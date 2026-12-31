// RH-Emu — o VDP1 do Saturn na placa de vídeo (D-136) e a conferência dele contra o processador. Ver vdp1.comp.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <random>

#include "../g3d/computo.hpp"
#include "vdp1.hpp"

#ifdef __SWITCH__
extern const unsigned char kVdp1Comp[];
extern const unsigned kVdp1CompTam;
#endif

namespace rhemu::sat {
namespace {
enum { BSai, BQuadro, BPedacos, BItens, BRetas, BComandos, BVram, BInversos, kBlocos };
constexpr uint32_t kInversos = 8200, kPag = 4096;
constexpr uint32_t kCabe[kBlocos] = {kFb / 4, kFb / 4, 2 + 3 * 256, 1u << 20, 8u << 17, 8u << 14, kVram1 / 4, kInversos};
static_assert(sizeof(Reta) == 32 && sizeof(Comando) == 32);

class PelaPlaca final : public DesenhistaVdp1 {
public:
    explicit PelaPlaca(std::unique_ptr<g3d::Computo> p) : p_(std::move(p)), sw_(vdp1_software()), copia_(kVram1, 0) {
        uint32_t* v = p_->bloco(0, BInversos);
        v[0] = 0;
        for (uint32_t k = 1; k < kInversos; k++) v[k] = (uint32_t)(0x80000000u / k);
    }
    ~PelaPlaca() override { esperar(); }
    const char* nome() const override { return falhou_ ? "processador (a placa falhou)" : p_->nome(); }
    bool pela_placa() const override { return true; }
    bool falhou() const override { return falhou_; }

