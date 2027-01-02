// RH-Emu — a plataforma falsa dos testes do app, com um robô que usa os menus lendo a tela, como uma pessoa faria.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <deque>
#include <functional>
#include <mutex>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "../src/app/app.hpp"

namespace falsa {
using namespace rhemu;
using namespace rhemu::app;

class Falsa;

// Passos na ordem: esperar quadros, apertar teclas, andar na barra até um item, rodar uma conferência. Cada aperto dura um
// quadro e é seguido de um quadro solto.
class Robo {
 public:
  Robo& esperar(int n) { return por({[n](Falsa&, int k) { return k < n ? kEspera : kFim; }, "esperar"}); }
  Robo& apertar(uint32_t t) { return por({[t](Falsa&, int k) { return k == 0 ? t : k == 1 ? kEspera : kFim; }, "apertar"}); }
  Robo& segurar(uint32_t t, int n) { return por({[t, n](Falsa&, int k) { return k < n ? t : kFim; }, "segurar"}); }
  Robo& ir(const std::string& item);              // cima e baixo até o item ficar selecionado
  Robo& escolher(const std::string& item) { return ir(item).apertar(TA); }
  Robo& ate(std::function<bool(Falsa&)> f, const std::string& o_que, int max = 6000);
  Robo& ver(std::function<void(Falsa&)> f) {
    return por({[f](Falsa& p, int) { f(p); return kFim; }, "ver"});
  }
  uint32_t teclas(Falsa& f);
  bool acabou() const { return passos_.size() <= 1; }  // o último aperto pode ter fechado o app
  std::string falha;                              // onde ele se perdeu ("" = tudo certo)

 private:
  static constexpr uint32_t kEspera = 0, kFim = 1u << 31, kErro = 1u << 30;
  struct Passo { std::function<uint32_t(Falsa&, int)> f; std::string nome; };
  Robo& por(Passo p) { passos_.push_back(std::move(p)); return *this; }
  std::deque<Passo> passos_;
  int k_ = 0;
};

// Plataforma falsa: um roteiro de teclas por quadro apresentado.
class Falsa final : public Plataforma {
 public:
  std::function<uint32_t(long)> roteiro;  // quadro -> teclas
  long quadros = 0, quadros_jogo = 0, limite = 100000;
  bool applet = false;
  size_t amostras = 0;
  unsigned ultimo_jogo_l = 0, ultimo_jogo_a = 0;
  std::vector<std::string> telas;  // um texto curto por tela vista (para conferir)
  bool viu_pausa = false, viu_lista = false, viu_aviso = false;
  int dorme_ms = 0;                         // tempo de relógio por quadro (a thread de fundo trabalha)
  std::function<Energia(long)> energia_fn;  // quadro -> energia (nulo = PC)
  Energia energia() override {
    if (energia_fn) return energia_fn(quadros);
    Energia e;
    e.pc = true;
    return e;
  }

