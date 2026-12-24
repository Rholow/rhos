// RH-Emu — um código QR na tela de texto (S7: login do Google). Devolve o lado em pixels, com a borda; 0 = não coube.
#pragma once
#include <string>

#include "tela.hpp"

namespace rhemu::app {
int desenhar_qr(Tela& t, int x, int y, const std::string& texto, int lado_maximo);
}
