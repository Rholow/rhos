// RH-Emu — o VDP2 do Saturn pelo processador: a referência da placa e o que roda sem ela. Ver vdp2.hpp.
#include <atomic>
#include <cstring>
#include <thread>

#include "../g3d/fila_video.hpp"
#include "vdp2.hpp"

namespace rhemu::sat {
namespace {
using uint = uint32_t;
inline int max(int a, int b) { return a > b ? a : b; }
inline int mul16(int a, int b) { return (int)((int64_t)a * b >> 16); }

struct Conta {
    const int32_t *l_, *x_, *c_;
    const uint8_t *v_, *f_;
#define CONST_INT static constexpr int
#define L(k) l_[k]
#define X(k) x_[k]
#define C(k) c_[k]
#define VRAM32(k) palavra(v_, k)
#define FB32(k) palavra(f_, k)
    static uint palavra(const uint8_t* p, int k) { uint v; std::memcpy(&v, p + (size_t)k * 4, 4); return v; }
#include "vdp2_conta.inc"
};
static_assert(Conta::L_TAM == 184);

class Software final : public DesenhistaVdp2 {
public:
    const char* nome() const override { return "processador"; }
    void desenhar(const Quadro2& q) override {
        tela_.resize((size_t)q.larg * (size_t)q.alt);
        std::atomic<int> prox{0};
        const auto anda = [&] {
            Conta c{};
            c.l_ = q.linhas.data(), c.x_ = q.x.data(), c.c_ = q.cor.data(), c.v_ = q.vram, c.f_ = q.quadro;
            for (int y; (y = prox.fetch_add(8)) < q.alt;)
                for (int j = y; j < y + 8 && j < q.alt; j++)
                    for (int x = 0; x < q.larg; x++) tela_[(size_t)j * (size_t)q.larg + (size_t)x] = (uint32_t)c.ponto_vdp2(j, x);
        };
        std::vector<std::thread> t;
        for (int k = 1; k < 3 && !g3d::FilaVideo::aqui(); k++) t.emplace_back(anda);
        anda();
        for (auto& x : t) x.join();
    }
    const uint32_t* pronto() override { return tela_.data(); }
    bool aos_poucos() const override { return true; }
    void faixa(const Fichas& f, int y0, int y1) override {
        if (tela_.size() < (size_t)f.larg * (size_t)y1) tela_.resize((size_t)f.larg * 256);
        Conta c{};
        c.l_ = f.linhas, c.x_ = f.x, c.c_ = f.cor, c.v_ = f.vram, c.f_ = f.quadro;
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < f.larg; x++) tela_[(size_t)y * (size_t)f.larg + (size_t)x] = (uint32_t)c.ponto_vdp2(y, x);
    }

private:
    std::vector<uint32_t> tela_;
};
}  // namespace

std::unique_ptr<DesenhistaVdp2> vdp2_software() { return std::make_unique<Software>(); }
}  // namespace rhemu::sat
