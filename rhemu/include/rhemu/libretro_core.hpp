// RH-Emu — adaptador libretro: roda um núcleo libretro (.dll/.so) atrás da interface rhemu::Core.
//
// Serve para a transição (os núcleos que o rhos-emu usava: LRPS2/ARMSX2, pcsx_rearmed, mgba...) e
// para comparar os núcleos próprios com eles. Só no PC: no Switch homebrew não há carga dinâmica
// de bibliotecas (decisoes.md, D-27).
//
// Sem GPU: o adaptador recusa SET_HW_RENDER; núcleos que desenham pela CPU funcionam (o LRPS2 com
// pcsx2_renderer = "Software (SW)").
//
// Medidor: o tempo de cada parte vem do tempo de CPU de cada thread do processo, pelo nome da
// thread (regras em medidor.hpp). A thread que chama retro_run é "@principal".
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "rhemu/core.hpp"
#include "rhemu/medidor.hpp"

namespace rhemu {

// Registro (mensagens do núcleo e do adaptador). Padrão: avisos e erros no stderr.
// nivel: 0 depuração, 1 informação, 2 aviso, 3 erro, kRegistroJa = a linha tem de estar no cartão antes de seguir (D-371).
constexpr int kRegistroJa = 4;
void definir_registro(std::function<void(int nivel, const std::string& texto)> f);
void registrar(int nivel, const std::string& texto);

class NucleoLibretro final : public Core {
 public:
  static std::unique_ptr<NucleoLibretro> abrir(const std::string& caminho_biblioteca, const Pastas& pastas,
                                               std::string& erro);
  ~NucleoLibretro() override;

  InfoNucleo info() const override;
  bool carregar_jogo(const std::string& caminho, std::string& erro) override;
  void descarregar_jogo() override;
  InfoAV av() const override;
  void definir_entrada(const Entrada& e) override;
  void rodar_quadro(Saida& s) override;
  void reiniciar() override;
  bool salvar_estado(std::vector<uint8_t>& dados) override;
  bool carregar_estado(std::span<const uint8_t> dados) override;
  std::span<uint8_t> memoria_save() override;
  void definir_opcao(const std::string& chave, const std::string& valor) override;
  void limpar_trapacas() override;
  void definir_trapaca(unsigned indice, bool ligada, const std::string& codigo) override;
  void ligar_medidor(Medidor* m) override;

  // Regras de nome de thread -> parte (padrão: regras_de_fabrica pelo nome do núcleo).
  void definir_regras(const std::vector<RegraThread>& regras);
  // Tabela das threads vistas (nome, parte, CPU total) para o resumo do medidor.
  std::string tabela_threads() const;

  // Opções que o núcleo declarou (chave -> valor padrão) e o valor em uso.
  std::map<std::string, std::string> opcoes_declaradas() const;
  std::string valor_opcao(const std::string& chave) const;

  bool pediu_para_fechar() const { return fechar_; }
  const std::string& caminho_biblioteca() const { return caminho_; }

  // Chamado pelas funções de retorno da libretro (estáticas); não use de fora.
  struct Ponte;

 private:
  NucleoLibretro() = default;
  struct Simbolos;
  struct Opcao {
    std::string padrao;
    std::string valor;  // vazio = usa o padrão
    bool definida_pelo_usuario = false;
  };
  struct ThreadVista {
    std::string nome;
    std::string parte;
    double total_ms = 0;
    bool principal = false;
  };

  void* lib_ = nullptr;
  std::unique_ptr<Simbolos> s_;
  std::string caminho_;
  Pastas pastas_;
  std::string pasta_bios_, pasta_saves_, pasta_dados_;  // ponteiros dados ao núcleo
  InfoNucleo info_;
  bool precisa_caminho_ = false;
  bool iniciado_ = false, jogo_carregado_ = false, fechar_ = false;
  InfoAV av_;
  FormatoPixel formato_ = FormatoPixel::XRGB1555;
  Entrada entrada_;
  Saida* saida_ = nullptr;
  std::vector<int16_t> audio_solto_;
  std::vector<uint8_t> conteudo_;
  std::string caminho_jogo_;
  std::map<std::string, Opcao> opcoes_;
  std::map<std::string, std::string> pedidas_antes_;  // definidas antes do núcleo declarar
  bool opcoes_mudaram_ = false;
  void* frame_time_cb_ = nullptr;
  int64_t frame_time_ref_ = 0;
  // medidor
  Medidor* medidor_ = nullptr;
  std::vector<RegraThread> regras_;
  AmostradorThreads amostrador_;
  std::vector<InfoThread> antes_, depois_;
  std::map<uint64_t, uint64_t> ultimo_cpu_;
  std::map<uint64_t, ThreadVista> vistas_;
  std::vector<int> indice_parte_;  // cache por regra
  double frontend_ms_ = 0;

  bool ambiente(unsigned cmd, void* dados);
  void registrar_opcao(const std::string& chave, const std::string& padrao);
  std::string parte_da_thread(const std::string& nome, bool principal) const;
  void atribuir_tempos(double parede_ms);
};

}  // namespace rhemu
