#include "cache.h"

#include <cstring>
#include <filesystem>
#include <vector>

#include "hash.h"

namespace rh::tr {
namespace {

constexpr uint32_t kMagicArquivo = 0x31434852;  // "RHC1"
constexpr uint32_t kMagicBloco = 0x314B4C42;    // "BLK1"
constexpr uint32_t kMaxInsts = 1u << 16;

struct Cabecalho {
    uint32_t magic, versao_ir, versao_tradutor, reservado;
};
struct CabecalhoBloco {
    uint32_t magic, pc, bytes;
    uint8_t nivel, reservado[3];
    uint64_t hash;
    uint32_t n, reservado2;
};
static_assert(sizeof(CabecalhoBloco) == 32, "formato do cache");

void serializar(const Bloco& b, std::vector<uint8_t>& out) {
    CabecalhoBloco c{};
    c.magic = kMagicBloco;
    c.pc = b.pc;
    c.bytes = b.bytes;
    c.nivel = (uint8_t)b.nivel;
    c.hash = b.hash;
    c.n = (uint32_t)b.insts.size();
    out.resize(sizeof c + 16 * c.n + 8);
    std::memcpy(out.data(), &c, sizeof c);
    std::memcpy(out.data() + sizeof c, b.insts.data(), 16 * c.n);
    uint64_t soma = xxh3(out.data(), out.size() - 8);
    std::memcpy(out.data() + out.size() - 8, &soma, 8);
}

}  // namespace

CacheTraducao::CacheTraducao(std::string arquivo, uint32_t versao) : arquivo_(std::move(arquivo)), versao_(versao) {}

CacheTraducao::~CacheTraducao() {
    if (f_) std::fclose(f_);
}

size_t CacheTraducao::abrir() {
    std::lock_guard<std::mutex> l(mu_);
    por_pc_.clear();
    total_ = 0;
    registros_no_arquivo_ = 0;
    std::FILE* f = std::fopen(arquivo_.c_str(), "rb");
    if (f) {
        Cabecalho h{};
        if (std::fread(&h, sizeof h, 1, f) == 1 && h.magic == kMagicArquivo && h.versao_ir == kVersaoIR &&
            h.versao_tradutor == versao_) {
            std::vector<uint8_t> buf;
            for (;;) {
                CabecalhoBloco c{};
                if (std::fread(&c, sizeof c, 1, f) != 1 || c.magic != kMagicBloco || c.n == 0 || c.n > kMaxInsts) break;
                buf.resize(sizeof c + 16 * c.n + 8);
                std::memcpy(buf.data(), &c, sizeof c);
                if (std::fread(buf.data() + sizeof c, 16 * c.n + 8, 1, f) != 1) break;  // cortado: ignora o resto
                uint64_t soma;
                std::memcpy(&soma, buf.data() + buf.size() - 8, 8);
                if (soma != xxh3(buf.data(), buf.size() - 8)) break;
                Bloco b;
                b.pc = c.pc;
                b.bytes = c.bytes;
                b.hash = c.hash;
                b.nivel = (Nivel)c.nivel;
                b.insts.resize(c.n);
                std::memcpy(b.insts.data(), buf.data() + sizeof c, 16 * c.n);
                if (!validar(b)) continue;
                registros_no_arquivo_++;
                guardar_na_memoria(std::move(b));
            }
        }
        std::fclose(f);
    }
    return total_;
}

void CacheTraducao::guardar_na_memoria(Bloco b) {
    auto& lista = por_pc_[b.pc];
    for (auto& x : lista) {
        if (x.hash == b.hash && x.bytes == b.bytes) {
            if (b.nivel >= x.nivel) x = std::move(b);
            return;
        }
    }
    lista.push_back(std::move(b));
    total_++;
}

bool CacheTraducao::abrir_para_acrescentar() {
    if (f_) return true;
    std::error_code ec;
    auto pasta = std::filesystem::path(arquivo_).parent_path();
    if (!pasta.empty()) std::filesystem::create_directories(pasta, ec);
    // Arquivo novo ou de outra versão: começa do zero.
    bool valido = false;
    if (std::FILE* t = std::fopen(arquivo_.c_str(), "rb")) {
        Cabecalho h{};
        valido = std::fread(&h, sizeof h, 1, t) == 1 && h.magic == kMagicArquivo && h.versao_ir == kVersaoIR &&
                 h.versao_tradutor == versao_;
        std::fclose(t);
    }
    if (!valido) {
        std::FILE* n = std::fopen(arquivo_.c_str(), "wb");
        if (!n) return false;
        Cabecalho h{kMagicArquivo, kVersaoIR, versao_, 0};
        std::fwrite(&h, sizeof h, 1, n);
        std::fclose(n);
        registros_no_arquivo_ = 0;
    }
    f_ = std::fopen(arquivo_.c_str(), "ab");
    return f_ != nullptr;
}

bool CacheTraducao::procurar(uint32_t pc, const std::function<uint64_t(uint32_t)>& hash_de, Bloco& saida) const {
    std::lock_guard<std::mutex> l(mu_);
    auto it = por_pc_.find(pc);
    if (it == por_pc_.end()) return false;
    for (const Bloco& b : it->second) {
        if (hash_de(b.bytes) == b.hash) {
            saida = b;
            return true;
        }
    }
    return false;
}

std::vector<Bloco> CacheTraducao::blocos_rapidos() const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<Bloco> r;
    for (auto& [pc, lista] : por_pc_)
        for (auto& b : lista)
            if (b.nivel == Nivel::Rapido) r.push_back(b);
    return r;
}

