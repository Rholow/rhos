// RH-Emu — a fonte lisa do app (Prompt V, D-455): a Inter (OFL 1.1, third_party/inter) desenhada pelo stb_truetype
// (third_party/stb), com suavização, no tamanho exato de pixel da tela (1280×720 no portátil, 1920×1080 na TV), nada
// ampliado. Cada letra desenhada fica guardada (cobertura de 8 bits por ponto) até o tamanho mudar.
//
// Fica no rhemu-core junto da Tela, mas sem os bytes da fonte: quem embute a Inter é o app (rhemu-app), que entrega os
// bytes aqui. Sem eles (ou com uma fonte que não abre), a Tela volta à fonte 8x8 de reserva.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace rhemu::app {

class Fonte {
 public:
  Fonte();
  ~Fonte();
  Fonte(const Fonte&) = delete;
  Fonte& operator=(const Fonte&) = delete;

  // Os bytes ficam com quem chamou (a fonte embutida no .nro). `forte` pode ser nulo (o normal faz as vezes). false = não abriu.
  bool abrir(const unsigned char* normal, size_t n_normal, const unsigned char* forte, size_t n_forte);
  bool aberta() const { return ok_; }

  struct Glifo {
    int x0 = 0, y0 = 0, l = 0, a = 0;   // a caixa da letra, a partir do ponto da linha de base
    float avanco = 0;                   // em pixels
    int indice = 0;                     // na fonte (0 = a fonte não tem a letra)
    std::vector<uint8_t> cob;           // cobertura, l × a (já passada pela curva_cobertura)
  };
  // `px` = altura da linha, em pixels inteiros (da subida à descida da fonte).
  const Glifo& glifo(char32_t cp, bool forte, int px);
  float kern(int ia, int ib, bool forte, int px);   // ajuste entre duas letras, em pixels
  float subida(bool forte, int px) const;            // da linha de cima à linha de base
  // Largura em pixels de uma linha (sem "\n").
  float largura(const std::u32string& t, bool forte, int px);
  size_t guardadas() const { return cache_.size(); }

 private:
  struct Face;
  std::unique_ptr<Face> f_[2];
  bool ok_ = false;
  std::unordered_map<uint64_t, Glifo> cache_;
  std::unordered_map<uint64_t, int16_t> kern_[2];   // pares em unidades da fonte
  std::vector<uint8_t> tmp_;
};

// A cobertura passa por esta curva antes de misturar (a letra clara no fundo escuro não fica fina demais).
const uint8_t* curva_cobertura();

}  // namespace rhemu::app
