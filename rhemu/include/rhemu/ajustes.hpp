// RH-Emu — ajustes em camadas, chave por chave (recursos.md #30 e #33):
//   fábrica (código) -> geral (config/geral.conf) -> sistema (config/<sis>/.sistema.conf) -> jogo (config/<sis>/<jogo>.conf)
//   -> linha de comando.
// Cada arquivo tem linhas "chave = valor" ('#' comenta; aspas em volta do valor são tiradas).
// As opções dos núcleos libretro (ex.: pcsx2_renderer) são ajustes como os outros.
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "rhemu/core.hpp"

namespace rhemu {

using MapaAjustes = std::map<std::string, std::string>;

bool ler_ajustes_texto(const std::string& texto, MapaAjustes& saida, std::string& erro);
bool ler_ajustes_arquivo(const std::string& caminho, MapaAjustes& saida, std::string& erro);
std::string escrever_ajustes(const MapaAjustes& m);
// O texto com "chave = valor" trocada ou acrescentada no fim; valor vazio tira a linha. O resto não muda.
std::string trocar_ajuste(const std::string& texto, const std::string& chave, const std::string& valor);

class Ajustes {
 public:
  enum Camada { Fabrica = 0, Geral, Sistema, Jogo, Linha, TotalCamadas };

  void definir(Camada c, const std::string& chave, const std::string& valor);
  void mesclar(Camada c, const MapaAjustes& m);
  // Lê as camadas de sistema e de jogo das pastas do RH-Emu (arquivo que não existe = camada vazia).
  bool carregar(const std::string& raiz, const std::string& sistema, const std::string& jogo,
                std::string& erro);

  // Muda uma chave na camada (Geral, Sistema ou Jogo) e no arquivo dela, sem mexer nas outras linhas (comentários do dono
  // ficam). As camadas acima perdem a chave, senão a escolha nova não valeria neste jogo.
  bool gravar(Camada c, const std::string& raiz, const std::string& sistema, const std::string& jogo, const std::string& chave,
              const std::string& valor, std::string& erro);

  // Prompt U1 ("Voltar ao padrão"): tira da camada (Geral, Sistema ou Jogo) e do arquivo dela as chaves que `qual` escolhe; as
  // outras linhas e as outras camadas ficam como estão.
  bool apagar(Camada c, const std::string& raiz, const std::string& sistema, const std::string& jogo,
              const std::function<bool(const std::string&)>& qual, std::string& erro);
  // Valor de uma chave só numa camada ("" e false se ela não tem).
  bool na_camada(Camada c, const std::string& chave, std::string& valor) const;

  // Valor final de uma chave (a camada mais alta vence).
  bool obter(const std::string& chave, std::string& valor) const;
  MapaAjustes final_() const;
  // De qual camada veio o valor (para o registro); -1 se não existe.
  int origem(const std::string& chave) const;

  // Passa todas as chaves finais ao núcleo (Core::definir_opcao).
  void aplicar(Core& c) const;

 private:
  MapaAjustes camadas_[TotalCamadas];
};

// Ajustes de fábrica do RH-Emu para um núcleo (ex.: LRPS2 no front-end headless usa o GS em
// software, que dá o mesmo hash em qualquer PC). Ver decisoes.md, D-30.
MapaAjustes ajustes_de_fabrica(const std::string& nome_nucleo, bool headless);

}  // namespace rhemu
