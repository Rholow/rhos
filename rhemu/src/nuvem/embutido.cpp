// RH-Emu — Prompt N (D-580): o cliente do Google que o build põe dentro do app (cmake/cliente_google.cmake).
#include "cliente_google.h"
#include "nuvem.hpp"

namespace rhemu::nuvem {

std::string revelar(const unsigned char* d, size_t n) {
  std::string r(n, '\0');
  unsigned k = 92;
  for (size_t i = 0; i < n; i++) {
    k = (k * 29 + 113 + static_cast<unsigned>(i)) & 255;   // a mesma sequência do cmake/cliente_google.cmake
    r[i] = static_cast<char>(d[i] ^ k);
  }
  return r;
}

Cliente cliente_embutido() { return {revelar(kClienteId, kClienteIdN), revelar(kClienteSegredo, kClienteSegredoN)}; }

}  // namespace rhemu::nuvem
