// RH-Emu — PS2: o caminho rápido do desenho pelo processador (D-373, refeito na D-442). As mesmas contas do Pintor (gs_software.cpp), oito
// pontos de cada vez, com a textura já aberta em 32 bits numa cópia linear. Vale para retângulos e triângulos que não leem a própria
// memória que escrevem; o resto fica com o Pintor. Os testes gs-rapido e gs-casos conferem um contra o outro.
// A ideia de guardar a textura aberta e só refazer o pedaço cuja memória mudou vem do desenho por processador do PCSX2 (GSTextureCacheSW);
// o código é nosso.
#pragma once
#include <array>
#include <bitset>
#include <unordered_map>

#include "gs_vetor.hpp"

namespace rhemu::ps2 {
namespace {
struct Faixa { uint32_t ini, n; };
Faixa paginas(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t x1, uint32_t y0, uint32_t y1) {   // em blocos de 256 bytes
    const FormaGs& f = formas_gs[forma_gs[psm & 63]];
    const uint32_t por = bw >> f.meia, a = (y0 >> f.alt) * por, b = (y1 >> f.alt) * por + (x1 >> (6 + f.meia)) + 1;
    return {(bp + (a << 5)) & 0x3FFF, (b - a) << 5};
}
bool cruza(const Faixa& a, const Faixa& b) { return ((b.ini - a.ini) & 0x3FFF) < a.n || ((a.ini - b.ini) & 0x3FFF) < b.n; }

// ---------------------------------------------------------------- texturas abertas
constexpr uint32_t kTijolo = 32;   // a textura é aberta em pedaços de 32×32
struct Textura {
    struct Chave {
        uint32_t bp = 0, bw = 0, psm = 0, l2 = 0, a = 0, ta = 0, pal = 0;   // l2: log2 da largura; a: altura
        bool operator==(const Chave&) const = default;
    } c;
    std::vector<uint32_t> px;
    std::vector<uint8_t> tem;              // por tijolo
    std::vector<uint32_t> versoes;         // das páginas que ela cobre, quando foi conferida
    uint32_t faltam = 0;                   // tijolos por abrir
    uint64_t vez = 0, geral = ~0ull;
    uint32_t ini = 0, np = 0;              // páginas de 8 KB
};
class Texturas {
public:
    explicit Texturas(const uint8_t* m) : m_(m) { versao_.fill(1); }
    void mudou(uint32_t pagina) { versao_[pagina & 511]++, geral_++; }
    void mudou(const Faixa& f) { for (uint32_t p = f.ini >> 5, n = std::min(512u, ((f.ini & 31) + f.n + 31) >> 5); n--; p++) versao_[p & 511]++; geral_++; }
    void paleta(const uint32_t* c) {
        if (tem_pal_ && !std::memcmp(pal_, c, sizeof pal_)) return;
        std::memcpy(pal_, c, sizeof pal_), tem_pal_ = true;
        uint64_t h = 1469598103934665603ull;
        for (int k = 0; k < 256; k += 2) { uint64_t v; std::memcpy(&v, c + k, 8), h = (h ^ v) * 0x9E3779B97F4A7C15ull, h ^= h >> 29; }
        const auto [i, novo] = nomes_.try_emplace(h);
        if (novo || std::memcmp(i->second.c.data(), c, sizeof pal_)) std::memcpy(i->second.c.data(), c, sizeof pal_), i->second.id = ++ids_;
        id_ = i->second.id;
        if (nomes_.size() > 2048) { nomes_.clear(); tem_pal_ = false; }   // os números não se repetem: as texturas velhas só ficam sem dono
    }
    const uint32_t* cores() const { return pal_; }
    // A textura deste estado, com o que mudou na memória já jogado fora. Nada é aberto aqui.
    Textura& pegar(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t l2, uint32_t a, uint32_t texa_lo, uint32_t texa_hi) {
        const uint32_t bits = bits_gs(psm);
        const Textura::Chave c{bp, bw, psm, l2, a, bits == 24 ? texa_lo : bits == 16 ? texa_lo | texa_hi << 16 : 0, bits <= 8 ? id_ : 0};
        Textura* t = nullptr;
        for (auto& k : todas_) if (k->c == c) { t = k.get(); break; }
        if (!t) t = &nova(c);
        t->vez = ++vez_;
        if (t->geral != geral_) {
            t->geral = geral_;
            bool igual = true;
            for (uint32_t k = 0; k < t->np; k++) { uint32_t& v = t->versoes[k]; const uint32_t w = versao_[(t->ini + k) & 511]; igual &= v == w, v = w; }
            if (!igual && t->faltam != t->tem.size()) std::fill(t->tem.begin(), t->tem.end(), 0), t->faltam = (uint32_t)t->tem.size();
        }
        return *t;
    }
    // Abre o que falta do retângulo (em pontos, com as pontas).
    void garantir(Textura& t, uint32_t u0, uint32_t v0, uint32_t u1, uint32_t v1) {
        if (!t.faltam) return;
        const uint32_t cols = 1u << (t.c.l2 - 5), L = 1u << t.c.l2;
        u1 = std::min(u1, L - 1), v1 = std::min(v1, t.c.a - 1);
        for (uint32_t j = v0 / kTijolo; j <= v1 / kTijolo; j++)
            for (uint32_t i = u0 / kTijolo; i <= u1 / kTijolo; i++) {
                uint8_t& tem = t.tem[j * cols + i];
                if (!tem) tem = 1, t.faltam--, abrir(t, i * kTijolo, j * kTijolo);
            }
    }

private:
    Textura& nova(const Textura::Chave& c) {
        const size_t tam = ((size_t)1 << c.l2) * c.a;
        while (!todas_.empty() && (total_ + tam > kMaxTexels || todas_.size() >= 256)) {   // sai a que está parada há mais tempo
            size_t v = 0;
            for (size_t k = 1; k < todas_.size(); k++) if (todas_[k]->vez < todas_[v]->vez) v = k;
            total_ -= todas_[v]->px.size();
            std::swap(todas_[v], todas_.back()), todas_.pop_back();
        }
        auto& t = todas_.emplace_back(std::make_unique<Textura>());
        t->c = c, t->px.resize(tam), total_ += tam;
        t->tem.assign(tam / (kTijolo * kTijolo), 0), t->faltam = (uint32_t)t->tem.size();
        const Faixa f = paginas(c.psm, c.bp, c.bw, (1u << c.l2) - 1, 0, c.a - 1);
        t->ini = f.ini >> 5, t->np = std::min(512u, ((f.ini & 31) + f.n + 31) >> 5);
        t->versoes.assign(t->np, 0);
        return *t;
    }
    template <int B>
    void linhas(Textura& t, uint32_t u, uint32_t v) {
        const uint32_t ta0 = t.c.ta & 255, aem = t.c.ta >> 15 & 1, ta1 = t.c.ta >> 16;
        LinhaGs li;
        for (uint32_t y = v; y < v + kTijolo; y++) {
            li.por(t.c.psm, t.c.bp, t.c.bw, y);
            uint32_t* o = &t.px[((size_t)y << t.c.l2) + u];
            for (uint32_t x = 0; x < kTijolo; x++) {
                const uint32_t a = li.em(u + x);
                uint32_t w;
                if constexpr (B == 8) { o[x] = pal_[m_[a >> 1]]; continue; }
                if constexpr (B == 4) { o[x] = pal_[m_[a >> 1] >> 4 * (a & 1) & 15]; continue; }
                std::memcpy(&w, m_ + (a >> 1 & ~3u), 4);
                w >>= 4 * (a & 7);
                if constexpr (B == 24) w &= 0xFFFFFF, w |= (aem && !w ? 0 : ta0) << 24;
                if constexpr (B == 16) w &= 0xFFFF, w = (abrir16_gs(w) & 0xFFFFFF) | (w >> 15 ? ta1 : aem && !w ? 0 : ta0) << 24;
                o[x] = w;
            }
        }
    }
    void abrir(Textura& t, uint32_t u, uint32_t v) {
        switch (bits_gs(t.c.psm)) {
            case 32: linhas<32>(t, u, v); break;
            case 24: linhas<24>(t, u, v); break;
            case 16: linhas<16>(t, u, v); break;
            case 8: linhas<8>(t, u, v); break;
            default: linhas<4>(t, u, v);
        }
    }
    static constexpr size_t kMaxTexels = 4u << 20;   // 16 MB
    struct Nome { std::array<uint32_t, 256> c; uint32_t id = 0; };
    const uint8_t* m_;
    std::vector<std::unique_ptr<Textura>> todas_;
    std::unordered_map<uint64_t, Nome> nomes_;
    std::array<uint32_t, 512> versao_;
    uint32_t pal_[256] = {}, id_ = 0, ids_ = 0;
    bool tem_pal_ = false;
    uint64_t geral_ = 0, vez_ = 0;
    size_t total_ = 0;
};

// ---------------------------------------------------------------- o que só depende do estado
struct Nivel {   // um nível da textura
    Textura* t = nullptr;
    const uint32_t* px = nullptr;
    uint32_t l2 = 0;
    uint32_t mu[2] = {}, mv[2] = {};      // repetir ou região: x & [0] | [1]; prender: entre [0] e [1]
    bool pu = false, pv = false;          // prender?
    float esc = 1.f;
    uint32_t lu = 0, lv = 0;              // até onde a cópia vai
    int32_t du0 = 0, du1 = -1, dv0 = 0, dv1 = -1;   // já aberto (todo o retângulo)
};
struct Plano {
    EstadoGs e{};
    bool simples = false, pronto = false, formato = false, usa_z = false, le_z = false, grava_z = false, cheio = false, rgb = false, date = false;
    uint32_t bits = 32, zbits = 32, masc = 0;
    bool nivel_fixo = true, linear = false;
    uint32_t nivel = 0, niveis = 1;       // niveis: quantos este estado pode usar
    Nivel n[7];
    int cx0 = 0, cy0 = 0, cx1 = -1, cy1 = -1;   // a caixa dos desenhos que já passaram por aqui
    bool caixa_livre = false;             // nela, nada do que se escreve é lido
    bool perto = false;                   // mas um tijolo aberto pode ter pegado pontos do que se escreve (fora do que é lido)
    bool aberta = false;                  // abrir_niveis() já passou
    bool marcada = false;                 // as páginas da caixa já foram anotadas (D-446)
    Faixa fc{}, fz{};                     // o que a caixa escreve
};

constexpr uint16_t kUm = 0xFFFF;
alignas(16) constexpr uint16_t kBordas[24] = {0, 0, 0, 0, 0, 0, 0, 0, kUm, kUm, kUm, kUm, kUm, kUm, kUm, kUm, 0, 0, 0, 0, 0, 0, 0, 0};
inline uint32_t fecha16(uint32_t v) { return (v >> 3 & 31) | (v >> 6 & 0x3E0) | (v >> 9 & 0x7C00) | (v >> 16 & 0x8000); }

struct Rapido {
    const Pintor& k;
    Plano& pl;
    Texturas& tx;
    const EstadoGs& e = k.e;
    const PrimGs& p = k.p;
    uint8_t* const m = k.m;
    const int eu = 2;                     // a metade que pinta: 0 ou 1 (faixas de 8 linhas); 2 = todas
    bool minha(int& y) const {            // esta linha é desta metade? Senão, `y` vai para o fim da faixa
        if (eu == 2 || (y >> 3 & 1) == eu) return true;
        y |= 7;
        return false;
    }

