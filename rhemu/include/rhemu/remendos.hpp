// RH-Emu — patches de fã (traduções, correções e hacks de ROM), Prompt 4 (D-508 a D-510). O arquivo do jogo nunca muda: o
// patch é aplicado na memória, ao abrir.
//   cartuchos  IPS, BPS, UPS, xdelta (VCDIFF, como o xdelta3 grava sem compressão secundária) e PPF, sobre a ROM inteira
//   discos     xdelta e PPF sobre a imagem (depois de aberta: .bin, .iso, .chd, .pbp, .cdi, CSO e ZSO), sem copiar o disco:
//              o que o patch não muda é lido do disco na hora
// O BPS e o UPS dizem o CRC do jogo de origem, o PPF 2 e 3 um pedaço da imagem e o xdelta o Adler-32 de cada janela: se não
// bate, o patch não entra (aviso) e o jogo abre sem ele.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace rhemu::leitor {
class Imagem;
}

namespace rhemu::remendos {

enum class Formato { Nenhum, Ips, Bps, Ups, Xdelta, Ppf };
Formato formato(const std::vector<uint8_t>& patch);   // pelo começo do arquivo
const char* nome(Formato f);
// Aplica um patch na memória. Falso: `erro` diz o porquê e `dados` fica como estava.
bool aplicar(std::vector<uint8_t>& dados, const std::vector<uint8_t>& patch, std::string& erro);

// Os patches do jogo que vai abrir. `alvo` = o caminho que o núcleo recebe (o .cue, o .chd, a ROM, "x.zip/jogo.gba"...); os
// arquivos, na ordem. Vale até esquecer().
void preparar(const std::string& alvo, const std::vector<std::string>& arquivos);
void esquecer();
std::vector<std::string> avisos();     // o que não entrou e por quê (pega e esvazia)
std::vector<std::string> aplicados();  // os nomes dos que entraram
// Quem quer ver a ROM já com os patches (o hash das conquistas): chamado dentro de ler_rom.
void ao_ler_rom(std::function<void(const std::vector<uint8_t>&)> f);

// A ROM do cartucho para o núcleo: ler_arquivo e, se é o jogo preparado, os patches por cima.
bool ler_rom(const std::string& caminho, std::vector<uint8_t>& dados, std::string& erro);
// A imagem do disco com os patches por cima (o primeiro arquivo de dados do disco preparado; ele mesmo nas outras vezes).
std::unique_ptr<leitor::Imagem> sobre_imagem(const std::string& pedido, std::unique_ptr<leitor::Imagem> im);

// O que sai de um patch sobre uma fonte que se lê aos pedaços (os discos): trechos da fonte e trechos novos.
class Leitura {
 public:
  virtual ~Leitura() = default;
  virtual uint64_t tamanho() const = 0;
  virtual size_t ler(uint64_t pos, uint8_t* d, size_t n) const = 0;
};
// PPF e xdelta sobre `fonte`. Nulo: `erro` diz o porquê.
std::shared_ptr<const Leitura> remendar(std::shared_ptr<const Leitura> fonte, const std::vector<uint8_t>& patch, std::string& erro);

}  // namespace rhemu::remendos
