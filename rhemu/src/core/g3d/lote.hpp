// RH-Emu — desenhista 3D da placa de vídeo, a parte que não depende da placa (S5, D-99): junta os triângulos de um quadro,
// separa por quadrados de 8×8 pixels e manda tudo de uma vez para o ubershader. A placa fica atrás de `Aparelho`: deko3d
// no Switch (gpu.cpp) e OpenGL no teste (tests/teste_g3d.cpp), com o mesmo shader.
#pragma once
#include <string>
#include <unordered_map>
#include <vector>

#include "preparo.hpp"

namespace rhemu::g3d {

enum Bloco { BlEstados, BlTriangulos, BlQuadrados, BlTexels, BlCor, BlFundo, kNumBlocos };
constexpr uint32_t kMaxEstados = 2048, kMaxTri = 16384, kMaxRefs = 1u << 20, kMaxTexels = 4u << 20;
constexpr uint32_t kQuadrados = (kMaxLinha / 8) * (kMaxLinha / 8);
// Tamanho de cada bloco, em palavras de 4 bytes.
constexpr uint32_t kPalavras[kNumBlocos] = {16 + 64 * kMaxEstados, 52 * kMaxTri, 4 * kQuadrados + kMaxRefs, kMaxTexels,
                                            kMaxLinha* kMaxLinha, kMaxLinha* kMaxLinha};

class Aparelho {
public:
    virtual ~Aparelho() = default;
    virtual const char* nome() const = 0;
    virtual uint32_t* bloco(Bloco b) = 0;  // memória do bloco, para o processador
    // Manda o ubershader rodar em `grupos` quadrados. `usadas` = palavras com valor em cada bloco. Falso = a placa falhou.
    virtual bool enviar(uint32_t grupos, const uint32_t (&usadas)[kNumBlocos]) = 0;
    // Espera o que foi enviado (um lote por vez); a cor e o fundo voltam nos blocos deles. Falso = a placa falhou no caminho.
    virtual bool esperar(const uint32_t (&usadas)[kNumBlocos]) = 0;
};

// Os triângulos de um lote pintados pelo processador, com os estados e os texels como vão para a placa (D-400).
void pintar_lote(const Alvo& a, const std::vector<Tri>& tri, const uint32_t* estados, const uint32_t* texels);
constexpr uint32_t kPalavrasEstado = 64;   // o Estado e, depois dele, onde começa a textura (56), a largura, a altura e se há textura

std::unique_ptr<Desenhista> criar_por_lote(std::unique_ptr<Aparelho> a);
// Fora do Switch não há placa: os testes põem aqui quem cria uma (OpenGL), e criar_gpu() a usa.
extern std::unique_ptr<Desenhista> (*fabrica_de_teste)();
// Desenha uma cena curta nos dois e compara: quantos pixels em mil saíram diferentes por mais de `folga` níveis. É a
// prova de que a placa deste aparelho faz as contas certas, antes de o jogo começar.
int conferir(Desenhista& a, Desenhista& b, int folga, uint32_t semente, uint32_t desenhos);

}  // namespace rhemu::g3d
