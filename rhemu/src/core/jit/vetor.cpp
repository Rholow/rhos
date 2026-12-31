// Compilado com -frounding-math e -ffp-contract=off, como o fp_host.cpp.
#include "vetor.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>

#include "fp_host.hpp"

namespace rhemu::jit {

namespace {
template <class T, class F>
Vet por_elem(const Vet& a, const Vet& b, F f) {
    T x[16 / sizeof(T)], y[16 / sizeof(T)];
    std::memcpy(x, &a, 16), std::memcpy(y, &b, 16);
    for (size_t k = 0; k < 16 / sizeof(T); k++) x[k] = (T)f(x[k], y[k]);
    Vet r;
    std::memcpy(&r, x, 16);
    return r;
}
// f(a, b) com sinal, em 64 bits; o resultado é cortado na largura.
template <class F>
Vet com_sinal(uint8_t larg, const Vet& a, const Vet& b, F f) {
    switch (larg) {
        case 8: return por_elem<int8_t>(a, b, [&](int64_t x, int64_t y) { return f(x, y); });
        case 16: return por_elem<int16_t>(a, b, [&](int64_t x, int64_t y) { return f(x, y); });
        default: return por_elem<int32_t>(a, b, [&](int64_t x, int64_t y) { return f(x, y); });
    }
}
template <class F>
Vet sem_sinal(uint8_t larg, const Vet& a, const Vet& b, F f) {
    switch (larg) {
        case 8: return por_elem<uint8_t>(a, b, [&](int64_t x, int64_t y) { return f(x, y); });
        case 16: return por_elem<uint16_t>(a, b, [&](int64_t x, int64_t y) { return f(x, y); });
        default: return por_elem<uint32_t>(a, b, [&](int64_t x, int64_t y) { return f(x, y); });
    }
}
// Troca de lugar: g(k) = elemento de origem (0..n-1 de a, n..2n-1 de b).
template <class G>
Vet mover(uint8_t larg, const Vet& a, const Vet& b, G g) {
    const size_t nb = larg / 8, n = 16 / nb;
    uint8_t e[32], s[16];
    std::memcpy(e, &a, 16), std::memcpy(e + 16, &b, 16);
    for (size_t k = 0; k < n; k++) std::memcpy(s + k * nb, e + g(k, n) * nb, nb);
    Vet r;
    std::memcpy(&r, s, 16);
    return r;
}
uint32_t meia(const Vet& v, int k) { return v.w[k / 2] >> (16 * (k & 1)) & 0xFFFF; }
Vet fp(Op op, const Vet& a, const Vet& b, uint16_t aux = 0) {
    Vet r;
    for (int k = 0; k < 4; k++) r.w[k] = fp_conta(op, a.w[k], b.w[k], 0, aux);
    return r;
}
}  // namespace

Vet vetor_avaliar(const Inst& in, const Vet& a, const Vet& b, const Vet& c, uint32_t x) {
    const uint8_t l = in.larg;
    // D-241: com 64 bits, 2⁶³ − 1 sem passar por 2⁶³ (o deslocamento e a subtração estouravam o int64_t).
    const int64_t mx = l < 64 ? ((int64_t)1 << (l - 1)) - 1 : INT64_MAX, mn = -mx - 1, mu = l < 64 ? ((int64_t)1 << l) - 1 : 0;
    const auto z = [](size_t v) { return v; };
    Vet r{};
    switch (in.op) {
        case Op::VSplat:
            if (l == 8) x = (x & 0xFF) * 0x01010101u;
            else if (l == 16) x = (x & 0xFFFF) * 0x00010001u;
            return Vet{{x, x, x, x}};
        case Op::VTira:
            r.w[0] = a.w[in.aux * l / 32] >> (in.aux * l % 32);
            if (l < 32) r.w[0] &= (uint32_t)mu;
            return r;
        case Op::VPoe:
            r = a;
            if (l == 16) r.w[in.aux / 2] = in.aux & 1 ? (r.w[in.aux / 2] & 0xFFFF) | x << 16 : (r.w[in.aux / 2] & 0xFFFF0000u) | (x & 0xFFFF);
            else r.w[in.aux] = x;
            return r;
        case Op::VE: for (int k = 0; k < 4; k++) r.w[k] = a.w[k] & b.w[k]; return r;
        case Op::VOu: for (int k = 0; k < 4; k++) r.w[k] = a.w[k] | b.w[k]; return r;
        case Op::VXou: for (int k = 0; k < 4; k++) r.w[k] = a.w[k] ^ b.w[k]; return r;
        case Op::VNao: for (int k = 0; k < 4; k++) r.w[k] = ~a.w[k]; return r;
        case Op::VSel: for (int k = 0; k < 4; k++) r.w[k] = (a.w[k] & b.w[k]) | (~a.w[k] & c.w[k]); return r;
        case Op::VMescla: for (int k = 0; k < 4; k++) r.w[k] = in.aux >> k & 1 ? b.w[k] : a.w[k]; return r;
        case Op::VSoma: return com_sinal(l, a, b, [](int64_t p, int64_t q) { return p + q; });
        case Op::VSub: return com_sinal(l, a, b, [](int64_t p, int64_t q) { return p - q; });
        case Op::VSomaSS: return com_sinal(l, a, b, [&](int64_t p, int64_t q) { return std::clamp(p + q, mn, mx); });
        case Op::VSubSS: return com_sinal(l, a, b, [&](int64_t p, int64_t q) { return std::clamp(p - q, mn, mx); });
        case Op::VSomaSU: return sem_sinal(l, a, b, [&](int64_t p, int64_t q) { return std::min(p + q, mu); });
        case Op::VSubSU: return sem_sinal(l, a, b, [&](int64_t p, int64_t q) { return std::max<int64_t>(p - q, 0); });
        case Op::VIgual: return com_sinal(l, a, b, [](int64_t p, int64_t q) { return p == q ? -1 : 0; });
        case Op::VMaiorS: return com_sinal(l, a, b, [](int64_t p, int64_t q) { return p > q ? -1 : 0; });
        case Op::VMaxS: return com_sinal(l, a, b, [](int64_t p, int64_t q) { return std::max(p, q); });
        case Op::VMinS: return com_sinal(l, a, b, [](int64_t p, int64_t q) { return std::min(p, q); });
        case Op::VAbsSS: return com_sinal(l, a, a, [&](int64_t p, int64_t) { return std::min(p < 0 ? -p : p, mx); });
        case Op::VShl: return sem_sinal(l, a, a, [&](int64_t p, int64_t) { return p << in.aux; });
        case Op::VShr: return sem_sinal(l, a, a, [&](int64_t p, int64_t) { return p >> in.aux; });
        case Op::VSar: return com_sinal(l, a, a, [&](int64_t p, int64_t) { return p >> in.aux; });
        case Op::VZip1: return mover(l, a, b, [&](size_t k, size_t n) { return z(k / 2 + (k & 1) * n); });
        case Op::VZip2: return mover(l, a, b, [&](size_t k, size_t n) { return z(n / 2 + k / 2 + (k & 1) * n); });
        case Op::VUzp1: return mover(l, a, b, [&](size_t k, size_t) { return z(2 * k); });
        case Op::VUzp2: return mover(l, a, b, [&](size_t k, size_t) { return z(2 * k + 1); });
        case Op::VPerm: return mover(32, a, a, [&](size_t k, size_t) { return z(in.aux >> 2 * k & 3); });
        case Op::VPermH: return mover(16, a, a, [&](size_t k, size_t) { return z((k & 4) + (in.aux >> 2 * (k & 3) & 3)); });
        case Op::VFSoma: return fp(Op::FSoma, a, b);
        case Op::VFSub: return fp(Op::FSub, a, b);
        case Op::VFMul: return fp(Op::FMul, a, b);
        case Op::VFPrende: for (int k = 0; k < 4; k++) r.w[k] = prender(a.w[k]); return r;
        case Op::VFMax: for (int k = 0; k < 4; k++) r.w[k] = maior_ps2(a.w[k], b.w[k]); return r;
        case Op::VFMin: for (int k = 0; k < 4; k++) r.w[k] = menor_ps2(a.w[k], b.w[k]); return r;
        case Op::VFDeInt: return fp(Op::FDeInt, a, a);
        case Op::VFParaInt: return fp(Op::FParaInt, a, a, 1);
        case Op::VMascS: for (int k = 0; k < 4; k++) r.w[0] |= (a.w[k] >> 31) << (3 - k); return r;
        case Op::VMascZ: for (int k = 0; k < 4; k++) r.w[0] |= (uint32_t)!(a.w[k] & 0x7FFFFFFF) << (3 - k); return r;
        // RSP (D-416)
        case Op::VMul: return sem_sinal(l, a, b, [](int64_t p, int64_t q) { return (int64_t)((uint64_t)p * (uint64_t)q); });
        case Op::VMulLS: case Op::VMulLU: case Op::VMacLS:
            for (int k = 0; k < 4; k++) {
                const uint32_t p = meia(a, 4 * in.aux + k), q = meia(b, 4 * in.aux + k);
                r.w[k] = in.op == Op::VMulLU ? p * q : (uint32_t)((int32_t)(int16_t)p * (int32_t)(int16_t)q);
                if (in.op == Op::VMacLS) r.w[k] += c.w[k];
            }
            return r;
        case Op::VAlargS: for (int k = 0; k < 4; k++) r.w[k] = (uint32_t)(int32_t)(int16_t)meia(a, 4 * in.aux + k); return r;
        case Op::VAlargU: for (int k = 0; k < 4; k++) r.w[k] = meia(a, 4 * in.aux + k); return r;
        case Op::VSomaLU: for (int k = 0; k < 4; k++) r.w[k] = a.w[k] + meia(b, 4 * in.aux + k); return r;
        case Op::VSubLS: for (int k = 0; k < 4; k++) r.w[k] = a.w[k] - (uint32_t)(int32_t)(int16_t)meia(b, 4 * in.aux + k); return r;
        case Op::VSomaSar: for (int k = 0; k < 4; k++) r.w[k] = a.w[k] + (uint32_t)((int32_t)b.w[k] >> in.aux); return r;
        case Op::VSomaShr: for (int k = 0; k < 4; k++) r.w[k] = a.w[k] + (b.w[k] >> in.aux); return r;
        case Op::VSarArr: for (int k = 0; k < 4; k++) r.w[k] = (uint32_t)(((int64_t)(int32_t)a.w[k] + (1ll << (in.aux - 1))) >> in.aux); return r;
        case Op::VEstreitaSS:
            for (int k = 0; k < 8; k++) {
                const int32_t v = std::clamp<int32_t>((int32_t)(k < 4 ? a : b).w[k & 3], -32768, 32767);
                r.w[k / 2] |= (uint32_t)(uint16_t)v << (16 * (k & 1));
            }
            return r;
        case Op::VTrocaB: for (int k = 0; k < 4; k++) r.w[k] = (a.w[k] & 0x00FF00FF) << 8 | (a.w[k] >> 8 & 0x00FF00FF); return r;
        case Op::VDup: { const uint32_t v = meia(a, in.aux) * 0x10001u; return Vet{{v, v, v, v}}; }
        case Op::VTrn1: return mover(l, a, b, [&](size_t k, size_t n) { return z((k & ~size_t(1)) + (k & 1) * n); });
        case Op::VTrn2: return mover(l, a, b, [&](size_t k, size_t n) { return z((k | 1) + (k & 1) * n); });
        case Op::VMaiorU: return sem_sinal(l, a, b, [](int64_t p, int64_t q) { return p > q ? -1 : 0; });
        case Op::VJunta: {
            uint8_t p[16], q[16];
            std::memcpy(p, &a, 16), std::memcpy(q, &b, 16);
            for (int k = 0; k < 16; k++) if (const uint8_t o = (uint8_t)(k + x); o < 16) p[k] = q[o];
            std::memcpy(&r, p, 16);
            return r;
        }
        case Op::VMasc16: for (int k = 0; k < 8; k++) r.w[0] |= meia(a, k) & (1u << k); return r;
        default: return r;
    }
}

}  // namespace rhemu::jit