    // ------------------------------------------------ preparo
    static bool formato_certo(uint32_t f) {
        switch (f) { case PSMCT32: case PSMCT24: case PSMCT16: case PSMCT16S: case PSMZ32: case PSMZ24: case PSMZ16: case PSMZ16S: return true; default: return false; }
    }
    void por_estado() {
        pl.pronto = true, pl.caixa_livre = pl.perto = pl.marcada = pl.aberta = false, pl.cx1 = -1;
        pl.bits = k.bits, pl.zbits = k.zbits;
        pl.formato = formato_certo(e.fpsm);
        pl.date = (e.test_lo >> 14 & 1) && k.bits != 24;
        const uint32_t zt = e.test_lo >> 16 & 1 ? e.test_lo >> 17 & 3 : 1;
        pl.le_z = zt >= 2, pl.grava_z = !e.zmsk, pl.usa_z = pl.le_z || pl.grava_z;
        pl.rgb = (e.test_lo & 1) && (e.test_lo >> 12 & 3) == 3 && k.bits == 32;
        const uint32_t masc = e.fbmsk | (k.bits == 24 ? 0xFF000000u : 0);
        pl.masc = k.bits == 16 ? fecha16(masc) : masc;
        // `cheio`: cada ponto recebe a mesma cor e o mesmo Z, sem olhar para o que já está lá.
        pl.cheio = !k.tex && !k.mistura && !pl.le_z && !pl.date && !pl.masc && !(e.test_lo & 1) && zt == 1 && !(e.dthe && k.bits == 16) && (!pl.grava_z || k.zbits != 24);
        pl.simples = k.bits == 32 && k.zbits >= 24 && !pl.masc && !k.neblina && !pl.date && (e.colclamp || !k.mistura);
        if (!k.tex) return;
        pl.nivel_fixo = !(k.mxl || (k.mmin & 1) != k.mmag || k.mmin == 4) || k.lcm || k.fst;
        pl.linear = k.mmag, pl.nivel = 0;
        if (pl.nivel_fixo) por_nivel(0x3F800000, pl.linear, pl.nivel);
        pl.niveis = k.mxl && k.mmin >= 2 ? std::min(k.mxl, 6u) + 1 : 1;
        for (Nivel& n : pl.n) n.t = nullptr;
    }
    // O filtro e o nível para um Q, como em Pintor::amostra().
    void por_nivel(uint32_t q, bool& linear, uint32_t& nivel) const {
        linear = k.mmag, nivel = 0;
        if (!(k.mxl || (k.mmin & 1) != k.mmag || k.mmin == 4)) return;
        const int32_t lod = k.lcm ? k.K : -(((int32_t)(q >> 19 & 0xFFF) - (127 << 4)) * (1 << k.L)) + k.K;
        if (lod <= 0) return;
        linear = k.mmin == 1 || k.mmin >= 4;
        if (k.mmin >= 2) nivel = std::min({(uint32_t)(lod + 8) >> 4, k.mxl, 6u});
    }
    Nivel& nivel(uint32_t q) {
        Nivel& n = pl.n[q];
        if (n.t) return n;
        uint32_t bp = e.tex0_lo & 0x3FFF, bw = e.tex0_lo >> 14 & 63;
        if (q) {
            const uint32_t c = (q - 1) % 3, w = (q - 1) / 3 * 2, m0 = e.mip[w], m1 = e.mip[w + 1];
            bp = c == 0 ? m0 & 0x3FFF : c == 1 ? (m0 >> 20 | m1 << 12) & 0x3FFF : m1 >> 8 & 0x3FFF;
            bw = c == 0 ? m0 >> 14 & 63 : c == 1 ? m1 >> 2 & 63 : m1 >> 22 & 63;
        }
        n = {};
        n.esc = 1.f / (float)(1u << q);
        const auto eixo = [&](uint32_t modo, uint32_t t, uint32_t mn, uint32_t mx, uint32_t (&o)[2], bool& prende) -> uint32_t {   // devolve o tamanho alcançável
            switch (modo) {
                case 0: o[0] = t - 1, o[1] = 0, prende = false; return t;
                case 1: o[0] = 0, o[1] = t - 1, prende = true; return t;
                case 2: o[0] = mn, o[1] = mx, prende = true; return std::max(mn, mx) + 1;
                default: o[0] = mn, o[1] = mx, prende = false; return (mn | mx) + 1;
            }
        };
        n.lu = eixo(k.wms, std::max(1u, (1u << k.tw) >> q), k.minu >> q, k.maxu >> q, n.mu, n.pu);
        n.lv = eixo(k.wmt, std::max(1u, (1u << k.th) >> q), k.minv >> q, k.maxv >> q, n.mv, n.pv);
        n.l2 = 5;
        while (1u << n.l2 < n.lu) n.l2++;
        n.t = &tx.pegar(k.psm, bp, bw, n.l2, (n.lv + kTijolo - 1) & ~(kTijolo - 1), e.texa_lo & 0x80FF, e.texa_hi & 255);
        n.px = n.t->px.data();
        return n;
    }
    // Abre as texturas pequenas inteiras, logo antes de pintar: ler a memória antes das duas metades se encontrarem seria cedo (D-446).
    void abrir_niveis() {
        pl.aberta = true;
        if (!k.tex) return;
        for (uint32_t q = 0; q < pl.niveis; q++) {
            if (pl.nivel_fixo && q != pl.nivel) continue;
            Nivel& n = nivel(q);
            if (n.lu <= 64 && n.lv <= 64) tx.garantir(*n.t, 0, 0, n.lu - 1, n.lv - 1);
            if (!n.t->faltam) n.du1 = (int32_t)n.lu - 1, n.dv1 = (int32_t)n.lv - 1;
        }
    }
    void quero(Nivel& n, int32_t u0, int32_t v0, int32_t u1, int32_t v1) const {   // retângulo já dentro da cópia
        if (u0 >= n.du0 && u1 <= n.du1 && v0 >= n.dv0 && v1 <= n.dv1) return;
        if (n.du1 >= n.du0) u0 = std::min(u0, n.du0), u1 = std::max(u1, n.du1), v0 = std::min(v0, n.dv0), v1 = std::max(v1, n.dv1);
        tx.garantir(*n.t, (uint32_t)u0, (uint32_t)v0, (uint32_t)u1, (uint32_t)v1);
        // Tijolos inteiros: a próxima pergunta costuma cair no mesmo.
        n.du0 = u0 & ~31, n.dv0 = v0 & ~31, n.du1 = std::min(u1 | 31, (int32_t)n.lu - 1), n.dv1 = std::min(v1 | 31, (int32_t)n.lv - 1);
    }

