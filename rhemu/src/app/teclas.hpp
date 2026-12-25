// RH-Emu — teclas do app com repetição: segurar para cima ou para baixo anda a lista.
#pragma once
#include <cstdint>

namespace rhemu::app {

class Teclas {
 public:
  void atualizar(uint32_t agora) {
    apertadas_ = agora & ~antes_;
    for (int i = 0; i < kBits; i++) {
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
  // Quantos quadros a tecla (um bit) está segurada.
  int quadros(uint32_t t) const {
    for (int i = 0; i < kBits; i++)
      if (t == 1u << i) return segurando_[i];
    return 0;
  }
  uint32_t agora() const { return antes_; }
  uint32_t apertadas() const { return apertadas_; }
  // Apertou agora ou está segurando (repete depois de 24 quadros, a cada 5).
  bool repete(uint32_t t) const {
    if (apertou(t)) return true;
    for (int i = 0; i < kBits; i++)
      if ((t >> i) & 1) {
        int s = segurando_[i];
        if (s > 24 && (s - 24) % 5 == 0) return true;
      }
    return false;
  }

 private:
  static constexpr int kBits = 20;   // as 16 do Switch e o analógico como direcional (controles.hpp)
  uint32_t antes_ = 0, apertadas_ = 0;
  int segurando_[kBits] = {};
};

}  // namespace rhemu::app
