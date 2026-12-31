// RH-Emu — o PowerVR2 na placa de vídeo (D-130). A VRAM tem uma cópia só na placa, e só as páginas mexidas vão de novo; por isso
// há um desenho por vez.
#include <algorithm>
#include <bit>
#include <random>

#include "../g3d/computo.hpp"
#include "pvr.hpp"

#ifdef __SWITCH__
extern const unsigned char kPvrComp[];
extern const unsigned kPvrCompTam;
#endif

namespace rhemu::dc {
namespace {
enum { BSai, BQuadro, BItem, BTri, BVer, BPol, BTab, BVram, kBlocos };
constexpr uint32_t kPag = 4096;
constexpr uint32_t kCabe[kBlocos] = {1280 * 1024, 32 + 16 * 5 * 1280 + 1, 1u << 20, 20u * 80000, 1u << 21, 6u * 32768, 1152 + 336, kVram / 4};

class PelaPlaca final : public DesenhistaPvr {
public:
    explicit PelaPlaca(std::unique_ptr<g3d::Computo> p) : p_(std::move(p)), sw_(pvr_software()) {}
    ~PelaPlaca() override { pronto(); }
    const char* nome() const override { return p_->nome(); }
    bool pela_placa() const override { return true; }
    bool falhou() const override { return falhou_; }

