// RH-Emu — trapaças no formato .cht da base da libretro (recursos.md #36):
//   cheats = 2
//   cheat0_desc = "Vidas infinitas"
//   cheat0_code = "XXXXXXXX+YYYYYYYY"
//   cheat0_enable = false
// Arquivo por jogo: cheats/<sistema>/<jogo>.cht. O .pnach do PS2 entra na S7 (núcleo próprio).
#pragma once

#include <string>
#include <vector>

#include "rhemu/core.hpp"

namespace rhemu {

struct Trapaca {
  std::string descricao;
  std::string codigo;
  bool ligada = false;
};

bool ler_cht(const std::string& texto, std::vector<Trapaca>& saida, std::string& erro);
std::string escrever_cht(const std::vector<Trapaca>& t);
void aplicar_trapacas(Core& c, const std::vector<Trapaca>& t);

}  // namespace rhemu