bool CacheTraducao::gravar(const Bloco& b) {
    std::vector<uint8_t> reg;
    serializar(b, reg);
    std::lock_guard<std::mutex> l(mu_);
    for (auto& x : por_pc_[b.pc])
        if (x.hash == b.hash && x.bytes == b.bytes && x.nivel > b.nivel) return true;  // já tem um melhor
    guardar_na_memoria(b);
    if (!abrir_para_acrescentar()) return false;
    bool ok = std::fwrite(reg.data(), reg.size(), 1, f_) == 1;
    std::fflush(f_);
    registros_no_arquivo_++;
    const bool precisa_compactar = registros_no_arquivo_ > 64 && registros_no_arquivo_ > 2 * total_;
    if (precisa_compactar) {
        // compactar() pega o mutex de novo; faz aqui mesmo, já com o mutex.
        std::fclose(f_);
        f_ = nullptr;
        std::string tmp = arquivo_ + ".tmp";
        std::FILE* n = std::fopen(tmp.c_str(), "wb");
        if (!n) return ok;
        Cabecalho h{kMagicArquivo, kVersaoIR, versao_, 0};
        std::fwrite(&h, sizeof h, 1, n);
        for (auto& [pc, lista] : por_pc_)
            for (auto& bl : lista) {
                serializar(bl, reg);
                std::fwrite(reg.data(), reg.size(), 1, n);
            }
        std::fclose(n);
        std::error_code ec;
        std::filesystem::rename(tmp, arquivo_, ec);
        if (ec) std::filesystem::remove(tmp, ec);
        else registros_no_arquivo_ = total_;
    }
    return ok;
}

bool CacheTraducao::compactar() {
    std::lock_guard<std::mutex> l(mu_);
    if (f_) { std::fclose(f_); f_ = nullptr; }
    std::error_code ec;
    auto pasta = std::filesystem::path(arquivo_).parent_path();
    if (!pasta.empty()) std::filesystem::create_directories(pasta, ec);
    std::string tmp = arquivo_ + ".tmp";
    std::FILE* n = std::fopen(tmp.c_str(), "wb");
    if (!n) return false;
    Cabecalho h{kMagicArquivo, kVersaoIR, versao_, 0};
    std::fwrite(&h, sizeof h, 1, n);
    std::vector<uint8_t> reg;
    for (auto& [pc, lista] : por_pc_)
        for (auto& bl : lista) {
            serializar(bl, reg);
            std::fwrite(reg.data(), reg.size(), 1, n);
        }
    std::fclose(n);
    std::filesystem::rename(tmp, arquivo_, ec);
    if (ec) { std::filesystem::remove(tmp, ec); return false; }
    registros_no_arquivo_ = total_;
    return true;
}

size_t CacheTraducao::blocos() const {
    std::lock_guard<std::mutex> l(mu_);
    return total_;
}

size_t CacheTraducao::blocos_otimizados() const {
    std::lock_guard<std::mutex> l(mu_);
    size_t n = 0;
    for (auto& [pc, lista] : por_pc_)
        for (auto& b : lista) n += b.nivel == Nivel::Otimizado;
    return n;
}

}  // namespace rh::tr