    // Dá para usar? Só quando nada do que a primitiva escreve é lido por outro ponto dela.
    bool cabe() {
        if ((p.tipo != 3 && p.tipo != 6) || !pl.formato) return false;
        if (p.x1 > 2047 || p.y1 > 2047 || p.x0 < 0 || p.y0 < 0) return false;
        if (pl.caixa_livre && p.x0 >= pl.cx0 && p.y0 >= pl.cy0 && p.x1 <= pl.cx1 && p.y1 <= pl.cy1) return true;
        // A caixa cresce: primeiro tenta com ela toda, que serve para os próximos; se não der, só com esta primitiva.
        const int x1 = pl.cx1 < 0 ? p.x1 : std::max(p.x1, pl.cx1), y0 = pl.cx1 < 0 ? p.y0 : std::min(p.y0, pl.cy0), y1 = pl.cx1 < 0 ? p.y1 : std::max(p.y1, pl.cy1), x0 = pl.cx1 < 0 ? p.x0 : std::min(p.x0, pl.cx0);
        pl.cx0 = x0, pl.cy0 = y0, pl.cx1 = x1, pl.cy1 = y1;
        pl.marcada = pl.aberta = false;
        pl.caixa_livre = livre(x1, y0, y1);
        if (!pl.caixa_livre && !livre(p.x1, p.y0, p.y1)) return false;
        return true;
    }
    bool livre(int x1, int y0, int y1) {
        const Faixa cor = paginas(e.fpsm, e.fbp, e.fbw, (uint32_t)x1, (uint32_t)y0, (uint32_t)y1), z = paginas(e.zpsm, e.zbp, e.fbw, (uint32_t)x1, (uint32_t)y0, (uint32_t)y1);
        if (cor.n > 0x4000 || (pl.usa_z && (z.n > 0x4000 || cruza(cor, z)))) return false;
        pl.fc = cor, pl.fz = z;
        tx.mudou(cor);
        if (pl.grava_z) tx.mudou(z);
        if (!k.tex) return true;
        const auto sem = [&](const Faixa& t) { return t.n <= 0x4000 && !cruza(cor, t) && (!pl.grava_z || !cruza(z, t)); };
        for (uint32_t q = 0; q < pl.niveis; q++) {
            if (pl.nivel_fixo && q != pl.nivel) continue;
            Nivel& n = pl.n[q];
            n.t = nullptr;   // as versões mudaram: confere de novo
            nivel(q);
            const Faixa toda = paginas(k.psm, n.t->c.bp, n.t->c.bw, (1u << n.l2) - 1, 0, n.t->c.a - 1);
            pl.perto |= !sem(toda);   // os tijolos são de 32×32: podem ir além do que é lido
            // O pedaço que os desenhos alcançam, quando dá para saber; senão ela toda.
            uint32_t u1 = n.lu - 1, v0 = 0, v1 = n.lv - 1;
            if (!q && p.tipo == 6 && !pl.caixa_livre) alcance(u1, v0, v1);
            if (!sem(paginas(k.psm, n.t->c.bp, n.t->c.bw, u1, v0, v1))) return false;
        }
        return true;
    }
    // Retângulo sozinho: o canto mais longe que ele lê, com folga (é o caso de copiar uma parte da tela para outra).
    void alcance(uint32_t& u1, uint32_t& v0, uint32_t& v1) const {
        const float w = (float)(p.x1 - p.x0), h = (float)(p.y1 - p.y0);
        const auto um = [](float a, float b, uint32_t modo, uint32_t t, uint32_t& lo, uint32_t& hi) {
            const float l = std::min(a, b) - 3, u = std::max(a, b) + 3;
            if (!(l > -60000.f && u < 60000.f) || modo == 3 || (modo == 0 && (l < 0 || u >= (float)t))) return;
            lo = (uint32_t)std::clamp((int)l, (int)lo, (int)hi), hi = (uint32_t)std::clamp((int)u, (int)lo, (int)hi);
        };
        uint32_t u0 = 0;
        um(p.s[0], p.s[0] + p.s[1] * w, k.wms, 1u << k.tw, u0, u1);
        um(p.t[0], p.t[0] + p.t[2] * h, k.wmt, 1u << k.th, v0, v1);
    }

