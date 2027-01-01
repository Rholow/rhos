#include "imagem.hpp"
#include "rhemu/remendos.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "libchdr/chd.h"
#include "miniz.h"
#include "pacote.hpp"
#include "rhemu/util.hpp"

namespace rhemu::leitor {

namespace {
struct Comum final : Imagem {
    std::unique_ptr<Fonte> a;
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

// Um bloco de LZ4 (o formato é uma sequência de "copie n bytes daqui" e "repita n bytes de trás"). Para quando a saída enche: o
// que sobra na entrada é só alinhamento.
size_t lz4(const uint8_t* e, size_t ne, uint8_t* d, size_t nd) {
    size_t i = 0, o = 0;
    const auto comprido = [&](size_t n) {
        if (n == 15) for (uint8_t x = 255; x == 255 && i < ne; n += x) x = e[i++];
        return n;
    };
    while (i < ne && o < nd) {
        const uint8_t t = e[i++];
        const size_t n = std::min({comprido(t >> 4), ne - i, nd - o});
        std::memcpy(d + o, e + i, n), i += n, o += n;
        if (i + 2 > ne || o == nd) break;
        const size_t atras = e[i] | e[i + 1] << 8;
        i += 2;
        if (!atras || atras > o) return 0;
        for (size_t k = std::min(comprido(t & 15) + 4, nd - o); k--; o++) d[o] = d[o - atras];
    }
    return o;
}

struct Mudo final : Imagem {   // uma faixa de música que não dá para ler
    size_t ler(uint64_t, void* d, size_t n) override { return std::memset(d, 0, n), n; }
};

// CISO: 24 bytes de cabeçalho e, por bloco, uma posição de 31 bits (deslocada por `alinha`). O bit 31 diz "sem compressão" na
// versão 1 e no ZSO; na versão 2, diz LZ4 (senão, deflate), e sem compressão é o bloco que ocupa o tamanho cheio.
struct Cso final : Blocos {
    static constexpr uint32_t kPagina = 4096;   // o índice de um DVD tem até 9 MB: só um pedaço dele fica na memória
    std::unique_ptr<Fonte> a;
    std::vector<uint8_t> indice, junto;
    uint64_t pagina = ~0ull, total = 0;
    int alinha = 0;
    bool zso = false, v2 = false;
    bool abrir(const uint8_t* c, std::string& erro) {
        tam = le32(c + 8) | (uint64_t)le32(c + 12) << 32;
        tam_bloco = le32(c + 16), alinha = c[21];
        zso = c[0] == 'Z', v2 = !zso && c[20] == 2;
        if (!zso && c[20] > 2) return erro = "este .cso é de uma versão que o RH-Emu não conhece (" + std::to_string(c[20]) + ")", false;
        if (!tam || tam_bloco < 512 || tam_bloco > 1u << 20 || tam_bloco & (tam_bloco - 1) || alinha > 16) return erro = "." + minusculo() + " estragado (cabeçalho)", false;
        total = (tam + tam_bloco - 1) / tam_bloco;
        if (24 + (total + 1) * 4 > a->tam) return erro = "." + minusculo() + " cortado", false;
        return true;
    }
    std::string minusculo() const { return zso ? "zso" : "cso"; }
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
        if (v2 ? ate >= de + tam_bloco : i >> 31) return a->ler(de, d, cheio) == cheio;
        if (ate <= de || ate - de > tam_bloco + 4096u + (1u << alinha)) return false;
        junto.resize((size_t)(ate - de));
        const size_t li = a->ler(de, junto.data(), junto.size());   // o último pode ter menos, por causa do alinhamento
        if (zso || (v2 && i >> 31)) return lz4(junto.data(), li, d, cheio) == cheio;
        return tinfl_decompress_mem_to_mem(d, tam_bloco, junto.data(), li, 0) >= cheio;
    }
};

uint16_t le16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }
uint8_t so_bcd(uint8_t v) { return (uint8_t)((v >> 4) * 10 + (v & 15)); }

// .pbp do PS1 (o PSISOIMG do popstation): o CD em blocos de 16 setores crus. Com mais de um disco, o PSTITLEIMG tem até cinco.
struct Pbp final : Blocos {
    struct Bloco { uint32_t pos; uint32_t tam; };
    std::unique_ptr<Fonte> a;
    std::vector<Bloco> b;
    std::vector<uint8_t> junto;
    uint64_t dados = 0;
    static bool discos(Fonte& a, std::vector<uint64_t>& r) {
        uint8_t c[40], m[12], t[20];
        r.clear();
        if (a.ler(0, c, 40) != 40 || std::memcmp(c, "\0PBP", 4)) return false;
        const uint64_t psar = le32(c + 36);
        if (a.ler(psar, m, 12) != 12) return false;
        if (!std::memcmp(m, "PSISOIMG", 8)) return r.push_back(psar), true;
        if (std::memcmp(m, "PSTITLEIMG", 10) || a.ler(psar + 0x200, t, 20) != 20) return false;
        for (int k = 0; k < 5 && le32(t + k * 4); k++) r.push_back(psar + le32(t + k * 4));
        return !r.empty();
    }
    bool abrir(uint64_t base, std::string& erro) {
        uint8_t m[12], t[1020];
        if (a->ler(base, m, 12) != 12 || std::memcmp(m, "PSISOIMG", 8) || a->ler(base + 0x800, t, sizeof t) != sizeof t) return erro = "o .pbp está estragado (disco do PS1)", false;
        std::vector<uint8_t> i(0x100000 - 0x4000);
        i.resize(a->ler(base + 0x4000, i.data(), i.size()));
        dados = base + 0x100000, tam_bloco = 16 * 2352, passo = 2352;
        for (size_t o = 0; o + 32 <= i.size(); o += 32) {
            const uint32_t p = le32(&i[o]), n = le32(&i[o + 4]) & 0xFFFF;   // alguns programas usam a metade de cima para outra coisa
            if (!n) break;
            b.push_back({p, n});
        }
        if (b.empty()) return erro = "o .pbp está estragado (índice do disco)", false;
        tam = (uint64_t)b.size() * tam_bloco;
        const auto lba = [](const uint8_t* q) { return (so_bcd(q[0]) * 60 + so_bcd(q[1])) * 75 + so_bcd(q[2]) - 150; };
        const int n = so_bcd(t[17]);                                         // entrada A1: a última faixa
        const int32_t fim = std::min<int32_t>(lba(t + 27), (int32_t)(tam / 2352));   // A2: onde o disco acaba
        for (int k = 0; k < n && k < 99; k++) {
            const uint8_t* q = t + 30 + k * 10;
            Faixa f;
            f.numero = so_bcd(q[2]), f.audio = !(q[0] & 0x40);
            f.musica = lba(q + 7);
            f.inicio = f.no_arquivo = k ? std::clamp(lba(q + 3), 0, std::max(f.musica, 0)) : 0;
            if (k && f.musica - f.inicio > 750) f.inicio = f.no_arquivo = f.musica;
            f.desloc = (uint64_t)f.no_arquivo * 2352;
            if (f.musica < 0 || (k && f.inicio < faixas.back().musica)) break;
            f.fim = fim;
            if (k) faixas.back().fim = f.inicio;
            faixas.push_back(f);
        }
        if (faixas.empty()) faixas.push_back(Faixa{}), faixas[0].fim = (int32_t)(tam / 2352);
        return true;
    }
    bool bloco(uint64_t n, uint8_t* d) override {
        if (n >= b.size()) return false;
        const Bloco& x = b[(size_t)n];
        if (x.tam >= tam_bloco) return a->ler(dados + x.pos, d, tam_bloco) == tam_bloco;
        junto.resize(x.tam);
        const size_t li = a->ler(dados + x.pos, junto.data(), junto.size());
        const size_t r = tinfl_decompress_mem_to_mem(d, tam_bloco, junto.data(), li, 0);
        if (r == TINFL_DECOMPRESS_MEM_TO_MEM_FAILED) return false;
        std::memset(d + r, 0, tam_bloco - r);   // o último bloco pode ser menor
        return true;
    }
};

// .cdi (DiscJuggler): os setores vêm soltos no arquivo e a descrição das sessões e das faixas fica no fim dele. A ordem dos
// campos é a do cdirip, como o Flycast lê.
struct Cdi final : Imagem {
    std::unique_ptr<Fonte> a;
    size_t ler(uint64_t pos, void* d, size_t n) override { return a->ler(pos, d, n); }
    static bool e_cdi(Fonte& a, uint32_t& versao, uint32_t& pos) {
        uint8_t c[8];
        if (a.tam < 64 || a.ler(a.tam - 8, c, 8) != 8) return false;
        versao = le32(c), pos = le32(c + 4);
        return versao >= 0x80000004 && versao <= 0x80000006 && pos && pos < a.tam;
    }
    bool abrir(uint32_t versao, uint32_t pos, std::string& erro) {
        static const uint8_t kMarca[20] = {0, 0, 1, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 1, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF};
        const uint64_t de = versao == 0x80000006 ? a->tam - pos : pos;
        std::vector<uint8_t> d((size_t)std::min<uint64_t>(a->tam - de, 1u << 20));
        if (a->ler(de, d.data(), d.size()) != d.size()) return erro = "o .cdi está cortado", false;
        const auto ruim = [&] { return erro = "o .cdi está estragado", false; };
        size_t o = 0;
        const auto cabe = [&](size_t n) { return o + n <= d.size(); };
        if (!cabe(2)) return ruim();
        const int sessoes = le16(&d[0]);
        uint64_t arq = 0;
        o = 2;
        for (int s = 0; s < sessoes; s++) {
            if (!cabe(2)) return ruim();
            const int n = le16(&d[o]);
            o += 2;
            for (int k = 0; k < n; k++) {
                if (!cabe(24)) return ruim();
                if (le32(&d[o])) o += 8;   // versão 3.00.780 em diante
                o += 4;
                if (!cabe(25) || std::memcmp(&d[o], kMarca, 20)) return ruim();
                o += 24;
                o += 1 + d[o] + 11 + 4 + 4;
                if (!cabe(12)) return ruim();
                o += le32(&d[o]) == 0x80000000 ? 12 : 4;
                o += 2;
                if (!cabe(60)) return ruim();
                const uint32_t pausa = le32(&d[o]), tamanho = le32(&d[o + 4]), modo = le32(&d[o + 14]), lba = le32(&d[o + 30]), todo = le32(&d[o + 34]), t = le32(&d[o + 54]);
                o += 58 + 29;
                if (versao != 0x80000004) {
                    if (!cabe(9)) return ruim();
                    const bool mais = le32(&d[o + 5]) == 0xFFFFFFFF;
                    o += mais ? 87 : 9;
                }
                const uint32_t setor = t == 0 ? 2048 : t == 1 ? 2336 : t == 2 ? 2352 : t == 4 ? 2448 : 0;
                if (!setor || modo > 2 || pausa > 1000000 || tamanho > 1000000 || lba > 1000000) return ruim();
                Faixa f;
                f.numero = (int)faixas.size() + 1, f.audio = modo == 0, f.passo = setor, f.tam_setor = setor == 2448 ? 2352 : setor;
                f.inicio = f.no_arquivo = f.musica = (int32_t)(lba + pausa) - 150;
                f.fim = f.musica + (int32_t)tamanho;
                f.desloc = arq + (uint64_t)pausa * setor;
                if (k) f.inicio -= (int32_t)pausa;                                   // a pausa antes da faixa
                if (k && f.audio) f.no_arquivo = f.inicio, f.desloc = arq;           // também tem som, no arquivo
                arq += (uint64_t)todo * setor;
                if (tamanho && f.desloc < a->tam) faixas.push_back(f);
            }
            o += versao == 0x80000004 ? 12 : 13;
        }
        passo = 2352;
        if (faixas.empty()) return erro = "o .cdi não tem faixas", false;
        for (size_t k = 0; k + 1 < faixas.size(); k++) faixas[k].fim = std::min(faixas[k].fim, faixas[k + 1].inicio);
        return true;
    }
};

struct FonteChd { std::unique_ptr<Fonte> a; uint64_t pos = 0; };
const core_file_callbacks kArquivoChd = {
    [](void* a) -> uint64_t { return static_cast<FonteChd*>(a)->a->tam; },
    [](void* d, size_t t, size_t n, void* a) -> size_t {
        auto& x = *static_cast<FonteChd*>(a);
        const size_t k = t ? x.a->ler(x.pos, d, t * n) : 0;
        x.pos += k;
        return t ? k / t : 0;
    },
    [](void* a) -> int { delete static_cast<FonteChd*>(a); return 0; },
    [](void* a, int64_t o, int de) -> int {
        auto& x = *static_cast<FonteChd*>(a);
        x.pos = (de == SEEK_SET ? 0 : de == SEEK_CUR ? x.pos : x.a->tam) + (uint64_t)o;
        return 0;
    }};

struct Chd final : Blocos {
    chd_file* c = nullptr;
    ~Chd() override { if (c) chd_close(c); }
    bool abrir(std::unique_ptr<Fonte> a, std::string& erro) {
        const chd_error e = chd_open_core_file_callbacks(&kArquivoChd, new FonteChd{std::move(a)}, CHD_OPEN_READ, nullptr, &c);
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
            f.numero = num, f.audio = f.trocar = t == "AUDIO";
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

int Imagem::discos(const std::string& caminho) {
    if (caminho.size() < 4 || (caminho.back() | 32) != 'p') return 1;   // só o .pbp guarda mais de um
    std::string e;
    std::vector<uint64_t> d;
    const auto a = abrir_fonte(caminho, e);
    return a && Pbp::discos(*a, d) ? (int)d.size() : 1;
}

static std::unique_ptr<Imagem> abrir_sem_patch(const std::string& pedido, std::string& erro) {
    // "jogo.pbp|2" é o segundo disco do .pbp ('|' não existe em nome de arquivo no cartão).
    const size_t barra = pedido.rfind('|');
    const std::string caminho = pedido.substr(0, barra);
    const size_t disco = barra == pedido.npos ? 1 : (size_t)std::max(1, std::atoi(pedido.c_str() + barra + 1));
    auto a = abrir_fonte(caminho, erro);
    if (!a) return nullptr;
    uint8_t c[24] = {};
    const size_t n = a->ler(0, c, sizeof c);
    if (n == sizeof c && !std::memcmp(c, "MComprHD", 8)) {
        auto i = std::make_unique<Chd>();
        i->tipo = "CHD";
        if (!i->abrir(std::move(a), erro)) return nullptr;
        return i;
    }
    if (n == sizeof c && (!std::memcmp(c, "CISO", 4) || !std::memcmp(c, "ZISO", 4))) {
        auto i = std::make_unique<Cso>();
        i->tipo = c[0] == 'Z' ? "ZSO" : "CSO", i->a = std::move(a);
        if (!i->abrir(c, erro)) return nullptr;
        return i;
    }
    if (std::vector<uint64_t> d; n >= 4 && !std::memcmp(c, "\0PBP", 4) && Pbp::discos(*a, d)) {
        if (disco > d.size()) return erro = "o .pbp não tem o disco " + std::to_string(disco), nullptr;
        auto i = std::make_unique<Pbp>();
        i->tipo = "PBP", i->a = std::move(a);
        if (!i->abrir(d[disco - 1], erro)) return nullptr;
        return i;
    }
    if (n >= 4 && !std::memcmp(c, "\0PBP", 4)) return erro = "este .pbp não tem um disco do PS1", nullptr;
    if (uint32_t v = 0, p = 0; Cdi::e_cdi(*a, v, p)) {
        auto i = std::make_unique<Cdi>();
        i->tipo = "CDI", i->a = std::move(a);
        if (!i->abrir(v, p, erro)) return nullptr;
        return i;
    }
    auto i = std::make_unique<Comum>();
    i->tam = a->tam, i->a = std::move(a);
    return i;
}

// .wav de um .cue: o que interessa é o som, no formato do CD (44.100 Hz, estéreo, 16 bits). Outro formato é convertido na hora.
struct Onda final : Imagem {
    std::unique_ptr<Fonte> a;
    uint64_t dados = 0, quadros = 0;   // no arquivo
    uint32_t canais = 2, bits = 16, taxa = 44100, bloco = 4;
    bool abrir(std::string& erro) {
        uint8_t c[12], f[16];
        if (a->ler(0, c, 12) != 12 || std::memcmp(c, "RIFF", 4) || std::memcmp(c + 8, "WAVE", 4)) return erro = "não é um .wav", false;
        uint32_t formato = 0;
        for (uint64_t o = 12; a->ler(o, c, 8) == 8;) {
            const uint32_t n = le32(c + 4);
            if (!std::memcmp(c, "fmt ", 4) && n >= 16 && a->ler(o + 8, f, 16) == 16) formato = le16(f), canais = le16(f + 2), taxa = le32(f + 4), bloco = le16(f + 12), bits = le16(f + 14);
            if (!std::memcmp(c, "data", 4)) {
                dados = o + 8;
                quadros = bloco ? std::min<uint64_t>(n, a->tam - dados) / bloco : 0;
                break;
            }
            o += 8 + (uint64_t)n + (n & 1);
        }
        if ((formato != 1 && formato != 0xFFFE) || !quadros || !canais || !taxa || (bits != 8 && bits != 16 && bits != 24) || bloco != canais * bits / 8) return erro = "o .wav não é PCM comum", false;
        tam = quadros * 44100 / taxa * 4;
        return true;
    }
    size_t ler(uint64_t pos, void* d, size_t n) override {
        if (pos >= tam) return 0;
        n = (size_t)std::min<uint64_t>(n, tam - pos);
        if (canais == 2 && bits == 16 && taxa == 44100) return a->ler(dados + pos, d, n);
        const uint64_t q0 = pos / 4, q1 = (pos + n + 3) / 4, a0 = q0 * taxa / 44100, a1 = std::min<uint64_t>(q1 * taxa / 44100 + 2, quadros);
        std::vector<uint8_t> e((size_t)(a1 - a0) * bloco);
        e.resize(a->ler(dados + a0 * bloco, e.data(), e.size()) / bloco * bloco);
        if (e.empty()) return 0;
        const uint64_t tem = e.size() / bloco;
        const auto amostra = [&](uint64_t q, uint32_t canal) {
            const uint8_t* p = &e[(size_t)(std::min(q - a0, tem - 1) * bloco + std::min(canal, canais - 1) * bits / 8)];
            return bits == 8 ? (p[0] - 128) * 256 : (int)(int16_t)le16(p + (bits == 24));
        };
        for (size_t k = 0; k < n; k++) {
            const uint64_t q = (pos + k) / 4, x = q * taxa;
            const uint32_t canal = (uint32_t)((pos + k) % 4 / 2);
            const int f = (int)(x % 44100 * 256 / 44100), v = (amostra(x / 44100, canal) * (256 - f) + amostra(x / 44100 + 1, canal) * f) / 256;
            static_cast<uint8_t*>(d)[k] = (uint8_t)((pos + k) & 1 ? v >> 8 : v);
        }
        return n;
    }
};

// Prompt 4 (D-509): os patches de fã (xdelta e PPF) do jogo que está abrindo vão por cima da imagem já aberta.
std::unique_ptr<Imagem> Imagem::abrir(const std::string& pedido, std::string& erro) {
    return remendos::sobre_imagem(pedido, abrir_sem_patch(pedido, erro));
}

std::unique_ptr<Imagem> Imagem::abrir_faixa(const std::string& caminho, const std::string& tipo, std::string& erro) {
    std::string t = tipo;
    for (char& c : t) if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    if (t.empty() || t == "BINARY" || t == "MOTOROLA") {
        auto i = abrir(caminho, erro);
        if (i) i->trocar = t == "MOTOROLA";
        return i;
    }
    auto o = std::make_unique<Onda>();
    std::string e = t == "WAVE" ? "" : "o formato " + tipo + " não é lido";
    o->a = abrir_fonte(caminho, e);
    if (o->a && t == "WAVE" && o->abrir(e)) return o;
    avisar_dono("Uma faixa de música do .cue ficou sem som (" + e + ")");
    auto m = std::make_unique<Mudo>();
    m->tam = 2352 * 150;
    return m;
}

}  // namespace rhemu::leitor
