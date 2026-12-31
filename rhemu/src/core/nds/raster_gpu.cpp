// RH-Emu — o 3D do Nintendo DS na placa de vídeo (D-126). O quadro sai sem esperar, na linha 214, e é lido na linha 0. A conta
// é a mesma do processador, em inteiros: os dois dão os mesmos pixels.
#include <algorithm>
#include <random>

#include "../g3d/computo.hpp"
#include "raster.hpp"

#ifdef __SWITCH__
extern const unsigned char kRasterComp[];
extern const unsigned kRasterCompTam;
#endif

namespace rhemu::nds {
namespace {
enum { BSai, BQuadro, BTrecho, BPoligono, BItem, BTextura, BPaleta, kBlocos };
constexpr int kFatias = 2;
constexpr uint32_t kPixels = kLarg3d * kAlt3d, kGrupos = kAlt3d * kColunas, kNoQuadro = 36, kTamTrecho = 12;
// O que cabe: 2048 polígonos de no máximo 192 linhas. Um quadro maior que isto não existe na prática; vai pelo processador.
constexpr uint32_t kMaxTrechos = 1u << 17, kMaxItens = 1u << 19, kMaxPoligonos = 4096;

g3d::DescricaoComputo descricao() {
    g3d::DescricaoComputo d{};
    d.sombreador = "nds/raster";
#ifdef __SWITCH__
    d.codigo = kRasterComp, d.tam_codigo = kRasterCompTam;
#endif
    d.fatias = kFatias, d.blocos = kBlocos;
    const uint32_t p[kBlocos] = {kPixels * 6, kNoQuadro + kGrupos + 1, kMaxTrechos * kTamTrecho, kMaxPoligonos * 4, kMaxItens, kTamTex / 4, kTamPal / 4};
    std::copy(p, p + kBlocos, d.palavras);
    d.voltam = 1u << BSai;
    return d;
}

class PelaPlaca final : public Desenhista3d {
public:
    explicit PelaPlaca(std::unique_ptr<g3d::Computo> p) : p_(std::move(p)), sw_(raster_software()) {}
    ~PelaPlaca() override { pronto(); }
    const char* nome() const override { return p_->nome(); }
    bool pela_placa() const override { return true; }
    bool falhou() const override { return falhou_; }