    // ------------------------------------------------ textura
    struct Rampa { float base, passo; };
    static Rampa rampa(const float (&s)[3], float fy) { return {s[0] + s[2] * fy, s[1]}; }
    struct LinhaTri { Rampa s, t, q; };

    static v8::I16 borda(v8::I32 a, v8::I32 b, bool prende, const uint32_t (&l)[2], v8::I16& x1) {   // x1: o vizinho da direita (ou de baixo)
        using namespace v8;
        if (prende) {
            const I16 x = satura(a, b), mn = i16((int)l[0]), mx = i16((int)l[1]);
            x1 = menor(maior(mais_um(x), mn), mx);
            return menor(maior(x, mn), mx);
        }
        const U16 x = pares((U16)a, (U16)b), e0 = u16(l[0]), ou = u16(l[1]);
        x1 = (I16)(((x + 1) & e0) | ou);
        return (I16)((x & e0) | ou);
    }
    // Oito pontos de um triângulo (fa e fb: a distância até o canto).
    template <bool linear>
    __attribute__((always_inline)) void amostra8(const LinhaTri& r, Nivel& n, bool nivelado, v8::F32 fa, v8::F32 fb, v8::U32& oa, v8::U32& ob) const {
        using namespace v8;
        F32 ua = r.s.base + r.s.passo * fa, ub = r.s.base + r.s.passo * fb, va = r.t.base + r.t.passo * fa, vb = r.t.base + r.t.passo * fb;
        if (!k.fst) {
            const F32 qa = r.q.base + r.q.passo * fa, qb = r.q.base + r.q.passo * fb;
            ua = ua / qa, ub = ub / qb, va = va / qa, vb = vb / qb;
        }
        if (nivelado) ua = ua * n.esc, ub = ub * n.esc, va = va * n.esc, vb = vb * n.esc;
        ua = v8::na_faixa(ua, -65536.f, 65536.f), ub = v8::na_faixa(ub, -65536.f, 65536.f), va = v8::na_faixa(va, -65536.f, 65536.f), vb = v8::na_faixa(vb, -65536.f, 65536.f);
        I32 iua, iub, iva, ivb;
        U16 fu{}, fv{};
        if (linear) {
            iua = piso(ua * 16.f) - 8, iub = piso(ub * 16.f) - 8, iva = piso(va * 16.f) - 8, ivb = piso(vb * 16.f) - 8;
            fu = pares((U16)iua, (U16)iub) & 15, fv = pares((U16)iva, (U16)ivb) & 15;
            iua = iua >> 4, iub = iub >> 4, iva = iva >> 4, ivb = ivb >> 4;
        } else {
            iua = piso(ua), iub = piso(ub), iva = piso(va), ivb = piso(vb);
        }
        I16 u1, v1;
        const I16 u0 = borda(iua, iub, n.pu, n.mu, u1), v0 = borda(iva, ivb, n.pv, n.mv, v1);
        if (n.t->faltam) abrir8(n, u0, v0, u1, v1);
        const int l2 = (int)n.l2;
        const auto lugar = [&](I16 u, I16 v, uint32_t* o) {
            const U32 a = (U32)cruza1((U16)u, (U16)v), b = (U32)cruza2((U16)u, (U16)v);
            poe(o, (a & 0xFFFF) + (a >> 16 << l2)), poe(o + 4, (b & 0xFFFF) + (b >> 16 << l2));
        };
        const uint32_t* const px = n.px;
        alignas(16) uint32_t i0[8], i1[8];
        lugar(u0, v0, i0);
        if (!linear) {
            oa = U32{px[i0[0]], px[i0[1]], px[i0[2]], px[i0[3]]}, ob = U32{px[i0[4]], px[i0[5]], px[i0[6]], px[i0[7]]};
            return;
        }
        lugar(u0, v1, i1);
        uint64_t c[8], b[8];
        if (todos((U16)(u1 == u0 + 1))) {
            for (int i = 0; i < 8; i++) std::memcpy(&c[i], px + i0[i], 8), std::memcpy(&b[i], px + i1[i], 8);
        } else {
            alignas(16) uint32_t j0[8], j1[8];
            lugar(u1, v0, j0), lugar(u1, v1, j1);
            for (int i = 0; i < 8; i++) c[i] = px[i0[i]] | (uint64_t)px[j0[i]] << 32, b[i] = px[i1[i]] | (uint64_t)px[j1[i]] << 32;
        }
        alignas(16) uint16_t wu[8], wv[8];
        poe(wu, fu), poe(wv, fv);
        U16 r4[4];
        for (int i = 0; i < 8; i += 2) {
            const U16 x = mistura16(c[i], b[i], wv[i]), y = mistura16(c[i + 1], b[i + 1], wv[i + 1]);   // primeiro na vertical: cabe em 12 bits
            const uint16_t f = wu[i], g = wu[i + 1];
            const U16 w{f, f, f, f, g, g, g, g};
            r4[i >> 1] = (U16)baixos((U64)x, (U64)y) * (16 - w) + (U16)altos((U64)x, (U64)y) * w;
        }
        oa = (U32)byte_alto(r4[0], r4[1]), ob = (U32)byte_alto(r4[2], r4[3]);
    }
    __attribute__((noinline)) void abrir8(Nivel& n, v8::I16 u0, v8::I16 v0, v8::I16 u1, v8::I16 v1) const {
        const v8::U16 mu = v8::menor((v8::U16)u0, (v8::U16)u1), mv = v8::menor((v8::U16)v0, (v8::U16)v1);
        const v8::I16 Mu = v8::maior(u0, u1), Mv = v8::maior(v0, v1);
        int a = 65535, b = 0, c = 65535, d = 0;
        for (int i = 0; i < 8; i++) a = std::min(a, (int)mu[i]), b = std::max(b, (int)Mu[i]), c = std::min(c, (int)mv[i]), d = std::max(d, (int)Mv[i]);
        quero(n, a, c, b, d);
    }