    void desenhar(const Quadro& q, Vram& v) override {
        pronto();
        const std::vector<int32_t>* b[kBlocos] = {nullptr, &q.q, &q.item, &q.tri, &q.ver, &q.pol, &q.x, nullptr};
        bool cabe = !falhou_;
        for (int k = BQuadro; k < BVram; k++) cabe &= b[k]->size() <= kCabe[k];
        if (!cabe) {
            sw_->desenhar(q, v);
            tela_.assign(sw_->pronto(), sw_->pronto() + (size_t)q.larg * (size_t)q.alt);
            return;
        }
        uint32_t usadas[kBlocos] = {};
        for (int k = BQuadro; k < BVram; k++) {
            usadas[k] = (uint32_t)b[k]->size();
            if (usadas[k]) std::memcpy(p_->bloco(0, k), b[k]->data(), (size_t)usadas[k] * 4);
        }
        auto* d = reinterpret_cast<uint8_t*>(p_->bloco(0, BVram));
        for (uint32_t k = 0; k < kVram / kPag; k++) {
            if (!v.suja[k]) continue;
            std::memcpy(d + k * kPag, &v.m[k * kPag], kPag), v.suja[k] = 0;
            usadas[BVram] = (k + 1) * kPag / 4;
        }
        pontos_ = (uint32_t)(q.larg * q.alt);
        if (!p_->enviar(0, (uint32_t)((q.larg + 7) / 8 * ((q.alt + 7) / 8)), usadas)) refazer(q);
        else voando_ = true, q_ = &q;
    }
    const uint32_t* pronto() override {
        if (!voando_) return tela_.data();
        voando_ = false;
        const uint32_t voltam[kBlocos] = {pontos_};
        tela_.resize(pontos_);
        if (!p_->esperar(0, voltam)) return refazer(*q_), tela_.data();
        std::copy_n(p_->bloco(0, BSai), pontos_, tela_.data());
        return tela_.data();
    }

private:
    // A placa falhou, no envio ou com o quadro no caminho: ele sai pelo processador (D-400). Quem pede guarda o quadro até
    // pronto(); a memória é a que foi para a placa, que o jogo já pode ter mudado a dele.
    void refazer(const Quadro& q) {
        falhou_ = true;
        const auto v = std::make_unique<Vram>();
        std::memcpy(v->m.data(), p_->bloco(0, BVram), kVram);
        sw_->desenhar(q, *v);
        tela_.assign(sw_->pronto(), sw_->pronto() + (size_t)q.larg * (size_t)q.alt);
    }
    const Quadro* q_ = nullptr;
    std::unique_ptr<g3d::Computo> p_;
    std::unique_ptr<DesenhistaPvr> sw_;
    std::vector<uint32_t> tela_ = std::vector<uint32_t>(1280 * 1024);
    uint32_t pontos_ = 0;
    bool voando_ = false, falhou_ = false;
};
}  // namespace

int conferir_pvr(DesenhistaPvr& a, DesenhistaPvr& b, uint32_t semente) {
    std::mt19937 sorte(semente);
    const auto R = [&](uint32_t n) { return (uint32_t)(sorte() % n); };
    const auto fr = [&](float de, float ate) { return std::bit_cast<uint32_t>(de + (ate - de) * (float)R(65536) / 65536.0f); };
    Vram v;
    for (size_t k = 0; k + 4 <= v.m.size(); k += 4) { const uint32_t x = (uint32_t)sorte(); std::memcpy(&v.m[k], &x, 4); }
    std::vector<uint32_t> reg(0x2000 / 4);
    const auto r = [&](uint32_t o) -> uint32_t& { return reg[o >> 2]; };
    r(RCorteX) = 319u << 16, r(RCorteY) = 239u << 16, r(REscala) = 0x400, r(RFpuCfg) = 1u << 21, r(RParam) = 0x100000, r(RRegiao) = 0x200000;
    r(RPtRef) = R(256), r(RSombra) = R(512), r(RNevoaTab) = (uint32_t)sorte(), r(RNevoaVert) = (uint32_t)sorte(), r(RNevoaDens) = R(65536) & 0xFF07;
    r(RLimMax) = (uint32_t)sorte() | 0x80808080u, r(RLimMin) = (uint32_t)sorte() & 0x7F7F7F7Fu, r(RTexCtl) = R(32), r(RPalCtl) = R(4), r(RFundoZ) = fr(0.0001f, 0.01f);
    for (uint32_t k = 0; k < 1024; k++) r(RPaleta + k * 4) = (uint32_t)sorte();
    for (uint32_t k = 0; k < 128; k++) r(RNevoa + k * 4) = R(65536);
    const auto por = [&](uint32_t e, uint32_t x) { std::memcpy(&v.m[Vram::de32(e)], &x, 4); };
    const int passes = 1 + (int)R(2);
    for (int k = 0; k < passes; k++) por(0x200000 + (uint32_t)k * 24, (k + 1 == passes ? 1u << 31 : 0) | R(4) << 29);

    ListaTa l;
    const auto oito = [&](std::initializer_list<uint32_t> w) { l.d.insert(l.d.end(), w); l.d.resize((l.d.size() + 7) & ~(size_t)7); };
    for (int p = 0; p < passes; p++) {
        if (p) l.passadas.push_back((uint32_t)l.d.size());
        for (const uint32_t lista : {0u, 1u, 2u, 3u, 4u}) {
            const int n = 1 + (int)R(lista & 1 ? 4 : 14);
            for (int k = 0; k < n; k++) {
                const float cx = (float)R(340) - 10, cy = (float)R(260) - 10, ra = 2 + (float)R(R(4) ? 60 : 6000);
                const auto px = [&] { return std::bit_cast<uint32_t>(cx + ((float)R(2001) - 1000) / 1000 * ra); };
                const auto py = [&] { return std::bit_cast<uint32_t>(cy + ((float)R(2001) - 1000) / 1000 * ra); };
                const auto pz = [&] { return fr(0.001f, 0.2f); };
                if (R(3) == 0) oito({1u << 29, 0, 0, 0, R(5), R(4), 5 + R(6), 4 + R(4)});
                const uint32_t corte = R(4) ? 0 : 2 + R(2);
                if (lista & 1) {
                    oito({4u << 29 | lista << 24 | 1u << 23 | corte << 16, 0});
                    for (int j = 0; j < 5; j++) {
                        if (j == 4) oito({4u << 29 | lista << 24, (1 + R(2)) << 29});
                        oito({7u << 29, px(), py(), pz(), px(), py(), pz(), px(), py(), pz(), 0, 0, 0, 0, 0, 0});
                    }
                    continue;
                }
                const uint32_t tsp = (uint32_t)sorte(), tcw = (uint32_t)sorte() & ~(R(4) ? 0x06000000u : 0), isp = (R(3) ? 6 : R(8)) << 29 | (R(6) ? 0 : R(4)) << 27 | (R(8) ? 0 : 1u << 26);
                const uint32_t base = lista << 24 | 1u << 23 | corte << 16 | R(256);
                if (R(4) == 0) {   // sprites
                    oito({5u << 29 | base, isp, tsp, tcw, (uint32_t)sorte(), (uint32_t)sorte()});
                    for (int j = 0; j < 2; j++) {
                        const uint32_t x0 = px(), x1 = px(), y0 = py(), y1 = py();
                        oito({0xF0000000u, x0, y0, pz(), x1, y0, pz(), x1, y1, pz(), x0, y1, 0, (uint32_t)0x3F800000, 0x3F803F80, 0x3F80});
                    }
                    continue;
                }
                const uint32_t pcw = 4u << 29 | base;
                const int tipo = tipo_do_vertice(pcw);
                if (palavras_do_parametro(pcw) == 16) oito({pcw, isp, tsp, tcw, (uint32_t)sorte(), (uint32_t)sorte() & ~0x06000000u, 0, 0, fr(0, 1), fr(0, 1), fr(0, 1), fr(0, 1), fr(0, 1), fr(0, 1), fr(0, 1), fr(0, 1)});
                else if ((pcw >> 4 & 3) == 2) oito({pcw, isp, tsp, tcw, fr(0, 1), fr(0, 1), fr(0, 1), fr(0, 1)});
                else oito({pcw, isp, tsp, tcw, (uint32_t)sorte(), (uint32_t)sorte() & ~0x06000000u, 0, 0});
                const int nv = 3 + (int)R(5);
                for (int j = 0; j < nv; j++) {
                    uint32_t w[16] = {(j + 1 == nv ? 0xF0000000u : 0xE0000000u), px(), py(), pz()};
                    for (int m = 4; m < 16; m++) w[m] = R(65536) << 16 | R(65536);
                    if (tipo == 1 || tipo == 5 || tipo == 6) for (int m = tipo == 1 ? 4 : 8; m < (tipo == 1 ? 8 : 16); m++) w[m] = fr(0, 1);
                    for (const int m : {4, 5, 8, 9}) if ((tipo == 3 || tipo == 5 || tipo == 7 || tipo == 11 || tipo == 13) && (m < 6 || tipo >= 11)) w[m] = fr(-2, 3);
                    if (tipo == 4 || tipo == 6 || tipo == 8 || tipo == 12 || tipo == 14) w[4] = (fr(0, 2) & 0xFFFF0000u) | fr(0, 2) >> 16;
                    if (tipo == 2 || tipo == 7 || tipo == 8 || tipo >= 13) w[6] = fr(0, 1), w[7] = fr(0, 1);
                    if (tipo == 10) w[4] = fr(0, 1), w[5] = fr(0, 1);
                    l.d.insert(l.d.end(), w, w + palavras_do_vertice(tipo));
                }
            }
            oito({0});
        }
    }
    Quadro q;
    q.montar(l, reg.data(), v);
    v.sujar_tudo();
    a.desenhar(q, v);
    std::vector<uint32_t> ta(a.pronto(), a.pronto() + q.larg * q.alt);
    v.sujar_tudo();
    b.desenhar(q, v);
    const uint32_t* tb = b.pronto();
    int ruins = 0;
    for (size_t k = 0; k < ta.size(); k++) ruins += ta[k] != tb[k];
    return ruins;
}

std::unique_ptr<DesenhistaPvr> pvr_placa() {
    const auto novo = []() -> std::unique_ptr<DesenhistaPvr> {
        g3d::DescricaoComputo d{};
        d.sombreador = "dc/pvr";
#ifdef __SWITCH__
        d.codigo = kPvrComp, d.tam_codigo = kPvrCompTam;
#endif
        d.fatias = 1, d.blocos = kBlocos, d.voltam = 1u << BSai;
        std::copy(kCabe, kCabe + kBlocos, d.palavras);
        auto p = g3d::abrir_computo(d);
        return p ? std::make_unique<PelaPlaca>(std::move(p)) : nullptr;
    };
#ifdef __SWITCH__
    // Uma vez por abertura do app: a placa deste aparelho tem de dar o mesmo que o processador, senão não é usada.
    static int conferida = -1;
    if (conferida < 0) {
        auto a = novo(), b = pvr_software();
        if (!a) return nullptr;
        conferida = 1;
        for (uint32_t k = 1; k <= 3; k++) conferida &= conferir_pvr(*a, *b, k) == 0 && !a->falhou();
    }
    if (!conferida) return nullptr;
#endif
    return novo();
}
}  // namespace rhemu::dc
