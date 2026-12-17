// RH-Emu — trabalhos de fundo do app (S3b, D-68 e D-69): a fila do Pré-converter e do Otimizar jogos,
// numa thread própria no 3º núcleo com prioridade baixa.
//
// Pausa e retomada: o trabalho para (e grava o que já fez no cache) quando
//   * a pessoa aperta "Pausar";
//   * o Switch sai do dock e do carregador (padrão; `so_dock_ou_carregando=0` no rhemu.ini desliga);
//   * um jogo é aberto (o jogo usa o mesmo cache e precisa dos núcleos): pausar_para_jogo() só volta
//     depois que a thread soltou o arquivo.
// e continua sozinho quando o motivo passa, do ponto onde parou.
#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "rhemu/preconversao.hpp"

namespace rhemu::app {

class Fundo {
 public:
  Fundo(std::string pasta_cache, uint64_t limite);
  ~Fundo();
  Fundo(const Fundo&) = delete;
  Fundo& operator=(const Fundo&) = delete;

  // Põe na fila (o mesmo jogo e tipo não entra duas vezes).
  void pedir(const std::string& jogo, TipoTrabalho tipo);
  void cancelar_fila();

  void pausar_usuario(bool p);
  bool pausado_usuario() const;
  // Energia: false = nem no dock nem carregando (com a regra ligada).
  void definir_energia(bool permitido, const std::string& motivo);
  // Antes de abrir um jogo (true) e depois de fechar (false).
  void pausar_para_jogo(bool p);

  struct Situacao {
    bool ocupado = false;        // há trabalho atual ou na fila
    bool rodando = false;        // trabalhando agora (sem pausa)
    std::string jogo;            // o trabalho atual
    TipoTrabalho tipo = TipoTrabalho::PreConverter;
    EstadoTrabalho estado;
    size_t na_fila = 0;
    std::string pausa;           // por que está parado ("" = não está)
    std::string thread;          // núcleo e prioridade da thread
    uint64_t terminados = 0;     // sobe a cada trabalho terminado
  };
  Situacao situacao() const;
  // Barra de um jogo: o último estado conhecido (true = tem algo para mostrar).
  bool estado_de(const std::string& jogo, TipoTrabalho t, EstadoTrabalho& e, bool& na_fila) const;
  // Linhas para o log (a thread não escreve no log; o app tira daqui a cada quadro).
  std::vector<std::string> pegar_log();

 private:
  struct Pedido {
    std::string jogo;
    TipoTrabalho tipo;
  };
  void laco();
  std::string motivo_pausa_() const;  // com mu_ travado
  void log_(const std::string& l);    // com mu_ travado

  std::string pasta_;
  uint64_t limite_;
  mutable std::mutex mu_;
  std::condition_variable cv_, cv_suspenso_;
  std::deque<Pedido> fila_;
  std::unique_ptr<TrabalhoJogo> atual_;
  Pedido pedido_atual_;
  bool tem_atual_ = false;
  EstadoTrabalho estado_atual_;
  std::map<std::pair<std::string, int>, EstadoTrabalho> ultimos_;
  bool parar_ = false, pausa_usuario_ = false, pausa_jogo_ = false, energia_ok_ = true;
  std::string motivo_energia_;
  bool suspenso_ = true;   // a thread soltou o cache (sem trabalho ou pausada)
  std::string thread_;
  std::vector<std::string> log_pendente_;
  uint64_t terminados_ = 0;
  std::thread t_;
};

const char* nome_tipo(TipoTrabalho t);

}  // namespace rhemu::app