    // Num retângulo, u só depende de x e v só de y: as colunas se calculam uma vez, e cada linha da textura (já misturada na
    // horizontal) serve para todas as linhas da tela que caem nela.
    struct LinhaTex { int32_t v = -1; alignas(16) uint32_t c[2048]; alignas(16) uint16_t w[4 * 2048]; };
    struct Rasc { int32_t u0[2048], u1[2048], menor, maior, seguidos; uint16_t fu[2048]; alignas(16) uint32_t pronta[2048 + 16]; LinhaTex l[2]; };
    static Rasc& rasc() { static thread_local Rasc r; return r; }
    static void bordas(uint32_t modo, int32_t* x, int n, const uint32_t (&l)[2]) {
        const int a = (int)l[0], b = (int)l[1];
        if (modo == 1 || modo == 2) for (int i = 0; i < n; i++) x[i] = std::min(std::max(x[i], a), b);
        else for (int i = 0; i < n; i++) x[i] = (x[i] & a) | b;
    }
    void colunas(const Nivel& nv) const {
        Rasc& r = rasc();
        r.l[0].v = r.l[1].v = -1;
        const int n = p.x1 - p.x0 + 1;
        const float base = p.s[0] + p.s[2] * 0.f;
        for (int i = 0; i < n; i++) {
            float u = base + p.s[1] * (float)i;
            if (pl.nivel) u = u * nv.esc;
            u = na_faixa(u);
            const int32_t x = pl.linear ? (int32_t)std::floor(u * 16.f) - 8 : (int32_t)std::floor(u);
            r.fu[i] = (uint16_t)(x & 15), r.u0[i] = pl.linear ? x >> 4 : x, r.u1[i] = (x >> 4) + 1;
        }
        bordas(k.wms, r.u0, n, nv.mu);
        if (pl.linear) bordas(k.wms, r.u1, n, nv.mu);
        int32_t mn = r.u0[0], mx = mn, seg = -1, viz = -1;
        for (int i = 0; i < n; i++) mn = std::min(mn, r.u0[i]), mx = std::max(mx, r.u0[i]), seg &= -(int32_t)(r.u0[i] == r.u0[0] + i);
        if (pl.linear) for (int i = 0; i < n; i++) mn = std::min(mn, r.u1[i]), mx = std::max(mx, r.u1[i]), viz &= -(int32_t)(r.u1[i] == r.u0[i] + 1);
        r.menor = mn, r.maior = mx, r.seguidos = pl.linear ? viz : seg;
    }
    const LinhaTex& linha_tex(Nivel& nv, int32_t v, int guardar) const {
        using namespace v8;
        Rasc& r = rasc();
        if (r.l[0].v == v) return r.l[0];
        if (r.l[1].v == v) return r.l[1];
        LinhaTex& o = r.l[r.l[0].v == guardar ? 1 : 0];
        o.v = v;
        quero(nv, r.menor, v, r.maior, v);
        const uint32_t* const px = nv.px + ((size_t)v << nv.l2);
        const int n = p.x1 - p.x0 + 1;
        if (!pl.linear) {
            if (r.seguidos) std::memcpy(o.c, px + r.u0[0], 4 * (size_t)n);
            else for (int i = 0; i < n; i++) o.c[i] = px[r.u0[i]];
            return o;
        }
        for (int i = 0; i < n; i++) {
            uint64_t c;
            if (r.seguidos) std::memcpy(&c, px + r.u0[i], 8);
            else c = px[r.u0[i]] | (uint64_t)px[r.u1[i]] << 32;
            const U16 a = abre8(c) * (U16)U64{(16u - r.fu[i]) * 0x1000100010001ull, r.fu[i] * 0x1000100010001ull};
            const U64 s = (U64)(a + (U16)altos((U64)a, (U64)a));
            std::memcpy(o.w + 4 * i, &s, 8);
        }
        return o;
    }
    const uint32_t* linha_ret(Nivel& nv, float fy) const {   // a linha inteira do retângulo, já pronta
        using namespace v8;
        float v = p.t[0] + p.t[2] * fy;
        v = v + p.t[1] * 0.f;
        if (pl.nivel) v = v * nv.esc;
        v = na_faixa(v);
        const auto b = [&](int32_t y) { return nv.pv ? std::min(std::max(y, (int32_t)nv.mv[0]), (int32_t)nv.mv[1]) : (int32_t)(((uint32_t)y & nv.mv[0]) | nv.mv[1]); };
        if (!pl.linear) return linha_tex(nv, b((int32_t)std::floor(v)), -1).c;
        const int32_t y = (int32_t)std::floor(v * 16.f) - 8, y0 = b(y >> 4), y1 = b((y >> 4) + 1);
        const U16 f = u16((uint32_t)y & 15), g = 16 - f;
        const LinhaTex& c = linha_tex(nv, y0, y1);
        const LinhaTex& d = linha_tex(nv, y1, y0);
        uint32_t* o = rasc().pronta;
        for (int i = 0, n = p.x1 - p.x0 + 1; i < n; i += 4)
            poe(o + i, byte_alto(le<U16>(c.w + 4 * i) * g + le<U16>(d.w + 4 * i) * f, le<U16>(c.w + 4 * i + 8) * g + le<U16>(d.w + 4 * i + 8) * f));
        return o;
    }

    // ------------------------------------------------ memória: oito pontos seguidos de uma linha (x múltiplo de 8)
    // Nos formatos de 32 bits são quatro pares, de 16 em 16 bytes; nos de 16, o mesmo desenho, com o ponto x + 8 na metade de cima.
    static void le32(const uint8_t* o, v8::U32& a, v8::U32& b) { v8::le32(o, a, b); }
    static void esc32(uint8_t* o, v8::U32 a, v8::U32 b) { v8::esc32(o, a, b); }
    static v8::U16 le16(const uint8_t* o, bool cima) {
        v8::U32 a, b;
        le32(o, a, b);
        return cima ? v8::impares((v8::U16)a, (v8::U16)b) : v8::pares((v8::U16)a, (v8::U16)b);
    }
    static void esc16(uint8_t* o, bool cima, v8::U16 v) {
        using namespace v8;
        U32 a, b;
        le32(o, a, b);
        const U16 baixo = cima ? pares((U16)a, (U16)b) : v, alto = cima ? v : impares((U16)a, (U16)b);
        esc32(o, (U32)cruza1(baixo, alto), (U32)cruza2(baixo, alto));
    }
    uint8_t* onde(const LinhaGs& l, int x, bool meio) const { return m + (((l.base + l.x_[meio ? x & ~15 : x]) & (2 * kVram - 1)) >> 1); }

