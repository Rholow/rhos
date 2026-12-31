// RH-Emu — PS2: 8 pontos de cada vez para o desenho do GS pelo processador (Prompt PS2, D-442). São os vetores de 16 bytes do GCC, que
// viram NEON no Switch e SSE2 no PC; só o que ele não sabe escrever numa instrução usa a do processador. As contas dão o mesmo nos dois.
#pragma once
#include <cstdint>
#include <cstring>

#if defined(__aarch64__)
#include <arm_neon.h>
#else
#include <emmintrin.h>
#endif

namespace rhemu::ps2::v8 {

typedef uint8_t U8 __attribute__((vector_size(16)));
typedef uint16_t U16 __attribute__((vector_size(16)));
typedef int16_t I16 __attribute__((vector_size(16)));
typedef uint32_t U32 __attribute__((vector_size(16)));
typedef int32_t I32 __attribute__((vector_size(16)));
typedef uint64_t U64 __attribute__((vector_size(16)));
typedef float F32 __attribute__((vector_size(16)));

inline U16 u16(uint32_t v) { const uint16_t k = (uint16_t)v; return U16{k, k, k, k, k, k, k, k}; }
inline I16 i16(int v) { return (I16)u16((uint32_t)v); }
inline U32 u32(uint32_t v) { return U32{v, v, v, v}; }
inline F32 f32(float v) { return F32{v, v, v, v}; }
template <class T> inline T le(const void* p) { T v; std::memcpy(&v, p, 16); return v; }
template <class T> inline void poe(void* p, const T& v) { std::memcpy(p, &v, 16); }

inline U16 pares(U16 a, U16 b) { return __builtin_shuffle(a, b, U16{0, 2, 4, 6, 8, 10, 12, 14}); }
inline U16 impares(U16 a, U16 b) { return __builtin_shuffle(a, b, U16{1, 3, 5, 7, 9, 11, 13, 15}); }
inline U16 cruza1(U16 a, U16 b) { return __builtin_shuffle(a, b, U16{0, 8, 1, 9, 2, 10, 3, 11}); }
inline U16 cruza2(U16 a, U16 b) { return __builtin_shuffle(a, b, U16{4, 12, 5, 13, 6, 14, 7, 15}); }
inline U64 baixos(U64 a, U64 b) { return __builtin_shuffle(a, b, U64{0, 2}); }
inline U64 altos(U64 a, U64 b) { return __builtin_shuffle(a, b, U64{1, 3}); }
template <class T> inline T escolhe(T m, T a, T b) { return (a & m) | (b & ~m); }   // m: 0 ou -1 em cada pista

inline bool algum(U16 v) { const U64 q = (U64)v; return (q[0] | q[1]) != 0; }
inline bool todos(U16 v) { const U64 q = (U64)v; return (q[0] & q[1]) == ~0ull; }

#if defined(__aarch64__)
inline U16 menor(U16 a, U16 b) { return (U16)vminq_u16((uint16x8_t)a, (uint16x8_t)b); }
inline I16 menor(I16 a, I16 b) { return (I16)vminq_s16((int16x8_t)a, (int16x8_t)b); }
inline I16 maior(I16 a, I16 b) { return (I16)vmaxq_s16((int16x8_t)a, (int16x8_t)b); }
inline U32 menor(U32 a, U32 b) { return (U32)vminq_u32((uint32x4_t)a, (uint32x4_t)b); }
// d * f >> 7, com d entre -255 e 255 e f entre 0 e 255
inline I16 vezes7(I16 d, I16 f) { return (I16)vqdmulhq_s16(vshlq_n_s16((int16x8_t)d, 7), vshlq_n_s16((int16x8_t)f, 1)); }
inline I32 piso(F32 v) { return (I32)vcvtmq_s32_f32((float32x4_t)v); }
// Preso entre a e b; um NaN vira a, como em na_faixa().
inline F32 na_faixa(F32 v, float a, float b) { return (F32)vminq_f32(vmaxnmq_f32((float32x4_t)v, vdupq_n_f32(a)), vdupq_n_f32(b)); }
inline I32 para_int(F32 v) { return (I32)vcvtq_s32_f32((float32x4_t)v); }
inline I16 satura(I32 a, I32 b) { return (I16)vcombine_s16(vqmovn_s32((int32x4_t)a), vqmovn_s32((int32x4_t)b)); }
inline I16 mais_um(I16 a) { return (I16)vqaddq_s16((int16x8_t)a, vdupq_n_s16(1)); }
inline U8 byte_alto(U16 a, U16 b) { return (U8)vuzp2q_u8((uint8x16_t)a, (uint8x16_t)b); }
inline U16 abre8(uint64_t v) { return (U16)vmovl_u8(vcreate_u8(v)); }
// a * (16 - f) + b * f, de quatro cores de 8 bits por vez
inline U16 mistura16(uint64_t a, uint64_t b, uint32_t f) {
    return (U16)vmlal_u8(vmull_u8(vcreate_u8(a), vdup_n_u8((uint8_t)(16 - f))), vcreate_u8(b), vdup_n_u8((uint8_t)f));
}
#else
inline U16 menor(U16 a, U16 b) { return (U16)_mm_sub_epi16((__m128i)a, _mm_subs_epu16((__m128i)a, (__m128i)b)); }
inline I16 menor(I16 a, I16 b) { return (I16)_mm_min_epi16((__m128i)a, (__m128i)b); }
inline I16 maior(I16 a, I16 b) { return (I16)_mm_max_epi16((__m128i)a, (__m128i)b); }
inline U32 menor(U32 a, U32 b) { return escolhe<U32>((U32)(a < b), a, b); }
inline I16 vezes7(I16 d, I16 f) { return (I16)_mm_mulhi_epi16(_mm_slli_epi16((__m128i)d, 7), _mm_slli_epi16((__m128i)f, 2)); }
inline I32 piso(F32 v) {
    const __m128i i = _mm_cvttps_epi32((__m128)v);
    return (I32)_mm_add_epi32(i, _mm_castps_si128(_mm_cmpgt_ps(_mm_cvtepi32_ps(i), (__m128)v)));
}
inline F32 na_faixa(F32 v, float a, float b) { return (F32)_mm_min_ps(_mm_max_ps((__m128)v, _mm_set1_ps(a)), _mm_set1_ps(b)); }
inline I32 para_int(F32 v) { return (I32)_mm_cvttps_epi32((__m128)v); }
inline I16 satura(I32 a, I32 b) { return (I16)_mm_packs_epi32((__m128i)a, (__m128i)b); }
inline I16 mais_um(I16 a) { return (I16)_mm_adds_epi16((__m128i)a, _mm_set1_epi16(1)); }
inline U8 byte_alto(U16 a, U16 b) { return (U8)_mm_packus_epi16(_mm_srli_epi16((__m128i)a, 8), _mm_srli_epi16((__m128i)b, 8)); }
inline U16 abre8(uint64_t v) { return (U16)_mm_unpacklo_epi8(_mm_cvtsi64_si128((long long)v), _mm_setzero_si128()); }
inline U16 mistura16(uint64_t a, uint64_t b, uint32_t f) { return abre8(a) * u16(16 - f) + abre8(b) * u16(f); }
#endif
// Oito pontos seguidos de um desenho de 32 bits (x múltiplo de 8): quatro pares, de 16 em 16 bytes.
#ifdef __SANITIZE_THREAD__
// Numa linha ímpar a última leitura passa 8 bytes do bloco e joga fora o que veio: outra thread pode estar escrevendo lá (D-446).
inline void le32(const uint8_t* o, U32& a, U32& b) {
    uint64_t q[4];
    for (int i = 0; i < 4; i++) std::memcpy(&q[i], o + 16 * i, 8);
    a = (U32)U64{q[0], q[1]}, b = (U32)U64{q[2], q[3]};
}
#else
inline void le32(const uint8_t* o, U32& a, U32& b) { a = (U32)baixos(le<U64>(o), le<U64>(o + 16)), b = (U32)baixos(le<U64>(o + 32), le<U64>(o + 48)); }
#endif
inline void esc32(uint8_t* o, U32 a, U32 b) {
    const U64 x = (U64)a, y = (U64)b;
    const uint64_t q[4] = {x[0], x[1], y[0], y[1]};
    for (int i = 0; i < 4; i++) std::memcpy(o + 16 * i, &q[i], 8);
}
}  // namespace rhemu::ps2::v8
