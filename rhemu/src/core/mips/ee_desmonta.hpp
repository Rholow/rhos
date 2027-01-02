// RH-Emu — desmontador pequeno do EE (R5900) para o diagnóstico (ps2-preso.txt, D-628): uma instrução por linha, com os nomes dos
// registradores. O que ele não conhece sai como ".word". Só texto: nada do emulador depende dele.
#pragma once
#include <cstdint>
#include <string>

namespace rhemu::ee {
extern const char* const kNomesRegs[32];
std::string desmontar(uint32_t pc, uint32_t i);
}  // namespace rhemu::ee
