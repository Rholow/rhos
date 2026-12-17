#include "app.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <vector>

#include "registro.hpp"
#include "rhemu/audio.hpp"
#include "rhemu/estados.hpp"
#include "rhemu/util.hpp"

namespace fs = std::filesystem;

namespace rhemu::app {

namespace {

constexpr unsigned LarguraTela = 640, AlturaTela = 360;  // dobrada para 1280×720 no Switch
constexpr double QuadroMs = 1000.0 / 60.0;
constexpr double GravarSaveCadaS = 30.0;  // como no rhos-emu
constexpr int SlotPausa = 1;

// "1,5" em vez de "1.5" (o snprintf usa ponto).
std::string num(double v, int casas) {
  char b[32];
  std::snprintf(b, sizeof b, "%.*f", casas, v);
  std::string s = b;
  for (auto& c : s)
    if (c == '.') c = ',';
  return s;
}

// Caminhos em UTF-8 (no Windows, fs::path de "char" usaria a página de código do sistema).
fs::path caminho_u8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string texto_u8(const fs::path& p) {
  auto u = p.u8string();
  return std::string(u.begin(), u.end());
}

bool extensao_snes(const fs::path& p) {
  std::string e = texto_u8(p.extension());
  for (auto& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return e == ".sfc" || e == ".smc";
}

struct ItemJogo {
  std::string nome;     // sem extensão
  std::string caminho;
};

std::vector<ItemJogo> listar_jogos(const std::string& raiz) {
  std::vector<ItemJogo> r;
  for (const char* sub : {"jogos/snes", "jogos"}) {
    std::error_code ec;
    fs::path pasta = caminho_u8(juntar(raiz, sub));
    for (fs::directory_iterator it(pasta, ec), fim; !ec && it != fim; it.increment(ec)) {
      if (!it->is_regular_file(ec) || !extensao_snes(it->path())) continue;
      std::string c = texto_u8(it->path());
      r.push_back({nome_sem_extensao(c), c});
    }
  }
  std::sort(r.begin(), r.end(), [](const ItemJogo& a, const ItemJogo& b) { return a.nome < b.nome; });
  return r;
}

// Teclas com repetição (segurar para cima/baixo anda a lista).
class Teclas {
 public:
  void atualizar(uint32_t agora) {
    apertadas_ = agora & ~antes_;
    for (int i = 0; i < 16; i++) {
      uint32_t b = 1u << i;
      if (agora & b)
        segurando_[i]++;
      else
        segurando_[i] = 0;
    }
    antes_ = agora;
  }
  bool apertou(uint32_t t) const { return apertadas_ & t; }
  bool segurando(uint32_t t) const { return antes_ & t; }
  // Apertou agora ou está segurando (repete depois de 24 quadros, a cada 5).
  bool repete(uint32_t t) const {
    if (apertou(t)) return true;
    for (int i = 0; i < 16; i++)
      if ((t >> i) & 1) {
        int s = segurando_[i];
        if (s > 24 && (s - 24) % 5 == 0) return true;
      }
    return false;
  }

 private:
  uint32_t antes_ = 0, apertadas_ = 0;
  int segurando_[16] = {};
};

// FPS medido de verdade: quadros apresentados por segundo de relógio, separados por modo (portátil e TV).
class MedidaFps {
 public:
  void comecar(const std::string& modo) {
    t_janela_ = agora_s();
    modo_ = modo;
    quadros_ = 0;
    soma_ms_ = pior_ms_ = 0;
    acima_ = 0;
  }
  // Um quadro apresentado; "nucleo_ms" é o tempo do núcleo neste quadro.
  // Devolve true quando fechou um segundo (fps() e os outros números foram atualizados).
  bool quadro(double nucleo_ms, const std::string& modo) {
    quadros_++;
    soma_ms_ += nucleo_ms;
    pior_ms_ = std::max(pior_ms_, nucleo_ms);
    if (nucleo_ms > QuadroMs) acima_++;
    double t = agora_s();
    if (modo != modo_) {  // trocou de modo no meio: descarta a janela
      RLOG("Modo mudou: %s -> %s", modo_.c_str(), modo.c_str());
      comecar(modo);
      return false;
    }
    if (t - t_janela_ < 1.0) return false;
    fps_ = quadros_ / (t - t_janela_);
    media_ms_ = soma_ms_ / quadros_;
    pior_janela_ms_ = pior_ms_;
    acima_janela_ = acima_;
    auto& m = por_modo_[modo_ == "TV" ? 1 : 0];
    m.segundos++;
    m.soma_fps += fps_;
    if (fps_ >= 59.5) m.a_60++;
    m.pior_fps = m.segundos == 1 ? fps_ : std::min(m.pior_fps, fps_);
    m.soma_ms += media_ms_;
    m.pior_ms = std::max(m.pior_ms, pior_ms_);
    m.acima += acima_;
    m.quadros += quadros_;
    comecar(modo_);
    return true;
  }
  double fps() const { return fps_; }
  double media_ms() const { return media_ms_; }
  double pior_ms() const { return pior_janela_ms_; }
  int acima() const { return acima_janela_; }

  void resumo() const {
    const char* nomes[2] = {"portátil", "TV"};
    for (int i = 0; i < 2; i++) {
      const auto& m = por_modo_[i];
      if (!m.segundos) continue;
      RLOG("RESUMO %s: %d s medidos, FPS médio %s, pior segundo %s FPS, %d%% dos segundos a 60 FPS (>= 59,5), "
           "núcleo %s ms/quadro em média, pior quadro %s ms, %ld quadros acima de 16,7 ms",
           nomes[i], m.segundos, num(m.soma_fps / m.segundos, 2).c_str(), num(m.pior_fps, 1).c_str(),
           100 * m.a_60 / m.segundos, num(m.soma_ms / m.segundos, 2).c_str(), num(m.pior_ms, 2).c_str(), m.acima);
    }
  }

 private:
  struct PorModo {
    int segundos = 0, a_60 = 0;
    double soma_fps = 0, pior_fps = 0, soma_ms = 0, pior_ms = 0;
    long acima = 0, quadros = 0;
  };
  PorModo por_modo_[2];
  std::string modo_;
  double t_janela_ = 0, soma_ms_ = 0, pior_ms_ = 0;
  int quadros_ = 0, acima_ = 0;
  double fps_ = 0, media_ms_ = 0, pior_janela_ms_ = 0;
  int acima_janela_ = 0;
};

// Liga o núcleo à plataforma: imagem direto para a textura, som pelo reamostrador.
class SaidaApp final : public Saida {
 public:
  SaidaApp(Plataforma& p) : p_(p) {}
  void configurar(double taxa) {
    ream_.configurar(taxa, 48000.0);
    ream_.limpar();
  }
  void video(const Quadro& q) override {
    if (q.pixels) p_.video_jogo(q);
  }
  void audio(const int16_t* a, size_t n) override {
    if (mudo) return;
    ream_.ajustar(1.0, Reamostrador::ajuste_pela_ocupacao(p_.ocupacao_audio()));
    saida_.clear();
    ream_.processar(a, n, saida_);
    if (!saida_.empty()) p_.audio(saida_.data(), saida_.size() / 2);
  }
  bool mudo = false;

 private:
  Plataforma& p_;
  Reamostrador ream_;
  std::vector<int16_t> saida_;
};

class App {
 public:
  App(Plataforma& p, const ConfigApp& c) : p_(p), cfg_(c), tela_(LarguraTela, AlturaTela), saida_(p) {}

  int rodar() {
    RLOG("RH-Emu %s — modo %s, memória %s%s", cfg_.versao.c_str(), p_.modo().c_str(), p_.memoria().c_str(),
         p_.modo_applet() ? ", ABERTO COMO APPLET (Álbum)" : "");
    if (p_.modo_applet() && !aviso_applet()) return 0;
    if (!cfg_.jogo_inicial.empty()) {
      std::string erro;
      if (!abrir_jogo(cfg_.jogo_inicial, erro)) {
        RLOG("ERRO ao abrir %s: %s", cfg_.jogo_inicial.c_str(), erro.c_str());
        if (cfg_.segundos > 0 || cfg_.quadros > 0) return 1;  // teste automático: não fica na lista
        status_ = "Não abriu: " + erro;
      }
    }
    while (!sair_ && p_.continuar()) {
      teclas_agora_ = p_.teclas();
      teclas_.atualizar(teclas_agora_);
      if (!nucleo_)
        quadro_lista();
      else if (pausa_)
        quadro_pausa();
      else
        quadro_jogo();
    }
    fechar_jogo();
    RLOG("RH-Emu fechado.");
    return 0;
  }

 private:
  Plataforma& p_;
  ConfigApp cfg_;
  Tela tela_;
  SaidaApp saida_;
  Teclas teclas_;
  uint32_t teclas_agora_ = 0;
  bool sair_ = false;
  int conta_segundos_ = 0;

  // Lista
  std::vector<ItemJogo> jogos_;
  bool lista_lida_ = false;
  int sel_ = 0, topo_ = 0;
  std::string status_;

  // Jogo
  std::unique_ptr<Core> nucleo_;
  LocalJogo local_;
  SaveCartucho save_;
  double t_save_ = 0, t_inicio_jogo_ = 0;
  long quadros_jogo_ = 0;
  MedidaFps fps_;
  bool mostrar_fps_ = true;
  std::string aviso_;
  double aviso_ate_ = 0;
  bool tela_suja_ = true;
  std::string texto_fps_;

  // Pausa
  bool pausa_ = false;
  int sel_pausa_ = 0;

  // ------------------------------------------------------------------ aviso do modo applet
  bool aviso_applet() {
    RLOG("Aviso: aberto pelo Álbum (applet). Pedindo para abrir por um título ou pelo forwarder.");
    while (p_.continuar()) {
      teclas_.atualizar(p_.teclas());
      if (teclas_.apertou(TA)) {
        RLOG("A pessoa escolheu continuar no modo applet.");
        return true;
      }
      if (teclas_.apertou(TMais)) return false;
      tela_.limpar(cor::Fundo);
      tela_.texto(24, 24, "RH-Emu", cor::Texto, 3);
      tela_.texto(24, 64, "Aberto pelo Álbum (modo applet)", cor::Aviso, 2);
      std::string msg =
          "O RH-Emu precisa da memória toda do Switch. Aberto pelo Álbum, ele recebe só uma parte e os "
          "consoles maiores (PS1, PSP, PS2) não vão rodar.\n\n"
          "Abra o RH-Emu de um destes jeitos:\n"
          "- por um jogo instalado: segure R enquanto abre o jogo na tela inicial e escolha o RH-Emu no "
          "Homebrew Menu;\n"
          "- pelo forwarder do RH-Emu na tela inicial (se você o instalou).";
      int y = 100;
      for (auto& l : Tela::quebrar(msg, 74)) {
        tela_.texto(24, y, l, cor::Texto);
        y += 12;
      }
      tela_.texto(24, AlturaTela - 30, "A: continuar mesmo assim (só SNES)    +: sair", cor::Destaque);
      p_.apresentar(false, tela_, true);
    }
    return false;
  }

  // ------------------------------------------------------------------ lista de jogos
  void quadro_lista() {
    if (!lista_lida_) {
      jogos_ = listar_jogos(cfg_.raiz);
      lista_lida_ = true;
      sel_ = std::min(sel_, std::max(0, static_cast<int>(jogos_.size()) - 1));
      RLOG("Lista: %lu jogo(s) de SNES.", static_cast<unsigned long>(jogos_.size()));
    }
    int n = static_cast<int>(jogos_.size());
    if (teclas_.apertou(TMais)) sair_ = true;
    if (teclas_.apertou(TY)) lista_lida_ = false;
    if (n) {
      if (teclas_.repete(TBaixo)) sel_ = (sel_ + 1) % n;
      if (teclas_.repete(TCima)) sel_ = (sel_ + n - 1) % n;
      if (teclas_.repete(TDireita)) sel_ = std::min(n - 1, sel_ + 10);
      if (teclas_.repete(TEsquerda)) sel_ = std::max(0, sel_ - 10);
      if (teclas_.apertou(TA)) {
        std::string erro;
        if (!abrir_jogo(jogos_[sel_].caminho, erro)) {
          status_ = "Não abriu: " + erro;
          RLOG("ERRO ao abrir %s: %s", jogos_[sel_].caminho.c_str(), erro.c_str());
        }
        return;
      }
    }

    tela_.limpar(cor::Fundo);
    tela_.texto(24, 18, "RH-Emu", cor::Texto, 2);
    tela_.texto(24 + Tela::largura_texto("RH-Emu", 2) + 12, 26, cfg_.versao + " · SNES", cor::Apagado);
    tela_.texto(LarguraTela - 24 - Tela::largura_texto(p_.modo()), 26, p_.modo(), cor::Apagado);
    tela_.retangulo(24, 42, LarguraTela - 48, 1, cor::Painel);
    const int linhas = 22, y0 = 52;
    if (!n) {
      int y = y0 + 10;
      for (auto& l : Tela::quebrar("Nenhum jogo de SNES encontrado. Coloque os seus jogos (.sfc ou .smc) em "
                                   "sdmc:/switch/rhemu/jogos/snes/ e aperte Y para ler a pasta de novo.",
                                   70)) {
        tela_.texto(24, y, l, cor::Texto);
        y += 12;
      }
    } else {
      if (sel_ < topo_) topo_ = sel_;
      if (sel_ >= topo_ + linhas) topo_ = sel_ - linhas + 1;
      for (int i = topo_; i < std::min(n, topo_ + linhas); i++) {
        int y = y0 + (i - topo_) * 12;
        if (i == sel_) tela_.retangulo(20, y - 2, LarguraTela - 40, 12, cor::Destaque);
        std::string nome = jogos_[i].nome;
        auto u = utf8_para_u32(nome);
        if (u.size() > 72) nome = nome.substr(0, 69) + "...";
        tela_.texto(28, y, nome, i == sel_ ? 0xFFFFFFFF : cor::Texto);
      }
      tela_.texto(LarguraTela - 24 - Tela::largura_texto(std::to_string(sel_ + 1) + "/" + std::to_string(n)),
                  AlturaTela - 44, std::to_string(sel_ + 1) + "/" + std::to_string(n), cor::Apagado);
    }
    if (!status_.empty()) tela_.texto(24, AlturaTela - 44, status_, cor::Erro);
    tela_.retangulo(24, AlturaTela - 30, LarguraTela - 48, 1, cor::Painel);
    tela_.texto(24, AlturaTela - 22, "A: jogar   Y: ler a pasta de novo   +: sair", cor::Apagado);
    p_.apresentar(false, tela_, true);
  }

  // ------------------------------------------------------------------ jogo
  bool abrir_jogo(const std::string& caminho, std::string& erro) {
    fechar_jogo();
    Pastas pastas;
    pastas.bios = juntar(cfg_.raiz, "bios");
    pastas.saves = juntar(cfg_.raiz, "saves");
    pastas.dados = juntar(cfg_.raiz, "dados");
    auto n = abrir_nucleo("snes", pastas, erro);
    if (!n) return false;
    if (!n->carregar_jogo(caminho, erro)) return false;
    nucleo_ = std::move(n);
    local_ = {cfg_.raiz, "snes", nome_sem_extensao(caminho)};
    std::string e2;
    save_ = SaveCartucho();
    if (!save_.carregar(*nucleo_, local_, e2)) RLOG("Aviso: save não lido: %s", e2.c_str());
    InfoAV av = nucleo_->av();
    saida_.configurar(av.taxa_audio);
    RLOG("Jogo: %s (núcleo %s %s, %ux%u, %s Hz, save %lu bytes)", caminho.c_str(), nucleo_->info().nome.c_str(),
         nucleo_->info().versao.c_str(), av.largura, av.altura, num(av.fps, 3).c_str(),
         static_cast<unsigned long>(nucleo_->memoria_save().size()));
    t_save_ = t_inicio_jogo_ = agora_s();
    quadros_jogo_ = 0;
    pausa_ = false;
    status_.clear();
    fps_.comecar(p_.modo());
    texto_fps_.clear();
    tela_suja_ = true;
    return true;
  }

  void gravar_save() {
    if (!nucleo_) return;
    std::string erro;
    if (!save_.gravar_se_mudou(*nucleo_, local_, erro)) RLOG("ERRO ao gravar o save: %s", erro.c_str());
  }

  void fechar_jogo() {
    if (!nucleo_) return;
    gravar_save();
    fps_.resumo();
    RLOG("Jogo fechado depois de %ld quadros (%s s).", quadros_jogo_, num(agora_s() - t_inicio_jogo_, 1).c_str());
    nucleo_.reset();
    pausa_ = false;
  }

  void avisar(const std::string& texto) {
    aviso_ = texto;
    aviso_ate_ = agora_s() + 2.0;
    tela_suja_ = true;
    RLOG("%s", texto.c_str());
  }

  void quadro_jogo() {
    // − e + juntos abrem o menu de pausa.
    if (teclas_.segurando(TMais) && teclas_.segurando(TMenos) && (teclas_.apertou(TMais) || teclas_.apertou(TMenos))) {
      pausa_ = true;
      sel_pausa_ = 0;
      tela_suja_ = true;
      return;  // o menu aparece no próximo quadro (as mesmas teclas não o fecham)
    }
    Entrada e;
    e.jogador[0].botoes = teclas_para_botoes(teclas_agora_);
    nucleo_->definir_entrada(e);
    double t0 = agora_s();
    nucleo_->rodar_quadro(saida_);
    double nucleo_ms = (agora_s() - t0) * 1000.0;
    quadros_jogo_++;

    // Por cima do jogo: FPS (se ligado) e avisos.
    double agora = agora_s();
    if (!aviso_.empty() && agora > aviso_ate_) {
      aviso_.clear();
      tela_suja_ = true;
    }
    if (tela_suja_) {
      tela_.limpar(cor::Transparente);
      if (mostrar_fps_ && !texto_fps_.empty()) {
        tela_.retangulo(4, 4, Tela::largura_texto(texto_fps_) + 8, 14, 0x90000000);
        tela_.texto(8, 7, texto_fps_, cor::Texto);
      }
      if (!aviso_.empty()) {
        int l = Tela::largura_texto(aviso_) + 16;
        tela_.retangulo((LarguraTela - l) / 2, AlturaTela - 36, l, 20, 0xC0000000);
        tela_.texto((LarguraTela - l) / 2 + 8, AlturaTela - 30, aviso_, cor::Texto);
      }
    }
    p_.apresentar(true, tela_, tela_suja_);
    tela_suja_ = false;

    std::string modo = p_.modo();
    if (fps_.quadro(nucleo_ms, modo)) {
      texto_fps_ = num(fps_.fps(), 1) + " FPS · núcleo " + num(fps_.media_ms(), 1) + " ms · " + modo;
      tela_suja_ = mostrar_fps_;
      if (++conta_segundos_ % 5 == 0)
        RLOG("FPS %s | núcleo média %s ms, pior %s ms, %d quadro(s) acima de 16,7 ms | som: fila %d%%, faltas %u | %s",
             num(fps_.fps(), 2).c_str(), num(fps_.media_ms(), 2).c_str(), num(fps_.pior_ms(), 2).c_str(), fps_.acima(),
             static_cast<int>(p_.ocupacao_audio() * 100), p_.faltas_audio(), modo.c_str());
    }
    if (agora - t_save_ > GravarSaveCadaS) {
      gravar_save();
      t_save_ = agora;
    }
    if ((cfg_.segundos > 0 && agora - t_inicio_jogo_ >= cfg_.segundos) || (cfg_.quadros > 0 && quadros_jogo_ >= cfg_.quadros)) {
      RLOG("Tempo do teste acabou.");
      sair_ = true;
    }
  }

  // ------------------------------------------------------------------ menu de pausa
  void quadro_pausa() {
    const char* itens[] = {"Continuar",           "Salvar estado (slot 1)", "Carregar estado (slot 1)",
                           "Mostrar FPS",         "Reiniciar o jogo",       "Voltar à lista de jogos",
                           "Sair do RH-Emu"};
    const int n = 7;
    bool fechar = teclas_.apertou(TB) ||
                  (teclas_.segurando(TMais) && teclas_.segurando(TMenos) && (teclas_.apertou(TMais) || teclas_.apertou(TMenos)));
    if (teclas_.repete(TBaixo)) sel_pausa_ = (sel_pausa_ + 1) % n;
    if (teclas_.repete(TCima)) sel_pausa_ = (sel_pausa_ + n - 1) % n;
    if (teclas_.apertou(TA)) {
      std::string erro;
      switch (sel_pausa_) {
        case 0: fechar = true; break;
        case 1:
          if (salvar_estado(*nucleo_, local_, SlotPausa, erro))
            avisar("Estado salvo no slot 1");
          else
            avisar("Não salvou o estado: " + erro);
          fechar = true;
          break;
        case 2:
          if (carregar_estado(*nucleo_, local_, SlotPausa, erro))
            avisar("Estado do slot 1 carregado");
          else
            avisar("Não carregou o estado: " + erro);
          fechar = true;
          break;
        case 3:
          mostrar_fps_ = !mostrar_fps_;
          break;
        case 4:
          nucleo_->reiniciar();
          avisar("Jogo reiniciado");
          fechar = true;
          break;
        case 5:
          fechar_jogo();
          lista_lida_ = false;
          return;
        case 6:
          sair_ = true;
          return;
      }
    }
    if (fechar) {
      pausa_ = false;
      tela_suja_ = true;
      fps_.comecar(p_.modo());  // o tempo parado no menu não conta no FPS
      return;
    }
    tela_.limpar(0x80000000);
    const int l = 300, a = 30 + n * 16 + 20;
    int x = (LarguraTela - l) / 2, y = (AlturaTela - a) / 2;
    tela_.retangulo(x, y, l, a, 0xF020252D);
    tela_.texto(x + 16, y + 12, "Pausa", cor::Texto, 2);
    for (int i = 0; i < n; i++) {
      int yy = y + 36 + i * 16;
      if (i == sel_pausa_) tela_.retangulo(x + 8, yy - 4, l - 16, 15, cor::Destaque);
      std::string t = itens[i];
      if (i == 3) t += mostrar_fps_ ? ": sim" : ": não";
      tela_.texto(x + 16, yy, t, cor::Texto);
    }
    tela_.texto(x + 16, y + a - 14, "A: escolher   B: voltar ao jogo", cor::Apagado);
    p_.apresentar(true, tela_, true);
  }
};

}  // namespace

uint32_t teclas_para_botoes(uint32_t t) {
  uint32_t b = 0;
  auto liga = [&](uint32_t tecla, Botao botao) {
    if (t & tecla) b |= 1u << botao;
  };
  liga(TA, BotaoA);
  liga(TB, BotaoB);
  liga(TX, BotaoX);
  liga(TY, BotaoY);
  liga(TL, BotaoL);
  liga(TR, BotaoR);
  liga(TZL, BotaoL2);
  liga(TZR, BotaoR2);
  liga(TMais, BotaoStart);
  liga(TMenos, BotaoSelect);
  liga(TCima, BotaoCima);
  liga(TBaixo, BotaoBaixo);
  liga(TEsquerda, BotaoEsquerda);
  liga(TDireita, BotaoDireita);
  liga(TL3, BotaoL3);
  liga(TR3, BotaoR3);
  return b;
}

bool preparar_pastas(const std::string& raiz) {
  bool ok = true;
  for (const char* sub : {"", "bios", "cache", "jogos/snes", "saves/snes", "estados/snes"}) {
    std::string p = *sub ? juntar(raiz, sub) : raiz;
    if (!criar_pastas(p)) ok = false;
  }
  return ok;
}

int rodar_app(Plataforma& p, const ConfigApp& cfg) {
  App app(p, cfg);
  return app.rodar();
}

}  // namespace rhemu::app
