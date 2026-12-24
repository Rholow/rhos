#include "qr.hpp"

#include <algorithm>
#include <vector>

#include "../../third_party/qrcodegen/qrcodegen.h"

namespace rhemu::app {

int desenhar_qr(Tela& t, int x, int y, const std::string& texto, int lado_maximo) {
  constexpr int versao = 10;   // até uns 200 caracteres; o endereço do Google tem uns 30
  std::vector<uint8_t> tmp(qrcodegen_BUFFER_LEN_FOR_VERSION(versao)), qr(tmp.size());
  if (!qrcodegen_encodeText(texto.c_str(), tmp.data(), qr.data(), qrcodegen_Ecc_MEDIUM, 1, versao, qrcodegen_Mask_AUTO, true)) return 0;
  const int n = qrcodegen_getSize(qr.data()), borda = 4, p = lado_maximo / (n + 2 * borda);
  if (p < 1) return 0;
  const int lado = p * (n + 2 * borda);
  t.retangulo(x, y, lado, lado, 0xFFFFFFFF);   // escuro no claro: é o que todo leitor aceita
  for (int b = 0; b < n; b++)
    for (int a = 0; a < n; a++)
      if (qrcodegen_getModule(qr.data(), a, b)) t.retangulo(x + (a + borda) * p, y + (b + borda) * p, p, p, 0xFF000000);
  return lado;
}

}  // namespace rhemu::app