    // ------------------------------------------------ uma linha
    struct Cor { bool fixa; float base, passo; v8::I16 v; };
    Cor canal(const float (&s)[3], float fy) const {
        Cor c;
        c.fixa = s[1] == 0.f, c.base = s[0] + s[2] * fy, c.passo = s[1];
        c.v = v8::i16(c.fixa ? Pintor::canal(s, 0.f, fy) : 0);
        return c;
    }
    static v8::I16 cor8(const Cor& c, v8::F32 fa, v8::F32 fb) {
        using namespace v8;
        const I32 a = para_int(v8::na_faixa(c.base + c.passo * fa, 0.f, 255.f)), b = para_int(v8::na_faixa(c.base + c.passo * fb, 0.f, 255.f));
        return (I16)pares((U16)a, (U16)b);
    }
    // O trecho de cada linha que fica dentro do triângulo: ele é convexo, então é um só.
    struct Bordas {
        int64_t w[3];
        explicit Bordas(const PrimGs& p) { for (int j = 0; j < 3; j++) w[j] = (int32_t)((uint32_t)p.a[j] * (uint32_t)p.x0 + (uint32_t)p.b[j] * (uint32_t)p.y0 + (uint32_t)p.c[j]); }
        bool trecho(const PrimGs& p, int y, int& xa, int& xb) const {
            for (int j = 0; j < 3; j++) {
                const int64_t v = (int32_t)((uint32_t)w[j] + (uint32_t)p.b[j] * (uint32_t)(y - p.y0)), a = p.a[j];
                if (a == 0) { if (v < 0) return false; }
                else if (a > 0) { if (v < 0) xa = (int)std::max<int64_t>(xa, std::min<int64_t>(p.x0 + (-v + a - 1) / a, (int64_t)p.x1 + 1)); }
                else { if (v < 0) return false; xb = (int)std::min<int64_t>(xb, p.x0 + v / -a); }
            }
            return xa <= xb;
        }
    };
    uint64_t so_contar() const {   // Z "nunca": nada muda na memória
        Bordas bd{p};
        uint64_t n = 0;
        for (int y = p.y0; y <= p.y1; y++) { int xa = p.x0, xb = p.x1; if (minha(y) && bd.trecho(p, y, xa, xb)) n += (uint64_t)(xb - xa + 1); }
        return n;
    }
    // O nível é o mesmo nos quatro cantos da caixa? Então é em toda ela.
    bool nivel_da_caixa(bool& lin, uint32_t& nivel) const {
        const float w = (float)(p.x1 - p.x0);
        bool l2;
        uint32_t n2;
        if (!mesmo_nivel(rampa(p.q, 0.f), 0.f, w, lin, nivel) || !mesmo_nivel(rampa(p.q, (float)(p.y1 - p.y0)), 0.f, w, l2, n2)) return false;
        const float a = p.q[0], b = p.q[0] + p.q[2] * (float)(p.y1 - p.y0);
        return lin == l2 && nivel == n2 && (a < 0) == (b < 0);
    }
    // Todas as linhas da primitiva. O que não muda de uma linha para outra é feito uma vez, antes: um triângulo de personagem tem uns
    // 50 pontos em 26 linhas.
    // SIMPLES: cor de 32 bits sem máscara, Z de 32 ou 24, sem neblina, DATE nem pontilhado, com a cor presa entre 0 e 255: quase tudo.
    template <bool TEX, bool TRI, bool LISO, bool MIST, bool SIMPLES>
    uint64_t linhas() {
        using namespace v8;
        const uint32_t bits = SIMPLES ? 32 : pl.bits, zbits = pl.zbits;
        const bool f16 = bits == 16, z16 = !SIMPLES && zbits == 16, faz_z = pl.usa_z, le_z = pl.le_z, grava_z = pl.grava_z, testa_a = e.test_lo & 1, neblina = !SIMPLES && k.neblina,
                   pontilha = !SIMPLES && e.dthe && f16, date = !SIMPLES && pl.date, rgb = pl.rgb, prende = SIMPLES || e.colclamp, pabe = e.pabe,
                   z_igual = (e.test_lo >> 17 & 3) == 2, tcc = k.tcc;
        const uint32_t tfx = k.tfx;
        uint8_t* const mem = m;
        const auto onde = [mem](const LinhaGs& l, int x, bool meio) { return mem + (((l.base + l.x_[meio ? x & ~15 : x]) & (2 * kVram - 1)) >> 1); };
        const uint32_t zmax = zbits == 32 ? ~0u : (1u << zbits) - 1;
        const U32 zfixo = u32(std::min(p.z, zmax));
        const I16 ref = i16((int)(e.test_lo >> 4 & 255)), c255 = i16(255), zero{};
        const uint32_t afail = e.test_lo >> 12 & 3, atst = e.test_lo >> 1 & 7;
        const U16 quer = (e.test_lo >> 15 & 1) ? u16(kUm) : u16(0);
        const uint32_t A = e.alpha_lo & 3, B = e.alpha_lo >> 2 & 3, C = e.alpha_lo >> 4 & 3, D = e.alpha_lo >> 6 & 3;
        const I16 fix = i16((int)e.fix), fba = i16(e.fba ? 128 : 0);
        const U16 mrg = u16(pl.masc), mba = u16(pl.masc >> 16);
        const I16 lr = i16(Pintor::canal(p.r, 0.f, 0.f)), lg = i16(Pintor::canal(p.g, 0.f, 0.f)), lb = i16(Pintor::canal(p.bl, 0.f, 0.f)), la = i16(Pintor::canal(p.al, 0.f, 0.f));
        const bool liso_y = !TRI || (LISO && p.r[2] == 0.f && p.g[2] == 0.f && p.bl[2] == 0.f && p.al[2] == 0.f);
        Nivel* nv = TEX ? &pl.n[pl.nivel] : nullptr;
        bool lin = pl.linear, um_nivel = true;
        uint32_t ng = pl.nivel;
        if constexpr (TEX && TRI)
            if (!pl.nivel_fixo && (um_nivel = nivel_da_caixa(lin, ng))) nv = &pl.n[ng];
        uint64_t pontos = 0;
        Bordas bd{p};
        LinhaGs lc, lz;
        for (int y = p.y0; y <= p.y1; y++) {
            if (!minha(y)) continue;
            int xa = p.x0, xb = p.x1;
            if constexpr (TRI) if (!bd.trecho(p, y, xa, xb)) continue;
            pontos += (uint64_t)(xb - xa + 1);
            lc.por(e.fpsm, e.fbp, e.fbw, (uint32_t)y);
            if (faz_z) lz.por(e.zpsm, e.zbp, e.fbw, (uint32_t)y);
            const float fy = (float)(y - p.y0);
            lugar_y = fy;
            Cor cr{true, 0, 0, lr}, cg{true, 0, 0, lg}, cb{true, 0, 0, lb}, ca{true, 0, 0, la}, cf{};
            if (!liso_y) cr = canal(p.r, fy), cg = canal(p.g, fy), cb = canal(p.bl, fy), ca = canal(p.al, fy);
            if (neblina) cf = canal(p.fog, fy);
            LinhaTri tri{};
            const uint32_t* tr = nullptr;
            bool por_grupo = false;
            if constexpr (TEX) {
                if constexpr (TRI) {
                    tri = {rampa(p.s, fy), rampa(p.t, fy), rampa(p.q, fy)};
                    if (!um_nivel) por_grupo = !mesmo_nivel(tri.q, (float)(xa - p.x0), (float)(xb - p.x0), lin, ng), nv = &pl.n[ng];
                } else {
                    tr = linha_ret(*nv, fy) - p.x0;
                }
            }
            const Rampa dz = rampa(p.dz, fy);
            I16 pont{};
            if (pontilha) for (int i = 0; i < 8; i++) { const int g = (int)((y & 2 ? e.dimx_hi : e.dimx_lo) >> (4 * (i & 3) + 16 * (y & 1)) & 7); pont[i] = (int16_t)(g >= 4 ? g - 8 : g); }
            const int xi = xa & ~7;
            F32 fa = (float)(xi - p.x0) + F32{0, 1, 2, 3}, fb = (float)(xi - p.x0) + F32{4, 5, 6, 7};
            for (int x = xi; x <= xb; x += 8, fa += 8.f, fb += 8.f) {
                U16 vai = u16(kUm);
                if (x < xa) vai &= le<U16>(kBordas + 8 - (xa - x));
                if (x + 7 > xb) vai &= le<U16>(kBordas + 15 - (xb - x));
                U16 vz = vai;
                // ---- Z primeiro, quando ele não depende da cor: a maior parte do que está escondido acaba aqui
                U32 za = zfixo, zb = zfixo, da{}, db{};
                U16 d16{};
                uint8_t* oz = nullptr;
                if (faz_z) {
                    if constexpr (TRI) za = z4(dz, fa, zmax), zb = z4(dz, fb, zmax);
                    oz = onde(lz, x, z16);
                    if (z16) d16 = le16(oz, x & 8);
                    else le32(oz, da, db);
                    if (le_z) {
                        const bool igual = z_igual;
                        U16 passa;
                        if (z16) { const U16 z = pares((U16)za, (U16)zb); passa = igual ? (U16)(z >= d16) : (U16)(z > d16); }
                        else {
                            const U32 a = da & zmax, b = db & zmax;
                            passa = igual ? pares((U16)(za >= a), (U16)(zb >= b)) : pares((U16)(za > a), (U16)(zb > b));
                        }
                        vai &= passa, vz &= passa;
                        if (!algum(vai)) continue;
                    }
                }
                // ---- cor
                I16 r, g, b, a;
                if constexpr (TRI && !LISO) r = cr.fixa ? cr.v : cor8(cr, fa, fb), g = cg.fixa ? cg.v : cor8(cg, fa, fb), b = cb.fixa ? cb.v : cor8(cb, fa, fb), a = ca.fixa ? ca.v : cor8(ca, fa, fb);
                else r = cr.v, g = cg.v, b = cb.v, a = ca.v;
                if constexpr (TEX) {
                    U32 ta, tb;
                    if constexpr (TRI) {
                        if (por_grupo) grupo(tri, x, fa, fb, ta, tb);
                        else if (lin) amostra8<true>(tri, *nv, ng, fa, fb, ta, tb);
                        else amostra8<false>(tri, *nv, ng, fa, fb, ta, tb);
                    } else {
                        if (x >= p.x0 && x + 7 <= p.x1) ta = le<U32>(tr + x), tb = le<U32>(tr + x + 4);
                        else {
                            alignas(16) uint32_t t[8] = {};
                            for (int i = 0; i < 8; i++) if (x + i >= p.x0 && x + i <= p.x1) t[i] = tr[x + i];
                            ta = le<U32>(t), tb = le<U32>(t + 4);
                        }
                    }
                    const U16 rg = pares((U16)ta, (U16)tb), ba = impares((U16)ta, (U16)tb);
                    const U16 t0 = rg & 255, t1 = rg >> 8, t2 = ba & 255, t3 = ba >> 8;
                    if (tfx == 0) {
                        r = (I16)menor(t0 * (U16)r >> 7, (U16)c255), g = (I16)menor(t1 * (U16)g >> 7, (U16)c255), b = (I16)menor(t2 * (U16)b >> 7, (U16)c255);
                        if (tcc) a = (I16)menor(t3 * (U16)a >> 7, (U16)c255);
                    } else if (tfx == 1) {
                        r = (I16)t0, g = (I16)t1, b = (I16)t2;
                        if (tcc) a = (I16)t3;
                    } else {
                        r = menor((I16)(t0 * (U16)r >> 7) + a, c255), g = menor((I16)(t1 * (U16)g >> 7) + a, c255), b = menor((I16)(t2 * (U16)b >> 7) + a, c255);
                        if (tcc) a = tfx == 2 ? menor((I16)t3 + a, c255) : (I16)t3;
                    }
                }
                if (neblina) {
                    const U16 f = (U16)(TRI && !cf.fixa ? cor8(cf, fa, fb) : cf.v), n = 255 - f;
                    // c * f + fogcol * (255 - f) não passa de 255 * 255: cabe em 16 bits sem sinal
                    r = (I16)(((U16)r * f + u16(e.fogcol & 255) * n) >> 8), g = (I16)(((U16)g * f + u16(e.fogcol >> 8 & 255) * n) >> 8), b = (I16)(((U16)b * f + u16(e.fogcol >> 16 & 255) * n) >> 8);
                }
                U16 sorgb = u16(kUm);
                if (testa_a) {
                    U16 ok;
                    switch (atst) {
                        case 0: ok = u16(0); break;
                        case 1: ok = u16(kUm); break;
                        case 2: ok = (U16)(a < ref); break;
                        case 3: ok = (U16)(a <= ref); break;
                        case 4: ok = (U16)(a == ref); break;
                        case 5: ok = (U16)(a >= ref); break;
                        case 6: ok = (U16)(a > ref); break;
                        default: ok = (U16)(a != ref);
                    }
                    if (afail == 0) vai &= ok, vz &= ok;
                    else if (afail == 1) vz &= ok;
                    else if (afail == 2) vai &= ok;
                    else vz &= ok, sorgb = ok;
                }
                // ---- o que já está lá
                uint8_t* const oc = onde(lc, x, f16);
                U16 drg, dba{};
                if (f16) drg = le16(oc, x & 8);
                else { U32 a4, b4; le32(oc, a4, b4), drg = pares((U16)a4, (U16)b4), dba = impares((U16)a4, (U16)b4); }
                if (date) {
                    const U16 passa = ~((U16)((I16)(f16 ? drg : dba) >> 15) ^ quer);
                    vai &= passa, vz &= passa;
                }
                if (grava_z) {
                    if (z16) esc16(oz, x & 8, escolhe<U16>(vz, pares((U16)za, (U16)zb), d16));
                    else {
                        U32 ma = (U32)cruza1(vz, vz), mb = (U32)cruza2(vz, vz);
                        if (zbits == 24) ma &= 0xFFFFFF, mb &= 0xFFFFFF;
                        esc32(oz, escolhe<U32>(ma, za, da), escolhe<U32>(mb, zb, db));
                    }
                }
                if (!algum(vai)) continue;
                // ---- mistura
                if constexpr (MIST) {
                    I16 dr, dg, db_, da_;
                    if (f16) dr = (I16)((drg & 31) << 3), dg = (I16)((drg >> 5 & 31) << 3), db_ = (I16)((drg >> 10 & 31) << 3), da_ = (I16)(drg >> 15 << 7);
                    else dr = (I16)(drg & 255), dg = (I16)(drg >> 8), db_ = (I16)(dba & 255), da_ = bits == 24 ? i16(128) : (I16)(dba >> 8);
                    const I16 f = C == 0 ? a : C == 1 ? da_ : fix;
                    const auto um = [&](I16 c, I16 d) { return vezes7((A == 0 ? c : A == 1 ? d : zero) - (B == 0 ? c : B == 1 ? d : zero), f) + (D == 0 ? c : D == 1 ? d : zero); };
                    const I16 nr = um(r, dr), ng_ = um(g, dg), nb = um(b, db_);
                    if (pabe) { const I16 q = a < 128; r = escolhe<I16>(q, r, nr), g = escolhe<I16>(q, g, ng_), b = escolhe<I16>(q, b, nb); }
                    else r = nr, g = ng_, b = nb;
                }
                if (pontilha) r += pont, g += pont, b += pont;
                if (MIST || pontilha) {
                    if (prende) r = menor(maior(r, zero), c255), g = menor(maior(g, zero), c255), b = menor(maior(b, zero), c255);
                    else r &= 255, g &= 255, b &= 255;
                }
                a |= fba;
                // ---- grava
                if (f16) {
                    U16 s = (U16)r >> 3 | ((U16)g >> 3) << 5 | ((U16)b >> 3) << 10 | ((U16)a >> 7) << 15;
                    s = escolhe<U16>(vai & ~mrg, s, drg);
                    esc16(oc, x & 8, s);
                } else {
                    U16 rg = (U16)r | (U16)g << 8, ba = (U16)b | (U16)a << 8;
                    rg = escolhe<U16>(SIMPLES ? vai : (U16)(vai & ~mrg), rg, drg);
                    ba = escolhe<U16>((SIMPLES ? vai : (U16)(vai & ~mba)) & (rgb ? sorgb | 0xFF : u16(kUm)), ba, dba);
                    esc32(oc, (U32)cruza1(rg, ba), (U32)cruza2(rg, ba));
                }
            }
        }
        return pontos;
    }
    v8::U32 z4(const Rampa& d, v8::F32 f, uint32_t zmax) const {
        using namespace v8;
        const F32 v = d.base + d.passo * f;
        const I32 alto = piso(v * (1.f / 256)), resto = piso(v - __builtin_convertvector(alto, F32) * 256.f);
        const U32 q = p.z + ((U32)alto << 8) + (U32)resto, z = u32(p.z);
        const U32 neg = (U32)(v < 0.f), estoura = (U32)(q > z), falta = (U32)(q < z);
        const U32 r = escolhe<U32>(neg, q & ~estoura, q | falta);
        return menor(r, u32(zmax));
    }
    // O nível é o mesmo de ponta a ponta? Q anda sempre para o mesmo lado, então basta olhar as pontas (com o mesmo sinal).
    bool mesmo_nivel(const Rampa& q, float a, float b, bool& linear, uint32_t& nivel) const {
        const float v[2] = {q.base + q.passo * a, q.base + q.passo * b};
        uint32_t w[2], nb;
        bool lb;
        std::memcpy(w, v, 8);
        if ((w[0] ^ w[1]) >> 31 || !(std::abs(v[0]) < 1e30f) || !(std::abs(v[1]) < 1e30f)) return false;
        por_nivel(w[0], linear, nivel), por_nivel(w[1], lb, nb);
        return linear == lb && nivel == nb;
    }
    __attribute__((noinline)) void grupo(const LinhaTri& tri, int x, v8::F32 fa, v8::F32 fb, v8::U32& ta, v8::U32& tb) const {
        bool lin;
        uint32_t n;
        if (mesmo_nivel(tri.q, fa[0], fb[3], lin, n)) return lin ? amostra8<true>(tri, pl.n[n], n, fa, fb, ta, tb) : amostra8<false>(tri, pl.n[n], n, fa, fb, ta, tb);
        alignas(16) uint32_t t[8];
        const float fy = lugar_y;
        for (int i = 0; i < 8; i++) t[i] = x + i < p.x0 || x + i > p.x1 ? 0 : k.amostra((float)(x + i - p.x0), fy);
        ta = v8::le<v8::U32>(t), tb = v8::le<v8::U32>(t + 4);
    }
    float lugar_y = 0;

