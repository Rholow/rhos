#include "imagem.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include "libchdr/chd.h"
#include "miniz.h"

namespace rhemu::leitor {

namespace {
struct Arquivo {
    FILE* f = nullptr;
    uint64_t pos = 0, tam = 0;
    ~Arquivo() { if (f) std::fclose(f); }
    bool abrir(const std::string& c) {
        const std::filesystem::path p(std::u8string(c.begin(), c.end()));
        std::error_code ec;
        tam = std::filesystem::file_size(p, ec);
#if defined(_WIN32)
        f = _wfopen(p.c_str(), L"rb");
#else
        f = std::fopen(c.c_str(), "rb");
#endif
        return f && !ec;
    }
    bool ir(uint64_t p) {
        if (p == pos) return true;   // lendo em ordem, o que já está no buffer do arquivo não se perde
#if defined(_WIN32)
        const bool ok = _fseeki64(f, (long long)p, SEEK_SET) == 0;
#else
        const bool ok = fseeko(f, (off_t)p, SEEK_SET) == 0;
#endif
        pos = ok ? p : ~0ull;
        return ok;
    }
    size_t ler(uint64_t p, void* d, size_t n) {
        if (!ir(p)) return 0;
        const size_t k = std::fread(d, 1, n, f);
        pos = k == n ? p + n : ~0ull;
        return k;
    }
};

struct Comum final : Imagem {
    std::unique_ptr<Arquivo> a;
    size_t ler(uint64_t pos, void* d, size_t n) override { return a->ler(pos, d, n); }
};

// Imagem em blocos: guarda os últimos quatro abertos (um jogo costuma ler de dois arquivos ao mesmo tempo).
struct Blocos : Imagem {
    uint32_t tam_bloco = 0;
    struct Guardado { uint64_t n = ~0ull, uso = 0; std::vector<uint8_t> d; } g[4];
    uint64_t vez = 0;
    virtual bool bloco(uint64_t n, uint8_t* d) = 0;
    size_t ler(uint64_t pos, void* d, size_t n) override {
        size_t lido = 0;
        if (pos >= tam) return 0;
        n = (size_t)std::min<uint64_t>(n, tam - pos);
        while (lido < n) {
            const uint64_t b = (pos + lido) / tam_bloco;
            const size_t o = (size_t)((pos + lido) % tam_bloco), k = std::min(n - lido, tam_bloco - o);
            Guardado* x = std::find_if(g, g + 4, [&](const Guardado& q) { return q.n == b; });
            if (x == g + 4) {
                x = std::min_element(g, g + 4, [](const Guardado& p, const Guardado& q) { return p.uso < q.uso; });
                x->n = ~0ull, x->d.resize(tam_bloco);
                if (!bloco(b, x->d.data())) return lido;
                x->n = b;
            }
            x->uso = ++vez;
            std::memcpy(static_cast<uint8_t*>(d) + lido, x->d.data() + o, k);
            lido += k;
        }
        return lido;
    }
};

uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// CISO: 24 bytes de cabeçalho e, por bloco, uma posição de 31 bits (deslocada por `alinha`); o bit 31 diz "sem compressão".
struct Cso final : Blocos {
    static constexpr uint32_t kPagina = 4096;   // o índice de um DVD tem até 9 MB: só um pedaço dele fica na memória
    std::unique_ptr<Arquivo> a;
    std::vector<uint8_t> indice, junto;
    uint64_t pagina = ~0ull, total = 0;
    int alinha = 0;
    bool abrir(const uint8_t* c, std::string& erro) {
        tam = le32(c + 8) | (uint64_t)le32(c + 12) << 32;
        tam_bloco = le32(c + 16), alinha = c[21];
        if (c[20] > 1) return erro = "este .cso é da versão 2 (LZ4), que o RH-Emu não lê; refaça com o maxcso no formato cso1", false;
        if (!tam || tam_bloco < 512 || tam_bloco > 1u << 20 || tam_bloco & (tam_bloco - 1) || alinha > 16) return erro = ".cso estragado (cabeçalho)", false;
        total = (tam + tam_bloco - 1) / tam_bloco;
        if (24 + (total + 1) * 4 > a->tam) return erro = ".cso cortado", false;
        return true;
    }
    bool posicao(uint64_t n, uint32_t& v) {
        if (n / kPagina != pagina) {
            const uint64_t p = n / kPagina;
            const size_t q = (size_t)std::min<uint64_t>(kPagina, total + 1 - p * kPagina) * 4;
            indice.resize(q), pagina = ~0ull;
            if (a->ler(24 + p * kPagina * 4, indice.data(), q) != q) return false;
            pagina = p;
        }
        v = le32(&indice[(size_t)(n % kPagina) * 4]);
        return true;
    }
    bool bloco(uint64_t n, uint8_t* d) override {
        uint32_t i = 0, f = 0;
        if (!posicao(n, i) || !posicao(n + 1, f)) return false;
        const uint64_t de = (uint64_t)(i & 0x7FFFFFFF) << alinha, ate = (uint64_t)(f & 0x7FFFFFFF) << alinha;
        const size_t cheio = (size_t)std::min<uint64_t>(tam_bloco, tam - n * tam_bloco);
        if (i >> 31) return a->ler(de, d, cheio) == cheio;
        if (ate <= de || ate - de > tam_bloco + 4096u + (1u << alinha)) return false;
        junto.resize((size_t)(ate - de));
        const size_t li = a->ler(de, junto.data(), junto.size());   // o último pode ter menos, por causa do alinhamento
        return tinfl_decompress_mem_to_mem(d, tam_bloco, junto.data(), li, 0) >= cheio;
    }
};

const core_file_callbacks kArquivoChd = {
    [](void* a) -> uint64_t { return static_cast<Arquivo*>(a)->tam; },
    [](void* d, size_t t, size_t n, void* a) -> size_t {
        auto& x = *static_cast<Arquivo*>(a);
        return t ? x.ler(x.pos, d, t * n) / t : 0;
    },
    [](void* a) -> int { delete static_cast<Arquivo*>(a); return 0; },
    [](void* a, int64_t o, int de) -> int {
        auto& x = *static_cast<Arquivo*>(a);
        const uint64_t base = de == SEEK_SET ? 0 : de == SEEK_CUR ? x.pos : x.tam;
        return x.ir(base + (uint64_t)o) ? 0 : -1;
    }};

struct Chd final : Blocos {
    chd_file* c = nullptr;
    ~Chd() override { if (c) chd_close(c); }
    bool abrir(std::unique_ptr<Arquivo> a, std::string& erro) {
        const chd_error e = chd_open_core_file_callbacks(&kArquivoChd, a.release(), CHD_OPEN_READ, nullptr, &c);
        if (e != CHDERR_NONE) {
            c = nullptr;
            return erro = e == CHDERR_REQUIRES_PARENT ? std::string("este .chd depende de outro .chd (é só uma diferença)") : std::string(".chd: ") + chd_error_string(e), false;
        }
        const chd_header& h = *chd_get_header(c);
        tam = h.logicalbytes, tam_bloco = h.hunkbytes;
        if (!tam || !tam_bloco) return erro = ".chd vazio", false;
        chd_set_cache_budget(c, 128u << 10);   // junta as leituras pequenas do microSD
        char m[512];
        uint32_t n = 0;
        int32_t lba = 0;
        uint64_t quadro = 0;
        passo = h.unitbytes;
        for (uint32_t k = 0; k < 99; k++) {
            int num = 0, quadros = 0, pre = 0, pos = 0, sobra = 0;
            char tipo_f[32] = "", sub[32] = "", ptipo[32] = "", psub[32] = "";
            std::memset(m, 0, sizeof m);
            if (chd_get_metadata(c, CDROM_TRACK_METADATA2_TAG, k, m, sizeof m - 1, &n, nullptr, nullptr) == CHDERR_NONE) {
                if (std::sscanf(m, "TRACK:%d TYPE:%31s SUBTYPE:%31s FRAMES:%d PREGAP:%d PGTYPE:%31s PGSUB:%31s POSTGAP:%d", &num, tipo_f, sub, &quadros, &pre, ptipo, psub, &pos) < 4) break;
            } else if (chd_get_metadata(c, CDROM_TRACK_METADATA_TAG, k, m, sizeof m - 1, &n, nullptr, nullptr) == CHDERR_NONE) {
                if (std::sscanf(m, "TRACK:%d TYPE:%31s SUBTYPE:%31s FRAMES:%d", &num, tipo_f, sub, &quadros) < 4) break;
            } else if (chd_get_metadata(c, GDROM_TRACK_METADATA_TAG, k, m, sizeof m - 1, &n, nullptr, nullptr) == CHDERR_NONE ||
                       chd_get_metadata(c, GDROM_OLD_METADATA_TAG, k, m, sizeof m - 1, &n, nullptr, nullptr) == CHDERR_NONE) {
                // `sobra`: setores vazios até a próxima faixa; já contam em FRAMES.
                if (std::sscanf(m, "TRACK:%d TYPE:%31s SUBTYPE:%31s FRAMES:%d PAD:%d PREGAP:%d PGTYPE:%31s PGSUB:%31s POSTGAP:%d", &num, tipo_f, sub, &quadros, &sobra, &pre, ptipo, psub, &pos) < 5) break;
                gd = true;
            } else break;
            const std::string t = tipo_f;
            if (num < 1 || num > 99 || sobra < 0 || sobra > quadros || quadros <= 0 || quadros > 1000000 || pre < 0 || pre > 1000000 || pos < 0 || pos > 1000000) return erro = ".chd com uma faixa inválida", false;
            Faixa f;
            f.numero = num, f.audio = t == "AUDIO";
            f.tam_setor = t == "MODE1" || t == "MODE2_FORM1" ? 2048 : t == "MODE2" || t == "MODE2_FORM_MIX" ? 2336 : 2352;
            if (!f.audio && t != "MODE1_RAW" && t != "MODE2_RAW" && f.tam_setor == 2352) return erro = ".chd com uma faixa do tipo " + t + ", que o RH-Emu não lê", false;
            const bool gravada = ptipo[0] == 'V';   // a pausa está na imagem e conta em FRAMES
            f.inicio = lba;
            f.no_arquivo = lba + (gravada || faixas.empty() ? 0 : pre);   // a pausa antes da primeira faixa fica antes do LBA 0
            f.musica = lba + (faixas.empty() && !gravada ? 0 : pre);
            f.fim = f.no_arquivo + quadros;
            f.desloc = quadro * passo;
            lba = f.fim + pos;
            quadro += ((uint64_t)quadros + 3) / 4 * 4;   // cada faixa começa num múltiplo de 4 setores
            faixas.push_back(f);
        }
        if (!faixas.empty() && (passo < 2352 || faixas.back().desloc >= tam)) return erro = ".chd de CD com o tamanho errado", false;
        for (size_t k = 0; k + 1 < faixas.size(); k++) faixas[k].fim = faixas[k + 1].inicio;
        return true;
    }
    bool bloco(uint64_t n, uint8_t* d) override { return chd_read(c, (uint32_t)n, d) == CHDERR_NONE; }
};
}  // namespace

std::unique_ptr<Imagem> Imagem::abrir(const std::string& caminho, std::string& erro) {
    auto a = std::make_unique<Arquivo>();
    if (!a->abrir(caminho)) return erro = "não consegui abrir " + caminho, nullptr;
    uint8_t c[24] = {};
    const size_t n = a->ler(0, c, sizeof c);
    a->pos = ~0ull;
    if (n == sizeof c && !std::memcmp(c, "MComprHD", 8)) {
        auto i = std::make_unique<Chd>();
        i->tipo = "CHD";
        if (!i->abrir(std::move(a), erro)) return nullptr;
        return i;
    }
    if (n == sizeof c && !std::memcmp(c, "CISO", 4)) {
        auto i = std::make_unique<Cso>();
        i->tipo = "CSO", i->a = std::move(a);
        if (!i->abrir(c, erro)) return nullptr;
        return i;
    }
    if (n >= 4 && !std::memcmp(c, "ZISO", 4)) return erro = "formato ZSO não é lido; use .iso, .chd ou .cso", nullptr;
    auto i = std::make_unique<Comum>();
    i->tam = a->tam, i->a = std::move(a);
    return i;
}

}  // namespace rhemu::leitor
