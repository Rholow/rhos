// RH-Emu — teclas do app com repetição: segurar para cima ou para baixo anda a lista.
#pragma once
#include <cstdint>

namespace rhemu::app {

class Teclas {
 public:
  void atualizar(uint32_t agora) {
    apertadas_ = agora & ~antes_;
    for (int i = 0; i < 16; i++) {
      uint32_t b = 1u << i;
      if (agora & b)
        segurando_[i]++;
      else
        segurando_[i] = 0;
    }
    antes_ = agora;
  }
  bool apertou(uint32_t t) const { return apertadas_ & t; }
  bool segurando(uint32_t t) const { return antes_ & t; }
  // Apertou agora ou está segurando (repete depois de 24 quadros, a cada 5).
  bool repete(uint32_t t) const {
    if (apertou(t)) return true;
    for (int i = 0; i < 16; i++)
      if ((t >> i) & 1) {
        int s = segurando_[i];
        if (s > 24 && (s - 24) % 5 == 0) return true;
      }
    return false;
  }

 private:
  uint32_t antes_ = 0, apertadas_ = 0;
  int segurando_[16] = {};
};

}  // namespace rhemu::app