    // Cor e Z iguais em todos os pontos.
    template <int B>
    void encher_linha(const LinhaGs& l, uint32_t v) const {
        constexpr bool meio = B == 16;
        int x = p.x0;
        const auto um = [&] { const uint32_t a = ((l.base + l.x_[x]) & (2 * kVram - 1)) >> 1; std::memcpy(m + a, &v, B / 8); x++; };
        const int passo = meio ? 16 : 8, fim = p.x1 + 1;
        while (x < fim && x & (passo - 1)) um();
        const uint64_t q = meio ? (v & 0xFFFF) * 0x1000100010001ull : v * 0x100000001ull;
        for (; x + passo <= fim; x += passo) {
            uint8_t* o = onde(l, x, false);
            for (int i = 0; i < 4; i++) std::memcpy(o + 16 * i, &q, 8);
        }
        while (x < fim) um();
    }
    uint64_t encher() {
        const int c[4] = {Pintor::canal(p.r, 0, 0), Pintor::canal(p.g, 0, 0), Pintor::canal(p.bl, 0, 0), Pintor::canal(p.al, 0, 0)};
        int q[3] = {c[0], c[1], c[2]};
        if (k.neblina) { const int f = Pintor::canal(p.fog, 0, 0); for (int i = 0; i < 3; i++) q[i] = (q[i] * f + (int)(e.fogcol >> 8 * i & 255) * (255 - f)) >> 8; }
        uint32_t s = (uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)(c[3] | (e.fba ? 128 : 0)) << 24;
        if (pl.bits == 16) s = fecha16(s);
        const uint32_t z = pl.zbits == 32 ? p.z : std::min(p.z, (1u << pl.zbits) - 1);
        LinhaGs l;
        for (int y = p.y0; y <= p.y1; y++) {
            if (!minha(y)) continue;
            l.por(e.fpsm, e.fbp, e.fbw, (uint32_t)y);
            if (pl.bits == 16) encher_linha<16>(l, s);
            else encher_linha<32>(l, s);
            if (!pl.grava_z) continue;
            l.por(e.zpsm, e.zbp, e.fbw, (uint32_t)y);
            if (pl.zbits == 16) encher_linha<16>(l, z);
            else encher_linha<32>(l, z);
        }
        return area();
    }
    uint64_t area() const {
        int n = 0;
        for (int y = p.y0; y <= p.y1; y++) if (minha(y)) n++;
        return (uint64_t)(p.x1 - p.x0 + 1) * (uint64_t)n;
    }
    uint64_t tudo() {
        if (!pl.aberta) abrir_niveis();
        const uint32_t zt = e.test_lo >> 16 & 1 ? e.test_lo >> 17 & 3 : 1;
        if (zt == 0) return p.tipo == 6 ? area() : so_contar();   // Z "nunca": nada muda, só a conta de pontos
        if (p.tipo == 6) {
            if (pl.cheio) return encher();
            if (k.tex && !pl.nivel_fixo) por_nivel((uint32_t)p.sobra[0], pl.linear, pl.nivel);
            if (k.tex) return colunas(pl.n[pl.nivel]), por_forma<true, false, true>();
            return por_forma<false, false, true>();
        }
        const bool liso = p.r[1] == 0.f && p.g[1] == 0.f && p.bl[1] == 0.f && p.al[1] == 0.f;
        if (k.tex) return liso ? por_forma<true, true, true>() : por_forma<true, true, false>();
        return liso ? por_forma<false, true, true>() : por_forma<false, true, false>();
    }
    template <bool TEX, bool TRI, bool LISO>
    uint64_t por_forma() {
        if (k.mistura) return pl.simples ? linhas<TEX, TRI, LISO, true, true>() : linhas<TEX, TRI, LISO, true, false>();
        return pl.simples ? linhas<TEX, TRI, LISO, false, true>() : linhas<TEX, TRI, LISO, false, false>();
    }
};
}  // namespace
}  // namespace rhemu::ps2
