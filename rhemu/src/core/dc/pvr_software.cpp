// RH-Emu — o PowerVR2 pelo processador: a referência da placa e o que roda sem ela. Ver pvr.hpp.
#include <algorithm>
#include <atomic>
#include <bit>
#include <thread>

#include "../g3d/fila_video.hpp"
#include "pvr.hpp"

namespace rhemu::dc {
namespace {
using uint = uint32_t;
inline int min(int a, int b) { return a < b ? a : b; }
inline uint min(uint a, uint b) { return a < b ? a : b; }
inline int max(int a, int b) { return a > b ? a : b; }
inline int clamp(int v, int a, int b) { return min(max(v, a), b); }
inline int findMSB(int v) { return 31 - std::countl_zero((uint)v); }
inline uint mul_alto(uint a, uint b) { return (uint)((uint64_t)a * b >> 32); }
inline int mul_alto_s(int a, int b) { return (int)((int64_t)a * b >> 32); }

struct Conta {
    const int32_t *q_, *i_, *t_, *v_, *p_, *x_;
    const uint8_t* m_;
#define CONST_INT static constexpr int
#define SAI(t) t&
#define Q(k) q_[k]
#define I(k) i_[k]
#define T(k) t_[k]
#define V(k) v_[k]
#define P(k) p_[k]
#define X(k) x_[k]
#define TEX32(k) palavra(k)
    uint palavra(int k) const { uint v; std::memcpy(&v, m_ + (size_t)k * 4, 4); return v; }
#include "pvr_conta.inc"
};

class Software final : public DesenhistaPvr {
public:
    const char* nome() const override { return "processador"; }
    void desenhar(const Quadro& q, Vram& v) override {
        larg_ = q.larg;
        tela_.resize((size_t)q.larg * (size_t)q.alt);
        std::atomic<int> prox{0};
        const auto anda = [&] {
            Conta c{q.q.data(), q.item.data(), q.tri.data(), q.ver.data(), q.pol.data(), q.x.data(), v.m.data(), 0, 0, 0};
            for (int y; (y = prox.fetch_add(8)) < q.alt;)
                for (int j = y; j < min(y + 8, q.alt); j++)
                    for (int x = 0; x < q.larg; x++) tela_[(size_t)j * (size_t)q.larg + (size_t)x] = (uint32_t)c.ponto_pvr(x, j);
        };
        std::vector<std::thread> t;
        for (int k = 1; k < 3 && !g3d::FilaVideo::aqui(); k++) t.emplace_back(anda);
        anda();
        for (auto& x : t) x.join();
    }
    const uint32_t* pronto() override { return tela_.data(); }

private:
    std::vector<uint32_t> tela_;
    int larg_ = 0;
};
}  // namespace

std::unique_ptr<DesenhistaPvr> pvr_software() { return std::make_unique<Software>(); }
}  // namespace rhemu::dc
