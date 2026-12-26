// RH-Emu — o que o m68kcpu.h e o m68kfpu.c do Musashi pedem do SoftFloat, só para compilar (D-374). É a FPU do 68040, que o
// 68000 não tem e o RH-Emu nunca liga: nenhuma destas funções roda. O SoftFloat 2b que vem com o Musashi saiu porque a
// licença dele não combina com a GPL; aqui não há nada dele.
#pragma once
#include <stdint.h>
#include <string.h>
typedef int8_t flag;
typedef int8_t int8;
typedef int16_t int16;
typedef int32_t int32;
typedef int64_t int64;
typedef uint32_t float32;
typedef uint64_t float64;
typedef struct { uint16_t high; uint64_t low; } floatx80;
typedef uint8_t bits8;
typedef uint16_t bits16;
typedef uint32_t bits32;
typedef uint64_t bits64;
typedef int8_t sbits8;
typedef int16_t sbits16;
typedef int32_t sbits32;
typedef int64_t sbits64;
#define LIT64(a) a##ULL
enum { float_round_nearest_even = 0, float_round_to_zero = 1, float_round_down = 2, float_round_up = 3 };
extern int8_t float_rounding_mode;

floatx80 rhemu_sem_fpu(void);
#define floatx80_add(a, b) ((void)(a), (void)(b), rhemu_sem_fpu())
#define floatx80_sub(a, b) floatx80_add(a, b)
#define floatx80_mul(a, b) floatx80_add(a, b)
#define floatx80_div(a, b) floatx80_add(a, b)
#define floatx80_rem(a, b) floatx80_add(a, b)
#define floatx80_sqrt(a) ((void)(a), rhemu_sem_fpu())
#define int32_to_floatx80(a) ((void)(a), rhemu_sem_fpu())
#define float32_to_floatx80(a) ((void)(a), rhemu_sem_fpu())
#define float64_to_floatx80(a) ((void)(a), rhemu_sem_fpu())
#define floatx80_to_float32(a) ((void)(a), (float32)0)
#define floatx80_to_float64(a) ((void)(a), (float64)0)
#define floatx80_to_int32(a) ((void)(a), 0)
#define floatx80_to_int32_round_to_zero(a) ((void)(a), 0)
