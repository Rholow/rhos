#include "fundo.hpp"

#include <chrono>

namespace rhemu::app {

const char* nome_tipo(TipoTrabalho t) { return t == TipoTrabalho::PreConverter ? "Pré-converter" : "Otimizar"; }

Fundo::Fundo(std::string pasta_cache, uint64_t limite) : pasta_(std::move(pasta_cache)), limite_(limite) {
  t_ = std::thread([this] { laco(); });
}

Fundo::~Fundo() {
  {
    std::lock_guard<std::mutex> l(mu_);
    parar_ = true;
  }
  cv_.notify_all();
  if (t_.joinable()) t_.join();
}

void Fundo::log_(const std::string& l) {
  if (log_pendente_.size() < 256) log_pendente_.push_back(l);
}

void Fundo::pedir(const std::string& jogo, TipoTrabalho tipo) {
  {
    std::lock_guard<std::mutex> l(mu_);
    if (tem_atual_ && pedido_atual_.jogo == jogo && pedido_atual_.tipo == tipo) return;
    for (const Pedido& p : fila_)
      if (p.jogo == jogo && p.tipo == tipo) return;
    fila_.push_back({jogo, tipo});
    EstadoTrabalho e;
    e.texto = "na fila";
    ultimos_[{jogo, (int)tipo}] = e;
    log_(std::string(nome_tipo(tipo)) + ": " + jogo + " entrou na fila");
  }
  cv_.notify_all();
}

void Fundo::cancelar_fila() {
  std::lock_guard<std::mutex> l(mu_);
  for (const Pedido& p : fila_) ultimos_.erase({p.jogo, (int)p.tipo});
  if (!fila_.empty()) log_("Fila do Pré-converter/Otimizar esvaziada (" + std::to_string(fila_.size()) + " pedidos)");
  fila_.clear();
}

void Fundo::pausar_usuario(bool p) {
  {
    std::lock_guard<std::mutex> l(mu_);
    if (pausa_usuario_ == p) return;
    pausa_usuario_ = p;
    log_(p ? "Pré-converter/Otimizar: pausado pela pessoa" : "Pré-converter/Otimizar: retomado pela pessoa");
  }
  cv_.notify_all();
}

bool Fundo::pausado_usuario() const {
  std::lock_guard<std::mutex> l(mu_);
  return pausa_usuario_;
}

void Fundo::definir_energia(bool permitido, const std::string& motivo) {
  {
    std::lock_guard<std::mutex> l(mu_);
    if (energia_ok_ == permitido && motivo_energia_ == motivo) return;
    if (energia_ok_ != permitido)
      log_(permitido ? "Pré-converter/Otimizar: liberado (" + motivo + ")"
                     : "Pré-converter/Otimizar: em pausa (" + motivo + ")");
    energia_ok_ = permitido;
    motivo_energia_ = motivo;
  }
  cv_.notify_all();
}

void Fundo::pausar_para_jogo(bool p) {
  std::unique_lock<std::mutex> l(mu_);
  pausa_jogo_ = p;
  cv_.notify_all();
  // Abrindo um jogo: espera a thread gravar e soltar o cache (no máximo o tempo de uma gravação).
  if (p) cv_suspenso_.wait_for(l, std::chrono::seconds(30), [&] { return suspenso_; });
}

std::string Fundo::motivo_pausa_() const {
  if (pausa_jogo_) return "jogo aberto";
  if (pausa_usuario_) return "pausado (aperte L para continuar)";
  if (!energia_ok_) return motivo_energia_;
  return {};
}

Fundo::Situacao Fundo::situacao() const {
  std::lock_guard<std::mutex> l(mu_);
  Situacao s;
  s.ocupado = tem_atual_ || !fila_.empty();
  s.pausa = motivo_pausa_();
  s.rodando = s.ocupado && s.pausa.empty();
  s.jogo = tem_atual_ ? pedido_atual_.jogo : std::string();
  s.tipo = pedido_atual_.tipo;
  s.estado = estado_atual_;
  s.na_fila = fila_.size();
  s.thread = thread_;
  s.terminados = terminados_;
  return s;
}

bool Fundo::estado_de(const std::string& jogo, TipoTrabalho t, EstadoTrabalho& e, bool& na_fila) const {
  std::lock_guard<std::mutex> l(mu_);
  na_fila = false;
  for (const Pedido& p : fila_)
    if (p.jogo == jogo && p.tipo == t) na_fila = true;
  if (tem_atual_ && pedido_atual_.jogo == jogo && pedido_atual_.tipo == t) {
    e = estado_atual_;
    return true;
  }
  auto it = ultimos_.find({jogo, (int)t});
  if (it == ultimos_.end()) return false;
  e = it->second;
  return true;
}

std::vector<std::string> Fundo::pegar_log() {
  std::lock_guard<std::mutex> l(mu_);
  std::vector<std::string> r;
  r.swap(log_pendente_);
  return r;
}

void Fundo::laco() {
  {
    const std::string t = preparar_thread_de_fundo();
    std::lock_guard<std::mutex> l(mu_);
    thread_ = t;
    log_("Thread do Pré-converter/Otimizar: " + t);
  }
  for (;;) {
    std::unique_ptr<TrabalhoJogo> trabalho;
    {
      std::unique_lock<std::mutex> l(mu_);
      // Pausa (ou nada a fazer): solta o cache e espera.
      while (!parar_ && (!motivo_pausa_().empty() || (!tem_atual_ && fila_.empty()))) {
        if (atual_ && !suspenso_) {
          auto* a = atual_.get();
          l.unlock();
          a->suspender();  // grava e solta o arquivo (fora da trava: pode levar um tempo)
          l.lock();
        }
        suspenso_ = true;
        cv_suspenso_.notify_all();
        cv_.wait_for(l, std::chrono::milliseconds(200));
      }
      if (parar_) break;
      if (!tem_atual_) {
        pedido_atual_ = fila_.front();
        fila_.pop_front();
        atual_ = criar_trabalho(pedido_atual_.tipo, pedido_atual_.jogo, pasta_, limite_);
        tem_atual_ = true;
        estado_atual_ = EstadoTrabalho();
        estado_atual_.texto = "começando";
        log_(std::string(nome_tipo(pedido_atual_.tipo)) + ": começou " + pedido_atual_.jogo);
      }
      suspenso_ = false;
      trabalho = std::move(atual_);
    }
    // Uma fatia de trabalho (fora da trava; a tela continua viva).
    const bool fim = trabalho->passo(40.0);
    const EstadoTrabalho e = trabalho->estado();
    std::lock_guard<std::mutex> l(mu_);
    estado_atual_ = e;
    ultimos_[{pedido_atual_.jogo, (int)pedido_atual_.tipo}] = e;
    if (fim) {
      log_(trabalho->relatorio());
      trabalho.reset();
      tem_atual_ = false;
      terminados_++;
      suspenso_ = true;
      cv_suspenso_.notify_all();
    } else {
      atual_ = std::move(trabalho);
    }
  }
  std::lock_guard<std::mutex> l(mu_);
  if (atual_) atual_->suspender();
  suspenso_ = true;
  cv_suspenso_.notify_all();
}

}  // namespace rhemu::app
