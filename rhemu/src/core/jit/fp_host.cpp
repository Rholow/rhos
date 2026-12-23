// Compilado com -frounding-math e -ffp-contract=off (CMakeLists.txt): o modo muda rodando.
#include "fp_host.hpp"
#include "vetor.hpp"

#include <cfenv>
#include <cmath>
#include <cstring>
#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

namespace rhemu::jit {

namespace {
float F(uint32_t v) { float f; std::memcpy(&f, &v, 4); return f; }
uint32_t U(float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    return (v & 0x7FFFFFFFu) > 0x7F800000u ? kNanPadrao : v;
}
uint32_t para_int(float f, uint32_t modo) {
    if (f != f) return 0;
    float r = f;
    if (modo == 4) r = std::nearbyint(f);
    else if (modo == 1) r = std::trunc(f);
    else if (modo == 2) r = std::ceil(f);
    else if (modo == 3) r = std::floor(f);
    else if (std::fabs(f) < 8388608.0f) {  // perto (par), em qualquer modo do aparelho
        const float t = std::trunc(f), d = std::fabs(f - t);
        r = t;
        if (d > 0.5f || (d == 0.5f && ((int32_t)t & 1))) r = t + (std::signbit(f) ? -1.0f : 1.0f);
    }
    if (r >= 2147483648.0f) return 0x7FFFFFFFu;
    if (r < -2147483648.0f) return 0x80000000u;
    return (uint32_t)(int32_t)r;
}
}  // namespace

#if defined(__aarch64__)
uint64_t fp_guardar() { uint64_t v; __asm__ volatile("mrs %0, fpcr" : "=r"(v)); return v; }
void fp_repor(uint64_t v) { __asm__ volatile("msr fpcr, %0" : : "r"(v)); }
void fp_aplicar(uint32_t m) { fp_repor(fpcr_do_modo(m)); }
#elif defined(__x86_64__) || defined(_M_X64)
uint64_t fp_guardar() { return _mm_getcsr(); }
void fp_repor(uint64_t v) { _mm_setcsr((uint32_t)v & ~0x3Fu); }
void fp_aplicar(uint32_t m) {
    static constexpr uint32_t rc[4] = {0, 3, 2, 1};
    _mm_setcsr(0x1F80u | rc[m & 3] << 13 | ((m & FpSemDenormal) ? 0x8040u : 0));
}
#else
uint64_t fp_guardar() { return (uint64_t)std::fegetround(); }
void fp_repor(uint64_t v) { std::fesetround((int)v); }
void fp_aplicar(uint32_t m) {
    static const int r[4] = {FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD};
    std::fesetround(r[m & 3]);
}
#endif

uint32_t fp_conta(Op op, uint32_t a, uint32_t b, uint32_t c, uint16_t aux) {
    const float x = F(a), y = F(b);
    switch (op) {
        case Op::FSoma: return U(x + y);
        case Op::FSub: return U(x - y);
        case Op::FMul: return U(x * y);
        case Op::FDiv: return U(x / y);
        case Op::FRaiz: return U(std::sqrt(x));
        case Op::FMulSoma: return U(std::fma(x, y, F(c)));
        case Op::FMenor: return x < y;
        case Op::FMenorIg: return x <= y;
        case Op::FIgual: return x == y;
        case Op::FDeInt: return U((float)(int32_t)a);
        case Op::FParaInt: return para_int(x, aux);
        case Op::FPrende: return prender(a);
        default: return 0;
    }
}
uint32_t fp_avaliar(const Inst& in, uint32_t a, uint32_t b, uint32_t c) { return fp_conta(in.op, a, b, c, in.aux); }

}  // namespace rhemu::jit