    void desenhar(const Lista1& l, const uint8_t* vram, uint8_t* quadro) override {
        esperar();
        if (falhou_ || !repartir(l)) return sw_->desenhar(l, vram, quadro);
        if (itens_.empty()) return;
        uint32_t usadas[kBlocos] = {};
        const auto por = [&](int b, const void* d, size_t bytes) { std::memcpy(p_->bloco(0, b), d, bytes), usadas[b] = (uint32_t)(bytes / 4); };
        por(BQuadro, quadro, kFb), por(BPedacos, ped_.data(), ped_.size() * 4), por(BItens, itens_.data(), itens_.size() * 4);
        por(BRetas, l.reta.data(), l.reta.size() * sizeof(Reta)), por(BComandos, l.cmd.data(), l.cmd.size() * sizeof(Comando));
        auto* d = reinterpret_cast<uint8_t*>(p_->bloco(0, BVram));
        for (uint32_t k = 0; k < kVram1; k += kPag)   // só o que mudou
            if (nova_ || std::memcmp(&copia_[k], vram + k, kPag)) std::memcpy(&copia_[k], vram + k, kPag), std::memcpy(d + k, vram + k, kPag), usadas[BVram] = (k + kPag) / 4;
        if (nova_) usadas[BInversos] = kInversos;
        nova_ = false;
        quadro_ = quadro, tv_ = l.tv, lista_ = &l;
        if (p_->enviar(0, (uint32_t)(ped_.size() - 2) / 3, usadas)) voando_ = true;
        else falhou_ = true, sw_->desenhar(l, vram, quadro);
    }
    void esperar() override {
        if (!voando_) return;
        voando_ = false;
        const uint32_t voltam[kBlocos] = {kFb / 4};
        // Falhou com o desenho no caminho: o quadro ainda está como antes dele, e a memória, na nossa cópia (D-400).
        if (!p_->esperar(0, voltam)) { falhou_ = true, sw_->desenhar(*lista_, copia_.data(), quadro_); return; }
        const auto* s = reinterpret_cast<const uint8_t*>(p_->bloco(0, BSai));
        for (size_t k = 2; k < ped_.size(); k += 3) {   // só os pedaços que alguma reta tocou
            const int col = tv_ == 1 ? 32 : 16, x = ped_[k] % col * (tv_ ? 32 : 64), y0 = ped_[k] / col * 32;
            for (int y = y0; y < y0 + 32; y++) {
                const size_t o = (size_t)((y & 255) << 10 | (tv_ == 2 ? (y & 256) << 1 : 0) | x);
                std::memcpy(quadro_ + o, s + o, tv_ ? 32 : 64);
            }
        }
    }

private:
    // Que retas passam em que pedaço, na ordem da lista. Falso = não cabe ou a tela dá a volta: fica para o processador.
    bool repartir(const Lista1& l) {
        const int larg = l.larg(), alt = l.alt(), entre = l.entre & 1, col = larg / 32, total = col * (alt / 32);
        if (l.reta.size() * 8 > kCabe[BRetas] || l.cmd.size() * 8 > kCabe[BComandos]) return false;
        pares_.clear();
        std::fill(std::begin(conta_), std::end(conta_), 0);
        for (size_t i = 0; i < l.reta.size(); i++) {
            const Reta& r = l.reta[i];
            const int sis = l.cmd[(size_t)r.cmd].sis, mx = sis & 0xFFFF, my = sis >> 16;
            if (mx >= larg || my >> entre >= alt) return false;
            const int x = (int16_t)r.p, y = r.p >> 16, dx = (int16_t)r.d, dy = r.d >> 16, qx = std::abs(dx), qy = std::abs(dy), n = std::max(qx, qy) + 1;
            const bool vert = qy > qx;
            const int a0 = vert ? y : x, b0 = vert ? x : y, ia = (vert ? dy : dx) >= 0 ? 1 : -1, ib = (vert ? dx : dy) >= 0 ? 1 : -1, menor = std::min(qx, qy);
            const int lima = vert ? my : mx, limb = vert ? mx : my, ta = vert ? 5 + entre : 5, tb = vert ? 5 : 5 + entre;
            const int a1 = a0 + ia * (n - 1), de = std::max(std::min(a0, a1), 0), ate = std::min(std::max(a0, a1), lima);
            for (int t = de >> ta; t <= ate >> ta && de <= ate; t++) {
                // os passos dentro deste pedaço, com um de folga de cada lado
                const int lo = std::max(t << ta, de), hi = std::min((t << ta) + (1 << ta) - 1, ate);
                const int k0 = std::max((ia > 0 ? lo - a0 : a0 - hi) - 1, 0), k1 = std::min((ia > 0 ? hi - a0 : a0 - lo) + 1, n - 1);
                const auto sobe = [&](int k) { return n > 1 ? (int)((2ll * menor * k + n - 1) / (2 * (n - 1))) : 0; };
                int m0 = b0 + ib * std::max(sobe(k0) - 1, 0), m1 = b0 + ib * sobe(k1);
                if (m0 > m1) std::swap(m0, m1);
                m0 = std::max(m0, 0), m1 = std::min(m1, limb);
                for (int u = m0 >> tb; u <= m1 >> tb && m0 <= m1; u++) {
                    const int p = vert ? t * col + u : u * col + t;
                    pares_.push_back((uint64_t)(uint32_t)p << 40 | (uint64_t)i << 1 | (vert ? 1u : 0u)), conta_[p]++;
                }
            }
        }
        if (pares_.size() > kCabe[BItens]) return false;
        ped_.assign({l.tv, l.entre});
        itens_.resize(pares_.size());
        int onde[256], ultimo[256], soma = 0;
        for (int p = 0; p < total; p++) {
            onde[p] = soma, ultimo[p] = -1;
            if (!conta_[p]) continue;
            ped_.insert(ped_.end(), {p, soma, soma + conta_[p]});
            soma += conta_[p];
        }
        for (const uint64_t x : pares_) {
            const int p = (int)(x >> 40), v = (int)(x & 1);
            itens_[(size_t)onde[p]++] = (int32_t)(((x >> 1 & 0xFFFFFF) << 1) | (ultimo[p] >= 0 && ultimo[p] != v ? 1u : 0u));
            ultimo[p] = v;
        }
        return true;
    }