  // v0.4, Prompt 1 (D-230 e D-232): o pedido de saída do sistema (uma vez, neste quadro, como o HOME > Fechar com o
  // appletLockExit: depois o laço volta a dizer "continuar"), o foco por volta do laço e a volta do sono.
  long pedir_saida_em = -1, sono_em = -1, voltas = 0, esperas_foco = 0;
  std::function<bool(long)> foco_fn;   // volta do laço -> com foco?
  bool continuar() override {
    voltas++;
    if (pedir_saida_em >= 0 && quadros >= pedir_saida_em) {
      pedir_saida_em = -1;
      return false;
    }
    return quadros < limite;
  }
  bool em_foco() override { return !foco_fn || foco_fn(voltas); }
  bool voltou_do_sono() override {
    if (sono_em < 0 || quadros < sono_em) return false;
    sono_em = -1;
    return true;
  }
  void esperar_foco() override { esperas_foco++; }
  uint32_t teclas() override { return ultimas_ = roteiro ? roteiro(quadros) : robo ? robo->teclas(*this) : 0; }
  uint32_t cruz() override { return ultimas_ & ~so_analogico; }   // sem gastar um passo do robô
  uint32_t so_analogico = 0;   // Prompt U1: estas direções vêm do analógico, não do direcional
  std::vector<uint32_t> botoes;   // os botões que o jogo recebeu, um por quadro
  std::vector<Entrada> entradas;  // Prompt 4: a entrada inteira de cada quadro (os dois jogadores)
  void entrada_jogo(const Entrada& e) override {
    botoes.push_back(e.jogador[0].botoes);
    entradas.push_back(e);
  }
  // Prompt 4 (D-500 e D-501): mais controles. `outros[k]` dá as teclas do controle k + 2 por quadro; `n_controles` é o que o
  // aparelho diz ter (um terceiro pode existir: o app não pode lê-lo).
  unsigned n_controles = 1;
  std::vector<std::function<uint32_t(long)>> outros;
  unsigned maior_pedido = 0;   // o maior jogador que o app pediu
  unsigned controles() override { return n_controles; }
  uint32_t teclas_de(unsigned j) override {
    maior_pedido = std::max(maior_pedido, j);
    if (!j) return ultimas_;
    return j - 1 < outros.size() && outros[j - 1] ? outros[j - 1](quadros) : 0;
  }
  uint32_t cruz_de(unsigned j) override { return j ? teclas_de(j) : cruz(); }
  void analogicos_de(unsigned j, int16_t (&e)[2][2]) override {
    maior_pedido = std::max(maior_pedido, j);
    e[0][0] = e[0][1] = e[1][0] = e[1][1] = 0;
    if (j) e[0][0] = (int16_t)(1000 * j);   // cada jogador com o seu analógico
  }
  int applet_aberto = 0;
  bool trocar_controles() override {
    applet_aberto++;
    return true;
  }
  std::string nome_controles() override { return "Jogador 1: falso" + std::string(n_controles > 1 ? "; Jogador 2: falso" : ""); }
  // Prompt 4 (D-503): cada vibração pedida (jogador, forte, fraco), e a de agora por jogador.
  struct Vibrou { unsigned j; float forte, fraco; long quadro; };
  std::vector<Vibrou> vibrou;
  float vib_agora[4][2] = {};
  void vibrar(unsigned j, float forte, float fraco) override {
    vibrou.push_back({j, forte, fraco, quadros});
    if (j < 4) vib_agora[j][0] = forte, vib_agora[j][1] = fraco;
  }
  uint32_t ultimas_ = 0;
  Robo* robo = nullptr;
  void video_jogo(const Quadro& q) override {
    ultimo_jogo_l = q.largura;
    ultimo_jogo_a = q.altura;
  }
  // Guarda a próxima tela num .ppm, para olhar.
  std::string foto;
  void apresentar(bool com_jogo, const Tela& t, bool) override {
    if (!foto.empty()) {
      if (FILE* a = std::fopen(std::exchange(foto, "").c_str(), "wb")) {
        std::fprintf(a, "P6 %u %u 255\n", t.largura(), t.altura());
        for (unsigned k = 0; k < t.largura() * t.altura(); k++)
          for (int c = 16; c >= 0; c -= 8) std::fputc(static_cast<int>(t.pixels()[k] >> c & 255), a);
        std::fclose(a);
      }
    }
    quadros++;
    if (dorme_ms) std::this_thread::sleep_for(std::chrono::milliseconds(dorme_ms));
    if (com_jogo) quadros_jogo++;
    // A barra lateral: a coluna da esquerda opaca com o jogo atrás.
    if (com_jogo && (t.pixels()[(t.altura() - 2) * t.largura() + 3] >> 24) == 0xF0) viu_pausa = true;
    // A lista de jogos tem a dica "Jogar" (ou o aviso de que não há jogos) na barra de baixo; o aviso do applet não tem
    // (Prompt V: a tela tem o tamanho de pixel da tela, então pelo texto e não por um pixel).
    if (!com_jogo) {
      bool lista = false, aviso = false;
      for (const auto& e : escritos) {
        lista |= e.texto == "Jogar" || e.texto.rfind("Nenhum jogo encontrado", 0) == 0;
        aviso |= e.texto.rfind("Aberto pelo Álbum", 0) == 0;
      }
      if (lista) viu_lista = true;
      else if (aviso) viu_aviso = true;
    }
    if (ao_apresentar) ao_apresentar(*this, t);
  }
  std::function<void(Falsa&, const Tela&)> ao_apresentar;   // Prompt V: o teste das telas confere cada quadro
  void audio(const int16_t* a, size_t n) override {
    amostras += n;
    if (guardar_som) som.insert(som.end(), a, a + 2 * n);
  }
  bool guardar_som = false;
  std::vector<int16_t> som;
  OpcoesVideo video;
  void definir_video(const OpcoesVideo& o) override { video = o; }
  bool sem_fsr = false;   // Prompt U1: como o OpenGL de reserva, sem o FSR 1
  bool tem_filtro(Filtro f) override { return !(sem_fsr && f == Filtro::Fsr); }
  std::vector<Tela::Escrito> escritos;
  std::vector<Tela::Escrito>* diario() override { return &escritos; }
  // Prompt V (D-456): o tamanho da tela (portátil de fábrica; o teste da tela inteira também usa a TV).
  unsigned tela_l = 1280, tela_a = 720;
  void tamanho_tela(unsigned& l, unsigned& a) override { l = tela_l, a = tela_a; }
  // O item selecionado da barra (o único texto branco na coluna dela) e se um texto está na tela.
  std::string selecionado() const {
    for (const auto& e : escritos)
      if (e.x == 12 && e.argb == 0xFFFFFFFF) return e.texto;
    return "";
  }
  bool na_tela(const std::string& t) const {
    for (const auto& e : escritos)
      if (e.texto.find(t) != std::string::npos) return true;
    // Um texto quebrado em linhas: as linhas seguidas da mesma coluna e cor, juntas.
    std::string junto;
    for (size_t i = 0; i < escritos.size(); i++) {
      const bool segue = i && escritos[i].x == escritos[i - 1].x && escritos[i].argb == escritos[i - 1].argb;
      junto += (segue ? " " : "\n") + escritos[i].texto;
    }
    return junto.find(t) != std::string::npos;
  }
  double ocupacao_audio() override { return 0.5; }
  unsigned faltas_audio() override { return 0; }
  std::vector<std::map<std::string, uint32_t>> pedidos;  // S6: o que o app pediu de clocks
  std::string clocks(const std::map<std::string, uint32_t>& m) override {
    pedidos.push_back(m);
    return m.empty() ? "clocks devolvidos" : "clocks pedidos";
  }
  // D-178: com servico=false o app usa o modo de impulso (só nos 2D sem o FSR); impulsos guarda os pedidos.
  bool servico = false;
  std::vector<bool> impulsos;
  bool clocks_servico() override { return servico; }
  std::string impulso_cpu(bool liga) override {
    impulsos.push_back(liga);
    return liga ? "impulso ligado" : "impulso desligado";
  }
  uint32_t cpu_mhz() override { return servico || (!impulsos.empty() && impulsos.back()) ? 1785 : 1020; }
  // S7: a internet é um servidor falso do teste (nulo = sem internet), e o teclado devolve o que o teste mandar.
  std::function<std::unique_ptr<rede::Http>()> internet;
  // Prompt V (D-463): as capas pedem a internet da thread delas (o agente termina em " capas"); nos testes, só quem põe
  // `internet_capas` (o site falso da Libretro) responde. Sem ele, as capas ficam sem internet.
  std::function<std::unique_ptr<rede::Http>()> internet_capas;
  std::function<std::unique_ptr<rede::Http>()> internet_trapacas;
  std::mutex mu_http;
  std::unique_ptr<rede::Http> criar_http(const std::string& agente) override {
    std::lock_guard g(mu_http);
    if (agente.size() > 6 && agente.compare(agente.size() - 6, 6, " capas") == 0) return internet_capas ? internet_capas() : nullptr;
    // Prompt 4: as trapaças baixam pela internet delas (o agente termina em " trapacas").
    if (agente.size() > 9 && agente.compare(agente.size() - 9, 9, " trapacas") == 0) return internet_trapacas ? internet_trapacas() : nullptr;
    agentes.push_back(agente);
    return internet ? internet() : nullptr;
  }
  std::vector<std::string> agentes, digitar;
  // Prompt R (D-645): cada teclado aberto, com o que o app mandou (título, subtexto, guia, máximo, senha e o texto de começo).
  // Em `digitar`, kDesistir faz a pessoa fechar o teclado sem confirmar.
  struct Teclado { std::string titulo, subtexto, guia, comeco; bool senha; int maximo; };
  std::vector<Teclado> teclados;
  static inline const std::string kDesistir = "\x1b(desistiu)";
  bool teclado(const std::string& titulo, bool senha, std::string& t, const std::string& subtexto, const std::string& guia, int maximo) override {
    teclados.push_back({titulo, subtexto, guia, t, senha, maximo});
    if (digitar.empty()) return false;
    const std::string d = digitar.front();
    digitar.erase(digitar.begin());
    if (d == kDesistir) return false;
    t = d;
    return true;
  }
  // Prompt R (D-651): o endereço na rede local ("" = sem Wi-Fi).
  std::string ip;
  std::string ip_local() override { return ip; }
  std::string modo() override { return "PC"; }
  bool modo_applet() override { return applet; }
  std::string memoria() override { return "teste"; }
  uint64_t livre = 0;   // D-234: memória livre (0 = não sei)
  uint64_t memoria_livre() override { return livre; }
  uint64_t cartao = 0;  // D-377: espaço livre no cartão (0 = não sei)
  uint64_t espaco_livre(const std::string&) override { return cartao; }
};

inline Robo& Robo::ir(const std::string& item) {
  return por({[item](Falsa& f, int k) {
                if (k % 2 == 0) return kEspera;  // solta entre dois apertos
                if (f.selecionado().rfind(item, 0) == 0) return kFim;
                return k > 120 ? kErro : static_cast<uint32_t>(TBaixo);
              }, "ir até \"" + item + "\""});
}
inline Robo& Robo::ate(std::function<bool(Falsa&)> t, const std::string& o_que, int max) {
  return por({[t, max](Falsa& f, int k) { return t(f) ? kFim : k > max ? kErro : kEspera; }, o_que});
}
inline uint32_t Robo::teclas(Falsa& f) {
  while (!passos_.empty()) {
    const uint32_t t = passos_.front().f(f, k_);
    if (t == kErro) {
      falha = passos_.front().nome + " (selecionado: \"" + f.selecionado() + "\")";
      std::fprintf(stderr, "robô perdido em: %s\n", falha.c_str());
      for (const auto& e : f.escritos) std::fprintf(stderr, "  | %s\n", e.texto.c_str());
      passos_.clear();
      f.limite = 0;
      return 0;
    }
    if (t != kFim) {
      k_++;
      return t;
    }
    passos_.pop_front();
    k_ = 0;
  }
  return 0;
}

}  // namespace falsa
