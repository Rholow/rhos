// RH-Emu — otimizador comum da IR (vale para todos os tradutores de entrada).
#pragma once
#include <cstdint>

#include "ir.h"

namespace rh::tr {

struct OpcoesOtimizador {
    Nivel nivel = Nivel::Rapido;
    // Registradores que as funções de memória podem observar (ex.: contador de ciclos para o vídeo).
    // Uma escrita neles antes de um acesso à memória nunca é apagada.
    uint64_t regs_vistos_pela_memoria = 0;
};

struct EstatisticaOtimizador {
    uint32_t antes = 0, depois = 0, passadas = 0;
};

// Passagens: encaminhamento de registradores, dobra de constantes e simplificação algébrica,
// eliminação de subexpressões comuns, escrita morta de registrador (flags), código morto e
// compactação. O nível Otimizado repete tudo até estabilizar.
EstatisticaOtimizador otimizar(Bloco& b, const OpcoesOtimizador& o = {});

// Avalia uma operação pura com operandos constantes (usado também pelos testes).
bool avaliar_puro(Op op, uint32_t x, uint32_t y, uint32_t z, uint32_t& r);

}  // namespace rh::tr
