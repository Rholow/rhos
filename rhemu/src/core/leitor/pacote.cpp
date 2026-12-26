#include "pacote.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>

#include "../sistemas.hpp"
#include "imagem.hpp"
#include "miniz.h"
#include "rhemu/util.hpp"
extern "C" {
#include "../../../third_party/sete-zip/7z.h"
#include "../../../third_party/sete-zip/7zAlloc.h"
#include "../../../third_party/sete-zip/7zCrc.h"
#include "../../../third_party/sete-zip/Lzma2Dec.h"
#include "../../../third_party/sete-zip/LzmaDec.h"
}

namespace rhemu::leitor {

namespace fs = std::filesystem;
namespace {
constexpr uint64_t kNaMemoria = 4u << 20;        // até aqui, o que está no pacote fica na memória
constexpr uint64_t kParte = 0x7FF00000;          // o cartão em FAT32 não aceita arquivo de 4 GB: os abertos vão em partes
constexpr uint64_t kOlhar = 64u << 20;           // quanto se abre de um disco só para saber de que console ele é
constexpr size_t kPedaco = 256u << 10;

fs::path de(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string minusculas(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    return s;
}
uint32_t le16(const uint8_t* p) { return p[0] | p[1] << 8; }
uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
uint64_t le64(const uint8_t* p) { return le32(p) | (uint64_t)le32(p + 4) << 32; }

struct NoCartao final : Fonte {
    FILE* f = nullptr;
    uint64_t pos = 0;
    ~NoCartao() override { if (f) std::fclose(f); }
    bool abrir(const std::string& c) {
        const fs::path p = de(c);
        std::error_code ec;
        tam = fs::file_size(p, ec);
#if defined(_WIN32)
        f = _wfopen(p.c_str(), L"rb");
#else
        f = std::fopen(c.c_str(), "rb");
#endif
        return f && !ec;
    }
    size_t ler(uint64_t p, void* d, size_t n) override {
        if (p != pos) {   // lendo em ordem, o que já está no buffer do arquivo não se perde
#if defined(_WIN32)
            const bool ok = _fseeki64(f, (long long)p, SEEK_SET) == 0;
#else
            const bool ok = fseeko(f, (off_t)p, SEEK_SET) == 0;
#endif
            if (!ok) return pos = ~0ull, 0;
        }
        const size_t k = std::fread(d, 1, n, f);
        pos = k == n ? p + n : ~0ull;
        return k;
    }
};
struct Partes final : Fonte {
    std::vector<std::unique_ptr<NoCartao>> p;
    size_t ler(uint64_t pos, void* d, size_t n) override {
        size_t lido = 0;
        while (lido < n && pos + lido < tam) {
            const uint64_t a = pos + lido;
            const size_t k = (size_t)std::min<uint64_t>(n - lido, kParte - a % kParte), r = p[(size_t)(a / kParte)]->ler(a % kParte, (uint8_t*)d + lido, k);
            lido += r;
            if (r != k) break;
        }
        return lido;
    }
};
struct Janela final : Fonte {   // dentro do .zip, sem compressão
    std::unique_ptr<Fonte> f;
    uint64_t de_onde = 0;
    size_t ler(uint64_t pos, void* d, size_t n) override {
        return pos >= tam ? 0 : f->ler(de_onde + pos, d, (size_t)std::min<uint64_t>(n, tam - pos));
    }
};
struct Memoria final : Fonte {
    std::vector<uint8_t> d;
    size_t ler(uint64_t pos, void* s, size_t n) override {
        if (pos >= d.size()) return 0;
        n = std::min<size_t>(n, d.size() - (size_t)pos);
        std::memcpy(s, d.data() + pos, n);
        return n;
    }
};

using Saida = std::function<bool(const uint8_t*, size_t)>;   // false = já chega

struct Pacote {
    struct Item { std::string nome; uint64_t tam = 0; uint32_t crc = 0; bool tem_crc = false; };
    std::vector<Item> itens;
    std::unique_ptr<Fonte> f;
    virtual ~Pacote() = default;
    virtual bool abrir(std::string& erro) = 0;
    virtual bool extrair(size_t i, const Saida& sai, std::string& erro) = 0;
    virtual std::unique_ptr<Fonte> direto(size_t, const std::string&) { return nullptr; }   // sem compressão
    int achar(const std::string& nome) const {
        for (size_t k = 0; k < itens.size(); k++) if (itens[k].nome == nome) return (int)k;
        const std::string m = minusculas(nome);   // no cartão, maiúsculas e minúsculas são o mesmo nome
        for (size_t k = 0; k < itens.size(); k++) if (minusculas(itens[k].nome) == m) return (int)k;
        return -1;
    }
};

struct Zip final : Pacote {
    struct Extra { uint64_t pos = 0, junto = 0; uint32_t modo = 0; bool senha = false; };
    std::vector<Extra> ex;
    bool abrir(std::string& erro) override {
        std::vector<uint8_t> d((size_t)std::min<uint64_t>(f->tam, 65557 + 20));
        if (d.size() < 22 || f->ler(f->tam - d.size(), d.data(), d.size()) != d.size()) return erro = "o .zip está cortado", false;
        size_t k = d.size() - 22;
        while (k && le32(&d[k]) != 0x06054B50) k--;
        if (le32(&d[k]) != 0x06054B50) return erro = "não é um .zip, ou está cortado", false;
        const uint64_t aqui = f->tam - d.size() + k;
        uint64_t n = le16(&d[k + 10]), bytes = le32(&d[k + 12]), pos = le32(&d[k + 16]), fim = aqui;
        if (k >= 20 && le32(&d[k - 20]) == 0x07064B50) {   // zip64
            uint8_t z[56];
            const uint64_t p = le64(&d[k - 12]);
            if (f->ler(p, z, 56) == 56 && le32(z) == 0x06064B50) n = le64(z + 32), bytes = le64(z + 40), pos = le64(z + 48), fim = p;
        }
        if (bytes > 64u << 20 || bytes > fim) return erro = "o .zip está estragado (índice)", false;
        const uint64_t sobra = pos + bytes <= fim ? fim - pos - bytes : 0;   // alguma coisa colada antes do .zip
        d.resize((size_t)bytes);
        if (f->ler(pos + sobra, d.data(), d.size()) != d.size()) return erro = "o .zip está cortado", false;
        for (size_t o = 0; n-- && o + 46 <= d.size() && le32(&d[o]) == 0x02014B50;) {
            const uint8_t* c = &d[o];
            const size_t ln = le16(c + 28), lx = le16(c + 30), lc = le16(c + 32);
            if (o + 46 + ln + lx + lc > d.size()) break;
            Item i{std::string((const char*)c + 46, ln), le32(c + 24), le32(c + 16), true};
            Extra e{le32(c + 42), le32(c + 20), le16(c + 10), (le16(c + 8) & 1) != 0};
            for (size_t x = 46 + ln; x + 4 <= 46 + ln + lx; x += 4 + le16(c + x + 2)) {
                if (le16(c + x) != 1) continue;
                const uint8_t *p = c + x + 4, *pf = std::min(p + le16(c + x + 2), c + 46 + ln + lx);
                for (uint64_t* v : {&i.tam, &e.junto, &e.pos}) if (*v == 0xFFFFFFFF && p + 8 <= pf) *v = le64(p), p += 8;
                break;
            }
            e.pos += sobra;
            std::replace(i.nome.begin(), i.nome.end(), '\\', '/');
            if (!i.nome.empty() && i.nome.back() != '/') itens.push_back(i), ex.push_back(e);
            o += 46 + ln + lx + lc;
        }
        return true;
    }
    bool dados(size_t i, uint64_t& p, std::string& erro) {
        uint8_t c[30];
        if (ex[i].senha) return erro = itens[i].nome + " está com senha no .zip", false;
        if (f->ler(ex[i].pos, c, 30) != 30 || le32(c) != 0x04034B50) return erro = "o .zip está estragado em " + itens[i].nome, false;
        p = ex[i].pos + 30 + le16(c + 26) + le16(c + 28);
        return true;
    }
    std::unique_ptr<Fonte> direto(size_t i, const std::string& pac) override {
        std::string e;
        uint64_t p = 0;
        auto a = std::make_unique<NoCartao>();
        if (ex[i].modo != 0 || !dados(i, p, e) || !a->abrir(pac)) return nullptr;
        auto j = std::make_unique<Janela>();
        j->tam = itens[i].tam, j->de_onde = p, j->f = std::move(a);
        return j;
    }
    bool extrair(size_t i, const Saida& sai, std::string& erro) override {
        uint64_t p = 0, falta = ex[i].junto;
        if (!dados(i, p, erro)) return false;
        std::vector<uint8_t> e(kPedaco);
        const auto estragado = [&] { return erro = itens[i].nome + " está estragado no .zip", false; };
        if (ex[i].modo == 0) {
            for (falta = itens[i].tam; falta;) {
                const size_t k = (size_t)std::min<uint64_t>(falta, e.size());
                if (f->ler(p, e.data(), k) != k) return estragado();
                if (!sai(e.data(), k)) return true;
                p += k, falta -= k;
            }
            return true;
        }
        if (ex[i].modo != 8) return erro = "o .zip usa uma compressão que o RH-Emu não lê (método " + std::to_string(ex[i].modo) + "); refaça no modo comum (Deflate)", false;
        auto t = std::make_unique<tinfl_decompressor>();
        std::vector<uint8_t> j(TINFL_LZ_DICT_SIZE);
        tinfl_init(t.get());
        size_t oj = 0, tem = 0, oe = 0;
        for (;;) {
            if (oe == tem && falta) {
                tem = (size_t)std::min<uint64_t>(falta, e.size()), oe = 0;
                if (f->ler(p, e.data(), tem) != tem) return estragado();
                p += tem, falta -= tem;
            }
            size_t le = tem - oe, ls = j.size() - oj;
            const tinfl_status s = tinfl_decompress(t.get(), &e[0] + oe, &le, j.data(), j.data() + oj, &ls, falta ? TINFL_FLAG_HAS_MORE_INPUT : 0);
            oe += le;
            if (ls && !sai(&j[oj], ls)) return true;
            oj = (oj + ls) & (j.size() - 1);
            if (s == TINFL_STATUS_DONE) return true;
            if (s < 0 || (s == TINFL_STATUS_NEEDS_MORE_INPUT && oe == tem && !falta)) return estragado();
        }
    }
};

const ISzAlloc kMemoria7z = {[](ISzAllocPtr, size_t n) -> void* { return n ? std::malloc(n) : nullptr; }, [](ISzAllocPtr, void* p) { std::free(p); }};

struct Sete final : Pacote {
    struct Entrada {
        ISeekInStream v;
        Fonte* f;
        uint64_t pos;
    } en{};
    CLookToRead2 olha{};
    std::vector<uint8_t> junto;
    CSzArEx db{};
    std::vector<uint32_t> num;   // item → número no .7z
    ~Sete() override { SzArEx_Free(&db, &kMemoria7z); }
    bool abrir(std::string& erro) override {
        static std::once_flag uma;
        std::call_once(uma, [] { CrcGenerateTable(); });
        en.f = f.get(), en.pos = 0;
        en.v.Read = [](ISeekInStreamPtr p, void* d, size_t* n) -> SRes {
            auto& e = *(Entrada*)(void*)p;
            *n = e.f->ler(e.pos, d, (size_t)std::min<uint64_t>(*n, e.f->tam - std::min(e.pos, e.f->tam)));
            e.pos += *n;
            return SZ_OK;
        };
        en.v.Seek = [](ISeekInStreamPtr p, Int64* pos, ESzSeek o) -> SRes {
            auto& e = *(Entrada*)(void*)p;
            e.pos = (uint64_t)((o == SZ_SEEK_SET ? 0 : o == SZ_SEEK_CUR ? (Int64)e.pos : (Int64)e.f->tam) + *pos);
            *pos = (Int64)e.pos;
            return SZ_OK;
        };
        LookToRead2_CreateVTable(&olha, False);
        junto.resize(kPedaco);
        olha.realStream = &en.v, olha.buf = junto.data(), olha.bufSize = junto.size();
        LookToRead2_INIT(&olha)
        SzArEx_Init(&db);
        const SRes r = SzArEx_Open(&db, &olha.vt, &kMemoria7z, &kMemoria7z);
        if (r != SZ_OK) return erro = r == SZ_ERROR_NO_ARCHIVE ? "não é um .7z" : r == SZ_ERROR_UNSUPPORTED ? "o .7z está com senha ou usa uma compressão que o RH-Emu não lê" : r == SZ_ERROR_MEM ? "faltou memória para ler o .7z" : "o .7z está estragado ou cortado", false;
        std::vector<UInt16> u;
        for (uint32_t i = 0; i < db.NumFiles; i++) {
            if (SzArEx_IsDir(&db, i)) continue;
            u.resize(SzArEx_GetFileNameUtf16(&db, i, nullptr));
            SzArEx_GetFileNameUtf16(&db, i, u.data());
            std::u16string t(u.begin(), u.end());
            while (!t.empty() && !t.back()) t.pop_back();
            const std::u8string n = fs::path(t).generic_u8string();
            itens.push_back({std::string(n.begin(), n.end()), SzArEx_GetFileSize(&db, i), SzBitWithVals_Check(&db.CRCs, i) ? db.CRCs.Vals[i] : 0, SzBitWithVals_Check(&db.CRCs, i) != 0});
            num.push_back(i);
        }
        return true;
    }
    bool extrair(size_t i, const Saida& sai, std::string& erro) override {
        const uint32_t a = num[i], pasta = db.FileToFolder[a];
        uint64_t falta = itens[i].tam;
        if (pasta == (uint32_t)-1 || !falta) return true;
        uint64_t pula = db.UnpackPositions[a] - db.UnpackPositions[db.FolderToFile[pasta]];
        const auto estragado = [&](SRes r) {
            erro = r == SZ_ERROR_MEM ? "faltou memória para abrir " + itens[i].nome + " (o .7z foi feito com um dicionário grande demais; refaça com 64 MB ou menos)"
                 : r == SZ_ERROR_UNSUPPORTED ? "o .7z está com senha ou usa uma compressão que o RH-Emu não lê" : itens[i].nome + " está estragado no .7z";
            return false;
        };
        // Vários arquivos podem vir numa compressão só: o que vem antes deste é aberto e jogado fora.
        const auto passar = [&](const uint8_t* d, size_t n) {
            const size_t k = (size_t)std::min<uint64_t>(pula, n), m = (size_t)std::min<uint64_t>(falta, n - k);
            pula -= k, falta -= m;
            return (!m || sai(d + k, m)) && falta;
        };
        CSzData c;
        CSzFolder fo;
        c.Data = db.db.CodersData + db.db.FoCodersOffsets[pasta];
        c.Size = db.db.FoCodersOffsets[pasta + 1] - db.db.FoCodersOffsets[pasta];
        if (const SRes r = SzGetNextFolderItem(&fo, &c); r != SZ_OK) return estragado(r);
        const uint8_t* prop = db.db.CodersData + db.db.FoCodersOffsets[pasta] + fo.Coders[0].PropsOffset;
        const uint32_t metodo = fo.NumCoders == 1 ? fo.Coders[0].MethodID : ~0u;
        if (metodo != 0 && metodo != 0x21 && metodo != 0x30101) {   // com filtro (BCJ, Delta) ou PPMd: a pasta inteira na memória
            const uint64_t t = SzAr_GetFolderUnpackSize(&db.db, pasta);
            uint8_t* d = t < SIZE_MAX / 2 ? (uint8_t*)std::malloc((size_t)t) : nullptr;
            if (!d) return estragado(SZ_ERROR_MEM);
            const SRes r = SzAr_DecodeFolder(&db.db, pasta, &olha.vt, db.dataPos, d, (size_t)t, &kMemoria7z);
            if (r == SZ_OK) passar(d, (size_t)t);
            std::free(d);
            return r == SZ_OK || estragado(r);
        }
        const uint32_t s = db.db.FoStartPackStreamIndex[pasta];
        uint64_t p = db.dataPos + db.db.PackPositions[s], fim = db.dataPos + db.db.PackPositions[s + 1];
        std::vector<uint8_t> e(kPedaco), o(metodo ? kPedaco : 0);
        struct Lzma { CLzma2Dec d; ~Lzma() { Lzma2Dec_Free(&d, &kMemoria7z); } } l;
        Lzma2Dec_CONSTRUCT(&l.d)
        if (metodo) {
            const SRes r = metodo == 0x21 ? fo.Coders[0].PropsSize != 1 ? SZ_ERROR_DATA : Lzma2Dec_Allocate(&l.d, prop[0], &kMemoria7z)
                                          : LzmaDec_Allocate(&l.d.decoder, prop, fo.Coders[0].PropsSize, &kMemoria7z);
            if (r != SZ_OK) return estragado(r);
            if (metodo == 0x21) Lzma2Dec_Init(&l.d);
            else LzmaDec_Init(&l.d.decoder);
        }
        while (falta) {
            const size_t k = (size_t)std::min<uint64_t>(fim - p, e.size());
            if (!k || f->ler(p, e.data(), k) != k) return estragado(SZ_ERROR_DATA);
            p += k;
            if (!metodo) {
                if (!passar(e.data(), k)) return true;
                continue;
            }
            for (size_t oe = 0;;) {
                SizeT ls = o.size(), le = k - oe;
                ELzmaStatus st;
                const SRes r = metodo == 0x21 ? Lzma2Dec_DecodeToBuf(&l.d, o.data(), &ls, &e[0] + oe, &le, LZMA_FINISH_ANY, &st)
                                              : LzmaDec_DecodeToBuf(&l.d.decoder, o.data(), &ls, &e[0] + oe, &le, LZMA_FINISH_ANY, &st);
                if (r != SZ_OK) return estragado(r);
                oe += le;
                if (ls && !passar(o.data(), ls)) return true;
                if (!ls && !le) {
                    if (oe < k) return estragado(SZ_ERROR_DATA);
                    break;
                }
            }
        }
        return true;
    }
};

std::unique_ptr<Pacote> abrir_pacote(const std::string& c, std::string& erro) {
    auto a = std::make_unique<NoCartao>();
    uint8_t m[6] = {};
    if (!a->abrir(c)) return erro = "não consegui abrir " + c, nullptr;
    a->ler(0, m, 6);
    std::unique_ptr<Pacote> p;
    if (!std::memcmp(m, "7z\xBC\xAF\x27\x1C", 6)) p = std::make_unique<Sete>();
    else p = std::make_unique<Zip>();
    p->f = std::move(a);
    if (!p->abrir(erro)) return nullptr;
    return p;
}

std::recursive_mutex g_mu;       // um disco é aberto por vez (o jogo e o Pré-converter podem pedir o mesmo)
std::string g_abertos;
thread_local pacote::Andamento g_andamento;
thread_local int g_so_olhar = 0;

std::string pasta_abertos() {
    if (!g_abertos.empty()) return g_abertos;
    std::error_code ec;
    const auto t = (fs::temp_directory_path(ec) / "rhemu-abertos").u8string();
    return std::string(t.begin(), t.end());
}

std::unique_ptr<Partes> ja_aberto(const std::string& base, uint64_t tam) {
    auto r = std::make_unique<Partes>();
    r->tam = tam;
    uint64_t soma = 0;
    for (uint64_t k = 0; k * kParte < tam; k++) {
        auto a = std::make_unique<NoCartao>();
        if (!a->abrir(base + "." + std::to_string(k))) return nullptr;
        soma += a->tam;
        r->p.push_back(std::move(a));
    }
    if (soma != tam) return nullptr;
    return r;
}

std::unique_ptr<Fonte> abrir_dentro(const std::string& pac, const std::string& entrada, std::string& erro) {
    std::lock_guard<std::recursive_mutex> t(g_mu);
    auto p = abrir_pacote(pac, erro);
    if (!p) return nullptr;
    const int i = p->achar(entrada);
    if (i < 0) return erro = "o pacote " + pac + " não tem " + entrada, nullptr;
    const Pacote::Item it = p->itens[(size_t)i];
    if (auto d = p->direto((size_t)i, pac)) return d;
    const bool olhar = g_so_olhar > 0;
    std::string chave = pac + "|" + entrada + "|" + std::to_string(it.tam) + "|" + std::to_string(it.crc) + "|" + std::to_string(p->f->tam);
    const std::string pasta = pasta_abertos(), nome = hex64(xxh3(chave.data(), chave.size())), base = juntar(pasta, nome);
    if (it.tam > kNaMemoria)
        if (auto d = ja_aberto(base, it.tam)) {
            std::error_code ec;   // a data diz quais são os mais antigos, na hora de apagar
            for (size_t k = 0; k < d->p.size() && !olhar; k++) fs::last_write_time(de(base + "." + std::to_string(k)), fs::file_time_type::clock::now(), ec);
            return d;
        }
    if (olhar || it.tam <= kNaMemoria) {
        auto m = std::make_unique<Memoria>();
        const uint64_t max = std::min<uint64_t>(it.tam, olhar ? kOlhar : kNaMemoria);
        m->tam = it.tam;
        if (!p->extrair((size_t)i, [&](const uint8_t* d, size_t n) {
                m->d.insert(m->d.end(), d, d + std::min<uint64_t>(n, max - m->d.size()));
                return m->d.size() < max;
            }, erro)) return nullptr;
        return m;
    }
    std::error_code ec;
    fs::create_directories(de(pasta), ec);
    const auto livre = [&] { const auto s = fs::space(de(pasta), ec); return ec || !s.capacity ? ~0ull : (uint64_t)s.available; };
    constexpr uint64_t kFolga = 64u << 20;
    if (livre() < it.tam + kFolga) pacote::apagar_abertos(it.tam + kFolga - livre(), nome);
    if (const uint64_t l = livre(); l < it.tam + kFolga)
        return erro = "não cabe no cartão: " + entrada + " aberto ocupa " + std::to_string(it.tam >> 20) + " MB, e sobram " + std::to_string(l >> 20) + " MB", nullptr;
    anotar("Abrindo %s (%llu MB) de dentro de %s: fica em %s.", entrada.c_str(), (unsigned long long)(it.tam >> 20), pac.c_str(), pasta.c_str());
    std::vector<std::string> feitos;
    FILE* f = nullptr;
    uint64_t feito = 0, visto = 0;
    uint32_t crc = 0;
    bool grava = true, segue = true;
    const auto parte = [&] {
        if (f && std::fclose(f)) grava = false;
        f = nullptr;
    };
    const bool ok = p->extrair((size_t)i, [&](const uint8_t* d, size_t n) {
        crc = (uint32_t)mz_crc32(crc, d, n);
        while (n) {
            if (feito % kParte == 0 && (parte(), true)) {
                feitos.push_back(base + "." + std::to_string(feito / kParte));
#if defined(_WIN32)
                f = _wfopen(de(feitos.back() + ".tmp").c_str(), L"wb");
#else
                f = std::fopen((feitos.back() + ".tmp").c_str(), "wb");
#endif
            }
            const size_t k = (size_t)std::min<uint64_t>(n, kParte - feito % kParte);
            if (!f || std::fwrite(d, 1, k, f) != k) return grava = false;
            d += k, n -= k, feito += k;
        }
        if (g_andamento && feito - visto >= 2u << 20) visto = feito, segue = g_andamento(entrada, feito, it.tam);
        return segue;
    }, erro);
    parte();
    if (!ok || !grava || !segue || feito != it.tam) {
        for (const auto& x : feitos) fs::remove(de(x + ".tmp"), ec);
        if (!grava) erro = "não consegui gravar no cartão ao abrir " + entrada;
        else if (!segue) erro = "você cancelou";
        else if (ok) erro = entrada + " está cortado no pacote";
        return nullptr;
    }
    if (it.tem_crc && crc != it.crc) avisar_dono("O pacote está estragado (a soma não bate): o jogo pode falhar");
    for (const auto& x : feitos) fs::remove(de(x), ec), fs::rename(de(x + ".tmp"), de(x), ec);
    auto d = ja_aberto(base, it.tam);
    if (!d) erro = "não consegui ler de volta " + entrada;
    return d;
}

int nota(const std::string& nome) {   // o que abrir num pacote com vários arquivos
    static const char* const ordem[] = {".m3u", ".cue", ".gdi", ".chd", ".cdi", ".cso", ".zso", ".pbp", ".iso", ".img", ".bin", ".exe"};
    const std::string m = minusculas(nome);
    for (size_t k = 0; k < std::size(ordem); k++) if (m.ends_with(ordem[k])) return 40 - (int)k;
    return 60;   // cartucho com a extensão do console
}

// "Jogo (Disc 2) (Europe).chd" = disco 2 de "jogo (disc #) (europe)". O número vem depois de disc, disk, disco, cd ou dvd.
bool marca_de_disco(const std::string& arquivo, std::string& chave, int& n) {
    std::string m = minusculas(arquivo.substr(0, arquivo.find_last_of('.')));
    const auto letra = [](char c) { return std::isalnum((unsigned char)c) != 0; };
    for (const char* p : {"disco", "disc", "disk", "dvd", "cd"}) {
        const size_t t = std::strlen(p);
        for (size_t i = m.find(p); i != m.npos; i = m.find(p, i + 1)) {
            if (i == 0 || letra(m[i - 1])) continue;
            size_t a = i + t;
            while (a < m.size() && (m[a] == ' ' || m[a] == '_' || m[a] == '-')) a++;
            size_t b = a;
            while (b < m.size() && b < a + 2 && std::isdigit((unsigned char)m[b])) b++;
            if (b == a || (b < m.size() && letra(m[b])) || !(n = std::atoi(m.substr(a, b - a).c_str()))) continue;
            chave = m.substr(0, a) + "#" + m.substr(b);
            return true;
        }
    }
    return false;
}
// Os irmãos de `nome` na lista, um por número; com dois formatos do mesmo disco, o melhor deles.
std::map<int, std::string> irmaos(const std::string& nome, const std::vector<std::string>& lista) {
    const auto so = [](const std::string& c) { return c.substr(c.find_last_of("/\\") + 1); };
    const auto vale = [&](const std::string& c) { return pacote::e_pacote(c) ? 50 : nota(c); };
    std::map<int, std::string> r;
    std::string chave, k;
    int n = 0, eu = 0;
    if (!marca_de_disco(so(nome), chave, eu)) return r;
    r[eu] = nome;
    for (const std::string& c : lista) {
        if (nota(c) == 60 && !pacote::e_pacote(c)) continue;
        if (!marca_de_disco(so(c), k, n) || k != chave || n == eu) continue;
        std::string& x = r[n];
        if (x.empty() || vale(c) > vale(x) || (vale(c) == vale(x) && c < x)) x = c;
    }
    return r;
}
bool e_m3u(const std::string& c) { return c.size() > 4 && minusculas(c.substr(c.size() - 4)) == ".m3u"; }
}  // namespace

std::unique_ptr<Fonte> abrir_fonte(const std::string& caminho, std::string& erro) {
    std::string p, e;
    if (pacote::dentro(caminho, &p, &e)) return abrir_dentro(p, e, erro);
    auto a = std::make_unique<NoCartao>();
    if (!a->abrir(caminho)) return erro = "não consegui abrir " + caminho, nullptr;
    return a;
}

namespace pacote {

bool e_pacote(const std::string& c) {
    const std::string m = minusculas(c.size() > 4 ? c.substr(c.size() - 4) : c);
    return m == ".zip" || m.ends_with(".7z");
}
bool dentro(const std::string& c, std::string* pac, std::string* ent) {
    const std::string m = minusculas(c);
    for (size_t b = 0; (b = m.find_first_of("/\\", b + 1)) != m.npos;) {
        if (!e_pacote(m.substr(0, b))) continue;
        std::error_code ec;
        if (!fs::is_regular_file(de(c.substr(0, b)), ec)) continue;   // uma pasta também pode se chamar "x.zip"
        if (pac) *pac = c.substr(0, b);
        if (ent) *ent = c.substr(b + 1), std::replace(ent->begin(), ent->end(), '\\', '/');
        return true;
    }
    return false;
}
namespace {
std::string primeiro_do_m3u(const std::string& c, std::string* erro) {
    std::string e;
    for (const std::string& x : linhas_m3u(c))
        if (const std::string j = jogo(x, &e); !j.empty() && rhemu::existe(j.substr(0, j.find('|')))) return j;
    if (erro) *erro = "o .m3u não cita nenhum disco que esteja no cartão";
    return {};
}
}  // namespace
std::string jogo(const std::string& c, std::string* erro) {
    std::error_code ec;
    if (e_m3u(c)) return primeiro_do_m3u(c, erro);
    if (!e_pacote(c) || !fs::is_regular_file(de(c), ec)) return c;
    std::string e, melhor;
    std::lock_guard<std::recursive_mutex> t(g_mu);
    const auto p = abrir_pacote(c, e);
    if (!p) return erro ? *erro = e, "" : "";
    const std::string pasta = c.substr(0, c.find_last_of("/\\") + 1);
    std::pair<int, uint64_t> maior{-1, 0};
    for (const auto& i : p->itens) {
        const std::string nome = i.nome.substr(i.nome.find_last_of('/') + 1);
        if (nome.empty() || nome[0] == '.' || e_pacote(nome) || i.nome.rfind("__MACOSX/", 0) == 0 || sistema_do_caminho(pasta + nome).empty()) continue;
        const std::pair<int, uint64_t> n{nota(nome), i.tam};
        if (n > maior) maior = n, melhor = i.nome;
    }
    if (melhor.empty()) return erro ? *erro = "o pacote não tem um jogo que o RH-Emu reconheça", "" : "";
    if (e_m3u(melhor)) return primeiro_do_m3u(c + "/" + melhor, erro);
    std::vector<std::string> todos;
    for (const auto& i : p->itens) todos.push_back(i.nome);
    if (const auto v = irmaos(melhor, todos); !v.empty()) melhor = v.begin()->second;   // com vários discos, o primeiro
    return c + "/" + melhor;
}
std::vector<std::string> linhas_m3u(const std::string& c) {
    std::vector<uint8_t> d;
    std::vector<std::string> r;
    std::string e;
    if (!ler_arquivo(c, d, e)) return r;
    if (d.size() > 65536) d.resize(65536);
    std::string s(d.begin(), d.end()), linha;
    if (s.rfind("\xEF\xBB\xBF", 0) == 0) s.erase(0, 3);
    for (size_t i = 0; i <= s.size(); i++) {
        if (i < s.size() && s[i] != '\n' && s[i] != '\r') { linha += s[i]; continue; }
        while (!linha.empty() && (linha.back() == ' ' || linha.back() == '\t')) linha.pop_back();
        linha.erase(0, linha.find_first_not_of(" \t"));
        std::replace(linha.begin(), linha.end(), '\\', '/');
        while (linha.rfind("./", 0) == 0) linha.erase(0, 2);
        if (!linha.empty() && linha[0] != '#' && !e_m3u(linha)) {
            const bool inteiro = linha[0] == '/' || linha.find(":/") != linha.npos;
            r.push_back(inteiro ? linha : c.substr(0, c.find_last_of("/\\") + 1) + linha);
        }
        linha.clear();
    }
    return r;
}
std::vector<std::string> discos(const std::string& c, size_t& qual, std::string* erro) {
    std::vector<std::string> r;
    qual = 0;
    const auto juntar = [&](const std::string& x, std::string* e) {
        const std::string j = jogo(x, e);
        if (j.empty() || !rhemu::existe(j.substr(0, j.find('|')))) return anotar("O disco %s não está no cartão", x.c_str()), false;
        const int n = j.find('|') == j.npos && minusculas(j).ends_with(".pbp") ? Imagem::discos(j) : 1;
        if (n <= 1) r.push_back(j);
        else for (int k = 1; k <= n; k++) r.push_back(j + "|" + std::to_string(k));
        return true;
    };
    std::lock_guard<std::recursive_mutex> t(g_mu);
    // O .m3u aberto, ou o que está dentro do pacote aberto.
    std::string lista = e_m3u(c) ? c : "", e;
    std::error_code ec;
    const bool pac = e_pacote(c) && fs::is_regular_file(de(c), ec);
    std::vector<std::string> todos;
    if (pac) if (const auto p = abrir_pacote(c, e)) for (const auto& i : p->itens) {
        todos.push_back(c + "/" + i.nome);
        if (lista.empty() && e_m3u(i.nome)) lista = todos.back();
    }
    if (!lista.empty()) {
        for (const std::string& x : linhas_m3u(lista)) juntar(x, &e);
        if (r.empty() && erro) *erro = "o .m3u não cita nenhum disco que esteja no cartão";
        return r;
    }
    const std::string meu = jogo(c, erro);
    if (meu.empty()) return r;
    if (pac && !irmaos(meu, todos).empty()) {   // vários discos no mesmo pacote
        for (const auto& [n, x] : irmaos(meu, todos)) juntar(x, &e);
        if (r.size() > 1) return r;
        r.clear();
    }
    if (std::string s; !pac && dentro(c, &s)) return r.push_back(meu), r;   // já é o caminho de um arquivo dentro de um pacote
    const std::string pasta = c.substr(0, c.find_last_of("/\\") + 1);
    todos.clear();
    for (fs::directory_iterator i(de(pasta.empty() ? "." : pasta), ec), f; !ec && i != f; i.increment(ec)) {
        const auto n = i->path().filename().u8string();
        if (i->is_regular_file(ec)) todos.push_back(pasta + std::string(n.begin(), n.end()));
    }
    for (const auto& [n, x] : irmaos(c, todos)) {
        if (x == c) qual = r.size();
        juntar(x, &e);
    }
    if (r.empty()) juntar(c, erro);
    return r;
}
bool existe(const std::string& c) {
    std::string p, e, erro;
    if (!dentro(c, &p, &e)) return false;
    std::lock_guard<std::recursive_mutex> t(g_mu);
    const auto a = abrir_pacote(p, erro);
    return a && a->achar(e) >= 0;
}
bool ler_inteiro(const std::string& c, std::vector<uint8_t>& d, std::string& erro, uint64_t max) {
    std::string p, e;
    if (!dentro(c, &p, &e)) return erro = "não achei " + c, false;
    std::lock_guard<std::recursive_mutex> t(g_mu);
    const auto a = abrir_pacote(p, erro);
    if (!a) return false;
    const int i = a->achar(e);
    if (i < 0) return erro = "o pacote " + p + " não tem " + e, false;
    const auto& it = a->itens[(size_t)i];
    max = std::min(max, it.tam);
    d.clear(), d.reserve((size_t)max);
    if (!max) return true;
    if (!a->extrair((size_t)i, [&](const uint8_t* q, size_t n) { return d.insert(d.end(), q, q + std::min<uint64_t>(n, max - d.size())), d.size() < max; }, erro)) return false;
    if (d.size() != max) return erro = e + " está cortado no pacote", false;
    if (max == it.tam && it.tem_crc && (uint32_t)mz_crc32(0, d.data(), d.size()) != it.crc) avisar_dono("O pacote está estragado (a soma não bate): o jogo pode falhar");
    return true;
}
void pasta_dos_abertos(const std::string& pasta) {
    std::lock_guard<std::recursive_mutex> t(g_mu);
    g_abertos = pasta;
}
uint64_t apagar_abertos(uint64_t quanto, const std::string& menos) {
    struct Um { fs::file_time_type quando; fs::path p; uint64_t n; };
    std::lock_guard<std::recursive_mutex> t(g_mu);
    std::vector<Um> v;
    std::error_code ec;
    const std::string pasta = pasta_abertos();
    for (const auto& x : fs::directory_iterator(de(pasta), ec)) {
        const auto n = x.path().filename().u8string();
        if (!x.is_regular_file(ec) || (!menos.empty() && std::string(n.begin(), n.end()).rfind(menos, 0) == 0)) continue;
        v.push_back({x.last_write_time(ec), x.path(), (uint64_t)x.file_size(ec)});
    }
    std::sort(v.begin(), v.end(), [](const Um& a, const Um& b) { return a.quando < b.quando; });
    uint64_t soltos = 0;
    for (const Um& x : v) {
        if (soltos >= quanto) break;
        if (fs::remove(x.p, ec)) soltos += x.n;   // o que está aberto num jogo não se apaga no Switch
    }
    if (soltos) anotar("Apagados %llu MB de discos abertos de .zip e .7z (o RH-Emu abre de novo quando precisar).", (unsigned long long)(soltos >> 20));
    return soltos;
}
void andamento(Andamento f) { g_andamento = std::move(f); }
SoOlhar::SoOlhar() { g_so_olhar++; }
SoOlhar::~SoOlhar() { g_so_olhar--; }

}  // namespace pacote
}  // namespace rhemu::leitor