    std::unique_ptr<g3d::Computo> p_;
    std::unique_ptr<DesenhistaVdp1> sw_;
    std::vector<uint8_t> copia_;
    std::vector<uint64_t> pares_;
    std::vector<int32_t> ped_, itens_;
    int conta_[256] = {}, tv_ = 0;
    uint8_t* quadro_ = nullptr;
    const Lista1* lista_ = nullptr;
    bool voando_ = false, falhou_ = false, nova_ = true;
};
}  // namespace

// Uma lista de comandos ao acaso, desenhada pelos dois. Volta quantos pontos do quadro saíram diferentes.
int conferir_vdp1(DesenhistaVdp1& a, DesenhistaVdp1& b, uint32_t semente) {
    struct Outro final : DesenhistaVdp1 {
        DesenhistaVdp1& d;
        explicit Outro(DesenhistaVdp1& x) : d(x) {}
        const char* nome() const override { return d.nome(); }
        void desenhar(const Lista1& l, const uint8_t* v, uint8_t* q) override { d.desenhar(l, v, q); }
        void esperar() override { d.esperar(); }
    };
    std::mt19937 sorte(semente);
    const auto R = [&](uint32_t n) { return (uint32_t)(sorte() % n); };
    Vdp1 v[2];
    v[0].d = std::make_unique<Outro>(a), v[1].d = std::make_unique<Outro>(b);
    for (Vdp1& x : v) x.reiniciar();
    std::vector<uint8_t>& m = v[0].vram;
    const auto p16 = [&](uint32_t o, uint32_t x) { m[o] = (uint8_t)(x >> 8), m[o + 1] = (uint8_t)x; };
    for (uint32_t k = 0x10000; k < kVram1; k += 64) {   // texturas: ao acaso, quase sem código de fim, ou lisas
        const uint32_t modo = R(4), x = (uint32_t)sorte();
        for (uint32_t j = k; j < k + 64; j++) m[j] = (uint8_t)(modo == 0 ? sorte() : modo == 1 ? x >> (j & 3) * 8 : sorte() & (j & 1 ? 0x77 : 0xF7));
    }
    const uint32_t tv = R(4) ? 0 : 1 + 2 * R(2);
    const int lx = tv == 1 ? 703 : tv == 3 ? 511 : R(2) ? 319 : 351, ly = tv == 3 ? 511 : 223 + (int)R(33);
    uint32_t o = 0;
    const auto cmd = [&](std::initializer_list<int> w) { uint32_t k = 0; for (int x : w) p16(o + 2 * k++, (uint32_t)x); o += 32; };
    cmd({9, 0, 0, 0, 0, 0, 0, 0, 0, 0, lx, ly});
    cmd({10, 0, 0, 0, 0, 0, (int)R(64), (int)R(64)});
    const int n = 20 + (int)R(60);
    for (int k = 0; k < n; k++) {
        if (R(6) == 0) cmd({8, 0, 0, 0, 0, 0, (int)R(100), (int)R(100), 0, 0, (int)(100 + R(300)), (int)(100 + R(200))});
        const int raio = R(5) ? 8 + (int)R(60) : 200 + (int)R(900), cx = (int)R((uint32_t)lx + 60) - 60, cy = (int)R((uint32_t)ly + 60) - 60;
        const auto pt = [&](int c) { return (c + (int)R((uint32_t)raio * 2 + 1) - raio) & 0xFFFF; };
        const int tipos[8] = {0, 1, 2, 2, 4, 4, 5, 6}, tipo = tipos[R(8)];
        int modo = (int)R(8) << 3 | (int)(sorte() & 0x7E40) | (int)(R(4) ? 0 : R(8)) | (R(3) ? 0 : 4) | (R(10) ? 0 : 0x8000) | (R(3) ? 0x80 : 0) | (R(2) ? 0 : 0x800);
        if (R(3)) modo &= ~0x700;
        const int w = (int)R(R(3) ? 12 : 64), h = (int)R(R(3) ? 64 : 256);
        cmd({tipo | (int)R(4) << 4 | (int)(R(4) << 2 | R(4)) << 8, 0, modo, (int)(sorte() & 0xFFFF), (int)(0x2000 + R(0xD000)), w << 8 | h, pt(cx), pt(cy),
             tipo == 1 ? (int)R(200) : pt(cx), tipo == 1 ? (int)R(200) : pt(cy), pt(cx), pt(cy), pt(cx), pt(cy), (int)(0x2000 + R(0xD000))});
    }
    cmd({0x8000});
    v[1].vram = m;
    for (uint32_t k = 0; k < kFb; k++) v[0].quadro[0][k] = v[1].quadro[0][k] = (uint8_t)(k & 64 ? sorte() : 0);
    const uint16_t fbcr = (uint16_t)((R(4) ? 0 : 8 | R(2) << 2) | R(2) << 4);
    for (Vdp1& x : v) x.esc(0, (uint16_t)tv), x.esc(2, fbcr), x.desenhar(), x.desenho();
    int ruins = 0;
    for (uint32_t k = 0; k < kFb; k++) ruins += v[0].quadro[0][k] != v[1].quadro[0][k];
    return ruins;
}

std::unique_ptr<DesenhistaVdp1> vdp1_placa() {
    const auto novo = []() -> std::unique_ptr<DesenhistaVdp1> {
        g3d::DescricaoComputo d{};
        d.sombreador = "sat/vdp1";
#ifdef __SWITCH__
        d.codigo = kVdp1Comp, d.tam_codigo = kVdp1CompTam;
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
        auto a = novo(), b = vdp1_software();
        if (!a) return nullptr;
        conferida = 1;
        for (uint32_t k = 1; k <= 3; k++) conferida &= conferir_vdp1(*a, *b, k) == 0 && !a->falhou();
    }
    if (!conferida) return nullptr;
#endif
    return novo();
}
}  // namespace rhemu::sat
