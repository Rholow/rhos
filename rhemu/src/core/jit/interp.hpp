// RH-Emu — interpretador da IR da S2: referência do gerador e motor no PC até a P2 (D-49).
#pragma once
#include <cstdint>
#include <vector>

#include "contexto.hpp"
#include "ir.hpp"

namespace rhemu::jit {

// Executa o bloco e devolve o próximo PC. `v` é rascunho (cresce se precisar).
uint32_t interpretar(const Bloco& b, Contexto& ctx, std::vector<uint32_t>& v);

}  // namespace rhemu::jit
