// RH-Emu — RDP do N64 pelo processador: a referência da placa e o que roda sem ela. Ver rdp.hpp.
#include <algorithm>
#include <array>
#include <bit>

#include "rdp.hpp"

namespace rhemu::n64 {
#define PAR(b, d) (int)((uint32_t)(-(d) * 4) << 16 | b)
const int kInversoW[64] = {
#include "rdp_inverso.inc"
};
#undef PAR
namespace {
struct ivec4 {
    int x, y, z, w;
    ivec4() = default;
    constexpr ivec4(int a, int b, int c, int d) : x(a), y(b), z(c), w(d) {}
};
#define OP(o) \
    inline ivec4 operator o(ivec4 a, ivec4 b) { return {a.x o b.x, a.y o b.y, a.z o b.z, a.w o b.w}; } \
    inline ivec4 operator o(ivec4 a, int b) { return {a.x o b, a.y o b, a.z o b, a.w o b}; }
OP(+) OP(-) OP(*) OP(&) OP(>>) OP(<<)
#undef OP
using uint = uint32_t;
inline int min(int a, int b) { return a < b ? a : b; }
inline int max(int a, int b) { return a > b ? a : b; }
inline int clamp(int v, int a, int b) { return min(max(v, a), b); }
inline int findMSB(int v) { return 31 - std::countl_zero((uint32_t)(v < 0 ? ~v : v)); }
inline int findLSB(int v) { return v ? std::countr_zero((uint32_t)v) : -1; }
inline int bitCount(int v) { return std::popcount((uint32_t)v); }

// O divisor de 8 passos do misturador.
constexpr int dividir_mistura(int i) {
    const int d = i >> 11 & 15, n = i & 0x7FF, inv = ~d & 15;
    int r = (inv + (n >> 8) + 1) & 7, q = 0;
    bool pos = false;
    for (int k = 7; k >= 0; k--) {
        const int x = r << 1 | (n >> k & 1), t = pos ? inv + x + 1 : d + x;
        r = t & 7, pos = t & 16;
        if (pos) q |= 1 << k;
    }
    return q;
}
const std::array<uint8_t, 0x8000> kDivisor = [] {
    std::array<uint8_t, 0x8000> t{};
    for (int i = 0; i < 0x8000; i++) t[(size_t)i] = (uint8_t)dividir_mistura(i);
    return t;
}();

struct Conta {
    const int32_t *e_, *p_, *l_;
    const uint16_t* tmem_;
#define SAI(t) t&
#define ENTRA_SAI(t) t&
#define E(k) e_[k]
#define P(k) p_[k]
#define L(k) l_[k]
#define LS(k) l_[(k) + kLinhaRdp]
    int ler_tmem(int i) const { return tmem_[i & 0x7FF]; }
    static int div_mistura(int i) { return kDivisor[(size_t)(i & 0x7FFF)]; }
    static int inverso_w(int i) { return kInversoW[i & 63]; }
#include "rdp_conta.inc"
};

class Software final : public DesenhistaRdp {
public:
    explicit Software(MemoriaRdp m) : m_(m) {}
    const char* nome() const override { return "processador"; }
    void desenhar(const PedidoRdp& p) override {
        Conta c{p.estado, p.forma, p.linhas, p.tmem};
        const uint32_t masc = kRam - 1;
        const int fb = p.alvo.fb;
        if ((p.estado[0] >> 20 & 3) == 3 && fb >= FbRgba16) return preencher(c, p);
        for (int y = p.y0; y <= p.y1; y++, c.l_ += kLinhaRdp) {
            if (!(c.l_[14] & 1)) continue;
            const int xi = c.l_[13] & 0xFFFF, xf = std::min((int)(c.l_[13] >> 16 & 0xFFFF), p.x1);
            for (int x = xi; x <= xf; x++) {
                const uint32_t n = (uint32_t)y * p.alvo.larg + (uint32_t)x, o = p.alvo.cor + p.alvo.bytes(n), z = p.alvo.prof + 2 * n;
                const bool cabe = o < kRam, cabe_z = z < kRam;
                if (!cabe) continue;
                int cor = 0, prof = 0;
                uint8_t* m = m_.ram + (o & masc);
                uint8_t* h = m_.oculto + ((o & masc) >> 1);
                cor = abrir_cor_rdp(m, h, fb);
                uint8_t *mz = m_.ram + (z & masc), *hz = m_.oculto + ((z & masc) >> 1);
                if (p.usa_z && cabe_z) prof = mz[0] << 10 | mz[1] << 2 | (hz[0] & 3);
                const int r = c.ponto_rdp(x, y, (int)(p.alvo.cor / p.alvo.bytes(1) + n), fb, cor, prof);
                if (r & 1) fechar_cor_rdp(m, h, fb, (uint32_t)cor, o & 1);
                if ((r & 2) && cabe_z) mz[0] = (uint8_t)(prof >> 10), mz[1] = (uint8_t)(prof >> 2), hz[0] = prof & 3;
            }
        }
    }

private:
    // Modo de preencher (é o que limpa a tela): a cor só depende da posição na palavra de 8 bytes. A conta sai uma vez para quatro
    // pontos, e a linha é uma cópia deles (D-424).
    void preencher(Conta& c, const PedidoRdp& p) {
        const int fb = p.alvo.fb;
        const uint32_t por = p.alvo.bytes(1), hpor = por / 2, base = p.alvo.cor / por;
        uint8_t cor4[32], oc4[16];   // duas vezes os quatro pontos, para começar em qualquer um
        bool pronto = false;
        for (int y = p.y0; y <= p.y1; y++, c.l_ += kLinhaRdp) {
            if (!(c.l_[14] & 1)) continue;
            const int xi = c.l_[13] & 0xFFFF, xf = std::min((int)(c.l_[13] >> 16 & 0xFFFF), p.x1);
            const uint32_t n0 = (uint32_t)y * p.alvo.larg + (uint32_t)xi, o = p.alvo.cor + por * n0;
            if (xi > xf || o >= kRam) continue;
            const uint32_t n = std::min((uint32_t)(xf - xi + 1), (kRam - o + por - 1) / por);
            if (!pronto) {
                pronto = true;
                for (int k = 0; k < 8; k++) {
                    int v = 0, z = 0;
                    c.ponto_rdp(xi, y, k & 3, fb, v, z);
                    fechar_cor_rdp(cor4 + k * (int)por, oc4 + k * (int)hpor, fb, (uint32_t)v, false);
                }
            }
            const uint32_t fase = (base + n0) & 3;
            repetir(m_.ram + o, cor4 + fase * por, 4 * por, n * por);
            repetir(m_.oculto + (o >> 1), oc4 + fase * hpor, 4 * hpor, n * hpor);
        }
    }
    static void repetir(uint8_t* d, const uint8_t* m, uint32_t passo, uint32_t n) {
        uint8_t b[64];   // um múltiplo do passo (4, 8 ou 16)
        for (uint32_t k = 0; k < sizeof b; k += passo) std::memcpy(b + k, m, passo);
        for (; n >= sizeof b; n -= sizeof b, d += sizeof b) std::memcpy(d, b, sizeof b);
        std::memcpy(d, b, n);
    }

    MemoriaRdp m_;
};
}  // namespace

const uint8_t* divisor_rdp() { return kDivisor.data(); }
std::unique_ptr<DesenhistaRdp> rdp_software(MemoriaRdp m) { return std::make_unique<Software>(m); }
}  // namespace rhemu::n64
