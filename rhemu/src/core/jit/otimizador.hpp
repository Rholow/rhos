// RH-Emu — otimizador comum da IR da S2.
//
// Passos (nesta ordem):
//  1. Para a frente: leitura de registrador do console repetida vira o valor já conhecido (elimina
//     LerReg depois de LerReg/EscReg, como o get/set elimination do Dynarmic); dobra de constantes;
//     identidades (x+0, x&máscara que não muda nada, Sel com condição constante...).
//  2. Para trás: escrita de registrador sobrescrita antes de qualquer saída ou ajuda é apagada.
//  3. Código morto: o que não tem efeito e ninguém usa sai — inclusive CarryDe/OverflowDe, e com eles
//     o custo da flag (flags preguiçosas).
#pragma once
#include <cstdint>

#include "ir.hpp"

namespace rhemu::jit {

struct EstatisticaOtimizador {
    uint32_t antes = 0, depois = 0;
};

// Otimiza o bloco no lugar. O resultado continua válido (validar()).
EstatisticaOtimizador otimizar(Bloco& b);

// Avalia uma operação pura (usada pela dobra de constantes e pelo interpretador da IR).
uint32_t avaliar(const Inst& in, uint32_t a, uint32_t b, uint32_t c);
// Flags de SomaF/SubF a partir dos operandos.
uint32_t carry_de(const Inst& mae, uint32_t a, uint32_t b, uint32_t c);
uint32_t overflow_de(const Inst& mae, uint32_t a, uint32_t b, uint32_t c);

}  // namespace rhemu::jit
