// RH-Emu — interpretador da IR: referência para os geradores e reserva quando não há gerador.
#pragma once
#include <vector>

#include "contexto.h"
#include "ir.h"

namespace rh::tr {

// Executa o bloco e devolve o próximo PC. `rascunho` é reaproveitado entre chamadas.
uint32_t interpretar(const Bloco& b, Contexto& ctx, std::vector<uint32_t>& rascunho);

}  // namespace rh::tr
