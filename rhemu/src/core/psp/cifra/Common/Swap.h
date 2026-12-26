// RH-Emu — tipos little-endian que o PrxDecrypter.cpp usa (D-375). Todos os aparelhos do RH-Emu já são little-endian;
// may_alias e o alinhamento 1 deixam ler um número em qualquer ponto de um buffer de bytes.
#pragma once
#include "Common/Common.h"
typedef u16 u16_le __attribute__((may_alias, aligned(1)));
typedef u32 u32_le __attribute__((may_alias, aligned(1)));
typedef s32 s32_le __attribute__((may_alias, aligned(1)));