    void desenhar(const Trechos& t, const Texturas& v) override {
        pronto();
        const uint32_t nt = (uint32_t)t.trecho.size(), np = (uint32_t)t.poligono.size(), ni = (uint32_t)t.itens.size();
        if (falhou_ || nt > kMaxTrechos * kTamTrecho || np > kMaxPoligonos * 4 || ni > kMaxItens) {
            sw_->desenhar(t, v);
            std::copy_n(sw_->pronto(), kPixels, tela_.data());
            return;
        }
        fatia_ ^= 1;
        const auto por = [&](int b, const void* de, uint32_t n, uint32_t onde = 0) { if (n) std::memcpy(p_->bloco(fatia_, b) + onde, de, (size_t)n * 4); };
        por(BQuadro, t.quadro, kNoQuadro), por(BQuadro, t.inicio, kGrupos + 1, kNoQuadro);
        por(BTrecho, t.trecho.data(), nt), por(BPoligono, t.poligono.data(), np), por(BItem, t.itens.data(), ni);
        uint32_t usadas[kBlocos] = {0, kNoQuadro + kGrupos + 1, nt, np, ni, 0, 0};
        if (tem_[fatia_] != v.versao) {
            for (uint32_t k = 0; k < kTamTex >> 14; k++) por(BTextura, v.tex[k], 0x1000, k * 0x1000);
            for (uint32_t k = 0; k < kTamPal >> 14; k++) por(BPaleta, v.pal[k], 0x1000, k * 0x1000);
            tem_[fatia_] = v.versao;
            usadas[BTextura] = kTamTex / 4, usadas[BPaleta] = kTamPal / 4;
        }
        marcadas_ = t.quadro[0] & 0x20;
        if (marcadas_) std::copy_n(t.quadro, kNoQuadro, quadro_), tex_ = v;
        t_ = &t;
        if (!p_->enviar(fatia_, kGrupos, usadas)) refazer();
        else voando_ = true;
    }
    const uint32_t* pronto() override {
        if (!voando_) return tela_.data();
        voando_ = false;
        const uint32_t voltam[kBlocos] = {marcadas_ ? kPixels * 6 : kPixels};
        if (!p_->esperar(fatia_, voltam)) return refazer(), tela_.data();
        const uint32_t* s = p_->bloco(fatia_, BSai);
        if (marcadas_) terminar_quadro(quadro_, reinterpret_cast<const int32_t*>(s), tex_, tela_.data());
        else std::copy_n(s, kPixels, tela_.data());
        return tela_.data();
    }

private:
    // A placa falhou, no envio ou com o quadro no caminho: ele sai pelo processador, com as texturas que foram para a placa, que a
    // VRAM já pode ter mudado (D-400). Quem pede guarda os trechos até pronto().
    void refazer() {
        falhou_ = true;
        Texturas v;
        const auto pag = [&](int b, uint32_t k) { return reinterpret_cast<const uint8_t*>(p_->bloco(fatia_, b)) + (k << 14); };
        for (uint32_t k = 0; k < kTamTex >> 14; k++) v.tex[k] = pag(BTextura, k);
        for (uint32_t k = 0; k < kTamPal >> 14; k++) v.pal[k] = pag(BPaleta, k);
        sw_->desenhar(*t_, v);
        std::copy_n(sw_->pronto(), kPixels, tela_.data());
    }
    std::unique_ptr<g3d::Computo> p_;
    std::unique_ptr<Desenhista3d> sw_;
    std::vector<uint32_t> tela_ = std::vector<uint32_t>(kPixels);
    int32_t quadro_[kNoQuadro] = {};
    Texturas tex_;
    const Trechos* t_ = nullptr;
    uint32_t tem_[kFatias] = {};
    int fatia_ = 0;
    bool voando_ = false, falhou_ = false, marcadas_ = false;
};
}  // namespace

int conferir_raster(Desenhista3d& a, Desenhista3d& b, uint32_t semente) {
    std::mt19937 sorte(semente);
    const auto R = [&](uint32_t n) { return (int)(sorte() % n); };
    auto v = std::make_unique<Vram>();
    for (uint32_t k = 0; k + 4 <= sizeof v->e.mem; k += 4) { const uint32_t x = (uint32_t)sorte(); std::memcpy(v->e.mem + k, &x, 4); }
    // A, B, C e D como texturas; E, F e G como paletas.
    for (int k = 0; k < 4; k++) v->controle(k, (uint8_t)(0x83 | k << 3));
    v->controle(4, 0x83), v->controle(5, 0x93), v->controle(6, 0x9B), v->refazer();
    Quadro3d q;
    q.controle = (uint32_t)sorte() & 0x4FFF, q.por_w = R(2);
    q.cor_fundo = (uint32_t)sorte(), q.prof_fundo = (uint32_t)sorte(), q.cor_nevoa = (uint32_t)sorte(), q.desl_nevoa = (uint32_t)R(0x8000), q.alfa_ref = (uint32_t)R(8);
    for (uint16_t& x : q.borda) x = (uint16_t)R(0x8000);
    for (uint16_t& x : q.toon) x = (uint16_t)R(0x8000);
    for (uint8_t& x : q.nevoa) x = (uint8_t)R(128);
    const int np = 20 + R(200);
    uint32_t grupo = 0;
    for (int k = 0; k < np; k++) {
        Poligono p{};
        p.atrib = (uint32_t)sorte(), p.tex = (uint32_t)sorte(), p.pal = (uint32_t)R(0x1000);
        if (R(3)) p.atrib |= 0x1F0000;
        p.n = (uint8_t)(3 + R(2)), p.translucido = (p.atrib >> 16 & 31) != 31, p.de_frente = (uint8_t)R(2);
        if ((p.atrib >> 4 & 3) == 3) { p.sombra = (uint8_t)(1 + R(2)); if (p.sombra == 1 && R(2)) grupo++; p.grupo = (uint16_t)(grupo & 1023); }
        // Um polígono convexo: pontos em volta de um centro.
        const int cx = R(256), cy = R(192), rx = 1 + R(120), ry = 1 + R(90);
        const int px[4] = {cx, cx + rx, cx + R(20) - 10, cx - rx}, py[4] = {cy - ry, cy + R(20) - 10, cy + ry, cy + R(20) - 10};
        int y0 = 192, y1 = 0;
        for (int j = 0; j < p.n; j++) {
            const int c = p.de_frente ? p.n - 1 - j : j;
            Vertice t{};
            t.x = (int16_t)std::clamp(px[c], 0, 256), t.y = (int16_t)std::clamp(py[c], 0, 192), t.z = R(0x1000000), t.w = R(8) ? 1 + R(0x20000) : 0x1000;
            for (int16_t& x : t.cor) x = (int16_t)R(512);
            for (int16_t& x : t.st) x = (int16_t)R(0x10000);
            y0 = std::min<int>(y0, t.y), y1 = std::max<int>(y1, t.y);
            p.v[j] = (uint16_t)q.vertices.size(), q.vertices.push_back(t);
        }
        p.ymin = (uint8_t)std::min(y0, 191), p.ymax = (uint8_t)std::min(std::max(y1, y0 + 1), 192);
        q.poligonos.push_back(p);
    }
    Trechos t;
    t.montar(q);
    a.desenhar(t, *v), b.desenhar(t, *v);
    const uint32_t *ta = a.pronto(), *tb = b.pronto();
    int ruins = 0;
    for (uint32_t k = 0; k < kPixels; k++) ruins += ta[k] != tb[k];
    return ruins;
}

std::unique_ptr<Desenhista3d> raster_placa() {
    const auto novo = []() -> std::unique_ptr<Desenhista3d> {
        auto p = g3d::abrir_computo(descricao());
        return p ? std::make_unique<PelaPlaca>(std::move(p)) : nullptr;
    };
#ifdef __SWITCH__
    // Uma vez por abertura do app: a placa deste aparelho tem de dar o mesmo que o processador, senão não é usada.
    static int conferida = -1;
    if (conferida < 0) {
        auto a = novo(), b = raster_software();
        if (!a) return nullptr;
        conferida = 1;
        for (uint32_t k = 1; k <= 4; k++) conferida &= conferir_raster(*a, *b, k) == 0 && !a->falhou();
    }
    if (!conferida) return nullptr;
#endif
    return novo();
}
}  // namespace rhemu::nds
