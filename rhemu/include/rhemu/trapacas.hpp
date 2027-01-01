// RH-Emu — trapaças no formato .cht da base da libretro (recursos.md #36):
//   cheats = 2
//   cheat0_desc = "Vidas infinitas"
//   cheat0_code = "XXXXXXXX+YYYYYYYY"
//   cheat0_enable = false
// e o formato "avançado" da RetroArch (cheat0_address, _value, _memory_search_size, _handler = 1...), que vira código "@".
// Arquivo por jogo: cheats/<sistema>/<jogo>.cht.
//
// Prompt 4 (D-505 a D-507): o motor. Cada código vira uma lista de operações: escrever na RAM a cada quadro (com as
// condições do GameShark e do Action Replay) ou mudar a ROM uma vez (Game Genie), e volta ao que era ao desligar.
// Códigos aceitos por console:
//   todos        memória direta "AAAA:VV", "AAAAAA:VVVV", "AAAAAAAA:VVVVVVVV" (a largura pelo valor) e "AAAA?CC:VV";
//                "@AAAAAAAA:VV" = endereço das conquistas (o do formato avançado)
//   nes          Game Genie (6 ou 8 letras)
//   snes         Game Genie (XXXX-XXXX) e Pro Action Replay (AAAAAAVV)
//   md           Game Genie (XXXX-XXXX) e Pro Action Replay (AAAAAA:VVVV)
//   sms, gg      Game Genie (XXX-XXX-XXX) e Pro Action Replay (00AAAA:VV)
//   gb, gbc      Game Genie (XXX-XXX-XXX) e GameShark (01VVAAAA)
//   gba          GameShark / Action Replay v1 e v2 (cifrados ou não) e CodeBreaker sem cifra
//   n64          GameShark (80, 81, A0, A1, 88, 89, F0, F1, D0 a D3, 50; EE, DE e FF não fazem nada aqui)
//   ps1          GameShark (80, 30, 10, 11, 20, 21, D0, D1, E0, E1, 50)
//   ps2          .pnach (patch=1,EE,...) e códigos sem cifra (0, 1, 2, D, E)
//   psp          CWCheat (_L 0x... 0x...: 0, 1, 2 e D)
//   nds          Action Replay (0, 1, 2; D0 a D2 não fazem nada)
//   dc, saturn   Pro Action Replay do Saturn (1, 3, D; F e B não fazem nada) e 0/1/2 AAAAAAA VVVVVVVV no Dreamcast
#pragma once

#include <cstdint>
#include <string>
#include <utility>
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

struct OpTrapaca {
  enum Tipo : uint8_t { Gravar, Somar, Subtrair, SeIgual, SeDiferente, Rom, Nada } tipo = Gravar;
  uint8_t largura = 1;      // bytes: 1, 2 ou 4
  uint8_t pula = 1;         // SeIgual e SeDiferente: quantas operações seguintes dependem da condição
  bool ra = false;          // endereço já no espaço das conquistas (o formato avançado da RetroArch)
  bool grande = false;      // o valor vai do byte mais alto para o mais baixo (MD, Saturn, N64, ou big_endian no avançado)
  uint32_t endereco = 0, valor = 0;
  int32_t comparar = -1;    // Rom: o byte que tem de estar lá (-1 = qualquer um)
};
// O código (vários juntos por '+', ';' ou quebra de linha) vira operações. Falso: `erro` diz o que não foi aceito.
bool decodificar_trapaca(const std::string& sistema, const std::string& codigo, std::vector<OpTrapaca>& ops, std::string& erro);
// O endereço do console no espaço das conquistas (Core::memoria_conquistas); falso = não é RAM.
bool endereco_ra(const std::string& sistema, uint32_t endereco, uint32_t& ra);

// As trapaças ligadas de um jogo aberto. A RAM é escrita em quadro(), antes de cada quadro; a ROM muda ao ligar e volta ao
// desligar (ou em esquecer, antes de fechar o núcleo).
class MotorTrapacas {
 public:
  void comecar(Core* c, const std::string& sistema);   // jogo novo (nullptr = nenhum)
  bool ligar(unsigned indice, const std::string& codigo, std::string& erro);
  void desligar(unsigned indice);
  void esquecer();            // desliga todas e devolve a ROM
  void quadro();
  bool alguma() const { return !ligadas_.empty(); }
  bool ligada(unsigned indice) const;

 private:
  struct Ligada {
    unsigned indice = 0;
    std::vector<OpTrapaca> ops;
    std::vector<std::pair<uint32_t, uint8_t>> rom_antes;   // (posição na ROM, byte de antes)
  };
  bool ler(const OpTrapaca& o, uint32_t& v);
  void gravar(const OpTrapaca& o, uint32_t v);
  bool ponteiro(const OpTrapaca& o, uint32_t k, uint8_t*& p);
  void rodar(const std::vector<OpTrapaca>& ops);
  Core* c_ = nullptr;
  std::string sistema_;
  std::vector<Ligada> ligadas_;
  std::vector<TrechoMemoria> trechos_;
};

}  // namespace rhemu
