#include "app.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <future>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <set>
#include <thread>
#include <vector>

#include "../core/leitor/leitor.hpp"
#include "../core/leitor/pacote.hpp"
#include "../conquistas/conquistas.hpp"
#include "celular.hpp"
#include "../core/otimizacoes.hpp"
#include "../core/sistemas.hpp"
#include "../nuvem/nuvem.hpp"
#include "../video/plano.hpp"
#include "barra.hpp"
#include "controles.hpp"
#include "fonte.hpp"
#include "visual.hpp"
#include "capas.hpp"
#include "fundo.hpp"
#include "qr.hpp"
#include "registro.hpp"
#include "rhemu/ajustes.hpp"
#include "rhemu/audio.hpp"
#include "rhemu/estados.hpp"
#include "rhemu/remendos.hpp"
#include "rhemu/trapacas.hpp"
#include "rhemu/util.hpp"
#include "rhemu_ini.hpp"   // montado pelo CMake de config/rhemu.ini
#include "ritmo.hpp"
#include "som.hpp"
#include "teclas.hpp"
#include "teste_som.hpp"
#include "velocidade.hpp"
#include "voltar.hpp"

namespace fs = std::filesystem;

// Prompt V (D-455): a Inter embutida pelo CMake (third_party/inter, OFL 1.1).
extern const unsigned char kInterNormal[], kInterForte[];
extern const unsigned kInterNormalTam, kInterForteTam;

namespace rhemu::app {

namespace {

// As contas da tela do app, em pontos; a imagem tem o tamanho de pixel da tela (Prompt V, D-456: 2 pixels por ponto no
// portátil, 3 na TV), e o texto sai na fonte lisa nesse tamanho.
constexpr unsigned LarguraTela = Tela::kLogL, AlturaTela = Tela::kLogA;
constexpr double QuadroMs = 1000.0 / 60.0;
constexpr double GravarSaveCadaS = 30.0;  // como no rhos-emu
constexpr int TotalSlots = 4;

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

std::string extensao_minuscula(const std::string& c) {
  std::string e = texto_u8(caminho_u8(c).extension());
  for (auto& x : e) x = static_cast<char>(std::tolower(static_cast<unsigned char>(x)));
  return e;
}

struct ItemJogo {
  std::string nome;     // sem extensão
  std::string caminho;
  std::string sistema;  // id da tabela de sistemas (sistemas.hpp)
};

// D-387: os arquivos que os .m3u da pasta citam não aparecem sozinhos: a lista mostra só o .m3u.
std::set<std::string> discos_de_m3u(const std::vector<std::string>& pasta) {
  const auto igual = [](std::string s) {   // "a\\b" e "a/b" são o mesmo arquivo
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
  };
  std::set<std::string> citados, r;
  for (const std::string& c : pasta)
    if (extensao_minuscula(c) == ".m3u")
      for (const std::string& x : leitor::pacote::linhas_m3u(c)) citados.insert(igual(x.substr(0, x.find('|'))));
  if (!citados.empty())
    for (const std::string& c : pasta)
      if (citados.count(igual(c))) r.insert(c);
  return r;
}

// S4: jogos/<pasta>/ de cada console da tabela de sistemas, e jogos/ solto. Os consoles ainda sem núcleo
// aparecem também (com o aviso do que falta), para o dono ver que o jogo foi achado.
std::vector<ItemJogo> listar_jogos(const std::string& raiz) {
  std::vector<ItemJogo> r;
  std::vector<std::string> subs = {"jogos"};
  for (const Sistema& x : sistemas()) subs.push_back(std::string("jogos/") + x.pasta);
  for (const std::string& sub : subs) {
    std::error_code ec;
    fs::path pasta = caminho_u8(juntar(raiz, sub));
    std::vector<std::string> aqui;
    bool tem_indice = false;  // com .cue ou .gdi na pasta, as faixas (.bin, .img) não aparecem sozinhas
    for (fs::directory_iterator it(pasta, ec), fim; !ec && it != fim; it.increment(ec)) {
      if (!it->is_regular_file(ec)) continue;
      aqui.push_back(texto_u8(it->path()));
      const std::string e = extensao_minuscula(aqui.back());
      tem_indice |= e == ".cue" || e == ".gdi";
    }
    const std::set<std::string> citados = discos_de_m3u(aqui);
    for (const std::string& c : aqui) {
      const std::string e = extensao_minuscula(c);
      if (citados.count(c)) continue;
      if (tem_indice && (e == ".bin" || e == ".img")) continue;
      const std::string sis = sistema_do_arquivo(c);
      if (!sis.empty()) r.push_back({nome_sem_extensao(c), c, sis});
    }
  }
  std::sort(r.begin(), r.end(), [](const ItemJogo& a, const ItemJogo& b) { return a.nome < b.nome; });
  return r;
}

// S3b: a biblioteca lista todo jogo que o leitor reconhece em jogos/ (e uma pasta abaixo), inclusive os
// consoles das fases seguintes (o leitor já mostra o sistema e o ponto de entrada). Faixas de um .cue ou
// .gdi (os .bin/.raw ao lado) não aparecem sozinhas.
struct ItemBiblioteca {
  std::string nome, caminho, sistema;  // sistema pela extensão ("disco" até o leitor ver o conteúdo)
  bool marcado = false;
  bool lida = false;
  SituacaoCache situacao;
};

std::vector<ItemBiblioteca> listar_biblioteca(const std::string& raiz) {
  std::vector<ItemBiblioteca> r;
  std::vector<fs::path> pastas = {caminho_u8(juntar(raiz, "jogos"))};
  std::error_code ec;
  for (fs::directory_iterator it(pastas[0], ec), fim; !ec && it != fim; it.increment(ec))
    if (it->is_directory(ec)) pastas.push_back(it->path());
  for (const fs::path& pasta : pastas) {
    std::vector<ItemBiblioteca> aqui;
    bool tem_indice = false;  // .cue ou .gdi nesta pasta
    for (fs::directory_iterator it(pasta, ec), fim; !ec && it != fim; it.increment(ec)) {
      if (!it->is_regular_file(ec)) continue;
      const std::string c = texto_u8(it->path());
      const std::string sis = leitor::sistema_pela_extensao(c);
      if (sis.empty()) continue;
      const std::string e = extensao_minuscula(c);
      if (e == ".cue" || e == ".gdi") tem_indice = true;
      ItemBiblioteca i;
      i.nome = nome_sem_extensao(c);
      i.caminho = c;
      i.sistema = sis;
      aqui.push_back(i);
    }
    std::vector<std::string> nomes;
    for (const auto& i : aqui) nomes.push_back(i.caminho);
    const std::set<std::string> citados = discos_de_m3u(nomes);
    for (auto& i : aqui) {
      if (citados.count(i.caminho)) continue;
      const std::string e = extensao_minuscula(i.caminho);
      if (tem_indice && (e == ".bin" || e == ".img")) continue;
      r.push_back(i);
    }
  }
  std::sort(r.begin(), r.end(), [](const ItemBiblioteca& a, const ItemBiblioteca& b) { return a.nome < b.nome; });
  return r;
}

// Corta o texto em `n` caracteres (não bytes: acentos inteiros), com "..." no fim.
// Prompt 4 (D-507): baixa só o .cht deste jogo do libretro-database (CC BY-SA 4.0). Primeiro pelo nome do arquivo; sem ele,
// pela lista da pasta do console (o mesmo nome sem as etiquetas, o mais parecido). "" = gravou em `destino`; senão, o motivo.
std::string baixar_cht(rede::Http& h, const std::string& repo, const std::string& nome, const std::string& destino) {
  const std::string base = "https://raw.githubusercontent.com/libretro/libretro-database/master/cht/" + rede::codificar_url(repo) + "/";
  const auto pedir = [&](const std::string& url) {
    rede::Pedido q;
    q.url = url, q.limite_s = 30;
    return h.pedir(q);
  };
  rede::Resposta r = pedir(base + rede::codificar_url(nome) + ".cht");
  if (r.codigo == 0) return "Sem internet (" + r.erro + ").";
  if (r.codigo == 404) {
    rede::Pedido q;
    q.url = "https://api.github.com/repos/libretro/libretro-database/git/trees/master:cht/" + rede::codificar_url(repo);
    q.cabecalhos = {"Accept: application/vnd.github+json"}, q.limite_s = 30;
    const rede::Resposta l = h.pedir(q);
    if (!l.ok()) return "A Libretro não respondeu a lista de trapaças (" + std::to_string(l.codigo) + ").";
    std::vector<std::string> nomes;
    for (size_t i = 0; (i = l.corpo.find("\"path\"", i)) != std::string::npos;) {
      const size_t a = l.corpo.find('"', l.corpo.find(':', i) + 1);
      std::string n;
      size_t k = a + 1;
      for (; k < l.corpo.size() && l.corpo[k] != '"'; k++) {
        if (l.corpo[k] == '\\' && k + 1 < l.corpo.size()) k++;
        n += l.corpo[k];
      }
      i = k;
      if (n.size() > 4 && n.compare(n.size() - 4, 4, ".cht") == 0) nomes.push_back(n.substr(0, n.size() - 4));
    }
    const std::string quer = capas::sem_etiquetas(nome);
    std::vector<std::string> iguais;
    for (const std::string& n : nomes)
      if (capas::sem_etiquetas(n) == quer) iguais.push_back(n);
    if (iguais.empty()) return "A Libretro não tem trapaças para \"" + nome + "\".";
    const std::string achou = capas::parecidos(nome, iguais, 1).front();
    r = pedir(base + rede::codificar_url(achou) + ".cht");
  }
  if (!r.ok()) return "A Libretro respondeu " + std::to_string(r.codigo) + ".";
  std::vector<Trapaca> t;
  std::string e;
  if (!ler_cht(r.corpo, t, e)) return "O arquivo baixado não é um .cht: " + e;
  criar_pastas(std::filesystem::path(destino).parent_path().string());
  if (!gravar_atomico(destino, std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(r.corpo.data()), r.corpo.size()), e)) return "Não gravou no cartão: " + e;
  return "";
}

std::string cortar(const std::string& t, size_t n) {
  const auto u = utf8_para_u32(t);
  if (u.size() <= n) return t;
  std::string r;
  for (size_t k = 0; k + 3 < n; k++) {
    const char32_t c = u[k];
    if (c < 0x80) {
      r += static_cast<char>(c);
    } else if (c < 0x800) {
      r += static_cast<char>(0xC0 | (c >> 6));
      r += static_cast<char>(0x80 | (c & 0x3F));
    } else {
      r += static_cast<char>(0xE0 | (c >> 12));
      r += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      r += static_cast<char>(0x80 | (c & 0x3F));
    }
  }
  return r + "...";
}

// Sistemas cuja CPU roda pelo tradutor do RH-Emu (opções cpu, comparar e cache).
bool com_tradutor(const std::string& s) {
  const Sistema* x = sistema_por_id(s);
  return x && x->tradutor && x->nucleo;
}

// Consoles com analógico de verdade: nele, o esquerdo do Switch não vale como direcional.
bool tem_analogico(const std::string& s) { return s == "psp" || s == "ps2" || s == "n64" || s == "dc" || s == "saturn"; }

// v0.4, Prompt 1 (D-234): memória que cada console pede ao abrir um jogo (núcleo, jogo carregado e caches), em MB, do
// pico medido no headless (resumo.txt, "Memória:") com os programas de teste, arredondado para cima. Os 2D não entram: abrem
// sempre, também no applet. 0 = sem medida (não recusa).
uint32_t memoria_console_mb(const std::string& s) {
  static const std::map<std::string, uint32_t> t = {
      // medido (núcleo e jogo, no pico): PS1 22, PSP 51, PS2 93, N64 91, DS 23, DC 117, Saturn 163 (docs/desempenho.md);
      // aqui com uns 25% a mais para jogos maiores que os programas de teste, em passos de 8 MB.
      {"ps1", 32}, {"psp", 64}, {"ps2", 120}, {"n64", 120}, {"nds", 32}, {"dc", 152}, {"saturn", 208},
  };
  const auto i = t.find(s);
  return i == t.end() ? 0 : i->second;
}
constexpr uint32_t kFolgaMemoriaMb = 64;   // a tela, o som, os saves e o que o jogo crescer depois

std::string sigla(const std::string& sistema) {
  if (sistema == "disco") return "CD";
  const Sistema* x = sistema_por_id(sistema);
  return x ? x->sigla : sistema;
}

// FPS medido de verdade: quadros apresentados por segundo de relógio, separados por modo (portátil e TV).
class MedidaFps {
 public:
  // Esquece os segundos já medidos (o "Teste de 10 minutos" mede só os dele).
  void zerar(const std::string& modo) {
    por_modo_[0] = por_modo_[1] = PorModo();
    comecar(modo);
  }
  void comecar(const std::string& modo) {
    t_janela_ = agora_s();
    modo_ = modo;
    quadros_ = 0;
    soma_ms_ = pior_ms_ = 0;
    acima_ = 0;
    t_ant_ = 0;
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
    if (t_ant_ > 0) por_modo_[modo_ == "TV" ? 1 : 0].intervalo((t - t_ant_) * 1000);
    t_ant_ = t;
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
    t_ant_ = t;  // o próximo intervalo começa neste quadro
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
      RLOG("RESUMO %s, ritmo: 1%% pior %s FPS (%s ms), maior intervalo %s ms, %ld travadas (quadro na tela por mais de 50 ms)",
           nomes[i], num(1000 / m.p99(), 1).c_str(), num(m.p99(), 1).c_str(), num(m.maior, 0).c_str(), m.travadas);
    }
  }

 private:
  struct PorModo {
    int segundos = 0, a_60 = 0;
    double soma_fps = 0, pior_fps = 0, soma_ms = 0, pior_ms = 0;
    long acima = 0, quadros = 0;
    // Tempo entre dois quadros na tela (S6, para comparar com o registro do RhOS): faixas de meio milissegundo até 1 s.
    std::vector<uint32_t> faixas = std::vector<uint32_t>(2001);
    double maior = 0;
    long travadas = 0;
    void intervalo(double ms) {
      faixas[static_cast<size_t>(std::clamp(ms * 2, 0.0, 2000.0))]++;
      maior = std::max(maior, ms);
      if (ms > 50) travadas++;
    }
    double p99() const {  // 99% dos quadros ficaram na tela por este tempo ou menos
      uint64_t total = 0, soma = 0;
      for (const uint32_t n : faixas) total += n;
      for (size_t i = 0; i < faixas.size(); i++)
        if ((soma += faixas[i]) * 100 >= total * 99 && soma) return static_cast<double>(i + 1) / 2;
      return 0.5;
    }
  };
  PorModo por_modo_[2];
  std::string modo_;
  double t_janela_ = 0, t_ant_ = 0, soma_ms_ = 0, pior_ms_ = 0;
  int quadros_ = 0, acima_ = 0;
  double fps_ = 0, media_ms_ = 0, pior_janela_ms_ = 0;
  int acima_janela_ = 0;
};

// v0.4, Prompt 1 (D-236): os números de uma partida, para a linha do medidas.txt ao fechar o jogo.
struct Partida {
  long quadros = 0, acima = 0, tv = 0, portatil = 0;
  double soma_ms = 0, soma_placa_ms = 0, tempo_s = 0, t_ant = 0;
  uint32_t cpu = 0;                                          // o último clock real lido jogando
  std::vector<uint32_t> faixas = std::vector<uint32_t>(1001);   // o núcleo em décimos de ms, até 100 ms
  // Um quadro da tela: o núcleo (por quadro do jogo) e a espera da placa dentro dele. O tempo entre dois quadros
  // seguidos conta até 0,1 s (a barra e o "sem o foco" zeram t_ant e não contam).
  void quadro(double ms, double placa, bool na_tv, double t) {
    quadros++, soma_ms += ms, soma_placa_ms += placa;
    if (ms > QuadroMs) acima++;
    (na_tv ? tv : portatil)++;
    faixas[static_cast<size_t>(std::clamp(ms * 10, 0.0, 1000.0))]++;
    if (t_ant > 0) tempo_s += std::min(0.1, t - t_ant);
    t_ant = t;
  }
  double p99() const {
    uint64_t soma = 0;
    for (size_t i = 0; i < faixas.size(); i++)
      if ((soma += faixas[i]) * 100 >= static_cast<uint64_t>(quadros) * 99 && soma) return static_cast<double>(i + 1) / 10;
    return 0;
  }
};

class App {
 public:
  App(Plataforma& p, const ConfigApp& c)
      : p_(p), cfg_(c), tela_(LarguraTela, AlturaTela), saida_(p), comparar_(c.comparar) {
    tela_.diario = p.diario();
    // Sem a fonte (não abriu, ou o teste pediu), a 8x8 de reserva: o app abre igual (D-455).
    if (cfg_.fonte_lisa && !fonte_.abrir(kInterNormal, kInterNormalTam, kInterForte, kInterForteTam))
      RLOG("AVISO: a fonte do app (Inter) não abriu; usando a 8x8 de reserva.");
    acertar_tela();
  }
  // A tela para o vídeo; depois de subida, as linhas mudadas zeram (D-456: o vídeo sobe só a faixa que mudou).
  void mostrar(bool com_jogo, const Tela& t, bool mudou) {
    p_.apresentar(com_jogo, t, mudou);
    if (mudou) tela_.zerar_faixa();
  }
  // O tamanho da tela de agora (portátil ou TV): a imagem do app é desenhada nele.
  void acertar_tela() {
    unsigned l = 1280, a = 720;
    p_.tamanho_tela(l, a);
    if (!l || !a) l = 1280, a = 720;
    if (l == tela_.largura() && a == tela_.altura() && tela_.modo_app()) return;
    tela_.tamanho_app(l, a, &fonte_, cfg_.tamanho_letra == "grande" ? 1.15f : 1.0f);
    tela_suja_ = true;
  }

  std::string agente() const { return "RH-Emu/" + cfg_.versao + " (" + p_.sistema() + ")"; }

  int rodar() {
    RLOG("RH-Emu %s — modo %s, memória %s%s", cfg_.versao.c_str(), p_.modo().c_str(), p_.memoria().c_str(),
         p_.modo_applet() ? ", ABERTO COMO APPLET (Álbum)" : "");
    // Prompt U (D-607): a tela da nuvem cabe na memória do applet; o aviso do Álbum não aparece com --nuvem.
    // Prompt R (D-653): nem com --conquistas.
    if (p_.modo_applet() && !cfg_.so_nuvem && !cfg_.so_conquistas && !aviso_applet()) return 0;
    armar_reserva();
    leitor::pacote::pasta_dos_abertos(juntar(cfg_.raiz, "cache/abertos"));
    if (cfg_.cache) {
      fundo_ = std::make_unique<Fundo>(juntar(cfg_.raiz, "cache"), kCacheSemLimiteMb << 20);
      RLOG("Pré-converter/Otimizar: %s", cfg_.so_dock_ou_carregando ? "só no dock ou carregando (so_dock_ou_carregando=1)"
                                                                     : "sempre (so_dock_ou_carregando=0)");
    }
    if (auto h = p_.criar_http(agente())) {
      nuvem_ = std::make_unique<nuvem::Nuvem>(cfg_.raiz, std::move(h));
      RLOG("%s.", nuvem_->situacao().texto.c_str());
    }
    if (auto h = p_.criar_http(agente() + " " + conquistas::agente_rcheevos())) ra_ = std::make_unique<conquistas::Conquistas>(cfg_.raiz, std::move(h));
    // Prompt V (D-460): as capas numa thread de fundo; sem internet, só as do cartão.
    capas_ = std::make_unique<capas::Capas>(cfg_.raiz, cfg_.tipo_capa, cfg_.capas, [this] { return p_.criar_http(agente() + " capas"); });
    RLOG("Capas: %s, %s.", cfg_.capas ? "baixa sozinho (capas=1)" : "só as do cartão e as pedidas (capas=0)", capas::pasta_tipo(cfg_.tipo_capa).c_str());
    // Prompt L (D-591): o fundo da lista com a cena do jogo escolhido, noutra thread igual à das capas.
    if (cfg_.fundo_jogo != "console") {
      capas::Opcoes o;
      o.sub = "cenas";
      o.tipos = capas::tipos_do_fundo(cfg_.fundo_jogo);
      o.max_l = 640, o.max_a = 480;
      o.fundo = true;
      o.rotulo = "Baixando cenas: ";
      cenas_ = std::make_unique<capas::Capas>(cfg_.raiz, o, cfg_.capas, [this] { return p_.criar_http(agente() + " capas"); });
      RLOG("Fundo da lista: a %s do jogo escolhido (%s; sem ela, %s), desfocada e escurecida.", cfg_.fundo_jogo == "titulo" ? "tela de título" : "cena",
           capas::pasta_tipo(o.tipos[0]).c_str(), capas::pasta_tipo(o.tipos[1]).c_str());
    } else {
      RLOG("Fundo da lista: o do console (fundo_jogo=console).");
    }
    ajustes_gerais();
    if (cfg_.so_nuvem) comecar_so_nuvem();
    if (cfg_.so_conquistas) comecar_so_conquistas();
    if (!cfg_.jogo_inicial.empty()) {
      std::string erro;
      if (!abrir_jogo(cfg_.jogo_inicial, erro)) {
        RLOG("ERRO ao abrir %s: %s", cfg_.jogo_inicial.c_str(), erro.c_str());
        if (cfg_.segundos > 0 || cfg_.quadros > 0) return 1;  // teste automático: não fica na lista
        status_ = "Não abriu: " + erro;
      }
    }
    bool pedido_do_sistema = false;
    while (!sair_) {
      if (!p_.continuar()) {
        pedido_do_sistema = true;
        break;
      }
      if (cuidar_foco()) continue;
      acertar_tela();
      teclas_agora_ = p_.teclas();
      teclas_.atualizar(teclas_agora_);
      bruto_ = teclas_separadas(teclas_agora_, p_.cruz());   // Prompt U1: o analógico separado do direcional
      brutas_.atualizar(bruto_);
      cuidar_controles();
      cuidar_fundo();
      cuidar_clocks();
      cuidar_nuvem();
      cuidar_conquistas();
      // Prompt U (D-605): com --nuvem, fora da tela do QR e da página Nuvem o app fecha (volta para quem chamou).
      if (so_nuvem_ && !nucleo_ && !entrando_ && !pausa_) {
        RLOG("Nuvem (--nuvem): voltando para %s.", cfg_.voltar == "rhsetup" ? "o RH Setup" : "o RH Launcher");
        break;
      }
      // Prompt R (D-653): com --conquistas, o mesmo fora da barra (e da tela do celular).
      if (so_conquistas_ && !nucleo_ && !pausa_ && !celular_) {
        RLOG("Conquistas (--conquistas): voltando para %s.", quem_chamou().c_str());
        break;
      }
      if (!nucleo_ && abrindo_)
        quadro_abrindo();
      else if (!nucleo_ && entrando_)
        quadro_entrada();
      else if (folha_ != Folha::Nenhuma)
        quadro_folha();
      else if (celular_)
        quadro_celular();
      else if (!nucleo_ && som_teste_)
        quadro_som();
      else if (!nucleo_ && vel_teste_)
        quadro_velocidade();
      else if (!nucleo_ && pausa_)
        quadro_barra();
      else if (!nucleo_ && biblioteca_)
        quadro_biblioteca();
      else if (!nucleo_)
        quadro_lista();
      else if (!parada_.empty())
        quadro_parada();
      else if (teste_fim_)
        quadro_teste_fim();
      else if (pausa_)
        quadro_barra();
      else
        quadro_jogo();
    }
    if (pedido_do_sistema) {
      // D-230: com o appletLockExit o sistema espera; o jogo fecha pelo caminho de sempre e só então o app sai.
      saida_sistema_ = true;
      RLOG("O sistema pediu para fechar o RH-Emu (HOME > Fechar ou desligar): fechando o jogo pelo caminho normal.");
    }
    if (vel_teste_ && !vel_fim_) vel_teste_->cancelar(), terminar_velocidade();
    if (som_teste_ && !som_fim_) terminar_som(false);
    if (celular_) fechar_celular("");
    esquecer_entrar();
    fechar_jogo();
    cuidar_clocks();
    esperar_nuvem();
    if (fundo_) {
      fundo_.reset();  // grava o que o Pré-converter/Otimizar já fez
      cuidar_fundo();
    }
    RLOG("RH-Emu fechado.");
    return 0;
  }

  // S6 e Prompt 9B (D-178): overclock=1 e o jogo correndo = CPU a 1785 MHz (o PS2, os clocks do perfil dele), sem mexer
  // na GPU, na memória, no perfil nem no undervolt; na pausa, na lista e ao sair, os de antes. Sem o Horizon OC e sem o
  // sys-clk: o modo de impulso do sistema, só nos consoles 2D e sem o FSR (nele a GPU cai para 76,8 MHz).
  static constexpr uint32_t kCpuJogo = 1785;
  // v0.4, Prompt 1 (D-232): sem o foco (HOME, outro applet por cima), o mesmo que a pausa sem abrir a barra: o som desce
  // sem estalo, o save é gravado e o clock é devolvido. Na volta (do foco ou do sono), o som recomeça do silêncio, o ritmo
  // recomeça do zero (nada de correr quadros para alcançar) e o clock é pedido de novo. true = sem o foco agora.
  bool cuidar_foco() {
    if (!p_.em_foco()) {
      if (!fora_) {
        fora_ = true;
        RLOG("Sem o foco (HOME ou outro applet por cima)%s.", nucleo_ ? ": jogo parado, save gravado, clock devolvido" : "");
        if (nucleo_ && !pausa_ && parada_.empty()) saida_.parar();
        parar_vibracao();
        gravar_save();
        cuidar_clocks();
        if (som_teste_ && !som_fim_) terminar_som(false);
        if (vel_teste_ && !vel_fim_) {   // D-237: medir sem o foco não vale
          vel_teste_->cancelar();
          terminar_velocidade();
        }
      }
      p_.esperar_foco();
      return true;
    }
    const bool sono = p_.voltou_do_sono();
    if (fora_ || sono) {
      RLOG("%s: som do silêncio, ritmo do zero%s.", sono ? "De volta do sono" : "De volta ao foco", nucleo_ ? ", clock pedido de novo" : "");
      fora_ = false;
      if (sono) clocks_pedidos_ = impulso_ = false;   // o serviço pode ter voltado ao perfil dele: pede de novo
      saida_.recomecar();
      fps_.comecar(p_.modo());
      t_ultimo_quadro_ = 0, partida_.t_ant = 0;
      custo_ms_ = 0, conseguida_ = 1, t_som_ = 0;
      t_save_ = agora_s();
      tela_suja_ = true;
      cuidar_clocks();
    }
    return false;
  }

  void cuidar_clocks() {
    const bool jogando = cfg_.overclock && nucleo_ && !pausa_ && parada_.empty() && !fora_;
    if (jogando != clocks_pedidos_) {
      clocks_pedidos_ = jogando;
      std::map<std::string, uint32_t> m;
      if (jogando) {
        m = nucleo_->clocks();
        if (m.empty()) m = {{"cpu", kCpuJogo}};
      }
      if (const std::string t = p_.clocks(m); !t.empty()) RLOG("%s", t.c_str());
      if (jogando && p_.clocks_servico()) cpu_pedida_ = m["cpu"], conferir_cpu_ = 120;
    }
    const bool impulso = jogando && !p_.clocks_servico() && !console_3d(sistema_) && filtro() != "fsr";
    if (impulso != impulso_) {
      impulso_ = impulso;
      if (const std::string t = p_.impulso_cpu(impulso); !t.empty()) RLOG("%s", t.c_str());
      if (impulso) cpu_pedida_ = kCpuJogo, conferir_cpu_ = 120;
    } else if (jogando && !impulso && !p_.clocks_servico() && !aviso_sem_clock_) {
      aviso_sem_clock_ = true;
      RLOG("CPU no clock normal: sem o Horizon OC e sem o sys-clk, e o modo de impulso do sistema só vale nos consoles 2D sem o "
           "filtro FSR (%s)", console_3d(sistema_) ? "este console é 3D" : "o filtro FSR está ligado");
    }
    // Uns 2 s depois do pedido, o clock de verdade (o serviço aplica no laço dele).
    if (conferir_cpu_ > 0 && --conferir_cpu_ == 0 && (clocks_pedidos_ || impulso_)) {
      const uint32_t real = p_.cpu_mhz();
      if (real) RLOG("CPU: pedido %u MHz, real %u MHz", cpu_pedida_, real);
      else RLOG("CPU: pedido %u MHz, real não lido", cpu_pedida_);
    }
  }

 private:
  Plataforma& p_;
  ConfigApp cfg_;
  bool clocks_pedidos_ = false, impulso_ = false, aviso_sem_clock_ = false;
  bool fora_ = false;            // D-232: sem o foco
  bool saida_sistema_ = false;   // D-230: o sistema pediu para fechar (sem tela, só o que precisa)
  uint32_t cpu_pedida_ = 0;
  int conferir_cpu_ = 0;
  Fonte fonte_;
  Tela tela_;
  SaidaApp saida_;
  Teclas teclas_;
  uint32_t teclas_agora_ = 0;
  bool sair_ = false;
  int conta_segundos_ = 0;

  // Lista
  std::vector<ItemJogo> jogos_;
  bool lista_lida_ = false;
  int sel_ = 0;
  std::string status_;
  std::string aviso_lista_;   // um aviso das conquistas com a lista de jogos aberta
  double aviso_lista_ate_ = 0;

  // Nuvem (S7)
  std::unique_ptr<nuvem::Nuvem> nuvem_;
  struct Abrindo { ItemJogo jogo; bool continuar = false; double desde = 0; };
  std::optional<Abrindo> abrindo_;   // esperando a nuvem para abrir este jogo
  bool entrando_ = false;            // a tela do QR
  bool so_nuvem_ = false;            // Prompt U (D-605): aberto com --nuvem
  int volta_quadros_ = -1;           // com --nuvem, depois de entrar: quadros do "Conta ligada" antes de voltar

  // Conquistas (S7)
  std::unique_ptr<conquistas::Conquistas> ra_;
  // Prompt R (D-646 a D-653): a página "Entrar no RetroAchievements". Os dois campos só ficam na memória (nada no cartão antes
  // de o site aceitar); a senha é apagada depois do pedido, ao sair da página e ao fechar.
  std::string ra_usuario_, ra_senha_;
  std::string ra_aviso_;             // campo vazio, ou o que aconteceu na tela do celular ("" = nada)
  bool so_conquistas_ = false;       // aberto com --conquistas
  int volta_conq_ = -1;              // com --conquistas, depois de entrar: quadros do "Conectado" antes de voltar
  // "Digitar pelo celular" (D-650): o servidor, o endereço, até quando fica aberto e o que aconteceu.
  bool celular_ = false;
  celular::Servidor cel_;
  std::string cel_url_, cel_msg_;
  double cel_ate_ = 0;
  std::string ip_cache_;
  double ip_em_ = -100;
  // Capas (Prompt V, D-460): por último na ordem de destruição a sair é a primeira: a thread para antes do resto.
  std::unique_ptr<capas::Capas> capas_;
  std::unique_ptr<capas::Capas> cenas_;   // Prompt L (D-591): o fundo da lista (nulo com fundo_jogo=console)
  bool capa_de_fundo_ = false;            // a página "Escolher capa" escolhendo o fundo
  std::vector<std::string> capa_nomes_;   // a página "Escolher capa"
  std::string capa_erro_, capa_busca_;
  bool capa_pronta_ = false;
  std::deque<conquistas::Aviso> fila_avisos_;
  enum class Folha { Nenhuma, Lista, Jogos };   // a lista em tela cheia
  struct Linha { std::string texto, direita, detalhe; uint32_t cor; };
  Folha folha_ = Folha::Nenhuma;
  std::vector<Linha> linhas_folha_;
  int sel_folha_ = 0;
  std::string caminho_jogo_;

  // Jogo
  std::unique_ptr<Core> nucleo_;
  LocalJogo local_;
  SaveCartucho save_;
  double t_save_ = 0, t_inicio_jogo_ = 0;
  long quadros_jogo_ = 0;
  MedidaFps fps_;
  bool mostrar_fps_ = true;
  float proporcao_ = 4.0f / 3.0f;   // a do vídeo agora: diz onde está a imagem do jogo, para o toque
  std::string aviso_;
  double aviso_ate_ = 0;
  bool tela_suja_ = true;
  std::string texto_fps_;

  // Barra lateral (S7): por cima do jogo, com ele parado; na lista de jogos, só os ajustes gerais.
  enum class Pagina { Principal, Medir, Otimizar, Nuvem, Conquistas, Entrar, Controles, Confirmar, Jogo, Capa, Arquivos, Arquivo, Trapacas, Patches };
  std::string arq_rel_, arq_confirmar_;   // Prompt N: o arquivo escolhido na página Arquivos e o "A de novo para apagar"
  std::string codigo_;                                // do jogo aberto, para a lista de otimizações ("" = não se sabe)
  otimizacoes::ListaPorJogo lista_cartao_;
  std::map<std::string, std::string> otimiza_dada_;   // o que o núcleo aberto já recebeu
  Atraso atraso_;
  bool tv_vista_ = false;
  bool pausa_ = false;
  Pagina pagina_ = Pagina::Principal;
  Barra barra_l_;
  int slot_ = 1;
  size_t disco_sel_ = 0;   // o disco escolhido na barra (D-387)
  int vale_ = 0;                 // os ajustes da barra valem para: 0 este jogo, 1 este console, 2 todos
  Ajustes aj_;
  // Controles (Prompt U1, D-195 a D-199): as teclas separadas (o analógico à parte), os botões do console e o que liga cada um,
  // os atalhos, a captura do próximo botão e a troca que espera confirmação.
  uint32_t bruto_ = 0;
  Teclas brutas_;
  std::vector<BotaoConsole> bc_;
  std::vector<uint32_t> lig_[Core::kMaxPortas];   // Prompt 4 (D-501): as teclas de cada jogador (botao.* e botao2.*)
  unsigned jog_ctrl_ = 0;                          // o jogador que a tela Controles mostra
  uint32_t bruto2_ = 0;                            // as teclas do segundo controle, separadas como as do primeiro
  unsigned n_controles_ = 1;
  uint32_t atalho_[TotalAtalhos] = {};
  bool rapido_ = false;
  struct Captura {
    std::string chave, nome;   // botao.<x>, botao2.<x> ou atalho.<x>; o nome na tela
    bool atalho = false, soltou = false;
    unsigned jogador = 0;      // de quem é o botão (Prompt 4): o segundo aperta no controle dele
    uint32_t junto = 0;
    int quadros = 0;           // desde que soltou o A (5 s = 300 quadros sem apertar: cancela)
  };
  std::optional<Captura> captura_;
  struct Pendente { std::string chave, valor, nome, texto; };
  std::optional<Pendente> pendente_;
  std::string aviso_barra_;
  double aviso_barra_ate_ = 0;
  // Velocidade (S7): o que a pessoa pediu e o que o aparelho está conseguindo.
  ControleVelocidade vel_;
  double conseguida_ = 1, custo_ms_ = 0;
  // Voltar no tempo (S7)
  VoltarNoTempo volta_;
  int volta_sel_ = 1;            // índice em kVoltas

  // NES (S2): modo de comparação e o relatório da primeira diferença
  std::string sistema_;
  bool comparar_ = false;
  std::string parada_, titulo_parada_;
  std::vector<std::string> linhas_parada_;
  int topo_parada_ = 0;

  // S3b: biblioteca (Pré-converter e Otimizar jogos) e a thread de fundo.
  std::unique_ptr<Fundo> fundo_;
  bool biblioteca_ = false, bib_lida_ = false;
  std::vector<ItemBiblioteca> bib_;
  int bib_sel_ = 0, bib_topo_ = 0;
  uint64_t bib_terminados_ = 0;
  double t_energia_ = -10;
  Energia energia_;
  std::string bib_aviso_;

  // "Teste de 10 minutos" (menu de pausa): conta só o tempo de jogo, sem o tempo parado no menu.
  bool teste_ativo_ = false, teste_fim_ = false;
  bool medida_ = false;          // o teste é o "Medir 3 minutos": só FPS e som, sem comparação
  unsigned faltas_antes_ = 0;
  long lentos_jogo_ = 0;       // D-185: quadros com o núcleo acima de 16,7 ms desde que o jogo abriu
  unsigned faltas_jogo_ = 0;   // faltas de som quando o jogo abriu
  bool applet_ = false;
  std::string video3d_ = "auto";   // D-372: o que o núcleo está usando agora
  bool volta_da_placa_ = false;
  uint32_t cpu_mhz_ = 0;       // D-186
  // v0.4 (D-236 e D-238): a partida para o medidas.txt e a espera da placa no "Mostrar FPS" (média do último segundo).
  Partida partida_;
  double placa_janela_ = 0, placa_ms_ = 0;
  int placa_quadros_ = 0;
  bool placa_vista_ = false;
  // v0.4 (D-237): o "Teste de velocidade", aberto pelo menu da lista.
  std::unique_ptr<TesteVelocidade> vel_teste_;
  // Prompt S: o ritmo do jogo (D-538) e o "Teste de som" (D-541).
  Ritmo ritmo_;
  double t_som_ = 0, andou_ = 1;   // hora do quadro anterior e quanto do jogo rodou nele, para o ajuste do som
  std::unique_ptr<TesteSom> som_teste_;
  bool som_fim_ = false;
  std::vector<std::string> som_linhas_;
  bool vel_fim_ = false, vel_clock_ = false;
  uint32_t vel_cpu_ = 0;
  int vel_voltas_ = 0;
  std::string vel_aviso_;
  const char* nome_teste() const { return medida_ ? "Medida de 3 minutos" : "Teste de 10 minutos"; }
  double dura_teste() const { return medida_ ? cfg_.segundos_medida : cfg_.segundos_teste; }
  double teste_s_ = 0, t_ultimo_quadro_ = 0;
  std::vector<std::string> linhas_teste_;

  // ------------------------------------------------------------------ aviso do modo applet
  // D-234 e D-377: "pode faltar memória", antes de abrir um console grande no applet. true = abrir assim mesmo.
  bool aviso_memoria(const Sistema& x, uint64_t livre, uint32_t precisa) {
    RLOG("Aviso: %s no modo applet com %llu MB livres; o %s costuma usar uns %u MB, mais %u de folga.", x.nome, (unsigned long long)livre, x.nome,
         (unsigned)precisa, (unsigned)kFolgaMemoriaMb);
    if (cfg_.quadros > 0) return true;   // teste automático
    int sel = 0;
    while (p_.continuar()) {
      teclas_.atualizar(p_.teclas());
      if (teclas_.apertou(TCima)) sel = 0;
      if (teclas_.apertou(TBaixo)) sel = 1;
      const bool volta = teclas_.apertou(TB);
      if (volta || teclas_.apertou(TA)) {
        RLOG("Escolhido: %s.", volta || sel ? "voltar" : "abrir assim mesmo");
        tela_suja_ = true;
        return !volta && !sel;
      }
      tela_cheia();
      tela_.texto(24, 24, "RH-Emu", cor::Texto, 3);
      tela_.texto(24, 64, "Pode faltar memória para o " + std::string(x.nome), cor::Aviso, 2);
      const std::string msg = "Pode faltar memória; para a memória cheia, segure R ao abrir um jogo.\n\nAberto pelo Álbum (modo applet), o Switch dá ao "
                              "RH-Emu só uma parte da memória: sobraram " + std::to_string(livre) + " MB, e este console costuma usar uns " +
                              std::to_string(precisa) + " MB. Se ela acabar no meio do jogo, o RH-Emu salva o que der e volta para a lista.";
      int y = 100;
      for (auto& l : tela_.quebrar_l(msg, 592)) tela_.texto(24, y, l, cor::Texto), y += 12;
      const char* op[2] = {"Abrir assim mesmo", "Voltar"};
      for (int k = 0; k < 2; k++) {
        y += 20;
        if (k == sel) tela_.retangulo(20, y - 5, 260, 18, cor::Painel);
        tela_.texto(28, y, op[k], k == sel ? cor::Destaque : cor::Texto);
      }
      rodape("Cima e baixo: escolher    A: confirmar    B: voltar");
      mostrar(false, tela_, true);
    }
    return false;
  }

  // D-381: um disco compactado é aberto no cartão antes do jogo. B cancela.
  bool tela_abrindo(const std::string& nome, uint64_t feito, uint64_t total) {
    if (!p_.continuar()) return false;
    teclas_.atualizar(p_.teclas());
    if (teclas_.apertou(TB)) return false;
    tela_cheia();
    tela_.texto(24, 24, "RH-Emu", cor::Texto, 3);
    tela_.texto(24, 64, "Abrindo o disco compactado", cor::Texto, 2);
    tela_.texto(24, 100, nome, cor::Texto);
    tela_.retangulo(24, 124, LarguraTela - 48, 8, cor::Painel);
    tela_.retangulo(24, 124, static_cast<int>(static_cast<uint64_t>(LarguraTela - 48) * feito / std::max<uint64_t>(total, 1)), 8, cor::Destaque);
    tela_.texto(24, 144, std::to_string(feito >> 20) + " de " + std::to_string(total >> 20) + " MB. Só na primeira vez: o disco aberto fica no cartão.", cor::Apagado);
    rodape("B: cancelar");
    mostrar(false, tela_, true);
    return true;
  }

  // ------------------------------------------------------------------ memória que acaba no meio do jogo (D-377)
  // Uma exceção não atravessa o código do tradutor. Então a falta é vista antes: na primeira vez que o new não acha lugar,
  // a reserva abaixo é solta (o jogo segue) e a marca fica ligada; o app olha a marca a cada quadro, com calma.
  static constexpr const char* kSemMemoria = "a memória acabou. Para a memória cheia, segure R ao abrir um jogo";
  static constexpr size_t kReserva = 24u << 20;
  static std::atomic<bool>& memoria_acabou() { static std::atomic<bool> b{false}; return b; }
  static std::atomic<uint8_t*>& reserva() { static std::atomic<uint8_t*> p{nullptr}; return p; }
  static void sem_memoria() {
    uint8_t* r = reserva().exchange(nullptr);
    memoria_acabou() = true;
    if (!r) throw std::bad_alloc();
    std::free(r);
  }
  // false = nem a reserva cabe.
  static bool armar_reserva() {
    std::set_new_handler(sem_memoria);
    memoria_acabou() = false;
    if (!reserva()) reserva() = static_cast<uint8_t*>(std::malloc(kReserva));
    return reserva() != nullptr;
  }
  void cuidar_memoria() {
    if (!memoria_acabou()) return;
    const size_t fotos = volta_.bytes();
    if (volta_.motivo().empty()) volta_.desligar("A memória ficou curta neste jogo: desligado até o próximo");
    if (fotos >= 2 * kReserva && armar_reserva()) {
      RLOG_JA("A memória acabou no meio do jogo: soltei as fotos do voltar no tempo (%u MB) e o jogo seguiu.", (unsigned)(fotos >> 20));
      avisar("A memória ficou curta: voltar no tempo desligado neste jogo", 6.0);
      return;
    }
    fechar_sem_memoria();
  }
  void fechar_sem_memoria() {
    RLOG_JA("ERRO: a memória acabou no meio do jogo. Gravando o save e voltando para a lista.");
    volta_.fechar();
    try {
      fechar_jogo();
    } catch (const std::bad_alloc&) {   // nem o estado coube: o save já foi gravado antes dele
      RLOG_JA("A memória não deu para guardar onde o jogo parou; o save foi gravado.");
      nucleo_.reset();
      if (com_placa(sistema_)) apagar_marca();
      if (fundo_) fundo_->pausar_para_jogo(false);
      if (nuvem_) nuvem_->jogando(false);
      pausa_ = false;
    }
    armar_reserva();
    lista_lida_ = false;
    status_ = std::string("O jogo fechou: ") + kSemMemoria;
    tela_suja_ = true;
  }

  // ------------------------------------------------------------------ limpeza do cache (D-377)
  static constexpr uint64_t kCacheSemLimiteMb = 1ull << 20;
  static constexpr uint64_t kCartaoCheio = 300ull << 20;
  // O cache não tem limite. Só com o cartão quase cheio saem os de outros jogos, do parado há mais tempo para o mais novo.
  // A ordem de uso fica em cache/ultimos.txt (o arquivo do cache só é regravado quando muda, e a data dele não serve).
  void limpar_cache() {
    namespace fs = std::filesystem;
    const std::string pasta = juntar(cfg_.raiz, "cache"), lista = juntar(pasta, "ultimos.txt");
    std::set<std::string> deste;   // as pastas do jogo aberto, pelo que o núcleo diz
    const std::string st = nucleo_->status(), marca = "Cache: " + pasta + "/";
    for (size_t i = st.find(marca); i != std::string::npos; i = st.find(marca, i + 1)) {
      const size_t a = i + marca.size();
      deste.insert(st.substr(a, st.find('/', a) - a));
    }
    if (deste.empty()) return;
    std::vector<std::string> ordem;
    std::vector<uint8_t> d;
    std::string erro, novo;
    if (existe(lista) && ler_arquivo(lista, d, erro))
      for (size_t i = 0; i < d.size();) {
        size_t f = i;
        while (f < d.size() && d[f] != '\n') f++;
        if (std::string l(d.begin() + (long)i, d.begin() + (long)f); !l.empty() && !deste.count(l)) ordem.push_back(l);
        i = f + 1;
      }
    uint64_t livre = p_.espaco_livre(pasta);
    if (livre && livre < kCartaoCheio) livre += leitor::pacote::apagar_abertos(kCartaoCheio - livre);   // D-381
    int n = 0;
    if (livre && livre < kCartaoCheio) {
      struct Velho { long uso; fs::file_time_type quando; fs::path p; uint64_t bytes; };
      std::vector<Velho> v;
      std::error_code ec;
      for (const auto& x : fs::directory_iterator(caminho_u8(pasta), ec)) {
        const std::string nome = texto_u8(x.path().filename());
        if (!x.is_directory(ec) || deste.count(nome)) continue;
        Velho o{static_cast<long>(std::find(ordem.begin(), ordem.end(), nome) - ordem.begin()), fs::file_time_type::min(), x.path(), 0};
        if (o.uso == static_cast<long>(ordem.size())) o.uso = -1;   // de antes desta lista: os primeiros, pela data
        bool e_cache = false;
        for (const auto& a : fs::directory_iterator(x.path(), ec)) {
          if (!a.is_regular_file(ec)) continue;
          e_cache |= a.path().extension() == ".rhc";
          o.bytes += a.file_size(ec), o.quando = std::max(o.quando, a.last_write_time(ec));
        }
        if (e_cache) v.push_back(std::move(o));
      }
      std::sort(v.begin(), v.end(), [](const Velho& a, const Velho& b) { return a.uso != b.uso ? a.uso < b.uso : a.quando < b.quando; });
      uint64_t soltos = 0;
      for (const Velho& x : v) {
        if (livre + soltos >= kCartaoCheio) break;
        const std::string nome = texto_u8(x.p.filename());
        fs::remove_all(x.p, ec);
        if (ec) continue;
        n++, soltos += x.bytes, std::erase(ordem, nome);
        RLOG("Cartão quase cheio: apagado o cache %s (%.1f MB).", nome.c_str(), x.bytes / 1048576.0);
      }
      if (n) avisar_dono("Cartão quase cheio: apaguei o cache de " + std::to_string(n) + " jogo(s), os mais antigos");
      else RLOG("Aviso: cartão quase cheio (%llu MB livres) e nenhum cache de outro jogo para apagar.", (unsigned long long)(livre >> 20));
    }
    for (const auto& l : ordem) novo += l + "\n";
    for (const auto& l : deste) novo += l + "\n";
    if (std::vector<uint8_t> t(novo.begin(), novo.end()); t != d && !gravar_atomico(lista, t, erro)) RLOG("Aviso: %s", erro.c_str());
  }

  bool aviso_applet() {
    RLOG("Aviso: aberto pelo Álbum (applet). Pedindo para abrir por um título ou pelo forwarder.");
    while (p_.continuar()) {
      teclas_.atualizar(p_.teclas());
      if (teclas_.apertou(TA)) {
        RLOG("A pessoa escolheu continuar no modo applet.");
        return true;
      }
      if (teclas_.apertou(TMais)) return false;
      tela_cheia();
      tela_.texto(24, 24, "RH-Emu", cor::Texto, 3);
      tela_.texto(24, 64, "Aberto pelo Álbum (modo applet)", cor::Aviso, 2);
      std::string msg =
          "O RH-Emu precisa da memória toda do Switch. Aberto pelo Álbum, ele recebe só uma parte: os "
          "consoles 2D abrem bem, e os maiores podem ficar lentos ou parar por falta de memória.\n\n"
          "Abra o RH-Emu de um destes jeitos:\n"
          "- segure R e abra qualquer jogo na tela inicial: entra o RH Launcher com a memória cheia; "
          "nele, escolha o RH-Emu;\n"
          "- pelo app fixo do RH Pack: abra sem segurar R o jogo escolhido na tela \"App fixo\" do RH Setup "
          "e, no RH Launcher, escolha o RH-Emu.";
      int y = 100;
      for (auto& l : tela_.quebrar_l(msg, 592)) {
        tela_.texto(24, y, l, cor::Texto);
        y += 12;
      }
      rodape("A: continuar mesmo assim    +: sair");
      mostrar(false, tela_, true);
    }
    return false;
  }

  // D-184: o que o Pré-converter faz e o que não faz, igual no menu, na biblioteca e no LEIA-ME.
  static constexpr const char* kTextoPreconverter =
      "Traduz antes o código dos jogos: tira as travadinhas da primeira vez que cada parte do jogo roda. "
      "Não aumenta o FPS.";

  // ------------------------------------------------------------------ Teste de velocidade (v0.4, Prompt 1, D-237)
  static constexpr const char* kTextoVelocidade =
      "Roda os programas de teste do RH-Emu (DS, Dreamcast, Saturn, PS1, PS2, GBA e SNES) e grava o tempo de cada um em "
      "teste-velocidade.txt, ao lado da conta feita na nuvem. Leva uns 2 minutos; B cancela.";
  std::string pasta_velocidade() const { return juntar(juntar(cfg_.raiz, "cache"), "teste-velocidade"); }
  std::string cabecalho_velocidade(const std::string& clock) {
    return "RH-Emu " + cfg_.versao + " — Teste de velocidade\nData: " + p_.data_hora() + "\nModo: " + p_.modo() + " · aberto como " +
           (p_.modo_applet() ? "applet (Álbum)" : "aplicativo") + " · " + p_.sistema() + "\nCPU: " + clock +
           (vel_cpu_ ? ", real " + std::to_string(vel_cpu_) + " MHz" : ", real não lido") + "\n";
  }
  void comecar_velocidade() {
    Pastas pastas;
    pastas.bios = juntar(cfg_.raiz, "bios");   // só o PS1 usa: a BIOS que o dono já pôs ali
    pastas.saves = juntar(pasta_velocidade(), "saves");
    pastas.dados = juntar(cfg_.raiz, "dados");
    auto lista = programas_de_teste(pasta_velocidade());
    criar_pastas(pastas.saves);
    vel_teste_ = std::make_unique<TesteVelocidade>(std::move(lista), pastas, cfg_.quadros_velocidade);
    vel_fim_ = vel_clock_ = false, vel_cpu_ = 0, vel_voltas_ = 0;
    if (fundo_) fundo_->pausar_para_jogo(true);   // nada disputando a CPU
    if (nuvem_) nuvem_->jogando(true);
    vel_aviso_ = "clock normal (overclock=0)";
    if (cfg_.overclock) {   // a estimativa é a 1785 MHz: pede como num jogo (só ao Horizon OC ou ao sys-clk)
      if (const std::string t = p_.clocks({{"cpu", kCpuJogo}}); !t.empty()) RLOG("Teste de velocidade: %s", t.c_str());
      vel_clock_ = true;
      vel_aviso_ = p_.clocks_servico() ? "pedida 1785 MHz" : "sem o Horizon OC e sem o sys-clk, clock normal";
    }
    RLOG("Teste de velocidade: começou (%u programas, %d quadros cada).", (unsigned)vel_teste_->total(), vel_teste_->quadros());
    tela_suja_ = true;
  }
  void terminar_velocidade() {
    if (vel_fim_ || !vel_teste_) return;
    vel_fim_ = true;
    if (const uint32_t m = p_.cpu_mhz()) vel_cpu_ = m;
    if (vel_clock_) {
      if (const std::string t = p_.clocks({}); !t.empty()) RLOG("Teste de velocidade: %s", t.c_str());
      vel_clock_ = false;
    }
    if (fundo_) fundo_->pausar_para_jogo(false);
    if (nuvem_) nuvem_->jogando(false);
    std::string texto = vel_teste_->relatorio(cabecalho_velocidade(vel_aviso_), vel_cpu_);
    std::string erro;
    const std::string arq = juntar(cfg_.raiz, "teste-velocidade.txt");
    // As rodadas se acumulam, a mais nova no fim (uma no portátil e outra na TV vão juntas); passando de 200 KB, recomeça.
    if (std::vector<uint8_t> antes; ler_arquivo(arq, antes, erro) && !antes.empty() && antes.size() < 200 * 1024)
      texto = std::string(antes.begin(), antes.end()) + "\n==========\n\n" + texto;
    if (gravar_atomico(arq, std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(texto.data()), texto.size()), erro))
      RLOG("Teste de velocidade: %s, gravado em %s.", vel_teste_->cancelado() ? "CANCELADO" : "terminou", arq.c_str());
    else
      RLOG("ERRO: o Teste de velocidade não foi gravado: %s", erro.c_str());
    for (const auto& r : vel_teste_->resultados()) {
      if (!r.erro.empty()) RLOG("Teste de velocidade: %s %s não rodou: %s", sigla(r.p.console).c_str(), r.p.nome.c_str(), r.erro.c_str());
      else RLOG("Teste de velocidade: %s %s%s: %s ms (p99 %s, placa %s)", sigla(r.p.console).c_str(), r.p.nome.c_str(),
                r.p.video3d.empty() ? "" : (" (" + r.p.video3d + ")").c_str(), num(r.media_ms, 2).c_str(), num(r.p99_ms, 2).c_str(),
                num(r.placa_ms, 2).c_str());
    }
  }
  // ------------------------------------------------------------------ Teste de som (Prompt S, D-541)
  static constexpr const char* kTextoSom =
      "Toca 5 segundos de um apito e 5 segundos de uma musiquinha no NES, e grava teste-som.txt (os números) e teste-som.wav "
      "(o que foi mandado ao Switch). Serve para saber de onde vem um ruído. B cancela.";
  void comecar_som() {
    criar_pastas(juntar(cfg_.raiz, "cache"));
    if (fundo_) fundo_->pausar_para_jogo(true);
    if (nuvem_) nuvem_->jogando(true);
    som_teste_ = std::make_unique<TesteSom>(p_, cfg_.ritmo != "tela", juntar(cfg_.raiz, "cache/teste-som.nes"));
    som_fim_ = false, som_linhas_.clear();
    RLOG("Teste de som: começou.");
    tela_suja_ = true;
  }
  void terminar_som(bool inteiro) {
    if (som_fim_ || !som_teste_) return;
    som_fim_ = true;
    std::remove(juntar(cfg_.raiz, "cache/teste-som.nes").c_str());
    if (fundo_) fundo_->pausar_para_jogo(false);
    if (nuvem_) nuvem_->jogando(false);
    if (!inteiro) {
      som_teste_->parar();
      som_linhas_ = {"Cancelado: nada foi gravado."};
      RLOG("Teste de som: cancelado.");
      return;
    }
    som_teste_->medir();
    const uint32_t mhz = p_.cpu_mhz();
    std::string texto = som_teste_->relatorio("RH-Emu " + cfg_.versao + " — Teste de som\nData: " + p_.data_hora() + "\nModo: " + p_.modo() + " · aberto como " +
                                              (p_.modo_applet() ? "applet (Álbum)" : "aplicativo") + " · " + p_.sistema() +
                                              (mhz ? " · CPU " + std::to_string(mhz) + " MHz" : "") + "\n");
    som_linhas_ = Tela::quebrar(texto, 98);
    for (const auto& l : som_linhas_) if (!l.empty()) RLOG("Teste de som: %s", l.c_str());
    std::string erro;
    const std::string arq = juntar(cfg_.raiz, "teste-som.txt");
    // Como no teste-velocidade.txt: as rodadas se acumulam, a mais nova no fim. O .wav é só o da última.
    if (std::vector<uint8_t> antes; ler_arquivo(arq, antes, erro) && !antes.empty() && antes.size() < 200 * 1024)
      texto = std::string(antes.begin(), antes.end()) + "\n==========\n\n" + texto;
    if (!gravar_atomico(arq, std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(texto.data()), texto.size()), erro) ||
        !gravar_atomico(juntar(cfg_.raiz, "teste-som.wav"), som_teste_->wav(), erro)) {
      RLOG("ERRO: o Teste de som não foi gravado: %s", erro.c_str());
      som_linhas_.insert(som_linhas_.begin(), "Não foi gravado: " + erro);
    }
  }
  void quadro_som() {
    if (!som_fim_) {
      if (teclas_.apertou(TB)) terminar_som(false);
      else if (!som_teste_->passo(agora_s())) terminar_som(true);
    } else if (teclas_.apertou(TA) || teclas_.apertou(TB)) {
      som_teste_.reset();
      return;
    }
    tela_cheia();
    tela_.texto(24, 24, "Teste de som", cor::Texto, 2);
    int y = 56;
    if (!som_fim_) {
      tela_.texto(24, y, som_teste_->atual() == 0 ? "Parte 1 de 2: apito de 1 kHz (deve soar liso, sem chiado)" : "Parte 2 de 2: musiquinha no NES", cor::Texto);
      barra(24, y + 16, LarguraTela - 48, som_teste_->andamento(), cor::Destaque);
    }
    for (const auto& l : som_linhas_) tela_.texto(24, y, l, cor::Texto), y += 12;
    rodape(som_fim_ ? "A ou B: voltar à lista" : "B: cancelar");
    mostrar(false, tela_, true);
  }

  void quadro_velocidade() {
    TesteVelocidade& t = *vel_teste_;
    if (!vel_fim_) {
      if (teclas_.apertou(TB)) t.cancelar();
      const bool segue = !t.cancelado() && t.passo(40);
      if (++vel_voltas_ % 60 == 30)
        if (const uint32_t m = p_.cpu_mhz()) vel_cpu_ = m;
      if (!segue) terminar_velocidade();
    } else if (teclas_.apertou(TA) || teclas_.apertou(TB)) {
      vel_teste_.reset();
      return;
    }
    tela_cheia();
    tela_.texto(24, 24, "Teste de velocidade", cor::Texto, 2);
    int y = 56;
    if (const ProgramaTeste* p = vel_fim_ ? nullptr : t.rodando()) {
      tela_.texto(24, y, "Programa " + std::to_string(t.atual() + 1) + " de " + std::to_string(t.total()) + ": " + sigla(p->console) +
                             " " + p->nome + (p->video3d.empty() ? "" : " (desenho 3D: " + p->video3d + ")"), cor::Texto);
      barra(24, y + 16, LarguraTela - 48, static_cast<double>(t.quadro()) / t.quadros(), cor::Destaque);
      y += 40;
    } else {
      tela_.texto(24, y, t.cancelado() ? "Cancelado: o que foi medido está em teste-velocidade.txt." : "Pronto: gravado em switch/rhemu/teste-velocidade.txt.",
                  t.cancelado() ? cor::Aviso : cor::Ok);
      y += 24;
    }
    for (const auto& r : t.resultados()) {
      std::string l = sigla(r.p.console) + " " + r.p.nome + (r.p.video3d.empty() ? "" : " (" + r.p.video3d + ")") + ": ";
      if (!r.erro.empty()) l += "não rodou (" + r.erro + ")";
      else {
        l += num(r.media_ms, 1) + " ms";
        if (r.p.estimativa_ms) {
          const double e = TesteVelocidade::no_clock(r.p.estimativa_ms, vel_cpu_);
          l += " (conta: " + num(e, 1) + " ms, razão " + num(r.media_ms / e, 2) + ")";
        }
        if (r.placa_ms > 0) l += ", placa " + num(r.placa_ms, 1) + " ms";
      }
      tela_.texto(24, y, cortar(l, 76), r.erro.empty() ? cor::Texto : cor::Apagado);
      y += 12;
    }
    rodape(vel_fim_ ? "A ou B: voltar à lista" : "B: cancelar");
    mostrar(false, tela_, true);
  }

  // ------------------------------------------------------------------ lista de jogos
  // Há um "onde parou" deste jogo, aqui ou na nuvem? Pergunta ao cartão só quando a seleção muda.
  bool tem_auto(const ItemJogo& j) {
    if (nuvem_ && nuvem_->tem_na_nuvem("estados/" + j.sistema + "/" + j.nome + ".auto.state")) return true;
    if (j.caminho != auto_de_) {
      auto_de_ = j.caminho;
      auto_tem_ = existe(caminho_estado({cfg_.raiz, j.sistema, j.nome}, SlotAuto));
    }
    return auto_tem_;
  }
  std::string auto_de_;
  bool auto_tem_ = false;

  // Prompt V (D-457): <raiz>/jogados.txt, uma linha por jogo já jogado: "sistema/nome<TAB>segundos<TAB>AAAA-MM-DD HH:MM".
  // A lista mostra a última vez e o tempo total na linha de baixo do nome.
  struct Jogado { long segundos = 0; std::string quando; };
  std::map<std::string, Jogado> jogados_;
  bool jogados_lidos_ = false;
  std::string arquivo_jogados() const { return juntar(cfg_.raiz, "jogados.txt"); }
  void ler_jogados() {
    jogados_lidos_ = true;
    jogados_.clear();
    std::vector<uint8_t> b;
    std::string erro;
    if (!ler_arquivo(arquivo_jogados(), b, erro)) return;
    std::string l;
    for (size_t i = 0; i <= b.size(); i++) {
      if (i < b.size() && b[i] != '\n') { l += static_cast<char>(b[i]); continue; }
      if (!l.empty() && l.back() == '\r') l.pop_back();
      const size_t t1 = l.find('\t'), t2 = t1 == std::string::npos ? t1 : l.find('\t', t1 + 1);
      if (t2 != std::string::npos) jogados_[l.substr(0, t1)] = {std::atol(l.substr(t1 + 1, t2 - t1 - 1).c_str()), l.substr(t2 + 1)};
      l.clear();
    }
  }
  void anotar_jogado(const std::string& sistema, const std::string& nome, double segundos) {
    if (!jogados_lidos_) ler_jogados();
    Jogado& j = jogados_[sistema + "/" + nome];
    j.segundos += static_cast<long>(std::max(0.0, segundos));
    j.quando = p_.data_hora();
    std::string t;
    for (const auto& [k, v] : jogados_) t += k + "\t" + std::to_string(v.segundos) + "\t" + v.quando + "\n";
    std::string erro;
    if (!gravar_atomico(arquivo_jogados(), std::vector<uint8_t>(t.begin(), t.end()), erro)) RLOG("AVISO: não gravei o jogados.txt: %s", erro.c_str());
  }
  // "Jogado em 31/12/2026 · 2 h 15 min · save na nuvem" (ou "Ainda não jogado").
  std::string linha_do_jogo(const ItemJogo& j) {
    if (!jogados_lidos_) ler_jogados();
    std::vector<std::string> v;
    const auto it = jogados_.find(j.sistema + "/" + j.nome);
    if (it == jogados_.end() || it->second.quando.size() < 10) v.push_back("Ainda não jogado");
    else {
      const std::string& q = it->second.quando;
      v.push_back("Jogado em " + q.substr(8, 2) + "/" + q.substr(5, 2) + "/" + q.substr(0, 4));
      const long m = it->second.segundos / 60;
      v.push_back(m < 1 ? "menos de 1 min" : m < 60 ? std::to_string(m) + " min" : std::to_string(m / 60) + " h " + std::to_string(m % 60) + " min");
    }
    if (nuvem_ && nuvem_->tem_na_nuvem("saves/" + j.sistema + "/" + j.nome + ".srm")) v.push_back("save na nuvem");
    if (tem_auto(j)) v.push_back("dá para continuar de onde parou");
    const Sistema* sx = sistema_por_id(j.sistema);
    if (sx && !sx->nucleo) v.push_back(std::string(sx->sigla) + " em breve");
    std::string r;
    for (const auto& x : v) r += (r.empty() ? "" : " · ") + x;
    return r;
  }

  // As abas da linha de cima: "" (todos os jogos) e cada console com jogo, na ordem da tabela de sistemas.
  std::vector<std::string> abas_;
  size_t aba_ = 0;
  std::vector<int> vis_;                 // os jogos_ da aba, na ordem da lista
  std::map<std::string, int> sel_aba_;   // a seleção de cada aba, para voltar a ela
  struct Passagem {                     // Prompt L: de onde, para onde, onde está e quando começou
    float de = 0, para = 0, agora = 0;
    double t0 = 0;
  };
  float anim_aba_ = 0;                  // a posição desenhada, que corre atrás da escolhida (as transições)
  Passagem anim_sel_;                   // a da lista de jogos (Prompt L): uns 120 ms, pelo relógio
  visual::Faixa faixa_sel_;             // a faixa do jogo escolhido
  long quadro_lista_n_ = 0;
  visual::Fundo fundo_v_;
  visual::Icones icones_;

  void montar_abas() {
    const std::string antes = aba_ < abas_.size() ? abas_[aba_] : "";
    abas_ = {""};
    for (const Sistema& x : sistemas())
      if (std::any_of(jogos_.begin(), jogos_.end(), [&](const ItemJogo& j) { return j.sistema == x.id; })) abas_.push_back(x.id);
    aba_ = 0;
    for (size_t i = 0; i < abas_.size(); i++)
      if (abas_[i] == antes) aba_ = i;
    montar_aba();
    anim_aba_ = static_cast<float>(aba_);
    anim_sel_ = {static_cast<float>(sel_), static_cast<float>(sel_), static_cast<float>(sel_), 0};
  }
  void montar_aba() {
    vis_.clear();
    for (int i = 0; i < static_cast<int>(jogos_.size()); i++)
      if (abas_[aba_].empty() || jogos_[static_cast<size_t>(i)].sistema == abas_[aba_]) vis_.push_back(i);
    sel_ = std::clamp(sel_aba_[abas_[aba_]], 0, std::max(0, static_cast<int>(vis_.size()) - 1));
  }
  std::string nome_aba(size_t i) const {
    if (abas_[i].empty()) return "Todos os jogos";
    const Sistema* x = sistema_por_id(abas_[i]);
    return x ? x->nome : abas_[i];
  }
  // A letra de um nome para o L e o R: a primeira letra ou número, sem acento e maiúscula ("#" para o resto).
  static char32_t letra_de(const std::string& nome) {
    for (char32_t c : utf8_para_u32(nome)) {
      if (c >= U'a' && c <= U'z') return c - 32;
      if ((c >= U'A' && c <= U'Z') || (c >= U'0' && c <= U'9')) return c >= U'0' && c <= U'9' ? U'#' : c;
      static const std::u32string com = U"ÁÀÂÃÄáàâãäÉÈÊËéèêëÍÌÎÏíìîïÓÒÔÕÖóòôõöÚÙÛÜúùûüÇçÑñ";
      static const std::u32string sem = U"AAAAAAAAAAEEEEEEEEIIIIIIIIOOOOOOOOOOUUUUUUUUCCNN";
      if (const size_t k = com.find(c); k != std::u32string::npos) return sem[k];
      if (c != U' ' && c != U'[' && c != U'(' && c != U'\'' && c != U'"') return U'#';
    }
    return U'#';
  }
  int pular_letra(int d) const {
    const int n = static_cast<int>(vis_.size());
    if (!n) return 0;
    const auto L = [&](int i) { return letra_de(jogos_[static_cast<size_t>(vis_[static_cast<size_t>(i)])].nome); };
    int i = sel_;
    if (d > 0) {
      while (i < n && L(i) == L(sel_)) i++;
      return i < n ? i : sel_;
    }
    if (i > 0 && L(i - 1) == L(i)) {   // no meio de uma letra: vai para o começo dela
      while (i > 0 && L(i - 1) == L(sel_)) i--;
      return i;
    }
    if (i == 0) return 0;
    i--;
    while (i > 0 && L(i - 1) == L(i)) i--;
    return i;
  }

  void quadro_lista() {
    if (capas_) capas_->pausar(false);
    if (cenas_) cenas_->pausar(false);
    if (!lista_lida_) {
      jogos_ = listar_jogos(cfg_.raiz);
      lista_lida_ = true;
      montar_abas();
      RLOG("Lista: %lu jogo(s).", static_cast<unsigned long>(jogos_.size()));
    }
    const int n = static_cast<int>(vis_.size());
    if (teclas_.apertou(TMais)) sair_ = true;
    if (teclas_.apertou(TMenos)) {
      abrir_barra();
      return;
    }
    if (teclas_.apertou(TX) && fundo_) {
      biblioteca_ = true;
      bib_lida_ = false;
      RLOG("Biblioteca aberta.");
      return;
    }
    if (!n && teclas_.apertou(TY)) lista_lida_ = false;
    if (abas_.size() > 1) {
      size_t nova = aba_;
      if (teclas_.repete(TDireita) && aba_ + 1 < abas_.size()) nova = aba_ + 1;
      if (teclas_.repete(TEsquerda) && aba_ > 0) nova = aba_ - 1;
      if (nova != aba_) {
        sel_aba_[abas_[aba_]] = sel_;
        aba_ = nova;
        montar_aba();
        anim_sel_ = {static_cast<float>(sel_), static_cast<float>(sel_), static_cast<float>(sel_), 0};
      }
    }
    if (n) {
      if (teclas_.repete(TBaixo)) sel_ = (sel_ + 1) % n;
      if (teclas_.repete(TCima)) sel_ = (sel_ + n - 1) % n;
      if (teclas_.repete(TR)) sel_ = pular_letra(+1);
      if (teclas_.repete(TL)) sel_ = pular_letra(-1);
      sel_aba_[abas_[aba_]] = sel_;
      const ItemJogo& j = jogos_[static_cast<size_t>(vis_[static_cast<size_t>(sel_)])];
      const bool parou = tem_auto(j);
      if (teclas_.apertou(TA) || (parou && teclas_.apertou(TZR))) {
        pedir_jogo(j, !teclas_.apertou(TA));
        return;
      }
      if (teclas_.apertou(TY)) {
        abrir_menu_jogo(j);
        return;
      }
    }
    desenhar_lista();
    mostrar(false, tela_, true);
  }

  // As transições: a posição desenhada anda 40% do que falta a cada quadro (umas 8 telas até parar). Com fundo_animado=0,
  // sem passagem (Prompt L, D-590).
  float correr(float& a, float alvo) const {
    if (!cfg_.fundo_animado) return a = alvo;
    a += (alvo - a) * 0.4f;
    if (std::fabs(alvo - a) < 0.01f) a = alvo;
    return a;
  }
  // Prompt L (D-590): a passagem de um jogo para o outro, pelo relógio: uns 120 ms, rápida no começo e mansa no fim, do ponto
  // onde estava (rolar rápido emenda uma na outra). Com fundo_animado=0, direto.
  static constexpr double kPassagem = 0.12;
  float passagem(Passagem& p, float alvo) const {
    const double t = agora_s();
    if (alvo != p.para) p.de = p.agora, p.para = alvo, p.t0 = t;
    if (!cfg_.fundo_animado || std::fabs(p.para - p.de) > 40) return p.agora = p.de = p.para;   // um pulo grande: direto
    const double u = std::clamp((t - p.t0) / kPassagem, 0.0, 1.0);
    const float e = static_cast<float>(1 - (1 - u) * (1 - u) * (1 - u));
    p.agora = u >= 1 ? p.para : p.de + (p.para - p.de) * e;
    return p.agora;
  }

  void desenhar_lista() {
    quadro_lista_n_++;
    const int n = static_cast<int>(vis_.size());
    const std::string sis_aba = abas_.empty() ? "" : abas_[aba_];
    desenhar_fundo(sis_aba, false);
    const float esq = Tela::kMargemX + 6, dir = Tela::kLogL - Tela::kMargemX - 6;
    // O topo: o nome do app à esquerda; a nuvem e o modo à direita.
    Tela::Letra le;
    le.tam = 13;
    le.forte = true;
    tela_.escrever(esq, 7, "RH-Emu", cor::Texto, le);
    le = {};
    le.tam = 9;
    tela_.escrever(esq + tela_.medir("RH-Emu", 13, true) + 6, 10, cfg_.versao, cor::Apagado, le);
    std::string topo_dir = p_.modo();
    uint32_t cor_dir = cor::Apagado;
    if (const auto [t, c] = nuvem_curta(); !t.empty()) topo_dir = t + "  ·  " + topo_dir, cor_dir = c;
    le.alinhar = 2;
    le.largura_max = 300;
    tela_.escrever(dir, 10, topo_dir, cor_dir, le);

    // A linha dos consoles: o escolhido fica na coluna da lista, os outros seguem à direita (e os anteriores à esquerda).
    const float col = 92, passo = 58, cy = 50;
    const float pos = correr(anim_aba_, static_cast<float>(aba_));
    for (size_t i = 0; i < abas_.size(); i++) {
      const float d = static_cast<float>(i) - pos, x = col + d * passo;
      if (x < -30 || x > Tela::kLogL + 30) continue;
      const float perto = std::max(0.0f, 1 - std::fabs(d));
      // Dois tamanhos só (cada ícone é desenhado uma vez por tamanho); a transição vem da posição e do brilho.
      const float lado = perto > 0.5f ? 36 : 24;
      icones_.desenhar(tela_, abas_[i].empty() ? "todos" : abas_[i], x, cy, lado, static_cast<unsigned>(110 + 145 * perto));
    }
    le = {};
    le.tam = 12;
    le.forte = true;
    le.alinhar = 1;
    le.largura_max = 150;
    le.linhas_max = 1;
    tela_.escrever(col, 70, nome_aba(aba_), cor::Texto, le);
    le.tam = 9;
    le.forte = false;
    const std::string qtd = n == 1 ? "1 jogo" : std::to_string(n) + " jogos";
    tela_.escrever(col, 85, qtd, cor::Apagado, le);

    // As dicas de baixo primeiro: a lista vai até o topo delas.
    std::vector<visual::Dica> d;
    if (n) {
      const ItemJogo& j = jogos_[static_cast<size_t>(vis_[static_cast<size_t>(sel_)])];
      d.push_back({"A", "Jogar"});
      if (tem_auto(j)) d.push_back({"ZR", "continuar de onde parei"});
      d.push_back({"Y", "opções do jogo"});
      if (abas_.size() > 1) d.push_back({"←→", "console"});
      d.push_back({"L R", "letra"});
    } else {
      d.push_back({"Y", "ler a pasta de novo"});
    }
    if (fundo_) d.push_back({"X", "Pré-converter"});
    d.push_back({"−", "ajustes"});
    d.push_back({"+", "sair"});
    const float topo_dicas = visual::dicas(tela_, d);
    const float baixo = topo_dicas - 16;   // a linha de aviso fica entre a lista e as dicas

    if (!n) {
      le = {};
      le.tam = 11;
      le.largura_max = dir - 70;
      le.linhas_max = 8;
      tela_.escrever(70, 110,
                     "Nenhum jogo encontrado. Coloque os seus jogos em sdmc:/switch/rhemu/, uma pasta por console: " + pastas_e_extensoes(false) +
                         ". Depois aperte Y para ler a pasta de novo.",
                     cor::Texto, le);
    } else {
      // A coluna dos jogos (Prompt L, D-590): o escolhido fica parado numa faixa clara de ponta a ponta, com borda e a marca
      // do console à esquerda, a capa grande, o nome em letra forte e maior e a linha de baixo; a lista passa por baixo dela
      // (uns 120 ms de um jogo para o outro) e os outros ficam mais apagados, para o A não deixar dúvida.
      const float ps = passagem(anim_sel_, static_cast<float>(sel_));
      const float y_sel = 114, alto = 30, alto_sel = 58, x_capa = 60;
      le = {};
      le.alinhar = 2;
      le.tam = 9;
      const std::string conta = std::to_string(sel_ + 1) + "/" + std::to_string(n);
      tela_.escrever(dir, 85, conta, cor::Apagado, le);
      const visual::Tema tm = visual::tema(sis_aba);
      faixa_sel_.desenhar(tela_, esq - 4, y_sel - 4, dir - esq + 8, alto_sel, 8, 0x30FFFFFF, 0xC8FFFFFF, 1.25f);
      tela_.arredondado(esq + 1, y_sel + 8, 3.5f, alto_sel - 24, 1.75f, tm.onda | 0xFF000000u);
      const auto y_de = [&](float k) {   // k = posição relativa à escolhida
        if (k <= -1) return y_sel - alto + (k + 1) * alto;
        if (k < 0) return y_sel + k * alto;
        if (k <= 1) return y_sel + k * alto_sel;
        return y_sel + alto_sel + (k - 1) * alto;
      };
      const int i0 = std::max(0, static_cast<int>(std::floor(ps)) - 2), i1 = std::min(n, static_cast<int>(std::ceil(ps)) + 12);
      for (int i = i0; i < i1; i++) {
        const float k = static_cast<float>(i) - ps, y = y_de(k);
        const float f = std::max(0.0f, 1 - std::fabs(k));   // 1 na escolhida
        // A capa e a letra em dois tamanhos (o escolhido e os outros): cada um é desenhado uma vez e fica guardado.
        const bool grande = f > 0.5f;
        const float caixa = grande ? 50 : 24, altura_item = alto + (alto_sel - alto) * f;
        if (y < 92 || y + altura_item > baixo + 2) continue;
        const ItemJogo& j = jogos_[static_cast<size_t>(vis_[static_cast<size_t>(i)])];
        const float xt = x_capa + caixa + 10;
        const float cyc = y - 4 + altura_item / 2;
        desenhar_capa(j, x_capa - (grande ? 2 : 0), cyc - caixa / 2, caixa, grande, grande ? 255 : 165);
        Tela::Letra ln;
        ln.tam = grande ? 17 : 11.5f;
        ln.forte = grande;
        ln.largura_max = dir - xt - 4;
        ln.linhas_max = 1;
        ln.encolher = 0.6f;   // um nome muito longo diminui mais antes de qualquer "…"
        const Sistema* sx = sistema_por_id(j.sistema);
        const bool breve = sx && !sx->nucleo;
        const uint32_t cn = grande ? 0xFFFFFFFFu : breve ? 0xFF6E7580u : 0xFF9AA1AC;
        if (grande) {
          const float h1 = tela_.altura_linha(ln.tam);
          Tela::Letra l2;
          l2.tam = 9.5f;
          l2.largura_max = ln.largura_max;
          l2.linhas_max = 1;
          const float h2 = tela_.altura_linha(l2.tam);
          const float y0 = cyc - (h1 + 2 + h2) / 2;
          tela_.escrever(xt, y0, j.nome, cn, ln);
          tela_.escrever(xt, y0 + h1 + 2, linha_do_jogo(j), 0xFFC3C8D0, l2);
        } else {
          tela_.escrever(xt, cyc - tela_.altura_linha(ln.tam) / 2, j.nome, cn, ln);
        }
      }
    }
    // A linha de aviso: o erro da última tentativa, as conquistas ou o Pré-converter.
    std::string aviso;
    uint32_t cor_aviso = cor::Ok;
    if (!status_.empty()) aviso = status_, cor_aviso = cor::Erro;
    else if (!aviso_lista_.empty() && agora_s() < aviso_lista_ate_) aviso = aviso_lista_;
    else if (const std::string c = capas_ ? capas_->situacao() : ""; !c.empty()) aviso = c, cor_aviso = cor::Apagado;
    else if (const std::string c2 = cenas_ ? cenas_->situacao() : ""; !c2.empty()) aviso = c2, cor_aviso = cor::Apagado;
    else if (fundo_) {
      const auto st = fundo_->situacao();
      if (st.ocupado) {
        aviso = st.pausa.empty() ? "Biblioteca: " + nome_curto(st.jogo) + " — " + st.estado.texto : "Biblioteca em pausa: " + st.pausa;
        if (!st.pausa.empty()) cor_aviso = cor::Aviso;
      }
    }
    if (!aviso.empty()) {
      le = {};
      le.tam = 9.5f;
      le.largura_max = dir - esq;
      le.linhas_max = 1;
      tela_.escrever(esq, baixo + 1, aviso, cor_aviso, le);
    }
  }

  // ---- Prompt L (D-591, D-592): o fundo da lista com a cena do jogo escolhido.
  using JogoId = std::pair<std::string, std::string>;   // (sistema, caminho); vazio = o fundo do console
  JogoId fundo_atual_, fundo_antes_;                     // o que está na tela e o que está saindo (no esmaecer)
  double fundo_t0_ = 0;
  std::vector<JogoId> perto_;                            // os que o cenas_ guarda na memória
  int perto_l_ = 0, perto_a_ = 0;
  static constexpr double kEsmaecer = 0.2;
  // O fundo de um jogo, se estiver pronto na memória (perguntado a cada quadro: nenhum ponteiro fica guardado).
  const Imagem* imagem_fundo(const JogoId& j) {
    if (!cenas_ || j.first.empty()) return nullptr;
    const Imagem* im = cenas_->fundo(j.first, j.second, static_cast<int>(tela_.largura()), static_cast<int>(tela_.altura()));
    return im && im->l == static_cast<int>(tela_.largura()) && im->a == static_cast<int>(tela_.altura()) ? im : nullptr;
  }
  // Desenha o fundo: a cena do jogo escolhido quando ela está pronta; enquanto vem, fica a que estava (rolar rápido não pisca);
  // sem cena (ou fundo_jogo=console), o do console, com as ondas. A troca faz um esmaecer de 200 ms (nenhum com
  // fundo_animado=0). `parado` = por trás da barra lateral: sem esmaecer nem ondas andando, e sem pedir nada novo.
  void desenhar_fundo(const std::string& sis_aba, bool parado) {
    const visual::Tema tm = visual::tema(sis_aba);
    const int W = static_cast<int>(tela_.largura()), H = static_cast<int>(tela_.altura());
    const int n = static_cast<int>(vis_.size());
    if (!parado) {
      JogoId alvo;
      if (cenas_ && n && tela_.modo_app()) {
        const auto id = [&](int i) {
          const ItemJogo& j = jogos_[static_cast<size_t>(vis_[static_cast<size_t>((i % n + n) % n)])];
          return JogoId{j.sistema, j.caminho};
        };
        const JogoId sel = id(sel_);
        // Na memória: o escolhido, os dois vizinhos e os que estão na tela; os outros saem (D-592).
        std::vector<JogoId> v{sel};
        for (const JogoId& x : {id(sel_ - 1), id(sel_ + 1), fundo_atual_, fundo_antes_})
          if (!x.first.empty() && std::find(v.begin(), v.end(), x) == v.end()) v.push_back(x);
        if (v != perto_ || W != perto_l_ || H != perto_a_) {
          perto_ = v, perto_l_ = W, perto_a_ = H;
          cenas_->perto(perto_, W, H);
        }
        capas::Capas::Situacao sit = capas::Capas::Situacao::Vindo;
        const Imagem* im = cenas_->fundo(sel.first, sel.second, W, H, &sit);
        alvo = sit == capas::Capas::Situacao::Pronto && im ? sel : sit == capas::Capas::Situacao::Nenhum ? JogoId{} : fundo_atual_;
      }
      if (alvo != fundo_atual_) fundo_antes_ = fundo_atual_, fundo_atual_ = alvo, fundo_t0_ = agora_s();
    }
    const double u = parado || !cfg_.fundo_animado ? 1.0 : std::clamp((agora_s() - fundo_t0_) / kEsmaecer, 0.0, 1.0);
    if (u >= 1) fundo_antes_ = {};
    const Imagem* atual = imagem_fundo(fundo_atual_);
    const Imagem* antes = u < 1 ? imagem_fundo(fundo_antes_) : nullptr;
    const unsigned a = static_cast<unsigned>(std::lround(u * 255));
    const auto console = [&] { fundo_v_.desenhar(tela_, tm, parado ? 0 : quadro_lista_n_, cfg_.fundo_animado && !parado); };
    if (atual) {   // chegando uma cena: por cima do que estava
      if (antes) tela_.novo_quadro(), tela_.cobrir(antes->px.data(), 255);
      else if (a < 255) console();
      else tela_.novo_quadro();
      tela_.cobrir(atual->px.data(), a);
    } else {       // voltando ao fundo do console: a cena que sai some por cima dele
      console();
      if (antes) tela_.cobrir(antes->px.data(), 255 - a);
    }
  }

  // A capa de um jogo, ou o quadro com o ícone do console (sem capa ainda, ou sem internet). A capa vem do capas_ (item 4).
  // `alfa` < 255: a dos jogos que não estão escolhidos, mais apagada (Prompt L).
  void desenhar_capa(const ItemJogo& j, float x, float y, float lado, bool grande, unsigned alfa = 255) {
    const int n = tela_.px(lado);
    if (const Imagem* im = capas_ ? capas_->capa(j.sistema, j.caminho, n) : nullptr; im && !im->vazia()) {
      tela_.imagem(tela_.px(x) + (n - im->l) / 2, tela_.px(y) + (n - im->a) / 2, im->px.data(), im->l, im->a, true, alfa);
      return;
    }
    const Sistema* sx = sistema_por_id(j.sistema);
    visual::sem_capa(tela_, icones_, j.sistema, sx ? sx->sigla : j.sistema, x, y, lado, lado, grande, alfa);
  }

  // O menu do jogo (Y na lista): jogar, continuar e, com as capas, escolher outra.
  ItemJogo menu_jogo_;
  void abrir_menu_jogo(const ItemJogo& j) {
    menu_jogo_ = j;
    abrir_barra();
    pagina_ = Pagina::Jogo;
    barra_l_.ao_topo(menu_jogo_.nome);
  }
  std::vector<ItemBarra> itens_jogo() {
    std::vector<ItemBarra> v;
    v.push_back({"Jogar", "", [this] { fechar_barra(); pedir_jogo(menu_jogo_, false); }, {}, "", ""});
    if (tem_auto(menu_jogo_))
      v.push_back({"Continuar de onde parei", "", [this] { fechar_barra(); pedir_jogo(menu_jogo_, true); }, {}, "",
                   "Volta para onde o jogo estava quando você o fechou da última vez."});
    // Prompt V (D-462): a capa. A do dono (posta no cartão) não se troca por aqui.
    if (capas_) itens_capa_do_jogo(v);
    // Prompt L (D-593): o fundo (a cena do jogo atrás da lista), com os mesmos nomes parecidos.
    if (cenas_) {
      const std::string sem = capas::repositorio(menu_jogo_.sistema).empty() ? "Este console ainda não tem cenas na Libretro." : "";
      if (cenas_->do_dono(menu_jogo_.sistema, menu_jogo_.caminho)) {
        v.push_back({"Escolher fundo", "", {}, {}, "O fundo é a imagem que você pôs em capas/" + menu_jogo_.sistema + "/cenas/: troque o arquivo no cartão.", ""});
      } else {
        v.push_back({"Escolher fundo", ">", [this] { abrir_capa("", true); }, {}, sem,
                     "A imagem atrás da lista quando este jogo está escolhido: os 10 nomes mais parecidos da lista de cenas da Libretro. "
                     "A escolha fica guardada para este jogo."});
        v.push_back({"Apagar fundo", "", [this] {
                       cenas_->apagar(menu_jogo_.sistema, menu_jogo_.caminho);
                       perto_.clear();
                       RLOG("Fundo apagado: %s.", menu_jogo_.nome.c_str());
                     }, {}, "", "Tira a cena deste jogo (a lista fica com o fundo do console). Para ter de novo, Escolher fundo."});
      }
    }
    return v;
  }
  void itens_capa_do_jogo(std::vector<ItemBarra>& v) {
    const std::string sem = capas::repositorio(menu_jogo_.sistema).empty() ? "Este console ainda não tem capas na Libretro." : "";
    if (capas_->do_dono(menu_jogo_.sistema, menu_jogo_.caminho)) {
      v.push_back({"Escolher capa", "", {}, {}, "A capa é a imagem que você pôs em capas/" + menu_jogo_.sistema + "/: troque o arquivo no cartão.", ""});
      return;
    }
    ItemBarra esc{"Escolher capa", ">", [this] { abrir_capa(""); }, {}, sem,
                  "Os 10 nomes mais parecidos da lista de capas da Libretro (baixada uma vez, com internet). A escolha fica guardada para este jogo."};
    v.push_back(esc);
    ItemBarra busca{"Buscar pelo nome", ">", [this] {
                      std::string t = capas::sem_etiquetas(menu_jogo_.nome);
                      if (p_.teclado("Nome do jogo (em inglês, como na Libretro)", false, t) && !t.empty()) abrir_capa(t);
                    }, {}, sem, "Digite o nome do jogo e escolha a capa entre os nomes parecidos."};
    v.push_back(busca);
    if (capas_->tem_capa(menu_jogo_.sistema, menu_jogo_.caminho))
      v.push_back({"Apagar capa", "", [this] {
                     capas_->apagar(menu_jogo_.sistema, menu_jogo_.caminho);
                     RLOG("Capa apagada: %s.", menu_jogo_.nome.c_str());
                   }, {}, "", "Tira a capa deste jogo (a lista mostra o quadro do console). Para ter de novo, Escolher capa."});
  }
  void abrir_capa(const std::string& busca, bool de_fundo = false) {
    capa_de_fundo_ = de_fundo;
    capa_busca_ = busca;
    capa_pronta_ = false;
    capa_nomes_.clear(), capa_erro_.clear();
    qual_capa().pedir_parecidos(menu_jogo_.sistema, menu_jogo_.caminho, busca);
    pagina_ = Pagina::Capa;
    barra_l_.ao_topo(de_fundo ? "Escolher fundo" : "Escolher capa");
  }
  capas::Capas& qual_capa() { return capa_de_fundo_ && cenas_ ? *cenas_ : *capas_; }
  std::vector<ItemBarra> itens_capa() {
    std::vector<ItemBarra> v;
    if (!capa_pronta_) capa_pronta_ = qual_capa().parecidos_prontos(capa_nomes_, capa_erro_);
    if (!capa_pronta_) {
      v.push_back({"Procurando nomes parecidos…", "", {}, {},
                   capa_de_fundo_ ? "Baixando a lista de cenas da Libretro (uma vez por console)." : "Baixando a lista de capas da Libretro (uma vez por console).", ""});
      return v;
    }
    for (const auto& n : capa_nomes_)
      v.push_back({n, "", [this, n] {
                     qual_capa().escolher(menu_jogo_.sistema, menu_jogo_.caminho, n);
                     RLOG("%s escolhida para %s: %s.", capa_de_fundo_ ? "Cena do fundo" : "Capa", menu_jogo_.nome.c_str(), n.c_str());
                     if (capa_de_fundo_) perto_.clear();
                     pagina_ = Pagina::Jogo;
                   }, {}, "", capa_de_fundo_ ? "Baixa esta cena e guarda a escolha para este jogo." : "Baixa esta capa e guarda a escolha para este jogo."});
    if (v.empty()) v.push_back({"Nenhum nome parecido", "", {}, {}, capa_erro_.empty() ? "A lista da Libretro não tem um nome parecido." : capa_erro_, ""});
    return v;
  }

  // ------------------------------------------------------------------ biblioteca (S3b)
  static std::string nome_curto(const std::string& caminho) { return nome_sem_extensao(caminho); }

  // A cada quadro: log da thread de fundo e, uma vez por segundo, a energia.
  void cuidar_fundo() {
    if (!fundo_) return;
    for (const auto& l : fundo_->pegar_log()) {
      size_t i = 0;  // os relatórios longos vêm em várias linhas
      for (size_t f = l.find('\n'); ; f = l.find('\n', i)) {
        RLOG("%s", l.substr(i, f == std::string::npos ? std::string::npos : f - i).c_str());
        if (f == std::string::npos) break;
        i = f + 1;
      }
    }
    const double t = agora_s();
    if (t - t_energia_ < 1.0) return;
    t_energia_ = t;
    energia_ = p_.energia();
    const bool ok = !cfg_.so_dock_ou_carregando || energia_.pc || energia_.dock || energia_.carregando;
    fundo_->definir_energia(ok, ok ? texto_energia(energia_)
                                   : "o Switch não está no dock nem carregando: " + texto_energia(energia_));
  }

  void barra(int x, int y, int l, double f, uint32_t c) {
    tela_.retangulo(x, y, l, 8, cor::Painel);
    const int cheio = static_cast<int>(std::clamp(f, 0.0, 1.0) * l);
    if (cheio > 0) tela_.retangulo(x, y, cheio, 8, c);
  }

  void botao(int& x, int y, const std::string& tecla, const std::string& nome, bool ativo) {
    const std::string t = tecla + " " + nome;
    const int l = tela_.medir_t(t) + 12;
    tela_.retangulo(x, y, l, 15, ativo ? cor::Destaque : cor::Painel);
    tela_.texto(x + 6, y + 4, t, ativo ? 0xFFFFFFFF : cor::Texto);
    x += l + 8;
  }

  void quadro_biblioteca() {
    if (!bib_lida_) {
      bib_ = listar_biblioteca(cfg_.raiz);
      bib_lida_ = true;
      bib_sel_ = std::min(bib_sel_, std::max(0, static_cast<int>(bib_.size()) - 1));
      RLOG("Biblioteca: %lu jogo(s).", static_cast<unsigned long>(bib_.size()));
    }
    const auto st = fundo_->situacao();
    if (st.terminados != bib_terminados_) {  // um trabalho terminou: relê a situação dos jogos
      bib_terminados_ = st.terminados;
      for (auto& i : bib_) i.lida = false;
    }
    const int n = static_cast<int>(bib_.size());
    if (teclas_.apertou(TB)) {
      biblioteca_ = false;
      lista_lida_ = false;
      return;
    }
    if (teclas_.apertou(TMais)) {
      sair_ = true;
      return;
    }
    if (n) {
      if (teclas_.repete(TBaixo)) bib_sel_ = (bib_sel_ + 1) % n;
      if (teclas_.repete(TCima)) bib_sel_ = (bib_sel_ + n - 1) % n;
      if (teclas_.repete(TDireita)) bib_sel_ = std::min(n - 1, bib_sel_ + 10);
      if (teclas_.repete(TEsquerda)) bib_sel_ = std::max(0, bib_sel_ - 10);
      if (teclas_.apertou(TA)) bib_[bib_sel_].marcado = !bib_[bib_sel_].marcado;
      if (teclas_.apertou(TY)) {
        const bool todos = std::all_of(bib_.begin(), bib_.end(), [](const ItemBiblioteca& i) { return i.marcado; });
        for (auto& i : bib_) i.marcado = !todos;
      }
      if (teclas_.apertou(TX)) {  // Pré-converter: os marcados (ou o selecionado, se nenhum)
        int k = 0;
        for (auto& i : bib_)
          if (i.marcado) {
            fundo_->pedir(i.caminho, TipoTrabalho::PreConverter);
            k++;
          }
        if (!k) {
          fundo_->pedir(bib_[bib_sel_].caminho, TipoTrabalho::PreConverter);
          k = 1;
        }
        bib_aviso_ = std::to_string(k) + " jogo(s) na fila do Pré-converter";
      }
      if (teclas_.apertou(TR)) {  // Otimizar jogos: todos os que têm tradutor (sem cache = nada a fazer)
        int k = 0;
        for (auto& i : bib_)
          if (const Sistema* s = sistema_por_id(i.sistema); s && s->nucleo) {
            fundo_->pedir(i.caminho, TipoTrabalho::Otimizar);
            k++;
          }
        bib_aviso_ = std::to_string(k) + " jogo(s) na fila do Otimizar";
      }
    }
    if (teclas_.apertou(TL)) fundo_->pausar_usuario(!fundo_->pausado_usuario());
    if (teclas_.apertou(TZR)) {
      fundo_->cancelar_fila();
      bib_aviso_ = "fila esvaziada (o trabalho atual termina)";
    }

    tela_cheia();
    tela_.texto(24, 12, "Biblioteca", cor::Texto, 2);
    const std::string en = texto_energia(energia_);
    tela_.texto(LarguraTela - 24 - tela_.medir_t(en), 18, en, cor::Apagado);
    int bx = 24;
    botao(bx, 34, "X", "Pré-converter", false);
    botao(bx, 34, "R", "Otimizar jogos", false);
    botao(bx, 34, "L", fundo_->pausado_usuario() ? "Continuar" : "Pausar", fundo_->pausado_usuario());
    tela_.retangulo(24, 54, LarguraTela - 48, 1, cor::Painel);
    const int linhas = 16, y0 = 60;   // Prompt V: acima das duas linhas de texto e das dicas
    if (!n) {
      int y = y0 + 10;
      for (auto& l : tela_.quebrar_l("Nenhum jogo em sdmc:/switch/rhemu/jogos/. Todo console que roda no "
                                   "RH-Emu tem pré-conversão; os outros aparecem na lista com o motivo de ainda não "
                                   "terem.", 560)) {
        tela_.texto(24, y, l, cor::Texto);
        y += 12;
      }
    } else {
      if (bib_sel_ < bib_topo_) bib_topo_ = bib_sel_;
      if (bib_sel_ >= bib_topo_ + linhas) bib_topo_ = bib_sel_ - linhas + 1;
      for (int i = bib_topo_; i < std::min(n, bib_topo_ + linhas); i++) {
        ItemBiblioteca& it = bib_[i];
        if (!it.lida) {
          it.situacao = situacao_cache(it.caminho, juntar(cfg_.raiz, "cache"));
          if (!it.situacao.sistema.empty()) it.sistema = it.situacao.sistema;
          it.lida = true;
        }
        const int y = y0 + (i - bib_topo_) * 14;
        const bool sel = i == bib_sel_;
        if (sel) tela_.retangulo(20, y - 3, LarguraTela - 40, 14, cor::Destaque);
        const uint32_t ct = sel ? 0xFFFFFFFF : cor::Texto;
        tela_.texto(28, y, it.marcado ? "[x]" : "[ ]", ct);
        std::string nome = it.nome;
        nome = cortar(nome, 30);
        tela_.texto(56, y, nome, ct);
        tela_.texto(304, y, sigla(it.sistema), sel ? 0xFFFFFFFF : cor::Apagado);
        // Barra do trabalho deste jogo (o que está rodando, na fila ou o último), senão a situação do cache.
        EstadoTrabalho e;
        bool fila = false, tem = false;
        TipoTrabalho tipo = TipoTrabalho::PreConverter;
        for (TipoTrabalho t : {TipoTrabalho::PreConverter, TipoTrabalho::Otimizar}) {
          EstadoTrabalho x;
          bool f = false;
          const bool achou = fundo_->estado_de(it.caminho, t, x, f);
          const bool este_atual = st.jogo == it.caminho && st.tipo == t;
          if ((achou || f) && (!tem || este_atual || f)) {
            e = x;
            fila = f;
            tem = true;
            tipo = t;
          }
        }
        const int xb = 344;
        if (tem && !(e.fase == EstadoTrabalho::NadaAFazer || e.fase == EstadoTrabalho::SemTradutor)) {
          const bool atual = st.jogo == it.caminho && st.tipo == tipo;
          const bool erro = e.fase == EstadoTrabalho::Erro;
          const uint32_t cb = erro ? cor::Erro : e.fase == EstadoTrabalho::Pronto ? cor::Ok
                              : atual && st.rodando                         ? cor::Destaque
                                                                            : cor::Aviso;
          barra(xb, y + 1, 110, e.fase == EstadoTrabalho::Percorrendo ? 0.02 : e.fracao(), cb);
          std::string rot = std::string(tipo == TipoTrabalho::PreConverter ? "pré " : "otim ");
          if (erro) rot += "erro";
          else if (e.fase == EstadoTrabalho::Pronto) rot += "pronto";
          else if (fila && !atual) rot += "na fila";
          else if (atual && !st.rodando) rot += "pausa";
          else if (e.fase == EstadoTrabalho::Percorrendo) rot += "lendo";
          else rot += std::to_string(static_cast<int>(e.fracao() * 100)) + "%";
          tela_.texto(xb + 116, y, rot, ct);
        } else {
          std::string t = tem ? e.texto : it.situacao.texto;
          t = cortar(t, 34);
          tela_.texto(xb, y, t, sel ? 0xFFFFFFFF : cor::Apagado);
        }
      }
    }
    // As dicas embaixo; acima delas o trabalho de agora (ou a pausa) e o texto inteiro do jogo selecionado.
    std::vector<visual::Dica> dd = {{"A", "marcar"}, {"Y", "marcar todos"}, {"ZR", "limpar a fila"}, {"B", "voltar"}, {"+", "sair"}};
    const float topo_dicas = visual::dicas(tela_, dd);
    std::string linha;
    uint32_t cl = cor::Apagado;
    if (st.ocupado && st.pausa.empty()) {
      linha = std::string(nome_tipo(st.tipo)) + ": " + nome_curto(st.jogo) + " — " + st.estado.texto;
      cl = cor::Ok;
    } else if (st.ocupado) {
      linha = "Em pausa: " + st.pausa;
      cl = cor::Aviso;
    } else {
      linha = bib_aviso_.empty() ? "Nada na fila. Tira as travadas da primeira vez; não aumenta o FPS." : bib_aviso_;  // D-184
    }
    if (st.na_fila) linha += " (+" + std::to_string(st.na_fila) + " na fila)";
    Tela::Letra le;
    le.tam = 10;
    le.linhas_max = 1;
    le.largura_max = Tela::kLogL - 2 * 24;
    const float lh = tela_.altura_linha(le.tam);
    tela_.escrever(24, topo_dicas - 4 - lh, linha, cl, le);
    if (n) {
      const ItemBiblioteca& it = bib_[bib_sel_];
      EstadoTrabalho e;
      bool f = false;
      std::string det = it.situacao.texto;
      if (fundo_->estado_de(it.caminho, TipoTrabalho::PreConverter, e, f) && !e.texto.empty()) det = e.texto;
      if (!it.situacao.nota.empty() && det == it.situacao.texto) det += ". " + it.situacao.nota;
      tela_.escrever(24, topo_dicas - 6 - 2 * lh, sigla(it.sistema) + " · " + det, cor::Apagado, le);
    }
    mostrar(false, tela_, true);
  }

  // ------------------------------------------------------------------ jogo
  bool abrir_jogo(const std::string& caminho, std::string& erro) {
    fechar_jogo();
    // O Pré-converter/Otimizar para e solta o cache antes do jogo abrir (o jogo usa o mesmo arquivo).
    if (fundo_) fundo_->pausar_para_jogo(true);
    if (nuvem_) nuvem_->jogando(true);   // daqui até o jogo fechar, nada de internet
    if (capas_) capas_->pausar(true);    // nem de capas (o jogo tem o processador e a rede)
    if (cenas_) cenas_->pausar(true), cenas_->soltar(), perto_.clear();   // e os fundos saem da memória (Prompt L)
    fundo_atual_ = {}, fundo_antes_ = {};
    const bool ok = abrir_jogo_(caminho, erro);
    if (!ok && capas_) capas_->pausar(false);
    if (!ok && cenas_) cenas_->pausar(false);
    if (!ok && fundo_) fundo_->pausar_para_jogo(false);
    if (!ok && nuvem_) nuvem_->jogando(false);
    return ok;
  }

  bool abrir_jogo_(const std::string& caminho, std::string& erro) {
    Pastas pastas;
    pastas.bios = juntar(cfg_.raiz, "bios");
    pastas.saves = juntar(cfg_.raiz, "saves");
    pastas.dados = juntar(cfg_.raiz, "dados");
    const std::string sistema = sistema_do_arquivo(caminho);
    const Sistema* sx = sistema_por_id(sistema);
    if (!sx) {
      erro = "extensão desconhecida (" + pastas_e_extensoes(true) + ")";
      return false;
    }
    if (!sx->nucleo) {  // S4: o jogo aparece, mas o console ainda não tem vídeo e som
      erro = std::string(sx->nome) + ": " + (sx->tradutor ? "a CPU já tem tradutor; falta o " : "falta o ") + sx->fase;
      return false;
    }
    // D-234 e D-377: no applet (aberto pelo Álbum) o Switch dá só uma parte da memória. O jogo abre sempre; se ela parecer
    // pouca, um aviso antes.
    if (const uint32_t precisa = memoria_console_mb(sistema); precisa && p_.modo_applet()) {
      const uint64_t livre = p_.memoria_livre();
      if (livre && livre < static_cast<uint64_t>(precisa + kFolgaMemoriaMb) << 20 && !aviso_memoria(*sx, livre >> 20, precisa)) {
        erro = "você escolheu voltar (memória do modo applet)";
        return false;
      }
    }
    armar_reserva();
    auto n = cfg_.nucleo_falso ? cfg_.nucleo_falso(sistema, erro) : abrir_nucleo(sistema, pastas, erro);
    if (!n) return false;
    if (sistema == "snes") n->definir_opcao("som_nativo", "1");   // D-539
    if (com_tradutor(sistema)) {
      if (!cfg_.cpu.empty()) n->definir_opcao("cpu", cfg_.cpu);
      if (comparar_) n->definir_opcao("comparar", "1");
      // S3: cache de tradução em <raiz>/cache/<jogo>/ e a thread de tradução no 3º núcleo.
      n->definir_opcao("cache", juntar(cfg_.raiz, "cache"));
      n->definir_opcao("cache_mb", std::to_string(cfg_.cache ? kCacheSemLimiteMb : 0));
    }
    std::string e4;
    const std::string jogo = nome_sem_extensao(caminho);
    aj_ = Ajustes();
    aj_.carregar(cfg_.raiz, sistema, jogo, e4);
    // Prompt O: as otimizações deste jogo valem desde o começo.
    ler_lista_do_cartao();
    codigo_ = otimizacoes::lista_de_fabrica().fala_de(sistema) || lista_cartao_.fala_de(sistema) ? leitor::codigo_do_jogo(caminho, sistema) : std::string();
    otimiza_dada_.clear();
    otimizar(*n, sistema);
    // D-372: a marca do último jogo na placa ainda está aqui? Então ele não fechou direito: este jogo passa para o processador.
    volta_da_placa_ = false;
    if (com_placa(sistema)) {
      if (marca_de(caminho) && desenho_3d() == "auto") {
        if (!aj_.gravar(Ajustes::Jogo, cfg_.raiz, sistema, jogo, "video3d", "processador", e4)) RLOG("ERRO ao gravar o ajuste video3d: %s", e4.c_str());
        volta_da_placa_ = true;
        RLOG_JA("Este jogo não fechou direito da última vez, com o 3D na placa de vídeo: agora ele abre com o processador. "
                "Para voltar à placa: menu do jogo, item \"Desenho 3D\".");
      }
      video3d_ = desenho_3d();
      n->definir_opcao("video3d", video3d_);
      n->definir_opcao("rede_imagem", "1");   // D-438 e D-568: só o PS2 e o PSP usam
      marcar_jogo(caminho);
      RLOG_JA("Abrindo %s (%s, 3D: %s)", caminho.c_str(), sx->nome, video3d_ == "auto" ? "placa de vídeo" : "processador");
    }
    bool abriu = false;
    try {
      // D-381: de um .zip ou .7z, o núcleo recebe o jogo que está dentro; saves, estados e ajustes usam o nome do pacote.
      leitor::pacote::andamento([this](const std::string& nome, uint64_t feito, uint64_t total) { return tela_abrindo(nome, feito, total); });
      // D-387: com mais de um disco (.m3u, .pbp ou "(Disc 1)", "(Disc 2)"...), todos entram na lista da barra.
      size_t qual = 0;
      const std::vector<std::string> discos = leitor::pacote::discos(caminho, qual, &erro);
      if (!discos.empty() && discos[qual] != caminho) RLOG("O jogo aberto: %s", discos[qual].c_str());
      if (discos.size() > 1) RLOG("Jogo de %lu discos; no leitor, o disco %lu.", static_cast<unsigned long>(discos.size()), static_cast<unsigned long>(qual + 1));
      n->definir_discos(discos, qual);
      if (!discos.empty()) preparar_patches(sistema, caminho, discos[qual]);
      abriu = !discos.empty() && n->carregar_jogo(discos[qual], erro);
    } catch (const std::bad_alloc&) {
      erro = kSemMemoria;
    }
    leitor::pacote::andamento({});
    if (!abriu) {
      n.reset();
      remendos::esquecer();
      memoria_acabou().exchange(false);
      return apagar_marca(), false;
    }
    nucleo_ = std::move(n);
    sistema_ = sistema;
    local_ = {cfg_.raiz, sistema, nome_sem_extensao(caminho)};
    caminho_jogo_ = caminho;
    depois_dos_patches();
    parada_.clear();
    if (com_tradutor(sistema) && cfg_.cache) limpar_cache();
    if (com_tradutor(sistema)) {
      RLOG("%s: CPU %s, modo de comparação %s", sigla(sistema).c_str(), cfg_.cpu.empty() ? "tradutor (padrão)" : cfg_.cpu.c_str(),
           comparar_ ? "LIGADO" : "desligado");
      // O cache já foi lido e instalado (antes da primeira tela): o status mostra quanto veio dele.
      std::string st = nucleo_->status();
      for (size_t i = st.find("Cache"); i != std::string::npos; i = st.find("Cache", i + 1)) {
        const size_t f = st.find('\n', i);
        RLOG("%s", st.substr(i, f == std::string::npos ? std::string::npos : f - i).c_str());
        if (f == std::string::npos) break;
        i = f;
      }
      if (const size_t a = st.find("Aviso do cache"); a != std::string::npos) {
        const size_t f = st.find('\n', a);
        RLOG("%s", st.substr(a, f == std::string::npos ? std::string::npos : f - a).c_str());
      }
    }
    std::string e2;
    if (com_placa(sistema)) RLOG_JA("Jogo aberto; começando o primeiro quadro.");
    save_ = SaveCartucho();
    if (!save_.carregar(*nucleo_, local_save_, e2)) RLOG("Aviso: save não lido: %s", e2.c_str());
    InfoAV av = nucleo_->av();
    saida_.configurar(av.taxa_audio, Ritmo::base(av.fps));
    ritmo_.pelo_som(cfg_.ritmo != "tela"), ritmo_.recomecar();
    t_som_ = 0, andou_ = 1;
    p_.medida_audio(true);
    RLOG("Som: o núcleo informou %s Hz a %s quadros por segundo; ritmo=%s%s.", num(av.taxa_audio, 1).c_str(), num(av.fps, 3).c_str(),
         cfg_.ritmo.c_str(), Ritmo::diferente(av.fps) ? " (o jogo anda na velocidade dele, não na da tela)" : "");
    aj_ = Ajustes();
    if (std::string e3; !aj_.carregar(cfg_.raiz, sistema, local_.jogo, e3)) RLOG("Aviso: ajustes não lidos: %s", e3.c_str());
    vale_ = 0;
    conseguida_ = 1, custo_ms_ = 0;
    atraso_.recomecar();
    aplicar_ajustes();
    if (ra_) {
      const std::string a_mao = ajuste("ra_jogo", "");
      // Com patch: o hash é o do jogo com patch (D-510) e a escolha à mão (que é do jogo sem patch) não vale.
      const bool pat = !patches_aplicados_.empty();
      ra_->abriu(*nucleo_, sistema, nucleo_->caminho_do_disco(), pat ? "" : a_mao.substr(0, a_mao.find(' ')), pat ? hash_patch_ : "", pat);
    }
    abrir_trapacas();
    volta_.abrir(sistema, cfg_.voltar_max_ms, [this] { return p_.memoria_livre(); });
    RLOG("Jogo: %s (núcleo %s %s, %ux%u, %s Hz, save %lu bytes)", caminho.c_str(), nucleo_->info().nome.c_str(),
         nucleo_->info().versao.c_str(), av.largura, av.altura, num(av.fps, 3).c_str(),
         static_cast<unsigned long>(nucleo_->memoria_save().size()));
    t_save_ = t_inicio_jogo_ = agora_s();
    lentos_jogo_ = 0, faltas_jogo_ = p_.faltas_audio(), applet_ = p_.modo_applet();  // D-185
    partida_ = Partida(), placa_janela_ = placa_ms_ = 0, placa_quadros_ = 0, placa_vista_ = false;  // D-236 e D-238
    quadros_jogo_ = 0;
    pausa_ = false;
    status_.clear();
    fps_.comecar(p_.modo());
    texto_fps_.clear();
    tela_suja_ = true;
    if (volta_da_placa_) avisar("Fechou com erro da última vez: 3D pelo processador (menu: Desenho 3D)", 8.0);
    return true;
  }

  // ------------------------------------------------------------------ a marca "jogo aberto" (D-372)
  // Um erro da placa de vídeo pode fechar o app sem passar por nada nosso. Enquanto um jogo desenha pela placa, a marca
  // fica no cartão; fechar direito a apaga. Se ela ficou, o mesmo jogo abre com o processador.
  static bool com_placa(const std::string& s) { return s == "psp" || s == "ps2" || s == "n64" || s == "nds" || s == "dc" || s == "saturn"; }
  std::string arquivo_marca() const { return juntar(cfg_.raiz, "cache/jogo-aberto.txt"); }
  bool marca_de(const std::string& caminho) const {
    std::vector<uint8_t> d;
    std::string e;
    return existe(arquivo_marca()) && ler_arquivo(arquivo_marca(), d, e) && std::string(d.begin(), d.end()) == caminho + "\n";
  }
  // O rhemu.ini manda (video3d=processador vale para todos); com "auto", o ajuste do jogo ou do console.
  std::string desenho_3d() const { return cfg_.video3d == "processador" || ajuste("video3d", "auto") == "processador" ? "processador" : "auto"; }
  void marcar_jogo(const std::string& caminho) {
    if (video3d_ != "auto") return apagar_marca();
    const std::string t = caminho + "\n";
    std::string e;
    criar_pastas(juntar(cfg_.raiz, "cache"));
    if (!gravar_atomico(arquivo_marca(), std::vector<uint8_t>(t.begin(), t.end()), e)) RLOG("Aviso: a marca \"jogo aberto\" não foi gravada: %s", e.c_str());
  }
  void apagar_marca() { std::remove(arquivo_marca().c_str()); }

  void gravar_save() {
    if (!nucleo_) return;
    std::string erro;
    if (!save_.gravar_se_mudou(*nucleo_, local_save_, erro)) RLOG("ERRO ao gravar o save: %s", erro.c_str());
  }

  void fechar_jogo() {
    if (!nucleo_) return;
    if (teste_ativo_) RLOG("%s INTERROMPIDO aos %s s (o jogo foi fechado).", nome_teste(), num(teste_s_, 0).c_str());
    teste_ativo_ = teste_fim_ = false;
    if (!pausa_) saida_.parar();
    parar_vibracao();
    gravar_save();
    guardar_onde_parou();
    if (ra_) ra_->fechou();   // antes do núcleo: elas olham a memória dele
    fechar_trapacas();
    folha_ = Folha::Nenhuma;
    volta_.fechar();
    fps_.resumo();
    if (std::string st = nucleo_->status(); !st.empty()) {
      while (!st.empty() && st.back() == '\n') st.pop_back();
      RLOG("Status final: %s", st.c_str());
    }
    RLOG("Jogo fechado depois de %ld quadros (%s s).", quadros_jogo_, num(agora_s() - t_inicio_jogo_, 1).c_str());
    anotar_jogado(local_.sistema, local_.jogo, agora_s() - t_inicio_jogo_);
    // D-185: o que o Rholow manda quando diz que está lento: quadros lentos, faltas de som e como o app foi aberto.
    RLOG("Neste jogo: %ld quadro(s) lento(s) (núcleo acima de 16,7 ms), %u falta(s) de som; aberto %s.", lentos_jogo_,
         p_.faltas_audio() - faltas_jogo_,
         applet_ ? "COMO APPLET (Álbum): menos memória e CPU, o jogo pode ficar lento" : "como aplicativo (forwarder ou título)");
    gravar_medidas();
    nucleo_.reset();
    remendos::esquecer();
    if (com_placa(sistema_)) apagar_marca();   // só depois de a placa largar tudo
    if (fundo_) fundo_->pausar_para_jogo(false);
    if (nuvem_) {
      nuvem_->jogando(false);
      nuvem_->depois_de_fechar(local_);   // os ajustes (e o save sem patch)
      if (local_save_.jogo != local_.jogo) nuvem_->depois_de_fechar(local_save_);   // o save e os estados com patch
    }
    pausa_ = false;
    auto_de_.clear();
  }

  // v0.4, Prompt 1 (D-236): uma linha por partida em <raiz>/medidas.txt (o que o Rholow manda ao Claude quando algo
  // está lento). Só números do jogo e do console: nada de conta, token ou dado do Google.
  void gravar_medidas() {
    const Partida& m = partida_;
    if (m.quadros <= 0) return;
    const std::string arq = juntar(cfg_.raiz, "medidas.txt");
    const bool novo = !existe(arq);
    std::FILE* f = std::fopen(arq.c_str(), "ab");
    if (!f) {
      RLOG("Aviso: não consegui gravar %s", arq.c_str());
      return;
    }
    if (novo)
      std::fputs("# RH-Emu: uma linha por partida, gravada ao fechar o jogo (o tempo na barra e sem o foco não conta).\n"
                 "data\tconsole\tjogo\taberto como\tmodo\tCPU real (MHz)\tFPS médio\tnúcleo médio (ms)\tnúcleo p99 (ms)\t"
                 "quadros acima de 16,7 ms\tfaltas de som\tespera da placa por quadro (ms)\n", f);
    const Sistema* sx = sistema_por_id(sistema_);
    const std::string modo = m.tv && m.portatil ? "portátil e TV" : m.tv ? p_.modo() == "PC" ? "PC" : "TV" : p_.modo() == "PC" ? "PC" : "portátil";
    const std::string linha = p_.data_hora() + "\t" + (sx ? sx->nome : sistema_) + "\t" + texto_u8(caminho_u8(caminho_jogo_).filename()) +
                              "\t" + (applet_ ? "applet" : "aplicativo") + "\t" + modo + "\t" + (m.cpu ? std::to_string(m.cpu) : "-") +
                              "\t" + (m.tempo_s > 0 ? num(static_cast<double>(m.quadros) / m.tempo_s, 1) : "-") + "\t" +
                              num(m.soma_ms / m.quadros, 2) + "\t" + num(m.p99(), 1) + "\t" + std::to_string(m.acima) + "\t" +
                              std::to_string(p_.faltas_audio() - faltas_jogo_) + "\t" + num(m.soma_placa_ms / m.quadros, 2) + "\n";
    std::fputs(linha.c_str(), f);
    std::fclose(f);
    RLOG("Medidas desta partida em medidas.txt.");
  }

  // "Continuar de onde parei": o estado do jogo ao fechar. Só depois de 10 s de jogo, para um jogo aberto por engano não
  // apagar o lugar de antes.
  void guardar_onde_parou() {
    if (quadros_jogo_ < 600 || !parada_.empty() || !nucleo_->parada().empty()) return;
    std::string erro;
    if (salvar_estado(*nucleo_, local_save_, SlotAuto, erro, anexo())) RLOG("Onde parou: guardado.");
    else RLOG("Onde parou: não guardado (%s).", erro.c_str());
  }

  void carregar(int slot) {
    std::string erro;
    const std::string nome = slot == SlotAuto ? "onde você parou" : "slot " + std::to_string(slot);
    std::vector<uint8_t> andamento;
    const size_t disco = nucleo_->disco_atual();
    const bool foi = carregar_estado(*nucleo_, local_save_, slot, erro, &andamento);
    if (ra_ && nucleo_->disco_atual() != disco) ra_->trocou_disco(nucleo_->caminho_do_disco());   // o estado era de outro disco
    if (foi) {
      if (ra_) ra_->progresso(andamento);
      saida_.recomecar();
      volta_.esquecer();
      avisar("Carregado: " + nome);
    } else {
      avisar("Não carregou (" + nome + "): " + erro);
    }
  }

  // O andamento das conquistas, para ir junto com o estado salvo.
  std::vector<uint8_t> anexo() const { return ra_ ? ra_->progresso() : std::vector<uint8_t>(); }

  void avisar(const std::string& texto, double segundos = 2.0) {
    aviso_ = cortar(texto, 76);
    aviso_ate_ = agora_s() + segundos;
    tela_suja_ = true;
    RLOG("%s", texto.c_str());
  }

  void quadro_jogo() {
    // O atalho do menu (de fábrica, − e + juntos) abre o menu; segurar − e + por 3 s abre sempre (Prompt U1, D-198).
    if (disparou(atalho_[AtalhoMenu]) || std::min(brutas_.quadros(TMais), brutas_.quadros(TMenos)) == kQuadrosMenuSeguro) {
      abrir_barra();
      return;  // a barra aparece no próximo quadro (as mesmas teclas não a fecham)
    }
    usar_atalhos();
    if (!nucleo_ || pausa_) return;
    Entrada e;
    // Os botões do console pelo que a pessoa ligou (D-195); no console com analógico, o analógico esquerdo não vale também
    // como direcional (a tabela de fábrica já diz isso).
    e.jogador[0].botoes = bc_.empty() ? teclas_para_botoes(teclas_agora_) : botoes_das_teclas(bc_, lig_[0], bruto_);
    p_.analogicos(e.jogador[0].analogico);
    // Prompt 4 (D-500): o segundo controle só chega ao console que lê dois; um terceiro nunca é lido.
    if (std::min(nucleo_->portas(), Core::kMaxPortas) > 1 && n_controles_ > 1) {
      e.jogador[1].botoes = bc_.empty() ? teclas_para_botoes(p_.teclas_de(1)) : botoes_das_teclas(bc_, lig_[1], bruto2_);
      p_.analogicos_de(1, e.jogador[1].analogico);
    }
    if (float x = 0, y = 0; p_.toque(x, y)) {   // o dedo, na imagem do jogo
      const video::Retangulo r = video::encaixar(1280, 720, proporcao_);
      const float dx = (x * 1280 - (float)r.x) / (float)r.l, dy = (y * 720 - (float)r.y) / (float)r.a;
      if (dx >= 0 && dx < 1 && dy >= 0 && dy < 1) e.jogador[0].toque[0] = (int16_t)(dx * 32767), e.jogador[0].toque[1] = (int16_t)(dy * 32767);
    }
    p_.entrada_jogo(e);
    nucleo_->definir_entrada(e);
    // S7: acima de 1× o núcleo roda várias vezes por quadro da tela, só o que couber em 3/4 dele pelo custo dos últimos: a
    // tela continua a 60 e o jogo não trava, mesmo quando o aparelho não alcança o pedido. O som segue o que foi alcançado.
    const bool acelera = vel_.fator() != 1 && !teste_ativo_;
    int n = acelera ? vel_.rodadas() : 1;
    const bool tudo = !(n > 1 && custo_ms_ > 0) || QuadroMs * 0.75 / custo_ms_ >= n;
    if (!tudo) n = std::max(1, static_cast<int>(QuadroMs * 0.75 / custo_ms_));
    double t0 = agora_s();
    // Prompt S (D-537 e D-538): o ajuste do som, uma vez por quadro da tela, e quantos quadros do console cabem neste.
    const double fps_jogo = nucleo_->av().fps, dt = t_som_ > 0 && t0 - t_som_ < 0.25 ? t0 - t_som_ : 1 / Ritmo::kTela;
    t_som_ = t0;
    n = ritmo_.quadros(fps_jogo, n, saida_.quadro(dt, acelera ? dt * Ritmo::kTela : andou_, ritmo_.divida(fps_jogo), !acelera && ritmo_.pode()) && !acelera);
    andou_ = Ritmo::andou(fps_jogo, n);
    const uint64_t placa0 = espera_placa_ns();   // D-238
    if (const bool tv = p_.modo() == "TV"; tv != tv_vista_) tv_vista_ = tv, otimizar(*nucleo_, sistema_);   // 2x só na TV (D-482)
    for (int i = 0; i < n && nucleo_->parada().empty(); i++) {
      saida_.pular_video = i + 1 < n;
      nucleo_->quadro_atrasado(saida_.pular_video || atraso_.atrasado());   // D-476: só o pulo automático olha
      try {
        trap_.quadro();   // Prompt 4 (D-505): as escritas na RAM antes de cada quadro
        nucleo_->rodar_quadro(saida_);
        if (ra_) ra_->quadro();
        volta_.quadro(*nucleo_);
      } catch (const std::bad_alloc&) {
        quadros_jogo_ = 0;   // o quadro ficou pela metade: o estado dele não serve para o "onde parei"
        fechar_sem_memoria();
        return;
      }
      quadros_jogo_++;
    }
    cuidar_memoria();
    if (!nucleo_) return;
    cuidar_vibracao();
    if (nucleo_->ficou_no_processador()) {   // D-438
      video3d_ = "processador";
      std::string e3;
      if (!aj_.gravar(Ajustes::Jogo, cfg_.raiz, sistema_, local_.jogo, "video3d", "processador", e3)) RLOG("ERRO ao gravar o ajuste video3d: %s", e3.c_str());
      apagar_marca();
      RLOG_JA("Desenho 3D deste jogo gravado: processador. Para voltar à placa: menu do jogo, item \"Desenho 3D\".");
    }
    double nucleo_ms = (agora_s() - t0) * 1000.0;
    atraso_.quadro(dt * 1000, nucleo_ms);
    if (n) {   // um jogo de 50 quadros por segundo não roda em 1 de cada 6 quadros da tela
      if (nucleo_ms / n > QuadroMs) lentos_jogo_++;
      const double placa_ms = static_cast<double>(espera_placa_ns() - placa0) / 1e6 / n;
      partida_.quadro(nucleo_ms / n, placa_ms, p_.modo() == "TV", agora_s());
      placa_janela_ += placa_ms, placa_quadros_++;
      if (placa_ms > 0) placa_vista_ = true;
      custo_ms_ = custo_ms_ > 0 ? std::max(nucleo_ms / n, custo_ms_ * 0.9 + nucleo_ms / n * 0.1) : nucleo_ms / n;
      ritmo_.custou(nucleo_ms / n);
    }
    // Rodou tudo o que foi pedido: a velocidade é a pedida, exata (o 1,5× alterna 1 e 2 quadros, e o tom tremia com eles).
    conseguida_ += ((tudo && acelera && !vel_.maximo() ? vel_.fator() : andou_) - conseguida_) / 16;
    saida_.velocidade(acelera ? conseguida_ : 1, acelera && !vel_.maximo() ? vel_.fator() : 1);
    saida_.mudo(acelera && vel_.mudo());
    if (teste_ativo_) {
      // Só o tempo entre dois quadros de jogo seguidos (no máximo 0,1 s): o menu de pausa não conta.
      const double t = agora_s();
      if (t_ultimo_quadro_ > 0) teste_s_ += std::min(0.1, t - t_ultimo_quadro_);
      t_ultimo_quadro_ = t;
    }
    if (std::string r = nucleo_->parada(); !r.empty()) {
      if (teste_ativo_) {
        RLOG("%s PAROU aos %s s: %s.", nome_teste(), num(teste_s_, 0).c_str(),
             nucleo_->tipo_parada() == Core::TipoParada::Diferenca ? "o modo de comparação achou uma diferença" : nucleo_->titulo_parada(quadros_jogo_).c_str());
        teste_ativo_ = false;
      }
      registrar_parada(r);
      return;
    }
    if (teste_ativo_ && teste_s_ >= dura_teste()) {
      terminar_teste();
      return;
    }

    // Por cima do jogo: FPS (se ligado) e avisos.
    double agora = agora_s();
    if (!aviso_.empty() && agora > aviso_ate_) {
      aviso_.clear();
      tela_suja_ = true;
    }
    if (tela_suja_) {
      tela_.limpar(cor::Transparente);
      // Prompt V (D-459): o FPS, o tempo do teste e os avisos em pílulas escuras, dentro da margem segura da TV.
      Tela::Letra le;
      le.tam = 10;
      le.linhas_max = 1;
      const float alto = 15, x0 = Tela::kMargemX + 2, y0 = Tela::kMargemY + 2;
      float fim_fps = x0;
      if (mostrar_fps_ && !texto_fps_.empty()) {
        le.largura_max = Tela::kLogL - 2 * x0 - 120;
        const float w = std::min(le.largura_max, tela_.medir(texto_fps_, le.tam)) + 12;
        tela_.arredondado(x0, y0, w, alto, alto / 2, 0xA0000000);
        tela_.escrever(x0 + 6, y0 + (alto - tela_.altura_linha(le.tam)) / 2, texto_fps_, cor::Texto, le);
        fim_fps = x0 + w + 6;
      }
      if (teste_ativo_) {
        const int falta = std::max(0, static_cast<int>(std::ceil(dura_teste() - teste_s_)));
        char b[64];
        std::snprintf(b, sizeof b, "%s: falta %d:%02d", medida_ ? "Medida" : "Teste", falta / 60, falta % 60);
        le.largura_max = std::max(40.0f, Tela::kLogL - x0 - fim_fps - 12);
        const float w = std::min(le.largura_max, tela_.medir(b, le.tam)) + 12, x = Tela::kLogL - x0 - w;
        tela_.arredondado(x, y0, w, alto, alto / 2, 0xA0000000);
        tela_.escrever(x + 6, y0 + (alto - tela_.altura_linha(le.tam)) / 2, b, cor::Destaque, le);
      }
      if (!aviso_.empty()) {
        Tela::Letra la;
        la.tam = 11;
        la.linhas_max = 2;
        la.alinhar = 1;
        la.largura_max = Tela::kLogL - 2 * x0 - 20;
        const auto ls = tela_.quebrar_l(aviso_, la.largura_max, la.tam);
        const float h = tela_.altura_linha(la.tam) * static_cast<float>(std::min<size_t>(2, std::max<size_t>(1, ls.size()))) + 8;
        const float w = std::min(la.largura_max, tela_.medir(aviso_, la.tam)) + 20;
        const float y = Tela::kLogA - Tela::kMargemY - 4 - h;
        tela_.arredondado((Tela::kLogL - w) / 2, y, w, h, std::min(h / 2, 9.0f), 0xC8000000);
        tela_.escrever(Tela::kLogL / 2, y + 4, aviso_, cor::Texto, la);
      }
    }
    mostrar(true, tela_, tela_suja_);
    tela_suja_ = false;

    std::string modo = p_.modo();
    if (fps_.quadro(nucleo_ms, modo)) {
      // D-186: o clock da CPU de verdade (lido uma vez por segundo), para conferir o overclock na tela.
      cpu_mhz_ = p_.cpu_mhz();
      if (cpu_mhz_) partida_.cpu = cpu_mhz_;
      placa_ms_ = placa_quadros_ ? placa_janela_ / placa_quadros_ : 0;
      placa_janela_ = 0, placa_quadros_ = 0;
      // D-238: a espera da placa de vídeo (dentro do tempo do núcleo), só nos jogos que usam a placa.
      texto_fps_ = num(fps_.fps(), 1) + " FPS · núcleo " + num(fps_.media_ms(), 1) + " ms" +
                   (placa_vista_ ? " (placa " + num(placa_ms_, 1) + " ms)" : "") + " · " + modo +
                   (cpu_mhz_ ? " · CPU " + std::to_string(cpu_mhz_) + " MHz" : "") + (applet_ ? " · applet" : "");
      if (acelera) texto_fps_ += " · " + nome_velocidade(vel_.fator()) + " (chegou a " + num(conseguida_, 1) + "×)";
      tela_suja_ = mostrar_fps_ || teste_ativo_;
      if (conta_segundos_ == 9 || conta_segundos_ % 60 == 59) {   // aos 10 s também: um jogo que fica sem imagem diz logo o motivo
        std::string st = nucleo_->status();
        if (!st.empty()) {
          while (!st.empty() && st.back() == '\n') st.pop_back();
          RLOG("Status (%s s de jogo): %s", num(agora - t_inicio_jogo_, 0).c_str(), st.c_str());
        }
      }
      if (++conta_segundos_ % 5 == 0) {
        // Prompt S (D-540): a fila entre o mínimo e o máximo dos 5 s, e o que o ajuste da taxa fez com o tom neles.
        const FilaSom::Medida som = p_.medida_audio(true);
        const auto [am, ax] = saida_.ajuste_usado();
        RLOG_LEVE("FPS %s | núcleo média %s ms%s, pior %s ms, %d quadro(s) acima de 16,7 ms | som: fila %d%% (de %d%% a %d%%), faltas %u, emendas %u, "
             "ajuste de %s a %s, núcleo a %s Hz, %u quadro(s) a mais | %s%s%s",
             num(fps_.fps(), 2).c_str(), num(fps_.media_ms(), 2).c_str(),
             placa_vista_ ? (" (placa " + num(placa_ms_, 2) + " ms)").c_str() : "", num(fps_.pior_ms(), 2).c_str(), fps_.acima(),
             static_cast<int>(p_.ocupacao_audio() * 100), static_cast<int>(som.min * 100), static_cast<int>(som.max * 100), som.faltas, som.emendas,
             num(am, 4).c_str(), num(ax, 4).c_str(), num(nucleo_->av().taxa_audio, 0).c_str(), ritmo_.a_mais(), modo.c_str(),
             cpu_mhz_ ? (" | CPU " + std::to_string(cpu_mhz_) + " MHz").c_str() : "", applet_ ? " | APPLET" : "");
      }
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

  // ------------------------------------------------------------------ o núcleo parou (diferença no modo de comparação, ou o jogo saiu: D-683)
  // Grava no log.txt e em comparacao-<jogo>.txt, mostra o relatório e espera a pessoa.
  void registrar_parada(const std::string& r) {
    parada_ = r;
    saida_.parar();
    const std::string arq = juntar(cfg_.raiz, "comparacao-" + local_.jogo + ".txt");
    std::string erro;
    const std::string titulo = nucleo_->titulo_parada(quadros_jogo_);
    const bool diferenca = nucleo_->tipo_parada() == Core::TipoParada::Diferenca;
    titulo_parada_ = diferenca ? "Diferença entre o tradutor e o interpretador" : nucleo_->titulo_parada(quadros_jogo_, true);
    std::string texto = titulo + "\nRH-Emu " + cfg_.versao + " — " + local_.jogo + ", quadro " + std::to_string(quadros_jogo_) +
                        " (" + num(agora_s() - t_inicio_jogo_, 1) + " s de jogo)\n\n" + r;
    if (std::string st = nucleo_->status(); !st.empty()) texto += "\n" + st;
    const std::vector<uint8_t> bytes(texto.begin(), texto.end());
    const bool gravou = gravar_atomico(arq, bytes, erro);
    RLOG("%s%s. Relatório%s %s", diferenca ? "COMPARAÇÃO: " : "", titulo.c_str(),
         gravou ? " gravado em" : " NÃO gravado em", arq.c_str());
    for (auto& l : Tela::quebrar(r, 200)) RLOG("  %s", l.c_str());
    registro().descarregar();  // D-182: o jogo parou; o relatório vai para o cartão já
    linhas_parada_.clear();
    std::string linha;
    for (char c : r) {
      if (c == '\n') {
        for (auto& q : tela_.quebrar_l(linha, 784)) linhas_parada_.push_back(q);
        linha.clear();
      } else {
        linha += c;
      }
    }
    if (!linha.empty()) linhas_parada_.push_back(linha);
    topo_parada_ = 0;
    tela_suja_ = true;
  }

  void quadro_parada() {
    saida_.silencio();
    const int linhas = 24, n = static_cast<int>(linhas_parada_.size());
    if (teclas_.repete(TBaixo)) topo_parada_ = std::min(std::max(0, n - linhas), topo_parada_ + 1);
    if (teclas_.repete(TCima)) topo_parada_ = std::max(0, topo_parada_ - 1);
    if (teclas_.repete(TDireita)) topo_parada_ = std::min(std::max(0, n - linhas), topo_parada_ + linhas);
    if (teclas_.repete(TEsquerda)) topo_parada_ = std::max(0, topo_parada_ - linhas);
    if (teclas_.apertou(TA)) {
      fechar_jogo();
      lista_lida_ = false;
      return;
    }
    if (teclas_.apertou(TMais)) {
      sair_ = true;
      return;
    }
    tela_.limpar(0xE0101418);
    tela_.texto(16, 10, titulo_parada_, cor::Erro, 2);
    tela_.texto(16, 34, "Relatório em sdmc:/switch/rhemu/comparacao-" + local_.jogo + ".txt e no log.txt",
                cor::Apagado);
    for (int i = 0; i < linhas && topo_parada_ + i < n; i++)
      tela_.texto(16, 52 + i * 11, linhas_parada_[topo_parada_ + i], cor::Texto);
    rodape("Cima/baixo: rolar   A: voltar à lista   +: sair");
    mostrar(true, tela_, true);
  }

  // ------------------------------------------------------------------ "Teste de 10 minutos"
  void comecar_teste(bool medida) {
    medida_ = medida;
    if (com_tradutor(sistema_) && comparar_ == medida) {
      comparar_ = !medida;
      nucleo_->definir_opcao("comparar", comparar_ ? "1" : "0");
    }
    faltas_antes_ = p_.faltas_audio();
    teste_ativo_ = true;
    teste_fim_ = false;
    teste_s_ = 0;
    t_ultimo_quadro_ = 0;
    fps_.zerar(p_.modo());  // o RESUMO do fim mede só o teste
    if (medida) {
      RLOG("MEDIDA DE 3 MINUTOS COMEÇOU (%s, %s s de jogo, sem comparação).", sigla(sistema_).c_str(), num(dura_teste(), 0).c_str());
      avisar("Medida de 3 minutos começou");
      return;
    }
    RLOG("TESTE DE 10 MINUTOS COMEÇOU (%s s de jogo, %s%s).", num(cfg_.segundos_teste, 0).c_str(),
         (com_tradutor(sistema_) ? sigla(sistema_) + " com o modo de comparação LIGADO" : sigla(sistema_) + ", só FPS e som").c_str(),
         cfg_.cpu.empty() ? "" : (", CPU " + cfg_.cpu).c_str());
    avisar("Teste de 10 minutos começou");
  }

  void terminar_teste() {
    teste_ativo_ = false;
    teste_fim_ = true;
    saida_.parar();
    if (medida_)
      RLOG("MEDIDA DE 3 MINUTOS TERMINOU: %s s de jogo; faltas de som: %u.", num(teste_s_, 0).c_str(), p_.faltas_audio() - faltas_antes_);
    else
      RLOG("TESTE DE 10 MINUTOS TERMINOU: %s s de jogo, %ld quadros desde que o jogo abriu%s.", num(teste_s_, 0).c_str(),
         quadros_jogo_, com_tradutor(sistema_) ? ", nenhuma diferença entre tradutor e interpretador" : "");
    fps_.resumo();
    std::string st = nucleo_->status();
    while (!st.empty() && st.back() == '\n') st.pop_back();
    if (!st.empty()) RLOG("Status final: %s", st.c_str());
    linhas_teste_.clear();
    linhas_teste_.push_back(num(teste_s_ / 60, 1) + " minutos de jogo.");
    if (com_tradutor(sistema_) && !medida_) linhas_teste_.push_back("Nenhuma diferença entre o tradutor e o interpretador.");
    if (fps_.fps() > 0) linhas_teste_.push_back("Último segundo: " + num(fps_.fps(), 1) + " FPS (" + p_.modo() + ").");
    linhas_teste_.push_back("");
    linhas_teste_.push_back("O Status final e o RESUMO foram gravados em sdmc:/switch/rhemu/log.txt.");
    linhas_teste_.push_back("Feche o RH-Emu com + antes de copiar o log.");
    tela_suja_ = true;
  }

  void quadro_teste_fim() {
    saida_.silencio();
    if (teclas_.apertou(TA)) {
      teste_fim_ = false;
      tela_suja_ = true;
      fps_.comecar(p_.modo());
      return;
    }
    if (teclas_.apertou(TMais)) {
      sair_ = true;
      return;
    }
    tela_.limpar(0xE0101418);
    tela_.texto(24, 24, std::string(nome_teste()) + (medida_ ? " terminada" : " terminou"), cor::Destaque, 2);
    int y = 64;
    for (auto& l : linhas_teste_) {
      for (auto& q : tela_.quebrar_l(l, 592)) {
        tela_.texto(24, y, q, cor::Texto);
        y += 12;
      }
    }
    rodape("A: continuar jogando   +: sair do RH-Emu");
    mostrar(true, tela_, true);
  }

  // ------------------------------------------------------------------ ajustes da barra (S7)
  static constexpr double kVelocidades[] = {1, 2, 3, 0};  // 0 = Máximo
  static constexpr double kVoltas[] = {1, 5, 10, 30, 60};
  static std::string nome_velocidade(double v) { return v == 0 ? "Máximo" : num(v, 0) + "×"; }

  std::string ajuste(const char* chave, const char* padrao) const {
    std::string v;
    return aj_.obter(chave, v) ? v : padrao;
  }
  // Grava a chave na camada escolhida em "Vale para" e passa a valer na hora.
  void ajustar(const std::string& chave, const std::string& valor) {
    const Ajustes::Camada c = camada_vale();
    if (chave == "velocidade") rapido_ = false;
    std::string erro;
    if (!aj_.gravar(c, cfg_.raiz, nucleo_ ? local_.sistema : "", nucleo_ ? local_.jogo : "", chave, valor, erro))
      RLOG("ERRO ao gravar o ajuste %s: %s", chave.c_str(), erro.c_str());
    RLOG("Ajuste %s = %s (%s).", chave.c_str(), valor.c_str(), !nucleo_ || vale_ == 2 ? "todos os jogos" : vale_ == 1 ? "este console" : "este jogo");
    aplicar_ajustes();
  }
  static bool console_3d(const std::string& s) { return s == "ps1" || s == "psp" || s == "ps2" || s == "n64" || s == "nds" || s == "dc" || s == "saturn"; }
  // O filtro pedido; o de fábrica é nítido no 2D e suave no 3D. A tela de portátil só nos portáteis: nos outros, a de fábrica.
  static bool portatil(const std::string& s) { return s == "gb" || s == "gbc" || s == "gba" || s == "nds"; }
  std::string filtro() const {
    const std::string fabrica = nucleo_ && console_3d(sistema_) ? "suave" : "nitido", f = ajuste("filtro", fabrica.c_str());
    return f == "lcd" && nucleo_ && !portatil(sistema_) ? fabrica : f;
  }
  // Prompt U1 (D-200): valor no arquivo, nome na tela e o filtro.
  struct NomeFiltro { const char* valor; const char* nome; Filtro f; const char* ajuda; };
  static constexpr NomeFiltro kFiltros[] = {
      {"sem", "Sem filtro", Filtro::Vizinho, "Sem filtro: cada pixel do jogo como ele é, sem suavizar nada (pode tremer em escala quebrada)."},
      {"nitido", "Nítido", Filtro::Nitido, "Nítido: pixels inteiros, com a borda suavizada. O de fábrica nos jogos 2D."},
      {"suave", "Suave", Filtro::Suave, "Suave: borrado leve. O de fábrica nos jogos 3D."},
      {"fsr", "FSR 1", Filtro::Fsr, "FSR 1: amplia com nitidez, bom nos jogos 3D."},
      {"linhas", "Linhas de TV", Filtro::Linhas, "Linhas de TV: as linhas escuras entre as linhas do jogo, como numa TV antiga."},
      {"tubo", "TV de tubo", Filtro::Tubo, "TV de tubo: tela curva, máscara de fósforo, linhas e o brilho que vaza."},
      {"tubo_leve", "TV de tubo leve", Filtro::TuboLeve, "TV de tubo leve: a máscara e as linhas, mais fracas e sem curvatura."},
      {"lcd", "Tela de portátil", Filtro::Lcd, "Tela de portátil: a grade entre os pixels, como no LCD do Game Boy, GBA e DS."},
  };
  static bool filtro_de_tv(const std::string& f) { return f == "linhas" || f == "tubo" || f == "tubo_leve" || f == "lcd"; }

  void ajustes_gerais() {
    aj_ = Ajustes();
    std::string e;
    if (!aj_.carregar(cfg_.raiz, "", "", e)) RLOG("Aviso: ajustes não lidos: %s", e.c_str());
    aplicar_ajustes();
  }
  // Ajustes do app, não do jogo: valem sempre para todos.
  void ajustar_geral(const char* chave, const std::string& valor) {
    std::string erro;
    if (!aj_.gravar(Ajustes::Geral, cfg_.raiz, "", "", chave, valor, erro)) RLOG("ERRO ao gravar o ajuste %s: %s", chave, erro.c_str());
    RLOG("Ajuste %s = %s.", chave, valor.c_str());
    aplicar_ajustes();
  }

  void aplicar_ajustes() {
    if (ra_) ra_->sem_envio(ajuste("ra_envio", "1") == "0");
    if (nuvem_) nuvem_->opcoes({true, ajuste("nuvem_estados", "0") == "1", ajuste("nuvem_ajustes", "1") == "1"});
    const std::string v = ajuste("velocidade", "1");
    const double f = v == "maximo" ? 0 : std::atof(v.c_str());
    vel_.definir(rapido_ ? 3 : v == "maximo" ? 0 : f >= 1 && f <= 8 ? f : 1);   // o atalho "Avanço rápido": 3×
    mostrar_fps_ = ajuste("mostrar_fps", "1") != "0";
    OpcoesVideo o;
    const std::string x = filtro(), nit = ajuste("nitidez", "media"), forca = ajuste("intensidade_tv", "media");
    for (const auto& k : kFiltros)
      if (x == k.valor) o.filtro = k.f;
    if (!p_.tem_filtro(o.filtro)) o.filtro = Filtro::Nitido;   // D-202: o OpenGL de reserva não tem o FSR 1
    o.nitidez = nit == "suave" ? 0 : nit == "alta" ? 2 : 1;
    o.intensidade = forca == "fraca" ? 0 : forca == "forte" ? 2 : 1;
    if (nucleo_) {
      otimizar(*nucleo_, sistema_);
      if (sistema_ == "nds") nucleo_->definir_opcao("telas", ajuste("telas", "altas"));
      // Prompt 4 (D-504): o Rumble Pak do N64 é escolha de cada jogo; o Puru Puru do Dreamcast vai encaixado quando a vibração está ligada.
      if (sistema_ == "n64") nucleo_->definir_opcao("acessorio", ajuste("acessorio_n64", "controller_pak"));
      if (sistema_ == "dc") nucleo_->definir_opcao("puru", fator_vibracao(ajuste("vibracao", cfg_.vibracao.c_str())) > 0 ? "1" : "0");
      if (com_placa(sistema_) && desenho_3d() != video3d_) {
        video3d_ = desenho_3d();
        marcar_jogo(caminho_jogo_);
        RLOG_JA("Desenho 3D: %s", video3d_ == "auto" ? "placa de vídeo" : "processador");
        nucleo_->definir_opcao("video3d", video3d_);
      }
      const InfoAV av = nucleo_->av();
      o.proporcao = av.proporcao > 0 ? av.proporcao : av.altura ? static_cast<float>(av.largura) / static_cast<float>(av.altura) : 4.0f / 3.0f;
    }
    if (ajuste("proporcao", "console") == "cheia") o.proporcao = 0;
    proporcao_ = o.proporcao;
    aplicar_controles();
    p_.definir_video(o);
    tela_suja_ = true;
  }

  // ---- otimizações (Prompt O, D-484 a D-487)
  // <raiz>/otimizacoes-jogos.txt: a lista por jogo do dono, por cima da que vem dentro do RH-Emu.
  void ler_lista_do_cartao() {
    lista_cartao_ = {};
    const std::string arq = juntar(cfg_.raiz, "otimizacoes-jogos.txt");
    std::vector<uint8_t> d;
    std::string e;
    if (!existe(arq)) return;
    if (!ler_arquivo(arq, d, e)) return RLOG("Aviso: otimizacoes-jogos.txt não lido: %s", e.c_str());
    std::vector<std::string> erros;
    lista_cartao_.ler(std::string(d.begin(), d.end()), &erros);
    for (size_t k = 0; k < std::min<size_t>(erros.size(), 10); k++) RLOG("otimizacoes-jogos.txt, %s", erros[k].c_str());
    RLOG("otimizacoes-jogos.txt: %lu jogos.", static_cast<unsigned long>(lista_cartao_.jogos()));
  }
  // O que o dono escolheu para a chave, da barra (jogo, console, todos) ou do rhemu.ini; "" = nada, segue o modo.
  std::string otimiza_do_dono(const std::string& chave) const {
    if (chave == "video_thread" && !cfg_.video_thread) return "0";
    std::string v;
    if (aj_.obter(chave, v)) return v == "modo" || v == "console" ? "" : v;
    const auto i = cfg_.otimiza.find(chave);
    return i == cfg_.otimiza.end() ? "" : i->second;
  }
  otimizacoes::Decisao otimiza_agora(const std::string& sistema, const std::string& codigo) {
    return otimizacoes::decidir(sistema, codigo, p_.modo() == "TV", [this](const std::string& k) { return otimiza_do_dono(k); }, &lista_cartao_);
  }
  // Só o que mudou vai para o núcleo.
  void otimizar(Core& n, const std::string& sistema) {
    const auto d = otimiza_agora(sistema, codigo_);
    bool mudou = false;
    for (const auto& v : d.valores) {
      auto& dada = otimiza_dada_[v.chave];
      if (dada == v.valor) continue;
      dada = v.valor, mudou = true;
      n.definir_opcao(v.chave, v.valor);
    }
    if (mudou) RLOG("Otimizações%s: %s.", codigo_.empty() ? "" : (" (" + codigo_ + ")").c_str(), d.texto().c_str());
  }
  ItemBarra item_otimizacoes() {
    const auto d = otimiza_agora(nucleo_ ? sistema_ : "", codigo_);
    return {"Otimizações", nucleo_ || d.modo_do_dono ? std::string(otimizacoes::nome(d.modo)) + " >" : ">", [this] { pagina_ = Pagina::Otimizar; }, {}, "",
            "Modo de velocidade, pulo de quadros e outros atalhos para os jogos pesados."};
  }
  std::vector<ItemBarra> itens_otimizar() {
    std::vector<ItemBarra> v;
    const std::string s = nucleo_ ? sistema_ : "";
    const auto d = otimiza_agora(s, nucleo_ ? codigo_ : "");
    if (nucleo_)
      v.push_back({"Vale para", kNomesVale[vale_], {}, [this](int x) { vale_ = (vale_ + x + 3) % 3; }, "",
                   "Escolha antes de mudar. O ajuste do jogo vence o do console, e o do console vence o de todos."});
    const std::string fabrica = nucleo_ ? std::string("Do console (") + otimizacoes::nome(otimizacoes::modo_de_fabrica(s)) + ")" : "De cada console";
    v.push_back(escolha("Modo de velocidade", otimizacoes::kModo, d.modo_do_dono ? d.modo == otimizacoes::Exato ? "exato" : d.modo == otimizacoes::Rapido ? "rapido" : "equilibrado" : "console",
                        {{"console", fabrica}, {"exato", "Exato"}, {"equilibrado", "Equilibrado"}, {"rapido", "Rápido"}},
                        d.modo_do_dono && d.modo == otimizacoes::Rapido ? "Tudo o que acelera. Alguns jogos podem ficar com defeitos na imagem, falhar ou travar: se isso acontecer, volte ao Equilibrado."
                        : d.modo_do_dono && d.modo == otimizacoes::Exato ? "Nada é pulado: a imagem e o tempo mais fiéis. É o mais pesado."
                        : d.modo_do_dono ? "Pula quadros só quando o Switch não dá conta, e o que quase não tem risco."
                        : "De fábrica: Exato nos consoles 2D e Equilibrado nos 3D."));
    for (const auto& i : otimizacoes::itens()) {
      if (!otimizacoes::tem(i, s)) continue;
      const otimizacoes::Valor* ja = nullptr;
      for (const auto& x : d.valores) if (x.chave == i.chave) ja = &x;
      const auto nome = [&](const std::string& valor) { for (const auto& o : i.opcoes) if (valor == o.valor) return std::string(o.nome); return valor; };
      const std::string dono = otimiza_do_dono(i.chave);
      std::vector<std::pair<std::string, std::string>> op = {
          {"modo", !nucleo_ || !ja ? "Do modo" : ja->de == otimizacoes::De::DaLista ? "Deste jogo (" + nome(ja->valor) + ")"
                   : ja->de == otimizacoes::De::DoModo ? "Do modo (" + nome(ja->valor) + ")" : "Do modo"}};
      for (const auto& o : i.opcoes) if (otimizacoes::tem(i, s, o.valor)) op.push_back({o.valor, o.nome});
      ItemBarra it = escolha(i.nome, i.chave, otimizacoes::tem(i, s, dono) ? dono : "modo", op, i.ajuda);
      if (std::string(i.chave) == "video_thread" && !cfg_.video_thread) it.desligado = "O rhemu.ini está com video_thread=0, que vale para todos os jogos.";
      if (std::string(i.chave) == "resolucao" && dono == "2" && p_.modo() != "TV") it.ajuda = "No portátil fica em 1x: o 2x só vale na TV, e pesa bem mais.";
      v.push_back(it);
    }
    v.push_back({"Voltar ao padrão", "", [this] {
                   std::string erro;
                   const auto daqui = [](const std::string& k) { return k == otimizacoes::kModo || otimizacoes::item(k); };
                   if (!aj_.apagar(camada_vale(), cfg_.raiz, nucleo_ ? local_.sistema : "", nucleo_ ? local_.jogo : "", daqui, erro))
                     RLOG("ERRO ao voltar as otimizações ao padrão: %s", erro.c_str());
                   RLOG("Otimizações: voltar ao padrão (%s).", nucleo_ ? kNomesVale[vale_] : "Todos");
                   aplicar_ajustes();
                 }, {}, "", std::string("Apaga só as escolhas desta página em \"") + (nucleo_ ? kNomesVale[vale_] : "Todos") + "\"."});
    return v;
  }

  // Um item que anda numa lista de (valor gravado, nome na tela).
  ItemBarra escolha(const std::string& texto, const char* chave, const std::string& agora,
                    std::vector<std::pair<std::string, std::string>> opcoes, const std::string& ajuda) {
    size_t k = 0;
    for (size_t i = 0; i < opcoes.size(); i++)
      if (opcoes[i].first == agora) k = i;
    ItemBarra it;
    it.texto = texto;
    it.valor = opcoes[k].second;
    it.ajuda = ajuda;
    it.mudar = [this, chave, k, opcoes](int d) {
      ajustar(chave, opcoes[(k + opcoes.size() + static_cast<size_t>(d + static_cast<int>(opcoes.size()))) % opcoes.size()].first);
    };
    return it;
  }

  // ------------------------------------------------------------------ barra lateral por cima do jogo (S7)
  void abrir_barra() {
    parar_vibracao();  // Prompt 4 (D-503): na barra, nada vibra
    if (nucleo_) {
      saida_.parar();  // o som desce até zero em 10 ms: sem estalo
      gravar_save();
    } else {
      ajustes_gerais();
    }
    pausa_ = true;
    if (nucleo_ && nucleo_->discos() > 1) disco_sel_ = (nucleo_->disco_atual() + 1) % nucleo_->discos();   // o que mais se quer: o próximo
    pagina_ = Pagina::Principal;
    barra_l_.ao_topo("RH-Emu");
    barra_l_.ao_topo("Ajustes");
    tela_suja_ = true;
  }
  void trocar_disco(size_t n) {
    std::string erro;
    bool foi = false;
    try {
      leitor::pacote::andamento([this](const std::string& nome, uint64_t feito, uint64_t total) { return tela_abrindo(nome, feito, total); });
      foi = nucleo_->trocar_disco(n, erro);
    } catch (const std::bad_alloc&) {
      erro = kSemMemoria;
    }
    leitor::pacote::andamento({});
    if (!foi) {
      RLOG("ERRO ao trocar para o disco %lu: %s", static_cast<unsigned long>(n + 1), erro.c_str());
      return avisar("Não trocou o disco: " + erro);
    }
    volta_.esquecer();   // as fotos de antes são com o outro disco
    if (ra_) ra_->trocou_disco(nucleo_->caminho_do_disco());
    RLOG("Disco %lu de %lu no leitor; a tampa fecha em %s s.", static_cast<unsigned long>(n + 1), static_cast<unsigned long>(nucleo_->discos()),
         num(Core::kQuadrosTampa / nucleo_->av().fps, 0).c_str());
    avisar("Disco " + std::to_string(n + 1) + " no leitor");
  }
  void fechar_barra() {
    esquecer_entrar();   // Prompt R (D-648): o erro do login e os campos ficam até a barra fechar
    pausa_ = false;
    tela_suja_ = true;
    fps_.comecar(p_.modo());  // o tempo parado na barra não conta no FPS
    t_ultimo_quadro_ = 0;     // nem no teste de 10 minutos
    partida_.t_ant = 0;       // nem no medidas.txt
    custo_ms_ = 0;
  }

  void itens_de_ajuste(std::vector<ItemBarra>& v) {
    v.push_back(escolha("Velocidade", "velocidade", vel_.maximo() ? "maximo" : num(vel_.fator(), 0),
                        {{"1", "1×"}, {"2", "2×"}, {"3", "3×"}, {"maximo", "Máximo"}},
                        "O som acompanha a velocidade; no Máximo ele fica mudo."));
    {   // Prompt U1 (D-200 a D-203): o jogo atrás já mostra o filtro escolhido (a barra deixa de escurecer o jogo neste item).
      std::vector<std::pair<std::string, std::string>> op;
      std::string ajuda;
      const std::string f = filtro();
      for (const auto& k : kFiltros) {
        if (std::string(k.valor) == "lcd" && nucleo_ && !portatil(sistema_)) continue;
        op.push_back({k.valor, k.nome});
        if (f == k.valor) {
          ajuda = k.ajuda;
          if (!p_.tem_filtro(k.f)) ajuda = std::string("Este vídeo (OpenGL, o de reserva) não tem o ") + k.nome + ": a tela usa o Nítido.";
        }
      }
      if (!nucleo_) ajuda += " A tela de portátil só vale no GB, GBC, GBA e DS.";
      v.push_back(escolha("Filtro da tela", "filtro", f, op, ajuda));
      ItemBarra forca = escolha("Intensidade do filtro", "intensidade_tv", ajuste("intensidade_tv", "media"),
                                {{"fraca", "Fraca"}, {"media", "Média"}, {"forte", "Forte"}}, "As linhas, a máscara, a curva e a grade: fraca, média ou forte.");
      if (!filtro_de_tv(f)) forca.desligado = "Só vale com as linhas de TV, a TV de tubo e a tela de portátil.";
      v.push_back(forca);
    }
    ItemBarra nit = escolha("Nitidez do FSR", "nitidez", ajuste("nitidez", "media"), {{"suave", "Suave"}, {"media", "Média"}, {"alta", "Alta"}}, "");
    if (filtro() != "fsr") nit.desligado = "Só vale com o filtro FSR 1.";
    v.push_back(nit);
    v.push_back({"Filtro: voltar ao padrão", "", [this] {
                   std::string erro;
                   const auto do_filtro = [](const std::string& k) { return k == "filtro" || k == "intensidade_tv" || k == "nitidez"; };
                   if (!aj_.apagar(camada_vale(), cfg_.raiz, nucleo_ ? local_.sistema : "", nucleo_ ? local_.jogo : "", do_filtro, erro))
                     RLOG("ERRO ao voltar o filtro ao padrão: %s", erro.c_str());
                   RLOG("Filtro: voltar ao padrão (%s).", nucleo_ ? kNomesVale[vale_] : "Todos");
                   aplicar_ajustes();
                 }, {}, "", std::string("Apaga o filtro, a intensidade e a nitidez do FSR de \"") + (nucleo_ ? kNomesVale[vale_] : "Todos") +
                 "\" (escolha em \"Os ajustes valem para\")."});
    v.push_back(escolha("Proporção", "proporcao", ajuste("proporcao", "console"), {{"console", "Do console"}, {"cheia", "Tela cheia"}}, ""));
    if (nucleo_ && sistema_ == "nds")
      v.push_back(escolha("Telas do DS", "telas", ajuste("telas", "altas"), {{"altas", "Uma sobre a outra"}, {"lado", "Lado a lado"}},
                          "Lado a lado, cada tela fica maior. A caneta é o dedo na tela, ou o analógico direito com ZR."));
    if (nucleo_ && com_placa(sistema_)) {
      ItemBarra d3 = escolha("Desenho 3D", "video3d", desenho_3d(), {{"auto", "Placa de vídeo"}, {"processador", "Processador"}},
                             "A placa é bem mais rápida. O processador serve para quando a imagem sai errada ou o jogo fecha.");
      if (cfg_.video3d == "processador") d3.desligado = "O rhemu.ini está com video3d=processador, que vale para todos os jogos.";
      v.push_back(d3);
    }
    v.push_back(escolha("Mostrar FPS", "mostrar_fps", mostrar_fps_ ? "1" : "0", {{"0", "Não"}, {"1", "Sim"}}, ""));
  }

  std::vector<ItemBarra> itens_principal() {
    std::vector<ItemBarra> v;
    if (!nucleo_) {
      itens_de_ajuste(v);
      for (auto& i : v)
        if (i.ajuda.empty()) i.ajuda = "Vale para todos os jogos que não têm um ajuste próprio.";
      v.push_back(item_otimizacoes());
      v.push_back(item_controles());
      v.push_back(item_conquistas());
      v.push_back(item_nuvem());
      // D-184: o Pré-converter também no menu lateral (antes só pelo X da lista, que pouca gente achava).
      ItemBarra pre{"Pré-converter jogos", ">", [this] {
                      fechar_barra();
                      biblioteca_ = true;
                      bib_lida_ = false;
                      RLOG("Biblioteca aberta pelo menu lateral.");
                    }, {}, "", kTextoPreconverter};
      if (!fundo_) pre.desligado = "O Pré-converter não está disponível nesta plataforma.";
      v.push_back(pre);
      v.push_back({"Teste de velocidade", ">", [this] {
                     fechar_barra();
                     comecar_velocidade();
                   }, {}, "", kTextoVelocidade});
      // Prompt V (D-462): as capas de todos os jogos da lista, também as que não acharam antes.
      v.push_back({"Baixar capas de todos", "", [this] {
                     std::vector<std::pair<std::string, std::string>> js;
                     for (const auto& j : jogos_) js.push_back({j.sistema, j.caminho});
                     if (capas_) capas_->baixar_todos(js);
                     if (cenas_) cenas_->baixar_todos(js);   // Prompt L: as cenas do fundo também
                     RLOG("Capas: baixar de todos (%lu jogo(s)).", static_cast<unsigned long>(js.size()));
                     fechar_barra();
                   }, {}, capas_ ? "" : "Sem capas nesta plataforma.",
                   "Procura com internet as capas dos jogos que ainda não têm, uma por vez, sem travar a lista. Capas suas: "
                   "ponha a imagem em capas/<console>/ com o nome do arquivo do jogo."});
      v.push_back({"Teste de som", ">", [this] {
                     fechar_barra();
                     comecar_som();
                   }, {}, "", kTextoSom});
      return v;
    }
    const auto mudar_slot = [this](int d) { slot_ = (slot_ - 1 + d + TotalSlots) % TotalSlots + 1; };
    const std::string slot = "slot " + std::to_string(slot_);
    v.push_back({"Continuar", "", [this] { fechar_barra(); }, {}, "", ""});
    v.push_back({"Salvar estado", slot, [this] {
                   std::string erro;
                   if (salvar_estado(*nucleo_, local_save_, slot_, erro, anexo())) avisar("Estado salvo no slot " + std::to_string(slot_));
                   else avisar("Não salvou o estado: " + erro);
                   fechar_barra();
                 }, mudar_slot, "", "Esquerda e direita escolhem o slot."});
    ItemBarra car{"Carregar estado", slot, [this] { carregar(slot_); fechar_barra(); }, mudar_slot, "", "Esquerda e direita escolhem o slot."};
    if (!existe(caminho_estado(local_save_, slot_))) {   // vazio, ainda dá para trocar de slot: só o A fica sem efeito
      const std::string vazio = "O slot " + std::to_string(slot_) + " está vazio.";
      car.acao = [this, vazio] { avisar(vazio); }, car.ajuda = vazio;
    }
    v.push_back(car);
    if (const size_t n = nucleo_->discos(); n > 1) {   // D-387
      const size_t ja = nucleo_->disco_atual();
      disco_sel_ = std::min(disco_sel_, n - 1);
      const bool mesmo = disco_sel_ == ja;
      v.push_back({"Trocar disco", "disco " + std::to_string(disco_sel_ + 1) + " de " + std::to_string(n), [this] { trocar_disco(disco_sel_); fechar_barra(); },
                   [this, n](int d) { disco_sel_ = (disco_sel_ + n + static_cast<size_t>(d + static_cast<int>(n))) % n; }, "",
                   "No leitor está o disco " + std::to_string(ja + 1) + ". Esquerda e direita escolhem; A " +
                       (mesmo ? "abre e fecha a tampa com o mesmo disco." : "abre a tampa, põe o disco e fecha, como no console.")});
    }
    if (existe(caminho_estado(local_save_, SlotAuto)))
      v.push_back({"Continuar de onde parei", "", [this] { carregar(SlotAuto); fechar_barra(); }, {}, "", "Volta para onde o jogo estava quando você o fechou da última vez."});
    const double pode = volta_.segundos();
    ItemBarra tempo{"Voltar no tempo", num(kVoltas[volta_sel_], 0) + " s", [this] {
                      double s = 0;
                      if (volta_.voltar(*nucleo_, kVoltas[volta_sel_], s)) {
                        saida_.recomecar();
                        if (ra_) ra_->progresso({});   // as contagens recomeçam: a foto não as tem
                        avisar("Voltou " + num(s, 1) + " s");
                      } else {
                        avisar("Não deu para voltar no tempo");
                      }
                      fechar_barra();
                    }, [this](int d) { volta_sel_ = (volta_sel_ + d + 5) % 5; }, "", "Dá para voltar até " + num(pode, 0) + " s agora (no máximo 60). Neste jogo, uma foto a cada " + num(volta_.entre_fotos(), 0) + " s."};
    if (!volta_.motivo().empty()) tempo.desligado = volta_.motivo() + ".";
    else if (pode < 1) tempo.desligado = "Ainda não há o que voltar: jogue alguns segundos.";
    v.push_back(tempo);
    itens_de_ajuste(v);
    v.push_back({"Os ajustes valem para", kNomesVale[vale_], {}, [this](int d) { vale_ = (vale_ + d + 3) % 3; }, "",
                 "Escolha antes de mudar velocidade, filtro e os outros ajustes acima."});
    v.push_back(item_otimizacoes());
    v.push_back(item_controles());
    if (cfg_.trapacas) v.push_back(item_trapacas());
    if (cfg_.patches) v.push_back(item_patches());
    v.push_back(item_conquistas());
    v.push_back(item_nuvem());
    v.push_back({"Medir", ">", [this] { pagina_ = Pagina::Medir; }, {}, "", "FPS e som por 3 minutos, ou o teste de 10 minutos."});
    v.push_back({"Reiniciar o jogo", "", [this] {
                   nucleo_->reiniciar();
                   if (ra_) ra_->reiniciou();
                   volta_.esquecer();
                   avisar("Jogo reiniciado");
                   fechar_barra();
                 }, {}, "", ""});
    v.push_back({"Voltar à biblioteca", "", [this] { fechar_jogo(); lista_lida_ = false; }, {}, "", "Guarda onde você parou e fecha o jogo."});
    v.push_back({"Sair do RH-Emu", "", [this] { sair_ = true; }, {}, "", ""});
    return v;
  }

  // ------------------------------------------------------------------ trapaças (Prompt 4, D-505 a D-507)
  MotorTrapacas trap_;
  std::vector<Trapaca> traps_;
  std::map<unsigned, std::string> traps_recusa_;   // o código que não foi aceito e por quê
  std::string traps_msg_;
  bool trapaca_na_partida_ = false;                // uma trapaça foi ligada nesta partida: as conquistas não são enviadas
  std::future<std::string> baixando_cht_;

  std::string arquivo_trapacas() const { return juntar(cfg_.raiz, "cheats/" + local_.sistema + "/" + local_.jogo + ".cht"); }
  void ler_trapacas() {
    traps_.clear(), traps_recusa_.clear();
    if (!existe(arquivo_trapacas())) return;
    std::vector<uint8_t> d;
    std::string e;
    if (!ler_arquivo(arquivo_trapacas(), d, e) || !ler_cht(std::string(d.begin(), d.end()), traps_, e)) {
      traps_.clear();
      traps_msg_ = "O arquivo de trapaças não abriu: " + e;
      RLOG("Trapaças: %s", traps_msg_.c_str());
      return;
    }
    for (Trapaca& t : traps_) t.ligada = false;   // de fábrica tudo desligado: o "enable" do arquivo não vale
    RLOG("Trapaças: %lu em %s.", static_cast<unsigned long>(traps_.size()), arquivo_trapacas().c_str());
  }
  std::vector<unsigned> trapacas_escolhidas() const {
    std::vector<unsigned> v;
    const std::string t = ajuste("trapacas_ligadas", "");
    for (size_t i = 0; i < t.size();) {
      const size_t f = std::min(t.find(',', i), t.size());
      if (f > i) v.push_back(static_cast<unsigned>(std::strtoul(t.substr(i, f - i).c_str(), nullptr, 10)));
      i = f + 1;
    }
    return v;
  }
  void guardar_trapacas() {
    std::string v, e;
    for (size_t i = 0; i < traps_.size(); i++)
      if (traps_[i].ligada) v += (v.empty() ? "" : ",") + std::to_string(i);
    if (!aj_.gravar(Ajustes::Jogo, cfg_.raiz, local_.sistema, local_.jogo, "trapacas_ligadas", v, e)) RLOG("ERRO ao gravar as trapaças ligadas: %s", e.c_str());
  }
  // Liga ou desliga; o código recusado fica marcado ("Não aceito") e o jogo segue.
  bool ligar_trapaca(unsigned i, bool sim) {
    if (i >= traps_.size()) return false;
    if (!sim) {
      trap_.desligar(i);
      traps_[i].ligada = false;
      RLOG("Trapaça desligada: %s", traps_[i].descricao.c_str());
      return true;
    }
    std::string e;
    if (!trap_.ligar(i, traps_[i].codigo, e)) {
      traps_recusa_[i] = e, traps_[i].ligada = false;
      RLOG("Trapaça não aceita (%s): %s", traps_[i].descricao.c_str(), e.c_str());
      return false;
    }
    traps_recusa_.erase(i), traps_[i].ligada = true;
    RLOG("Trapaça ligada: %s", traps_[i].descricao.c_str());
    if (!trapaca_na_partida_) {
      trapaca_na_partida_ = true;
      if (ra_) ra_->sem_envio_nesta_partida();
      RLOG("Trapaça ligada: as conquistas desta partida não são enviadas.");
    }
    return true;
  }
  void abrir_trapacas() {   // depois das conquistas: elas precisam saber do jogo para parar o envio
    trap_.comecar(nucleo_.get(), local_.sistema);
    trapaca_na_partida_ = false, traps_msg_.clear();
    ler_trapacas();
    if (!cfg_.trapacas) return;
    size_t recusadas = 0;
    for (const unsigned i : trapacas_escolhidas())
      if (i < traps_.size() && !ligar_trapaca(i, true)) recusadas++;
    if (trapaca_na_partida_) avisar("Trapaça ligada: as conquistas desta partida não são enviadas", 5);
    else if (recusadas) avisar("Uma trapaça guardada não foi aceita: o jogo segue sem ela", 5);
  }
  void fechar_trapacas() {
    if (baixando_cht_.valid()) baixando_cht_.wait(), baixando_cht_ = {};   // o arquivo é deste jogo: termina antes de fechar
    trap_.esquecer();
    trap_.comecar(nullptr, "");
    traps_.clear(), traps_recusa_.clear();
  }
  void baixar_trapacas() {
    if (baixando_cht_.valid()) return;
    const std::string repo = capas::repositorio(local_.sistema);
    std::shared_ptr<rede::Http> h = p_.criar_http(agente() + " trapacas");
    if (repo.empty()) return void(traps_msg_ = "A Libretro não tem trapaças deste console.");
    if (!h) return void(traps_msg_ = "Sem internet.");
    traps_msg_ = "Baixando as trapaças deste jogo...";
    RLOG("Trapaças: baixando %s / %s.", repo.c_str(), local_.jogo.c_str());
    baixando_cht_ = std::async(std::launch::async, [h, repo, nome = local_.jogo, destino = arquivo_trapacas()] { return baixar_cht(*h, repo, nome, destino); });
  }
  void cuidar_baixando_cht() {
    if (!baixando_cht_.valid() || baixando_cht_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const std::string r = baixando_cht_.get();
    if (!r.empty()) {
      traps_msg_ = r;
      RLOG("Trapaças: não baixou: %s", r.c_str());
      return;
    }
    trap_.esquecer();
    ler_trapacas();
    for (const unsigned i : trapacas_escolhidas())
      if (i < traps_.size()) ligar_trapaca(i, true);
    traps_msg_ = "Baixou " + std::to_string(traps_.size()) + " trapaça(s). Todas desligadas de fábrica.";
    RLOG("Trapaças: %s", traps_msg_.c_str());
  }
  ItemBarra item_trapacas() {
    size_t n = 0;
    for (const Trapaca& t : traps_) n += t.ligada;
    return {"Trapaças", n ? std::to_string(n) + " ligada(s)" : ">", [this] { pagina_ = Pagina::Trapacas; }, {}, "",
            "Códigos de trapaça deste jogo, do arquivo cheats/" + local_.sistema + "/" + cortar(local_.jogo, 30) + ".cht."};
  }
  std::vector<ItemBarra> itens_trapacas() {
    cuidar_baixando_cht();
    std::vector<ItemBarra> v;
    ItemBarra b{"Baixar trapaças deste jogo", "", [this] { baixar_trapacas(); }, {}, "",
                "Só o arquivo deste jogo, da base da Libretro no GitHub (libretro-database, licença CC BY-SA 4.0)."};
    if (baixando_cht_.valid()) b.desligado = "Baixando...";
    v.push_back(b);
    if (traps_.empty())
      v.push_back({"Nenhuma trapaça", "", {}, {}, "Baixe ou ponha o arquivo em cheats/" + local_.sistema + "/" + cortar(local_.jogo, 30) + ".cht.", ""});
    for (unsigned i = 0; i < traps_.size(); i++) {
      const Trapaca& t = traps_[i];
      const auto r = traps_recusa_.find(i);
      const auto trocar = [this, i] {
        const bool sim = !traps_[i].ligada;
        if (!ligar_trapaca(i, sim)) traps_msg_ = "Código não aceito: " + traps_recusa_[i];
        else if (sim && trapaca_na_partida_) traps_msg_ = "Trapaça ligada: as conquistas desta partida não são enviadas.";
        else traps_msg_.clear();
        guardar_trapacas();
      };
      v.push_back({cortar(t.descricao.empty() ? "Trapaça " + std::to_string(i + 1) : t.descricao, 30),
                   r != traps_recusa_.end() ? "Não aceito" : t.ligada ? "Ligada" : "Desligada", trocar, [trocar](int) { trocar(); }, "",
                   r != traps_recusa_.end() ? "Não aceito: " + r->second : "Código: " + cortar(t.codigo, 60)});
    }
    return v;
  }
  std::string situacao_trapacas() const {
    if (!traps_msg_.empty()) return traps_msg_;
    size_t n = 0;
    for (const Trapaca& t : traps_) n += t.ligada;
    return std::to_string(traps_.size()) + " trapaça(s), " + std::to_string(n) + " ligada(s)" +
           (trapaca_na_partida_ ? ". Conquistas desta partida: sem envio." : ".");
  }

  // ------------------------------------------------------------------ patches de fã (Prompt 4, D-508 a D-510)
  // Os arquivos de patches/<console>/<jogo>/; os ligados, na ordem, no ajuste do jogo "patches_ligados" (nomes com |).
  // Valem na próxima abertura: o patch entra na memória ao carregar, o arquivo do jogo não muda.
  LocalJogo local_save_;                       // saves e estados: com patch, num nome só deles
  std::vector<std::string> patches_aplicados_;   // os que entraram nesta partida
  std::string hash_patch_;                     // o hash das conquistas da ROM com patch (cartuchos)
  std::string patches_msg_;

  static bool eh_patch(const std::string& n) {
    const size_t p = n.rfind('.');
    if (p == std::string::npos) return false;
    std::string e = n.substr(p + 1);
    for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e == "ips" || e == "bps" || e == "ups" || e == "xdelta" || e == "vcdiff" || e == "ppf";
  }
  std::string pasta_patches(const std::string& sis, const std::string& jogo) const { return juntar(cfg_.raiz, "patches/" + sis + "/" + jogo); }
  std::vector<std::string> arquivos_patches(const std::string& sis, const std::string& jogo) const {
    std::vector<std::string> v;
    std::error_code ec;
    for (std::filesystem::directory_iterator i(pasta_patches(sis, jogo), ec), f; !ec && i != f; i.increment(ec)) {
      const std::string n = i->path().filename().string();
      if (eh_patch(n) && !i->is_directory(ec)) v.push_back(n);
    }
    std::sort(v.begin(), v.end());
    return v;
  }
  // Os ligados, na ordem escolhida (só os que ainda estão na pasta).
  static std::vector<std::string> patches_ligados(const std::string& valor, const std::vector<std::string>& existem) {
    std::vector<std::string> v;
    for (size_t i = 0; i <= valor.size();) {
      const size_t f = std::min(valor.find('|', i), valor.size());
      const std::string n = valor.substr(i, f - i);
      if (!n.empty() && std::find(existem.begin(), existem.end(), n) != existem.end() && std::find(v.begin(), v.end(), n) == v.end()) v.push_back(n);
      i = f + 1;
    }
    return v;
  }
  void preparar_patches(const std::string& sistema, const std::string& caminho, const std::string& alvo) {
    hash_patch_.clear();
    remendos::esquecer();
    if (!cfg_.patches) return;
    const std::string jogo = nome_sem_extensao(caminho);
    const std::vector<std::string> existem = arquivos_patches(sistema, jogo);
    if (existem.empty()) return;
    Ajustes a;
    std::string e, valor;
    a.carregar(cfg_.raiz, sistema, jogo, e);
    a.obter("patches_ligados", valor);
    std::vector<std::string> arqs;
    for (const std::string& n : patches_ligados(valor, existem)) arqs.push_back(juntar(pasta_patches(sistema, jogo), n));
    if (arqs.empty()) return;
    RLOG("Patches: %lu ligado(s) para %s.", static_cast<unsigned long>(arqs.size()), alvo.c_str());
    remendos::preparar(alvo, arqs);
    if (ra_) remendos::ao_ler_rom([this, sistema, alvo](const std::vector<uint8_t>& d) { hash_patch_ = conquistas::hash_dos_dados(sistema, alvo, d); });
  }
  void depois_dos_patches() {
    patches_aplicados_ = remendos::aplicados();
    remendos::ao_ler_rom(nullptr);
    patches_msg_.clear();
    local_save_ = local_;
    if (!patches_aplicados_.empty()) {
      std::string s;
      for (std::string n : patches_aplicados_) {
        n = nome_sem_extensao(n);
        for (char& c : n)
          if (std::strchr("/\\:*?\"<>|", c)) c = '_';
        s += " + " + n;
      }
      if (s.size() > 120) {   // nome comprido demais para o cartão: um resumo
        uint32_t h = 2166136261u;
        for (const char c : s) h = (h ^ static_cast<uint8_t>(c)) * 16777619u;
        char b[24];
        std::snprintf(b, sizeof b, " + patch %08X", h);
        s = b;
      }
      local_save_.jogo += s;
      RLOG("Patches nesta partida: %lu; o save e os estados ficam em \"%s\".", static_cast<unsigned long>(patches_aplicados_.size()), local_save_.jogo.c_str());
    }
    std::string av;
    for (const std::string& a : remendos::avisos()) {
      RLOG("Patch não entrou: %s", a.c_str());
      av += (av.empty() ? "" : "; ") + a;
    }
    if (!av.empty()) {
      patches_msg_ = "Não entrou: " + av;
      avisar("Patch não entrou (o jogo abriu sem ele): " + cortar(av, 90), 8);
    } else if (!patches_aplicados_.empty()) {
      avisar("Com patch: " + cortar(patches_aplicados_.front(), 40) + (patches_aplicados_.size() > 1 ? " e mais " + std::to_string(patches_aplicados_.size() - 1) : ""), 4);
    }
  }
  std::vector<std::string> ordem_patches_agora() const { return patches_ligados(ajuste("patches_ligados", ""), arquivos_patches(local_.sistema, local_.jogo)); }
  void guardar_patches(const std::vector<std::string>& v) {
    std::string t, e;
    for (const std::string& n : v) t += (t.empty() ? "" : "|") + n;
    if (!aj_.gravar(Ajustes::Jogo, cfg_.raiz, local_.sistema, local_.jogo, "patches_ligados", t, e)) RLOG("ERRO ao gravar os patches ligados: %s", e.c_str());
    patches_msg_ = "Vale a partir da próxima abertura do jogo.";
  }
  ItemBarra item_patches() {
    const size_t n = patches_aplicados_.size();
    return {"Patches", n ? std::to_string(n) + " em uso" : ">", [this] { pagina_ = Pagina::Patches; }, {}, "",
            "Traduções, correções e hacks de fã, da pasta patches/" + local_.sistema + "/" + cortar(local_.jogo, 30) + "/."};
  }
  std::vector<ItemBarra> itens_patches() {
    std::vector<ItemBarra> v;
    const std::vector<std::string> existem = arquivos_patches(local_.sistema, local_.jogo);
    const std::vector<std::string> lig = patches_ligados(ajuste("patches_ligados", ""), existem);
    if (existem.empty()) {
      v.push_back({"Nenhum patch", "", {}, {}, "Ponha .ips, .bps, .ups, .xdelta ou .ppf em patches/" + local_.sistema + "/" + cortar(local_.jogo, 24) + "/.", ""});
      return v;
    }
    std::vector<std::string> ordem = lig;   // os ligados na ordem, depois os desligados
    for (const std::string& n : existem)
      if (std::find(ordem.begin(), ordem.end(), n) == ordem.end()) ordem.push_back(n);
    for (const std::string& n : ordem) {
      const auto it = std::find(lig.begin(), lig.end(), n);
      const bool on = it != lig.end();
      const size_t pos = static_cast<size_t>(it - lig.begin());
      const bool usado = std::find(patches_aplicados_.begin(), patches_aplicados_.end(), n) != patches_aplicados_.end();
      const auto trocar = [this, n] {
        std::vector<std::string> l = ordem_patches_agora();
        const auto i = std::find(l.begin(), l.end(), n);
        if (i != l.end()) l.erase(i);
        else l.push_back(n);
        guardar_patches(l);
      };
      const auto mover = [this, n, trocar](int d) {
        std::vector<std::string> l = ordem_patches_agora();
        const auto i = std::find(l.begin(), l.end(), n);
        if (i == l.end()) return d > 0 ? trocar() : void();
        const long k = (i - l.begin()) + d;
        if (k < 0 || k >= static_cast<long>(l.size())) return;
        std::swap(*i, l[static_cast<size_t>(k)]);
        guardar_patches(l);
      };
      v.push_back({cortar(n, 30), on ? "Ligado, " + std::to_string(pos + 1) + "º" : "Desligado", trocar, mover, "",
                   std::string(usado ? "Em uso nesta partida. " : "") + "A liga e desliga; ←→ muda a ordem (o 1º entra primeiro). Vale na próxima abertura do jogo."});
    }
    return v;
  }
  std::string situacao_patches() const {
    if (!patches_msg_.empty()) return patches_msg_;
    if (patches_aplicados_.empty()) return "Nesta partida, nenhum patch. O save do jogo com patch fica separado.";
    return "Nesta partida, " + std::to_string(patches_aplicados_.size()) + " patch(es) em uso; save e estados separados do jogo sem patch.";
  }

  // ------------------------------------------------------------------ controles (Prompt U1, D-195 a D-199)
  static constexpr const char* kNomesVale[] = {"Este jogo", "Este console", "Todos"};
  Ajustes::Camada camada_vale() const { return !nucleo_ || vale_ == 2 ? Ajustes::Geral : vale_ == 1 ? Ajustes::Sistema : Ajustes::Jogo; }

  void aplicar_controles() {
    bc_ = nucleo_ ? botoes_do_console(sistema_, tem_analogico(sistema_)) : std::vector<BotaoConsole>{};
    for (unsigned j = 0; j < Core::kMaxPortas; j++) {
      lig_[j].clear();
      for (const auto& b : bc_) {
        const std::string v = ajuste((prefixo_botao(j) + b.chave).c_str(), "");
        const uint32_t t = tecla_da_chave(v);
        lig_[j].push_back(v == "nenhum" ? 0 : t ? t : b.padrao);   // tecla que não existe: a de fábrica
      }
    }
    for (int k = 0; k < TotalAtalhos; k++) {
      uint32_t m = combinacao(ajuste(("atalho." + std::string(kAtalhos[k].chave)).c_str(), kAtalhos[k].padrao));
      // D-198: o menu nunca fica sem atalho, nem com um arquivo editado à mão.
      if (m == 0xFFFFFFFFu || (k == AtalhoMenu && m == 0)) m = combinacao(kAtalhos[k].padrao);
      atalho_[k] = m;
    }
  }
  // A combinação toda segurada e uma das teclas dela apertada agora.
  bool disparou(uint32_t m) const { return m && (bruto_ & m) == m && (brutas_.apertadas() & m); }
  void usar_atalhos() {
    if (disparou(atalho_[AtalhoSalvar])) {
      std::string erro;
      if (salvar_estado(*nucleo_, local_save_, slot_, erro, anexo())) avisar("Estado salvo no slot " + std::to_string(slot_));
      else avisar("Não salvou o estado: " + erro);
    }
    if (disparou(atalho_[AtalhoCarregar])) {
      if (existe(caminho_estado(local_save_, slot_))) carregar(slot_);
      else avisar("O slot " + std::to_string(slot_) + " está vazio.");
    }
    if (disparou(atalho_[AtalhoRapido])) {
      rapido_ = !rapido_;
      aplicar_ajustes();
      avisar(rapido_ ? "Avanço rápido: 3×" : "Velocidade de volta ao normal");
    }
    if (disparou(atalho_[AtalhoVoltar])) {
      double s = 0;
      if (volta_.motivo().empty() && volta_.voltar(*nucleo_, kVoltas[volta_sel_], s)) {
        saida_.recomecar();
        if (ra_) ra_->progresso({});
        avisar("Voltou " + num(s, 1) + " s");
      } else {
        avisar("Não deu para voltar no tempo");
      }
    }
  }

  void aviso_na_barra(const std::string& t) {
    aviso_barra_ = t;
    aviso_barra_ate_ = agora_s() + 4;
    RLOG("Controles: %s", t.c_str());
  }
  std::string situacao_controles() const {
    if (captura_)
      return "Aperte agora o botão do Switch para \"" + captura_->nome + "\"" + (captura_->atalho ? " (até 2 juntos)" : "") +
             ". 5 s sem apertar: cancela.";
    return agora_s() < aviso_barra_ate_ ? aviso_barra_ : "";
  }

  // Prompt 4 (D-501): o jogador 1 usa botao.<x> (as chaves de antes) e o 2, botao2.<x>.
  static std::string prefixo_botao(unsigned j) { return j ? "botao" + std::to_string(j + 1) + "." : "botao."; }
  // Quantos controles estão ligados (no máximo 2) e o que mudou desde o último quadro, no log.
  void cuidar_controles() {
    const unsigned n = std::clamp(p_.controles(), 1u, Core::kMaxPortas);
    if (n != n_controles_) {
      RLOG("Controles: %u ligado(s) (%s).", n, p_.nome_controles().c_str());
      if (nucleo_ && n > 1 && nucleo_->portas() < 2) avisar("Este console tem só um controle: o segundo não vale aqui.", 4);
      n_controles_ = n;
      tela_suja_ = true;
    }
    bruto2_ = n > 1 ? teclas_separadas(p_.teclas_de(1), p_.cruz_de(1)) : 0;
  }
  bool dois_jogadores() const { return nucleo_ && nucleo_->portas() > 1; }

  // ------------------------------------------------------------------ vibração (Prompt 4, D-503)
  // A força que o núcleo pede, vezes a do ajuste; vai para a plataforma a cada quadro enquanto vibra, e um "parar" quando
  // acaba. Na barra, sem o foco, ao fechar o jogo e ao sair: parar_vibracao.
  float vib_[Core::kMaxPortas][2] = {};
  static float fator_vibracao(const std::string& v) { return v == "desligada" ? 0.0f : v == "fraca" ? 0.4f : v == "forte" ? 1.0f : 0.7f; }
  void cuidar_vibracao() {
    const float f = fator_vibracao(ajuste("vibracao", cfg_.vibracao.c_str()));
    for (unsigned j = 0; j < Core::kMaxPortas; j++) {
      float a = 0, b = 0;
      if (f > 0 && j < nucleo_->portas() && (j == 0 || n_controles_ > 1)) nucleo_->vibracao(j, a, b);
      a = std::clamp(a * f, 0.0f, 1.0f), b = std::clamp(b * f, 0.0f, 1.0f);
      if (a > 0 || b > 0 || vib_[j][0] > 0 || vib_[j][1] > 0) p_.vibrar(j, a, b);
      vib_[j][0] = a, vib_[j][1] = b;
    }
  }
  void parar_vibracao() {
    for (unsigned j = 0; j < Core::kMaxPortas; j++)
      if (vib_[j][0] > 0 || vib_[j][1] > 0) p_.vibrar(j, 0, 0), vib_[j][0] = vib_[j][1] = 0;
  }
  ItemBarra item_vibracao() {
    return escolha("Vibração", "vibracao", ajuste("vibracao", cfg_.vibracao.c_str()),
                   {{"desligada", "Desligada"}, {"fraca", "Fraca"}, {"normal", "Normal"}, {"forte", "Forte"}},
                   "Nos jogos que vibram: PS1 e PS2 (DualShock), N64 (com o Rumble Pak), Dreamcast (Puru Puru) e os cartuchos de GBA com "
                   "motor. Para na barra e ao sair.");
  }

  ItemBarra item_controles() {
    return {"Controles", ">", [this] { pagina_ = Pagina::Controles; }, {}, "",
            nucleo_ ? "Troque os botões do console e os atalhos do RH-Emu." : "Atalhos do RH-Emu para todos os jogos. Os botões de cada console: dentro do jogo."};
  }
  std::vector<ItemBarra> itens_controles() {
    std::vector<ItemBarra> v;
    if (nucleo_)
      v.push_back({"Vale para", kNomesVale[vale_], {}, [this](int d) { vale_ = (vale_ + d + 3) % 3; }, "",
                   "Escolha antes de trocar. O ajuste do jogo vence o do console, e o do console vence o de todos."});
    // Prompt 4 (D-501): o applet do sistema escolhe quem é o jogador 1 e o 2 (um Joy-Con de lado, o par ou o Pro Controller).
    ItemBarra troca{"Trocar controles", std::to_string(n_controles_) + (n_controles_ > 1 ? " ligados" : " ligado"), [this] {
                      if (nucleo_) saida_.silencio();
                      parar_vibracao();
                      if (p_.trocar_controles()) {
                        cuidar_controles();
                        aviso_na_barra(p_.nome_controles());
                      } else {
                        aviso_na_barra("Este aparelho não tem a tela de controles do sistema.");
                      }
                    }, {}, "",
                    "Abre a tela do Switch para ligar até 2 controles: um Joy-Con de lado para cada um, o par ou o Pro Controller. "
                    "O primeiro é o jogador 1."};
    v.push_back(troca);
    v.push_back(item_vibracao());
    if (nucleo_ && sistema_ == "n64")
      v.push_back(escolha("Acessório do controle", "acessorio_n64", ajuste("acessorio_n64", "controller_pak"),
                          {{"controller_pak", "Controller Pak"}, {"rumble_pak", "Rumble Pak"}},
                          "Controller Pak guarda o jogo no cartão; Rumble Pak vibra. Os dados do Controller Pak ficam guardados. "
                          "O jogo procura o acessório de novo na tela de opções ou ao pausar."));
    if (dois_jogadores()) {
      jog_ctrl_ = std::min(jog_ctrl_, Core::kMaxPortas - 1);
      v.push_back({"Botões do", "Jogador " + std::to_string(jog_ctrl_ + 1), {}, [this](int) { jog_ctrl_ ^= 1; }, "",
                   "Esquerda e direita trocam entre o Jogador 1 e o Jogador 2. Cada um tem as suas teclas."});
    } else {
      jog_ctrl_ = 0;
    }
    const unsigned j = jog_ctrl_;
    for (size_t i = 0; i < bc_.size(); i++) {
      const BotaoConsole b = bc_[i];
      const std::string chave = prefixo_botao(j) + b.chave;
      ItemBarra it{b.nome, nome_teclas(lig_[j][i]), [this, b, chave, j] { capturar(chave, b.nome, false, j); }, {}, "",
                   "A e depois o botão do Switch que vai fazer o " + b.nome + " do console" +
                       (j ? " no controle do Jogador 2." : ".") + " Vale o analógico como direcional."};
      it.limpar = [this, b, chave] { trocar_controle(chave, "nenhum", b.nome); };
      v.push_back(it);
    }
    for (int k = 0; k < TotalAtalhos; k++) {
      const std::string chave = std::string("atalho.") + kAtalhos[k].chave, nome = kAtalhos[k].nome;
      ItemBarra it{"Atalho: " + nome, nome_teclas(atalho_[k], " e "), [this, chave, nome] { capturar(chave, nome, true); }, {}, "",
                   k == AtalhoMenu ? "Até 2 botões juntos. Segurar − e + por 3 segundos abre o menu sempre."
                                   : "Até 2 botões juntos, no jogo. Salvar e carregar usam o slot escolhido no menu."};
      it.limpar = [this, chave, nome] { trocar_controle(chave, "nenhum", nome); };
      v.push_back(it);
    }
    v.push_back({"Voltar ao padrão", "", [this] { padrao_controles(); }, {}, "",
                 std::string("Apaga só as trocas de botões e atalhos de \"") + (nucleo_ ? kNomesVale[vale_] : "Todos") + "\"."});
    return v;
  }
  void capturar(const std::string& chave, const std::string& nome, bool atalho, unsigned jogador = 0) {
    captura_ = Captura{chave, nome, atalho, false, jogador, 0, 0};
    aviso_barra_.clear();
  }
  void quadro_captura() {
    Captura& c = *captura_;
    bool fim = false;
    // Prompt 4: o botão do Jogador 2 vem do controle dele; com um controle só, do que está ligado.
    const uint32_t bruto = c.jogador && n_controles_ > 1 ? bruto2_ : bruto_;
    if (!c.soltou) {   // primeiro, soltar o A que escolheu
      if (!bruto_) c.soltou = true;
    } else if (!c.junto) {
      if (bruto) c.junto = c.atalho ? bruto : bruto & (~bruto + 1), fim = !c.atalho;
      else if (++c.quadros > 300) {
        captura_.reset();
        aviso_na_barra("Nada mudou: nenhum botão em 5 segundos.");
      }
    } else if (bruto) {
      c.junto |= bruto;
    } else {
      fim = true;
    }
    if (fim) {
      const Captura k = *std::exchange(captura_, std::nullopt);
      if (k.atalho && bits(k.junto) > 2) aviso_na_barra("Recusado: no máximo 2 botões juntos num atalho.");
      else trocar_controle(k.chave, k.atalho ? valor_combinacao(k.junto) : chave_da_tecla(k.junto), k.nome);
    }
    montar_pagina();
    desenhar_barra(0x70000000);
    mostrar(nucleo_ != nullptr, tela_, true);
  }
  // Confere a troca: recusa a que deixaria o menu sem atalho (D-198) e pede confirmação para um botão com duas funções (D-199).
  void trocar_controle(const std::string& chave, const std::string& valor, const std::string& nome) {
    if (chave == "atalho.menu" && (combinacao(valor) == 0 || combinacao(valor) == 0xFFFFFFFFu))
      return aviso_na_barra("Recusado: sem atalho não daria para abrir o menu. Escolha outro botão.");
    std::string conflito;
    if (chave.rfind("botao", 0) == 0) {
      const uint32_t t = tecla_da_chave(valor);
      const unsigned j = chave.rfind("botao.", 0) == 0 ? 0 : 1;
      std::string outros;
      for (size_t i = 0; t && i < bc_.size(); i++)
        if (prefixo_botao(j) + bc_[i].chave != chave && (lig_[j][i] & t)) outros += (outros.empty() ? "" : ", ") + bc_[i].nome;
      if (!outros.empty())
        conflito = "O " + nome_tecla(t) + " do Switch já faz " + outros + " no console. Ligar também a " + nome + "? Ele vai fazer as duas coisas.";
    } else {
      const uint32_t m = combinacao(valor);
      for (int k = 0; m && k < TotalAtalhos; k++)
        if (chave != std::string("atalho.") + kAtalhos[k].chave && atalho_[k] == m)
          conflito = nome_teclas(m, " e ") + " já é o atalho \"" + kAtalhos[k].nome + "\"" +
                     (k == AtalhoMenu ? ", que vem primeiro: este nunca vai acontecer." : ". Os dois vão acontecer juntos.");
      for (size_t i = 0; conflito.empty() && bits(m) == 1 && i < bc_.size(); i++)
        if (lig_[0][i] & m)
          conflito = "O " + nome_tecla(m) + " do Switch também é o " + bc_[i].nome + " do console: no jogo, os dois vão acontecer juntos.";
    }
    if (!conflito.empty()) {
      pendente_ = Pendente{chave, valor, nome, conflito};
      pagina_ = Pagina::Confirmar;
      RLOG("Controles: pedindo confirmação (%s = %s): %s", chave.c_str(), valor.c_str(), conflito.c_str());
      return;
    }
    gravar_controle(chave, valor, nome);
  }
  void gravar_controle(const std::string& chave, const std::string& valor, const std::string& nome) {
    ajustar(chave, valor);
    aviso_na_barra(valor == "nenhum" ? nome + ": sem botão." : nome + ": agora é " + nome_teclas(combinacao(valor), " e ") + ".");
  }
  std::vector<ItemBarra> itens_confirmar() {
    if (!pendente_) return {{"Voltar", "", [this] { pagina_ = Pagina::Controles; }, {}, "", ""}};
    const Pendente p = *pendente_;
    return {{"Sim, trocar assim", "", [this, p] {
               pendente_.reset();
               pagina_ = Pagina::Controles;
               gravar_controle(p.chave, p.valor, p.nome);
             }, {}, "", p.texto},
            {"Não, deixar como estava", "", [this] {
               pendente_.reset();
               pagina_ = Pagina::Controles;
               aviso_na_barra("Nada mudou.");
             }, {}, "", p.texto}};
  }
  void padrao_controles() {
    std::string erro;
    if (!aj_.apagar(camada_vale(), cfg_.raiz, nucleo_ ? local_.sistema : "", nucleo_ ? local_.jogo : "", chave_de_controle, erro))
      RLOG("ERRO ao voltar os controles ao padrão: %s", erro.c_str());
    aplicar_ajustes();
    aviso_na_barra(std::string("Botões e atalhos de \"") + (nucleo_ ? kNomesVale[vale_] : "Todos") + "\" voltaram ao padrão.");
  }

  std::vector<ItemBarra> itens_medir() {
    std::vector<ItemBarra> v;
    const std::string rodando = teste_ativo_ ? std::string(nome_teste()) + " já está rodando." : "";
    v.push_back({"Medir 3 minutos", "", [this] { comecar_teste(true); fechar_barra(); }, {}, rodando,
                 "Só FPS e som, a 1×. O resultado vai para o log.txt."});
    v.push_back({"Teste de 10 minutos", "", [this] { comecar_teste(false); fechar_barra(); }, {}, rodando,
                 "FPS, som e a comparação do tradutor com o interpretador."});
    if (com_tradutor(sistema_))
      v.push_back({"Comparar o tradutor", comparar_ ? "Sim" : "Não", {}, [this](int) {
                     comparar_ = !comparar_;
                     nucleo_->definir_opcao("comparar", comparar_ ? "1" : "0");
                     if (teste_ativo_ && comparar_ == medida_) {
                       RLOG("%s INTERROMPIDO aos %s s (a comparação mudou).", nome_teste(), num(teste_s_, 0).c_str());
                       teste_ativo_ = false;
                     }
                     RLOG("Modo de comparação %s pela barra.", comparar_ ? "LIGADO" : "desligado");
                   }, "", "Roda tudo duas vezes e para na primeira diferença. Deixa o jogo mais lento."});
    return v;
  }

  // ------------------------------------------------------------------ nuvem (S7, D-115)
  void cuidar_nuvem() {
    if (!nuvem_) return;
    for (const auto& l : nuvem_->pegar_log()) RLOG("%s", l.c_str());
  }
  // O estado curto, no alto da lista ("" = a pessoa não usa a nuvem).
  std::pair<std::string, uint32_t> nuvem_curta() const {
    if (!nuvem_) return {};
    const nuvem::Situacao s = nuvem_->situacao();
    switch (s.fase) {
      case nuvem::Fase::EmDia: return {s.na_fila ? "Nuvem: " + std::to_string(s.na_fila) + " para subir" : "Nuvem em dia", cor::Ok};
      case nuvem::Fase::Trabalhando: return {"Nuvem: trabalhando", cor::Destaque};
      case nuvem::Fase::SemInternet: return {"Nuvem: sem internet", cor::Aviso};
      case nuvem::Fase::Conflito: return {"Nuvem: conflito", cor::Aviso};
      case nuvem::Fase::Erro: return {"Nuvem: erro", cor::Erro};
      default: return {};
    }
  }

  // Abre o jogo; com a nuvem ligada, primeiro busca o que mudou nela.
  void pedir_jogo(const ItemJogo& j, bool continuar) {
    abrindo_ = {j, continuar, agora_s()};
    if (nuvem_) {
      const LocalJogo l{cfg_.raiz, j.sistema, j.nome};
      nuvem_->antes_de_abrir(l);
      if (nuvem_->abrir() != nuvem::Nuvem::Abrir::Nada) return;
    }
    abrir_pedido();
  }
  void abrir_pedido() {
    const Abrindo a = *std::exchange(abrindo_, std::nullopt);
    const std::string aviso = nuvem_ ? nuvem_->aviso_ao_abrir() : "";
    std::string erro;
    if (!abrir_jogo(a.jogo.caminho, erro)) {
      status_ = "Não abriu: " + erro;
      RLOG("ERRO ao abrir %s: %s", a.jogo.caminho.c_str(), erro.c_str());
      return;
    }
    if (a.continuar) carregar(SlotAuto);
    if (!aviso.empty()) avisar(aviso);
  }
  void quadro_abrindo() {
    using Abrir = nuvem::Nuvem::Abrir;
    const Abrir a = nuvem_->abrir();
    if (a == Abrir::Pronto || a == Abrir::Nada) return abrir_pedido();
    if (a == Abrir::Buscando && (teclas_.apertou(TB) || agora_s() - abrindo_->desde > 25)) {
      nuvem_->desistir_de_abrir();
      RLOG("Nuvem: jogando sem esperar.");
      return abrir_pedido();
    }
    if (a == Abrir::Escolher) {
      if (teclas_.apertou(TA)) return nuvem_->escolher(true);
      if (teclas_.apertou(TX)) return nuvem_->escolher(false);
      if (teclas_.apertou(TB)) {
        nuvem_->desistir_de_abrir();
        return abrir_pedido();
      }
    }
    tela_cheia();
    tela_.texto(24, 24, cortar(abrindo_->jogo.nome, 36), cor::Texto, 2);
    int y = 64;
    const auto linhas = [&](const std::string& t, uint32_t c) {
      for (const auto& l : tela_.quebrar_l(t, 592)) tela_.texto(24, y, l, c), y += 12;
      y += 6;
    };
    if (a == Abrir::Buscando) {
      linhas("Buscando o save na nuvem...", cor::Texto);
      rodape("B: jogar sem esperar (vale o save deste console)");
    } else {
      linhas("Este jogo mudou aqui e na nuvem desde a última vez. Qual dos dois vale?", cor::Aviso);
      for (const auto& c : nuvem_->conflitos()) {
        const auto kb = [](uint64_t b) { return std::to_string((b + 1023) / 1024) + " KB"; };
        linhas((c.o_que == "save" ? "Save" : "Estado salvo") + std::string(":\n  neste console: ") + nuvem::quando(c.console) + ", " + kb(c.bytes_console) +
                   "\n  na nuvem: " + nuvem::quando(c.nuvem) + ", " + kb(c.bytes_nuvem), cor::Texto);
      }
      linhas("O outro não se perde: fica guardado até a próxima troca, em Ajustes > Nuvem > Desfazer.", cor::Apagado);
      rodape("A: o deste console     X: o da nuvem     B: decidir depois (joga com o deste console e nada sobe)");
    }
    mostrar(false, tela_, true);
  }

  // Ao sair: o que falta subir ganha até 20 s, e a pessoa pode ir embora antes. O que não subir fica para a próxima vez.
  void esperar_nuvem() {
    const double t0 = agora_s();
    if (ra_) ra_->enviar_agora(false);   // a última chance desta vez; o que não subir fica no cartão (D-174)
    const auto falta = [this] { return (nuvem_ && !nuvem_->parada()) || (ra_ && ra_->mandando()); };
    // D-230: fechado pelo sistema, o app já está fora da tela: até 5 s, sem desenhar (o que não subir fica para a próxima vez).
    while (saida_sistema_ && falta() && agora_s() - t0 < 5 && p_.continuar()) {
      cuidar_conquistas();
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    while (!saida_sistema_ && falta() && agora_s() - t0 < 20 && p_.continuar()) {
      cuidar_conquistas();
      teclas_.atualizar(p_.teclas());
      if (teclas_.apertou(TB)) break;
      tela_cheia();
      tela_.texto(24, 24, "RH-Emu", cor::Texto, 2);
      int y = 64;
      if (nuvem_ && !nuvem_->parada()) {
        tela_.texto(24, y, "Subindo o save para a nuvem... (sair agora: sobe na próxima vez)", cor::Texto);
        tela_.texto(24, y + 16, nuvem_->situacao().texto, cor::Apagado);
        y += 40;
      }
      if (ra_ && ra_->mandando()) tela_.texto(24, y, "Enviando as conquistas... (sair agora: elas ficam guardadas no microSD)", cor::Texto);
      rodape("B: sair agora");
      mostrar(false, tela_, true);
    }
    cuidar_nuvem();
    cuidar_conquistas();
    if (const size_t n = ra_ ? ra_->guardadas() : 0) {
      // Sem internet: elas não se perdem (D-174). Um aviso curto, que o B pula.
      const std::string t = n == 1 ? "1 conquista ficou guardada no microSD para enviar depois." : std::to_string(n) + " conquistas ficaram guardadas no microSD para enviar depois.";
      RLOG("Conquistas: %s", t.c_str());
      const double t1 = agora_s();
      while (!saida_sistema_ && agora_s() - t1 < 3 && p_.continuar()) {
        teclas_.atualizar(p_.teclas());
        if (teclas_.apertou(TB)) break;
        tela_cheia();
        tela_.texto(24, 24, "RH-Emu", cor::Texto, 2);
        tela_.texto(24, 64, t, cor::Texto);
        tela_.texto(24, 80, "Elas vão para o RetroAchievements quando o RH-Emu abrir com internet.", cor::Apagado);
        rodape("B: sair agora");
        mostrar(false, tela_, true);
      }
    }
    ra_.reset();
    nuvem_.reset();
  }

  // ------------------------------------------------------------------ RetroAchievements (S7, D-116)
  void cuidar_conquistas() {
    if (ra_) {
      ra_->parado();
      for (const auto& l : ra_->pegar_log()) RLOG("%s", l.c_str());
    }
    // O que o núcleo avisa (D-375) entra na mesma fila.
    if (nucleo_)
      for (std::string t; !(t = tomar_aviso()).empty();) fila_avisos_.push_back({t, 6, false});
    for (const auto& a : ra_ ? ra_->pegar_avisos() : std::vector<conquistas::Aviso>{}) {
      // Fora do jogo, os que importam ali (a fila subiu, o login venceu...) aparecem na linha de baixo da lista.
      if (!nucleo_ && a.lista) aviso_lista_ = a.texto, aviso_lista_ate_ = agora_s() + a.segundos + 2, RLOG("%s", a.texto.c_str());
      fila_avisos_.push_back(a);
    }
    // Um de cada vez, para duas conquistas juntas aparecerem as duas.
    if (nucleo_ && !pausa_ && !fila_avisos_.empty() && aviso_.empty()) {
      avisar(fila_avisos_.front().texto, fila_avisos_.front().segundos);
      fila_avisos_.pop_front();
    }
    if (!nucleo_) fila_avisos_.clear();
  }

  ItemBarra item_conquistas() {
    if (!ra_) return {"Conquistas", "", {}, {}, "Este RH-Emu foi feito sem internet.", ""};
    const auto s = ra_->situacao();
    // Prompt R (D-648): o erro do último login fica aqui também, até a pessoa tentar de novo ou sair da página de entrar.
    const std::string m = msg_entrar();
    return {"Conquistas", s.fase == conquistas::Fase::Jogando ? std::to_string(s.ganhas) + "/" + std::to_string(s.total) : ">",
            [this] { pagina_ = Pagina::Conquistas; }, {}, "", !m.empty() ? m : s.conta() || s.fase != conquistas::Fase::Desligada ? s.texto : "RetroAchievements: ganhe conquistas nos jogos antigos. Precisa de uma conta em retroachievements.org."};
  }

  std::vector<ItemBarra> itens_conquistas() {
    using conquistas::Fase;
    std::vector<ItemBarra> v;
    const auto s = ra_->situacao();
    if (!s.conta()) {
      // Prompt R (D-649): uma página só para entrar, com os dois campos à vista.
      v.push_back({"Entrar", ">", [this] { abrir_entrar(); }, {}, s.fase == Fase::Entrando ? s.texto : "",
                   "Abre a página para digitar o usuário e a senha (ou pelo celular). O RH-Emu guarda a autorização do site, nunca a senha."});
    } else {
      v.push_back({"Ver as conquistas", s.total ? std::to_string(s.ganhas) + "/" + std::to_string(s.total) : "",
                   [this] { abrir_folha(Folha::Lista); }, {}, s.fase == Fase::Jogando ? "" : nucleo_ ? s.texto : "Abra um jogo primeiro.",
                   s.sem_envio ? "Sem envio: as que você já ganhou no site não aparecem aqui." : std::to_string(s.pontos) + " de " + std::to_string(s.pontos_total) + " pontos."});
    }
    const bool envia = ajuste("ra_envio", "1") == "1";
    v.push_back({"Enviar ao site", envia ? "Sim" : "Não", {}, [this, envia](int) { ajustar_geral("ra_envio", envia ? "0" : "1"); }, "",
                 std::string(envia ? "Modo normal: as conquistas valem na sua conta, e pode usar estado salvo e voltar no tempo."
                                   : "Sem envio: as conquistas aparecem, mas nada do que você joga vai para o site.") + (nucleo_ ? " Mudou? Vale no próximo jogo." : "")});
    v.push_back({"Modo hardcore", "Não", {}, {}, "O site só aceita hardcore de emuladores aprovados por ele, e o RH-Emu ainda não é. Sem ele os placares também ficam desligados. No modo normal as conquistas valem.", ""});
    if (nucleo_ && s.a_mao)
      v.push_back({"Esquecer o jogo escolhido", "", [this] { escolher_jogo(""); }, {}, "", "Volta a reconhecer o jogo pelo arquivo."});
    else if (nucleo_ && s.conta())
      v.push_back({"Escolher o jogo à mão", "", [this] { ra_->pedir_jogos(); abrir_folha(Folha::Jogos); }, {},
                   s.fase == Fase::NaoReconhecido && conquistas::console_do_site(sistema_) ? "" : "Só quando o site não reconhece o arquivo.",
                   "Para tradução ou versão que o site não conhece. Fica sem envio, porque o arquivo não é o que o site conferiu."});
    // A fila do cartão (D-174): quantas esperam e mandar agora.
    if (s.guardadas || s.de_outros) {
      const std::string n = std::to_string(s.guardadas) + " esperando";
      std::string ajuda = s.guardadas == 1 ? "1 conquista ganha sem internet está guardada no microSD." : std::to_string(s.guardadas) + " conquistas ganhas sem internet estão guardadas no microSD.";
      if (!envia) ajuda += " Com \"Enviar ao site: Não\" elas só sobem por aqui.";
      if (s.de_outros) ajuda += " Mais " + std::to_string(s.de_outros) + " de outra conta, que sobem quando ela entrar.";
      v.push_back({"Enviar agora", n, [this] { ra_->enviar_agora(true); }, {},
                   !s.conta() ? "Entre na conta que ganhou." : !s.guardadas ? "As guardadas são de outra conta." : ra_->mandando() ? "Enviando..." : "", ajuda});
    }
    if (s.conta()) v.push_back({"Sair da conta", "", [this] { ra_->sair_da_conta(); volta_conq_ = -1; }, {}, "",
                                "Apaga a autorização deste console. As conquistas guardadas ficam e sobem quando esta conta entrar de novo."});
    return v;
  }

  // ------------------------------------------------------------------ entrar no RetroAchievements (Prompt R, D-646 a D-653)
  static constexpr const char* kTituloEntrar = "Entrar no RetroAchievements";
  static constexpr uint16_t kPortaCelular = 8490;   // o RH Transfer usa a 8478 a 8481
  static std::string aparar(const std::string& t) {
    const size_t a = t.find_first_not_of(" \t\r\n"), b = t.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : t.substr(a, b - a + 1);
  }
  // A linha do que está acontecendo: entrando, um campo vazio ou o erro do site ("" = nada).
  std::string msg_entrar() const {
    if (!ra_) return {};
    const auto s = ra_->situacao();
    if (s.fase == conquistas::Fase::Entrando && !s.conta()) return s.texto;
    if (!ra_aviso_.empty()) return ra_aviso_;
    return s.erro;
  }
  void abrir_entrar() {
    pagina_ = Pagina::Entrar;
    barra_l_.selecionar(kTituloEntrar, ra_usuario_.empty() ? 0 : ra_senha_.empty() ? 1 : 2);
  }
  // B na página de entrar: a senha sai da memória; o usuário digitado e o erro ficam (na página Conquistas e no item Conquistas
  // da barra) até a pessoa tentar de novo ou fechar a barra (D-648).
  void sair_de_entrar() { celular::apagar_texto(ra_senha_); }
  void esquecer_entrar() {
    celular::apagar_texto(ra_senha_);
    ra_usuario_.clear(), ra_aviso_.clear();
    if (ra_) ra_->limpar_erro();
  }
  void digitar_usuario() {
    std::string u = ra_usuario_;
    if (p_.teclado("Usuário do RetroAchievements", false, u, "Passo 1 de 2: o nome da conta, não o e-mail", "Seu usuário", 20)) ra_usuario_ = aparar(u);
    ra_aviso_ = ra_usuario_.empty() ? "Falta o usuário." : "";
    if (!ra_usuario_.empty()) barra_l_.selecionar(kTituloEntrar, ra_senha_.empty() ? 1 : 2);
  }
  void digitar_senha() {
    // A senha do site vai até 128 letras: o teclado fica no modo caixa (D-645), onde só a guia aparece.
    std::string t;
    if (p_.teclado("Senha do RetroAchievements", true, t, "Passo 2 de 2", "Passo 2 de 2: sua senha", 128)) {
      celular::apagar_texto(ra_senha_);
      ra_senha_ = std::move(t);
    }
    celular::apagar_texto(t);
    ra_aviso_ = ra_senha_.empty() ? "Falta a senha." : ra_usuario_.empty() ? "Falta o usuário." : "";
    if (!ra_senha_.empty()) barra_l_.selecionar(kTituloEntrar, ra_usuario_.empty() ? 0 : 2);
  }
  void entrar_ra() {
    ra_aviso_.clear();
    ra_->entrar(ra_usuario_, ra_senha_);   // apaga a senha
    celular::apagar_texto(ra_senha_);
  }
  std::vector<ItemBarra> itens_entrar() {
    std::vector<ItemBarra> v;
    const auto s = ra_->situacao();
    const std::string ocupado = s.fase == conquistas::Fase::Entrando ? s.texto : "";
    v.push_back({"Usuário", ra_usuario_.empty() ? "toque para digitar" : cortar(ra_usuario_, 20), [this] { digitar_usuario(); }, {}, ocupado,
                 "O nome de usuário da conta (o do seu perfil no site), não o e-mail. O RH-Emu guarda só a autorização do site, nunca a senha."});
    v.push_back({"Senha", ra_senha_.empty() ? "toque para digitar" : "••••••", [this] { digitar_senha(); }, {}, ocupado,
                 "A senha da conta do retroachievements.org. Ela só vai ao site para entrar e depois é apagada da memória."});
    const std::string falta = ra_usuario_.empty() ? "Falta o usuário." : ra_senha_.empty() ? "Falta a senha." : "";
    v.push_back({"Entrar", "", [this] { entrar_ra(); }, {}, !ocupado.empty() ? ocupado : falta, "Manda o usuário e a senha ao retroachievements.org."});
    v.push_back({"Digitar pelo celular", ">", [this] { abrir_celular(); }, {}, !ocupado.empty() ? ocupado : ip_agora().empty() ? "Sem rede: use o teclado do console." : "",
                 "Mostra um QR e um código: no celular, na mesma rede Wi-Fi, digite o usuário, a senha e o código."});
    return v;
  }
  std::string situacao_entrar() const {
    const std::string m = msg_entrar();
    return !m.empty() ? m : "Use o nome de usuário e a senha da sua conta do retroachievements.org. O RH-Emu guarda só a autorização do site, nunca a senha.";
  }
  // Com --conquistas, a página das conquistas é a única: sem conta, a de entrar; com conta, a Conquistas ("Conectado como X").
  void comecar_so_conquistas() {
    so_conquistas_ = true;
    if (!ra_) {
      RLOG("Conquistas (--conquistas): este RH-Emu foi feito sem internet.");
      return;
    }
    abrir_barra();
    if (ra_->situacao().conta()) {
      pagina_ = Pagina::Conquistas;
      RLOG("Conquistas (--conquistas): a conta já está ligada; mostrando a página Conquistas.");
    } else {
      abrir_entrar();
      RLOG("Conquistas (--conquistas): sem conta; mostrando a página de entrar.");
    }
  }
  // Na barra, a cada quadro: a conta entrou pela página de entrar.
  void cuidar_entrar() {
    if (pagina_ != Pagina::Entrar || !ra_ || !ra_->situacao().conta() || ra_->situacao().fase == conquistas::Fase::Entrando) return;
    esquecer_entrar();
    pagina_ = Pagina::Conquistas;
    if (so_conquistas_) volta_conq_ = 90, RLOG("Conquistas (--conquistas): conta ligada.");
  }

  // ------------------------------------------------------------------ "Digitar pelo celular" (D-650)
  std::string ip_agora() {
    if (agora_s() - ip_em_ > 1) ip_cache_ = p_.ip_local(), ip_em_ = agora_s();
    return ip_cache_;
  }
  void abrir_celular() {
    const std::string ip = ip_agora();
    if (ip.empty()) return;
    std::string erro;
    if (!cel_.abrir(kPortaCelular, 3, cfg_.celular_127, erro)) {
      ra_aviso_ = "O celular não deu desta vez: use o teclado do console.";
      RLOG("celular: o servidor não abriu (%s).", erro.c_str());
      return;
    }
    cel_.codigo(celular::sortear_codigo());
    cel_url_ = "http://" + ip + ":" + std::to_string(cel_.porta()) + "/";
    cel_ate_ = agora_s() + cfg_.celular_segundos;
    cel_msg_.clear(), ra_aviso_.clear();
    celular_ = true;
    RLOG("celular: esperando na porta %u por até %s s.", static_cast<unsigned>(cel_.porta()), num(cfg_.celular_segundos, 0).c_str());
  }
  void fechar_celular(const std::string& aviso) {
    cel_.fechar();
    celular_ = false;
    cel_msg_.clear();
    ra_aviso_ = aviso;
    tela_suja_ = true;
  }
  void quadro_celular() {
    if (nucleo_) saida_.silencio();
    celular::Recebido r;
    switch (cel_.passo(r)) {
      case celular::Servidor::Evento::Recebido:
        RLOG("celular: recebido.");
        fechar_celular("");
        celular::apagar_texto(ra_senha_);
        ra_usuario_ = aparar(r.usuario), ra_senha_ = std::move(r.senha);
        celular::apagar_texto(r.senha);
        pagina_ = Pagina::Entrar;
        entrar_ra();
        return;
      case celular::Servidor::Evento::CodigoErrado:
        RLOG("celular: código errado.");
        if (cel_.erros() >= 3) return fechar_celular("Código errado 3 vezes: a tela do celular fechou. Abra de novo para ver outro código.");
        cel_msg_ = "Código errado (" + std::to_string(cel_.erros()) + " de 3). Confira os 6 números.";
        break;
      case celular::Servidor::Evento::Recusado: RLOG("celular: um endereço de fora da rede local foi recusado."); break;
      case celular::Servidor::Evento::Pagina: cel_msg_ = "O celular abriu a página."; break;
      case celular::Servidor::Evento::Nada: break;
    }
    if (teclas_.apertou(TB)) return fechar_celular("");
    const double falta = cel_ate_ - agora_s();
    if (falta <= 0) {
      RLOG("celular: a tela fechou sozinha pelo tempo.");
      return fechar_celular("A tela do celular fechou sozinha depois de " + num(cfg_.celular_segundos / 60, 0) + " minutos.");
    }
    tela_cheia();
    tela_.texto(24, 18, "Digitar pelo celular", cor::Texto, 2);
    const int lado = desenhar_qr(tela_, 24, 52, cel_url_, 232), x = 24 + lado + 24;
    int y = 58;
    const auto linhas = [&](const std::string& t, uint32_t c) {
      for (const auto& l : tela_.quebrar_l(t, LarguraTela - 16 - x)) tela_.texto(x, y, l, c), y += 12;
      y += 8;
    };
    linhas("1. No celular, na mesma rede Wi-Fi do console, aponte a câmera para o QR ou abra:", cor::Texto);
    linhas(cel_url_, cor::Destaque);
    linhas("2. Digite o usuário, a senha e este código:", cor::Texto);
    tela_.texto(x, y, cel_.codigo(), 0xFFFFFFFF, tela_.medir_t(cel_.codigo(), 3) + x + 16 <= static_cast<int>(LarguraTela) ? 3 : 2);
    y += 36;
    linhas("3. Toque em Entrar. Esta tela fecha sozinha e o RH-Emu entra.", cor::Texto);
    if (!cel_msg_.empty()) linhas(cel_msg_, cor::Aviso);
    const int seg = static_cast<int>(falta);
    linhas("Só funciona na mesma rede Wi-Fi. Fecha em " + std::to_string(seg / 60) + ":" + (seg % 60 < 10 ? "0" : "") + std::to_string(seg % 60) + ".", cor::Apagado);
    rodape("B: voltar");
    mostrar(false, tela_, true);
  }

  // "" = esquece a escolha. Vale só para este jogo.
  void escolher_jogo(const std::string& valor) {
    std::string erro;
    if (!aj_.gravar(Ajustes::Jogo, cfg_.raiz, local_.sistema, local_.jogo, "ra_jogo", valor, erro)) RLOG("ERRO ao gravar o jogo escolhido: %s", erro.c_str());
    ra_->abriu(*nucleo_, sistema_, leitor::pacote::jogo(caminho_jogo_), valor.substr(0, valor.find(' ')));
  }

  // Uma lista em tela cheia: as conquistas do jogo ou os jogos do site.
  void abrir_folha(Folha f) {
    folha_ = f;
    linhas_folha_.clear();
    sel_folha_ = 0;
  }
  void quadro_folha() {
    saida_.silencio();
    if (teclas_.apertou(TB)) {
      folha_ = Folha::Nenhuma;
      return;
    }
    std::string vazia;
    if (linhas_folha_.empty() && folha_ == Folha::Lista) {
      for (const auto& c : ra_->lista())
        linhas_folha_.push_back({c.titulo, c.ganha ? "ganha · " + std::to_string(c.pontos) : c.sem_suporte ? "não funciona aqui" : c.progresso.empty() ? std::to_string(c.pontos) : c.progresso + " · " + std::to_string(c.pontos),
                                 c.descricao, c.ganha ? cor::Ok : c.sem_suporte ? cor::Apagado : cor::Texto});
      if (linhas_folha_.empty()) vazia = "Nenhuma conquista.";
    } else if (linhas_folha_.empty()) {
      using J = conquistas::Conquistas::Jogos;
      const J j = ra_->jogos_situacao();
      vazia = j == J::Buscando ? "Buscando a lista de jogos do site..." : j == J::Falhou ? "O site não mandou a lista. Tente de novo mais tarde." : "O site não tem jogos deste console.";
      for (const auto& g : ra_->jogos()) linhas_folha_.push_back({g.nome, std::to_string(g.conquistas), "", cor::Texto});
      sel_folha_ = parecido(local_.jogo);
    }
    const int n = static_cast<int>(linhas_folha_.size()), cabem = 21;
    if (n) {
      if (teclas_.repete(TBaixo)) sel_folha_ = (sel_folha_ + 1) % n;
      if (teclas_.repete(TCima)) sel_folha_ = (sel_folha_ + n - 1) % n;
      if (teclas_.repete(TDireita)) sel_folha_ = std::min(n - 1, sel_folha_ + cabem);
      if (teclas_.repete(TEsquerda)) sel_folha_ = std::max(0, sel_folha_ - cabem);
      if (folha_ == Folha::Jogos && teclas_.apertou(TA)) {
        const auto& g = ra_->jogos()[static_cast<size_t>(sel_folha_)];
        const std::string valor = g.hash + " " + g.nome;
        folha_ = Folha::Nenhuma;
        escolher_jogo(valor);
        return;
      }
    }
    tela_cheia();
    tela_.texto(24, 12, folha_ == Folha::Lista ? "Conquistas" : "Qual é este jogo?", cor::Texto, 2);
    if (n) {
      const std::string onde = std::to_string(sel_folha_ + 1) + " de " + std::to_string(n);
      tela_.texto(LarguraTela - 24 - tela_.medir_t(onde), 18, onde, cor::Apagado);
    } else {
      tela_.texto(24, 48, vazia, cor::Apagado);
    }
    const int topo = std::clamp(sel_folha_ - cabem / 2, 0, std::max(0, n - cabem));
    for (int i = topo; i < std::min(n, topo + cabem); i++) {
      const Linha& l = linhas_folha_[static_cast<size_t>(i)];
      const int y = 40 + (i - topo) * 13;
      if (i == sel_folha_) tela_.retangulo(18, y - 2, LarguraTela - 36, 13, cor::Destaque);
      tela_.texto(24, y, cortar(l.texto, 52), i == sel_folha_ ? 0xFFFFFFFF : l.cor);
      tela_.texto(LarguraTela - 24 - tela_.medir_t(l.direita), y, l.direita, i == sel_folha_ ? 0xFFFFFFFF : cor::Apagado);
    }
    int y = 40 + cabem * 13 + 4;
    if (n)
      for (const auto& q : tela_.quebrar_l(linhas_folha_[static_cast<size_t>(sel_folha_)].detalhe, 592))
        if (y < static_cast<int>(AlturaTela) - 18) tela_.texto(24, y, q, cor::Texto), y += 11;
    rodape(folha_ == Folha::Jogos ? "A: é este   Esquerda e direita: página   B: voltar" : "Esquerda e direita: página   B: voltar");
    mostrar(nucleo_ != nullptr, tela_, true);
  }
  // O jogo da lista com o começo mais parecido com o nome do arquivo.
  int parecido(const std::string& nome) const {
    const auto limpo = [](const std::string& t) {
      std::string r;
      for (const char c : t) if (std::isalnum(static_cast<unsigned char>(c))) r += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      return r;
    };
    const std::string a = limpo(nome);
    size_t melhor = 0;
    int qual = 0;
    for (size_t i = 0; i < ra_->jogos().size(); i++) {
      const std::string b = limpo(ra_->jogos()[i].nome);
      size_t k = 0;
      while (k < a.size() && k < b.size() && a[k] == b[k]) k++;
      if (k > melhor) melhor = k, qual = static_cast<int>(i);
    }
    return qual;
  }

  ItemBarra item_nuvem() {
    using nuvem::Fase;
    if (!nuvem_) return {"Nuvem", "", {}, {}, "Este RH-Emu foi feito sem internet.", ""};
    const nuvem::Situacao s = nuvem_->situacao();
    // Prompt N (D-584): sem conta e sem jogo aberto, o QR aparece na hora; com conta, o menu da nuvem.
    ItemBarra i{"Nuvem", ">", [this] {
                  if (!nuvem_->situacao().ligada() && !nucleo_) entrando_ = true, pausa_ = false, nuvem_->entrar();
                  else pagina_ = Pagina::Nuvem;
                }, {}, "", s.ligada() ? s.texto : s.texto + ". A: mostra o QR para entrar com a sua conta do Google."};
    if (s.fase == Fase::SemConfig) {
      i.texto = "Nuvem desligada: falta configurar", i.valor = "";
      i.acao = {};
      i.ajuda = s.texto.find('(') != std::string::npos ? s.texto
                : "Este RH-Emu veio sem o cliente do Google e não há nuvem.ini em switch/rhemu. O guia diz como pôr um.";
    }
    return i;
  }

  std::vector<ItemBarra> itens_nuvem() {
    std::vector<ItemBarra> v;
    const nuvem::Situacao s = nuvem_->situacao();
    const std::string com_jogo = nucleo_ ? "Feche o jogo primeiro." : "";
    if (!s.ligada()) {
      v.push_back({"Entrar com o Google", "", [this] { entrando_ = true, pausa_ = false; nuvem_->entrar(); }, {}, com_jogo,
                   "Mostra um QR: escaneie com o celular e escolha a conta. O RH-Emu só vê os arquivos que ele mesmo criar no seu Drive."});
      return v;
    }
    v.push_back({"Arquivos na nuvem", ">", [this] { nuvem_->pedir(nuvem::Nuvem::Acao::Listar); pagina_ = Pagina::Arquivos; }, {}, com_jogo,
                 "Saves, estados e cartões de memória: o que está na nuvem e no cartão. Enviar, baixar, trocar e apagar."});
    const LocalJogo l = nucleo_ ? local_save_ : jogos_.empty() ? LocalJogo{} : LocalJogo{cfg_.raiz, jogos_[sel_].sistema, jogos_[sel_].nome};
    std::string sem_jogo = com_jogo.empty() && l.jogo.empty() ? "Escolha um jogo na lista." : com_jogo;
    v.push_back({"Subir agora", l.jogo.empty() ? "" : cortar(l.jogo, 18), [this, l] { nuvem_->depois_de_fechar(l); }, {}, sem_jogo,
                 "O save e os estados do jogo escolhido na lista. Ao fechar um jogo isso já acontece sozinho."});
    if (sem_jogo.empty() && !nuvem_->pode_desfazer(l)) sem_jogo = "A nuvem não trocou nada neste jogo.";
    v.push_back({"Desfazer a última troca", l.jogo.empty() ? "" : cortar(l.jogo, 9), [this, l] {
                   std::string erro;
                   bib_aviso_.clear();
                   status_ = nuvem_->desfazer(l, erro) ? "" : "Não desfez: " + erro;
                   auto_de_.clear();
                 }, {}, sem_jogo, "Volta o save que estava aqui antes de a nuvem trocar. Desfazer de novo refaz."});
    const auto sim_nao = [this](const char* nome, const char* chave, const char* padrao, const std::string& ajuda) {
      const bool sim = ajuste(chave, padrao) == "1";
      return ItemBarra{nome, sim ? "Sim" : "Não", {}, [this, chave, sim](int) { ajustar_geral(chave, sim ? "0" : "1"); }, "", ajuda};
    };
    v.push_back(sim_nao("Estados dos slots 1 a 4", "nuvem_estados", "0", "O \"continuar de onde parei\" sempre sobe. Estado maior que 8 MB não sobe."));
    v.push_back(sim_nao("Ajustes na nuvem", "nuvem_ajustes", "1", "Filtro, velocidade e os outros. Se mudaram nos dois lugares, vale o deste console."));
    v.push_back({"Sair da conta", "", [this] { nuvem_->sair_da_conta(); pagina_ = so_nuvem_ ? Pagina::Nuvem : Pagina::Principal; }, {}, com_jogo,
                 "Apaga daqui a entrada na sua conta. Os saves continuam no console e no seu Drive; para voltar, é só o QR de novo."});
    return v;
  }

  // ------------------------------------------------------------------ nuvem: a página Arquivos (Prompt N, D-583)
  // "saves/snes/Jogo.srm" -> "Jogo (save SNES)"; o cartão do PS2 e os dados do PSP pelo nome da pasta.
  static std::string nome_arquivo(const std::string& rel) {
    const auto sigla = [](const std::string& id) {
      for (const Sistema& x : sistemas())
        if (id == x.id) return std::string(x.sigla);
      return id;
    };
    const auto tira = [](std::string t, const std::string& fim) { return t.ends_with(fim) ? t.substr(0, t.size() - fim.size()) : t; };
    if (rel.rfind("saves/ps2/cartao/", 0) == 0) return tira(rel.substr(17), ".pasta") + " (cartão do PS2)";
    if (rel.rfind("saves/psp/SAVEDATA/", 0) == 0) return tira(rel.substr(19), ".pasta") + " (dados do PSP)";
    const size_t a = rel.find('/'), b = rel.find('/', a + 1);
    if (a == std::string::npos || b == std::string::npos) return rel;
    const std::string sis = sigla(rel.substr(a + 1, b - a - 1));
    std::string n = rel.substr(b + 1);
    if (rel.rfind("saves/", 0) == 0) return tira(n, ".srm") + " (save " + sis + ")";
    n = tira(n, ".state");
    if (n.ends_with(".auto")) return tira(n, ".auto") + " (onde parou, " + sis + ")";
    if (n.size() > 2 && n[n.size() - 2] == '.' && n.back() >= '2' && n.back() <= '4')
      return n.substr(0, n.size() - 2) + " (estado " + n.back() + ", " + sis + ")";
    return n + " (estado 1, " + sis + ")";
  }
  static std::string onde_esta(const nuvem::Arquivo& a) {
    if (a.no_cartao && a.na_nuvem) return a.iguais ? "iguais" : "diferentes";
    return a.na_nuvem ? "só na nuvem" : "só no cartão";
  }
  static std::string detalhe_arquivo(const nuvem::Arquivo& a) {
    const auto kb = [](uint64_t b) { return std::to_string((b + 1023) / 1024) + " KB"; };
    std::string t;
    if (a.no_cartao) t += "No cartão: " + nuvem::quando(a.cartao) + ", " + kb(a.bytes_cartao) + ". ";
    if (a.na_nuvem) t += "Na nuvem: " + nuvem::quando(a.nuvem) + ", " + kb(a.bytes_nuvem) + ".";
    return t;
  }
  std::vector<ItemBarra> itens_arquivos() {
    std::vector<ItemBarra> v;
    const std::string com_jogo = nucleo_ ? "Feche o jogo primeiro." : "";
    const auto lista = nuvem_->arquivos();
    for (const nuvem::Arquivo& a : lista)
      v.push_back({cortar(nome_arquivo(a.rel), 30), onde_esta(a), [this, rel = a.rel] { arq_rel_ = rel, arq_confirmar_.clear(); pagina_ = Pagina::Arquivo; }, {}, com_jogo,
                   detalhe_arquivo(a)});
    if (v.empty())
      v.push_back({nuvem_->listando() ? "Lendo..." : "Nenhum save ainda", "", {}, {}, "", "Jogue um jogo: o save e o \"onde parou\" aparecem aqui."});
    v.push_back({"Ler de novo", "", [this] { nuvem_->pedir(nuvem::Nuvem::Acao::Listar); }, {}, com_jogo,
                 "Só os arquivos que o RH-Emu criou no seu Drive aparecem (regra do Google para o login pelo QR)."});
    return v;
  }
  std::vector<ItemBarra> itens_arquivo() {
    using Acao = nuvem::Nuvem::Acao;
    std::vector<ItemBarra> v;
    nuvem::Arquivo a;
    for (const auto& x : nuvem_->arquivos()) if (x.rel == arq_rel_) a = x;
    const std::string com_jogo = nucleo_ ? "Feche o jogo primeiro." : nuvem_->listando() ? "Esperando a nuvem terminar." : "";
    const auto fazer = [this](Acao ac) { return [this, ac] { arq_confirmar_.clear(); nuvem_->pedir(ac, arq_rel_); }; };
    // Apagar pede o A duas vezes.
    const auto apagar = [this](Acao ac, const char* qual) {
      return [this, ac, qual] {
        if (arq_confirmar_ != qual) { arq_confirmar_ = qual; return; }
        arq_confirmar_.clear();
        nuvem_->pedir(ac, arq_rel_);
      };
    };
    const auto falta = [&](bool tem, const char* sem) { return !com_jogo.empty() ? com_jogo : tem ? std::string() : std::string(sem); };
    v.push_back({a.na_nuvem ? "Enviar (troca o da nuvem)" : "Enviar para a nuvem", "", fazer(Acao::Enviar), {}, falta(a.no_cartao, "Não está no cartão."),
                 "Põe o do cartão na nuvem. Se já havia um lá, ele é trocado por este."});
    v.push_back({a.no_cartao ? "Baixar (troca o do cartão)" : "Baixar para o cartão", "", fazer(Acao::Baixar), {}, falta(a.na_nuvem, "Não está na nuvem."),
                 "Põe o da nuvem no cartão. O que estava no cartão fica guardado: \"Desfazer a última troca\", no menu Nuvem, volta ele."});
    v.push_back({"Apagar da nuvem", arq_confirmar_ == "nuvem" ? "A de novo: apaga" : "", apagar(Acao::ApagarNuvem, "nuvem"), {}, falta(a.na_nuvem, "Não está na nuvem."),
                 "Vai para a lixeira do seu Drive (30 dias lá). Se você jogar este jogo de novo, o save volta a subir ao fechar."});
    v.push_back({"Apagar do cartão", arq_confirmar_ == "cartao" ? "A de novo: apaga" : "", apagar(Acao::ApagarCartao, "cartao"), {}, falta(a.no_cartao, "Não está no cartão."),
                 "Tira do cartão; fica uma cópia em nuvem/antes. Ao abrir o jogo, o da nuvem (se houver) volta sozinho."});
    return v;
  }

  // Prompt U (D-605): com --nuvem, a nuvem é a única tela. Sem conta, o QR na hora; com conta, a página Nuvem (ela mostra a
  // conta ligada). Sem o cliente do Google, a tela do QR diz o que falta e B volta.
  void comecar_so_nuvem() {
    so_nuvem_ = true;
    if (!nuvem_) {
      RLOG("Nuvem (--nuvem): este RH-Emu foi feito sem internet.");
      return;
    }
    const nuvem::Situacao s = nuvem_->situacao();
    if (s.ligada()) {
      abrir_barra();
      pagina_ = Pagina::Nuvem;
      RLOG("Nuvem (--nuvem): a conta já está ligada; mostrando a página Nuvem.");
    } else {
      entrando_ = true;
      nuvem_->entrar();
      RLOG("Nuvem (--nuvem): sem conta; mostrando o QR.");
    }
  }
  std::string quem_chamou() const { return cfg_.voltar == "rhsetup" ? "o RH Setup" : "o RH Launcher"; }

  void quadro_entrada() {
    const nuvem::Situacao s = nuvem_->situacao();
    if (so_nuvem_ && s.ligada()) {   // entrou: mostra um instante e volta para quem chamou
      if (volta_quadros_ < 0) volta_quadros_ = 90, RLOG("Nuvem (--nuvem): conta ligada.");
      tela_cheia();
      tela_.texto(24, 18, "Entrar com o Google", cor::Texto, 2);
      tela_.texto(24, 60, "Conta do Google ligada.", cor::Destaque, 2);
      tela_.texto(24, 96, "Voltando para " + quem_chamou() + "...", cor::Texto);
      mostrar(false, tela_, true);
      if (--volta_quadros_ <= 0) entrando_ = false;
      return;
    }
    if (so_nuvem_ && teclas_.apertou(TB)) {
      nuvem_->desistir_de_entrar();
      entrando_ = false;
      return;
    }
    if (teclas_.apertou(TB) || s.ligada()) {
      nuvem_->desistir_de_entrar();
      entrando_ = false;
      abrir_barra();
      pagina_ = Pagina::Nuvem;
      return;
    }
    tela_cheia();
    tela_.texto(24, 18, "Entrar com o Google", cor::Texto, 2);
    if (s.fase == nuvem::Fase::Entrando && !s.codigo.empty()) {
      const int lado = desenhar_qr(tela_, 24, 52, s.url, 232), x = 24 + lado + 24;
      int y = 58;
      const auto linhas = [&](const std::string& t, uint32_t c) {
        for (const auto& l : tela_.quebrar_l(t, LarguraTela - 16 - x)) tela_.texto(x, y, l, c), y += 12;
        y += 8;
      };
      linhas("1. Aponte a câmera do celular para o QR, ou abra:", cor::Texto);
      linhas(s.url, cor::Destaque);
      linhas("2. Digite este código:", cor::Texto);
      tela_.texto(x, y, s.codigo, 0xFFFFFFFF, tela_.medir_t(s.codigo, 3) + x + 16 <= static_cast<int>(LarguraTela) ? 3 : 2);
      y += 36;
      linhas("3. Escolha a sua conta e toque em Permitir. Pronto: esta tela fecha sozinha.", cor::Texto);
      linhas("Se aparecer \"O Google não verificou este app\", toque em Avançado e continue: o app é o RhOS, o do RH Pack.", cor::Apagado);
    } else {
      int y = 60;
      for (const auto& l : tela_.quebrar_l(s.texto, 592)) tela_.texto(24, y, l, s.fase == nuvem::Fase::Entrando ? cor::Texto : cor::Aviso), y += 12;
    }
    // Prompt N: se o pedido do código não deu certo (sem internet, cliente recusado), A pede de novo.
    const bool parou = s.fase == nuvem::Fase::Desligada;
    if (parou && teclas_.apertou(TA)) nuvem_->entrar();
    const std::string b = so_nuvem_ ? "B: voltar para " + quem_chamou() : "B: voltar";
    rodape(parou ? "A: tentar de novo  " + b : b);
    mostrar(false, tela_, true);
  }

  void quadro_barra() {
    if (nucleo_) saida_.silencio();
    if (captura_) return quadro_captura();
    const bool as_duas = teclas_.segurando(TMais) && teclas_.segurando(TMenos) && (teclas_.apertou(TMais) || teclas_.apertou(TMenos));
    // Prompt U (D-605): com --nuvem, B (ou −) na página Nuvem volta para quem chamou.
    if (so_nuvem_ && (as_duas || ((teclas_.apertou(TB) || teclas_.apertou(TMenos)) && (pagina_ == Pagina::Nuvem || pagina_ == Pagina::Principal)))) {
      pausa_ = false;
      return;
    }
    // Prompt R (D-653): com --conquistas, B (ou −) na página de entrar ou na Conquistas volta; depois de entrar, volta sozinho.
    cuidar_entrar();
    if (so_conquistas_ && (as_duas || (volta_conq_ >= 0 && --volta_conq_ <= 0) ||
                           ((teclas_.apertou(TB) || teclas_.apertou(TMenos)) &&
                            (pagina_ == Pagina::Entrar || pagina_ == Pagina::Conquistas || pagina_ == Pagina::Principal)))) {
      if (pagina_ == Pagina::Entrar) sair_de_entrar();
      pausa_ = false;
      return;
    }
    if (as_duas || teclas_.apertou(TB) || (!nucleo_ && teclas_.apertou(TMenos))) {
      if (pagina_ == Pagina::Principal || pagina_ == Pagina::Jogo || as_duas) {
        fechar_barra();
        return;
      }
      if (pagina_ == Pagina::Entrar) sair_de_entrar();
      pagina_ = pagina_ == Pagina::Confirmar ? Pagina::Controles : pagina_ == Pagina::Capa ? Pagina::Jogo
              : pagina_ == Pagina::Arquivo ? Pagina::Arquivos : pagina_ == Pagina::Arquivos ? Pagina::Nuvem
              : pagina_ == Pagina::Entrar ? Pagina::Conquistas : Pagina::Principal;
      arq_confirmar_.clear();
      pendente_.reset();
    }
    montar_pagina();
    barra_l_.usar(teclas_);
    if (!pausa_ || sair_) return;  // a ação fechou a barra
    montar_pagina();               // com o que a ação mudou
    // Prévia (D-203): no filtro e na intensidade, o jogo atrás aparece sem escurecer.
    const std::string sel = barra_l_.selecionado();
    const bool previa = pagina_ == Pagina::Principal && (sel.rfind("Filtro", 0) == 0 || sel.rfind("Intensidade", 0) == 0 || sel.rfind("Nitidez", 0) == 0);
    desenhar_barra(previa ? 0x00000000u : 0x70000000u);
    mostrar(nucleo_ != nullptr, tela_, true);
  }
  // Com o jogo, a barra vai por cima dele escurecido; na lista, por cima do fundo do console (sem as ondas andando).
  // Prompt V (D-459): as telas cheias (testes, avisos, nuvem) têm o fundo do console escolhido na lista, parado.
  void tela_cheia() { fundo_v_.desenhar(tela_, visual::tema(abas_.empty() ? "" : abas_[aba_]), 0, false); }
  // O rodapé "A: jogar   B: voltar" vira a barra de dicas: cada trecho (separado por dois espaços ou mais) é um botão e o
  // que ele faz.
  void rodape(const std::string& linha) {
    std::vector<visual::Dica> d;
    size_t i = 0;
    while (i < linha.size()) {
      size_t f = linha.find("  ", i);
      const std::string t = linha.substr(i, f == std::string::npos ? std::string::npos : f - i);
      const size_t dp = t.find(": ");
      std::string b = dp == std::string::npos ? "" : t.substr(0, dp), o = dp == std::string::npos ? t : t.substr(dp + 2);
      if (b == "Cima e baixo" || b == "Cima/baixo") b = "↑↓";
      else if (b == "Esquerda e direita") b = "←→";
      else if (b == "A ou B") b = "A/B";
      if (!t.empty()) d.push_back({b, o});
      if (f == std::string::npos) break;
      i = linha.find_first_not_of(' ', f);
      if (i == std::string::npos) break;
    }
    visual::dicas(tela_, d);
  }
  void desenhar_barra(uint32_t sobre_jogo) {
    if (nucleo_) return barra_l_.desenhar(tela_, sobre_jogo);
    desenhar_fundo(abas_.empty() ? "" : abas_[aba_], true);   // Prompt L: a cena do jogo escolhido fica atrás da barra
    barra_l_.desenhar(tela_, 0, false);
  }
  void montar_pagina() {
    switch (pagina_) {
      case Pagina::Medir: barra_l_.pagina("Medir", itens_medir()); break;
      case Pagina::Otimizar: barra_l_.pagina("Otimizações", itens_otimizar(), nucleo_ ? cortar(local_.jogo, 66) : ""); break;
      case Pagina::Conquistas:
        barra_l_.pagina("Conquistas", itens_conquistas(), "",
                        ra_->situacao().texto + (so_conquistas_ && volta_conq_ >= 0 ? " Voltando para " + quem_chamou() + "..." : ""),
                        !ra_->situacao().erro.empty());
        break;
      case Pagina::Entrar: {
        // O erro (e o campo que falta) na cor de aviso; "Entrando como X..." e a explicação, como sempre.
        const bool erro = ra_ && (!ra_aviso_.empty() || !ra_->situacao().erro.empty()) && ra_->situacao().fase != conquistas::Fase::Entrando;
        barra_l_.pagina(kTituloEntrar, itens_entrar(), "", situacao_entrar(), erro);
        break;
      }
      case Pagina::Nuvem: barra_l_.pagina("Nuvem", itens_nuvem(), "", nuvem_->situacao().texto); break;
      case Pagina::Arquivos: barra_l_.pagina("Arquivos na nuvem", itens_arquivos(), "", nuvem_->situacao().texto); break;
      case Pagina::Arquivo: {
        nuvem::Arquivo a;
        for (const auto& x : nuvem_->arquivos()) if (x.rel == arq_rel_) a = x;
        barra_l_.pagina(nome_arquivo(arq_rel_), itens_arquivo(), detalhe_arquivo(a), nuvem_->situacao().texto);
        break;
      }
      case Pagina::Controles: barra_l_.pagina("Controles", itens_controles(), "", situacao_controles()); break;
      case Pagina::Trapacas: barra_l_.pagina("Trapaças", itens_trapacas(), "", situacao_trapacas()); break;
      case Pagina::Patches: barra_l_.pagina("Patches", itens_patches(), "", situacao_patches()); break;
      case Pagina::Confirmar: barra_l_.pagina("Confirmar a troca", itens_confirmar()); break;
      case Pagina::Jogo: barra_l_.pagina(menu_jogo_.nome, itens_jogo(), linha_do_jogo(menu_jogo_)); break;
      case Pagina::Capa:
        barra_l_.pagina(capa_de_fundo_ ? "Escolher fundo" : "Escolher capa", itens_capa(), "",
                        capa_busca_.empty() ? "Parecidos com " + menu_jogo_.nome : "Parecidos com \"" + capa_busca_ + "\"");
        break;
      default: barra_l_.pagina(nucleo_ ? "RH-Emu" : "Ajustes", itens_principal(), nucleo_ ? cortar(local_.jogo, 66) : ""); break;
    }
  }
};

}  // namespace

// Disco só pela extensão não diz o console (PS1, PS2, Saturn...): decide a pasta (jogos/ps1/) ou, solto, o
// conteúdo.
std::string sistema_do_arquivo(const std::string& caminho) {
  const std::string s = sistema_do_caminho(caminho);
  if (s != "disco") return s;
  const std::string pasta = texto_u8(caminho_u8(caminho).parent_path().filename());
  for (const Sistema& x : sistemas())
    if (x.disco && pasta == x.pasta) return x.id;
  return leitor::sistema_do_disco(caminho);
}

std::string Plataforma::data_hora() {
  const std::time_t t = std::time(nullptr);
  std::tm l{};
#if defined(_WIN32)
  localtime_s(&l, &t);
#else
  localtime_r(&t, &l);
#endif
  char b[32];
  std::strftime(b, sizeof b, "%Y-%m-%d %H:%M", &l);
  return b;
}

std::string texto_energia(const Energia& e) {
  if (e.pc) return "PC (na tomada)";
  std::string t = e.dock ? "no dock" : e.carregando ? "carregando" : "na bateria";
  if (e.bateria >= 0) t += " (" + std::to_string(e.bateria) + "%)";
  return t;
}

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
  std::vector<std::string> subs = {"", "bios", "cache", "jogos"};
  for (const Sistema& x : sistemas())  // S4: uma pasta por console (jogos, saves e estados)
    for (const char* tipo : {"jogos/", "saves/", "estados/"}) subs.push_back(tipo + std::string(x.pasta));
  for (const std::string& sub : subs) {
    std::string p = sub.empty() ? raiz : juntar(raiz, sub);
    if (!criar_pastas(p)) ok = false;
  }
  return ok;
}

const char* ini_de_fabrica() { return kIniDeFabrica; }
// O arquivo de fábrica em pedaços: a chave e o texto dela (comentários e valor).
static std::vector<std::pair<std::string, std::string>> blocos_do_ini(const std::string& t) {
  std::vector<std::pair<std::string, std::string>> v;
  std::string bloco;
  for (size_t i = 0; i < t.size();) {
    const size_t f = std::min(t.find('\n', i), t.size() - 1);
    const std::string l = t.substr(i, f + 1 - i);
    i = f + 1;
    if (l == "\n") {
      bloco.clear();
      continue;
    }
    bloco += l;
    if (const auto ig = l.find('='); l[0] != ';' && ig != std::string::npos) v.push_back({l.substr(0, ig), bloco}), bloco.clear();
  }
  return v;
}

std::vector<std::string> ler_ini(const std::string& raiz, ConfigApp& cfg) {
  std::vector<std::string> log;
  const std::string arq = juntar(raiz, "rhemu.ini");
  std::vector<uint8_t> dados;
  std::string erro;
  if (!existe(arq)) {
    const std::string t = kIniDeFabrica;
    if (gravar_atomico(arq, std::vector<uint8_t>(t.begin(), t.end()), erro))
      log.push_back("rhemu.ini não existia: criado com os valores padrão (comparar=0, cpu=tradutor, segundos=0, cache=1, video3d=auto, video_thread=1, video=auto, "
                    "so_dock_ou_carregando=0, overclock=1, ritmo=som, capas=1, tipo_capa=caixa, fundo_animado=1, fundo_jogo=cena, tamanho_letra=normal, vibracao=normal, "
                    "joycon_lado=girar, trapacas=1, patches=1, modo_velocidade=console).");
    else
      log.push_back("ERRO: não consegui criar " + arq + ": " + erro + " (seguindo com os valores padrão).");
    return log;
  }
  if (!ler_arquivo(arq, dados, erro)) {
    log.push_back("ERRO: não consegui ler " + arq + ": " + erro + " (seguindo com os valores padrão).");
    return log;
  }
  const std::string texto(dados.begin(), dados.end());
  auto apara = [](std::string s) {
    const char* esp = " \t\r\n";
    s.erase(0, s.find_first_not_of(esp));
    const auto f = s.find_last_not_of(esp);
    s.erase(f == std::string::npos ? 0 : f + 1);
    return s;
  };
  size_t ini = 0;
  int n = 0;
  bool tem_cache = false;
  std::set<std::string> vistas;
  while (ini <= texto.size()) {
    size_t fim = texto.find('\n', ini);
    if (fim == std::string::npos) fim = texto.size();
    std::string linha = apara(texto.substr(ini, fim - ini));
    ini = fim + 1;
    n++;
    if (n == 1 && linha.rfind("\xEF\xBB\xBF", 0) == 0) linha = apara(linha.substr(3));  // BOM do Bloco de Notas
    if (linha.empty() || linha[0] == ';' || linha[0] == '#' || linha[0] == '[') continue;
    const auto ig = linha.find('=');
    std::string chave = ig == std::string::npos ? linha : apara(linha.substr(0, ig));
    std::string valor = ig == std::string::npos ? "" : apara(linha.substr(ig + 1));
    for (auto& c : chave) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (auto& c : valor) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const std::string onde = "rhemu.ini, linha " + std::to_string(n) + ": ";
    vistas.insert(chave);
    if (chave == "comparar" && (valor == "0" || valor == "1" || valor == "sim" || valor == "não" || valor == "nao")) {
      cfg.comparar = valor == "1" || valor == "sim";
    } else if (chave == "cpu" && (valor == "tradutor" || valor == "ir" || valor == "interpretador")) {
      cfg.cpu = valor;
    } else if (chave == "segundos" && !valor.empty() &&
               valor.find_first_not_of("0123456789") == std::string::npos && valor.size() <= 6) {
      cfg.segundos = std::atof(valor.c_str());
    } else if (chave == "so_dock_ou_carregando" &&
               (valor == "0" || valor == "1" || valor == "sim" || valor == "não" || valor == "nao")) {
      cfg.so_dock_ou_carregando = valor == "1" || valor == "sim";
    } else if (chave == "overclock" && (valor == "0" || valor == "1" || valor == "sim" || valor == "não" || valor == "nao")) {
      cfg.overclock = valor == "1" || valor == "sim";
    } else if (chave == "cache" && (valor == "0" || valor == "1" || valor == "sim" || valor == "não" || valor == "nao")) {
      cfg.cache = valor == "1" || valor == "sim", tem_cache = true;
    } else if (chave == "cache_mb" && !valor.empty() && valor.find_first_not_of("0123456789") == std::string::npos) {
      // Até a v0.3 era o limite por jogo. O limite acabou (D-377); o 0 continua querendo dizer "sem cache".
      const bool zero = valor.find_first_not_of('0') == std::string::npos;
      if (!tem_cache) cfg.cache = !zero;
      log.push_back(onde + (zero ? "cache_mb=0 vale como cache=0 (sem cache)." : "cache_mb não limita mais nada: o cache não tem limite de tamanho."));
    } else if (chave == "video3d" && (valor == "auto" || valor == "processador")) {
      cfg.video3d = valor;
    } else if (chave == "video_thread" && (valor == "0" || valor == "1" || valor == "sim" || valor == "não" || valor == "nao")) {
      cfg.video_thread = valor == "1" || valor == "sim";
    } else if (chave == otimizacoes::kModo && (valor == "console" || valor == "exato" || valor == "equilibrado" || valor == "rapido" || valor == "rápido")) {
      if (valor != "console") cfg.otimiza[chave] = valor == "rápido" ? "rapido" : valor;   // Prompt O
    } else if (otimizacoes::item(chave) && (valor == "modo" || otimizacoes::tem(*otimizacoes::item(chave), "", valor))) {
      if (valor != "modo") cfg.otimiza[chave] = valor;
    } else if (chave == "video" && (valor == "auto" || valor == "deko3d" || valor == "opengl")) {
      cfg.video = valor;
    } else if (chave == "ritmo" && (valor == "som" || valor == "tela")) {
      cfg.ritmo = valor;
    } else if (chave == "capas" && (valor == "0" || valor == "1" || valor == "sim" || valor == "não" || valor == "nao")) {
      cfg.capas = valor == "1" || valor == "sim";   // Prompt V (D-461)
    } else if (chave == "tipo_capa" && (valor == "caixa" || valor == "titulo" || valor == "título" || valor == "jogo")) {
      cfg.tipo_capa = valor == "título" ? "titulo" : valor;
    } else if (chave == "fundo_animado" && (valor == "0" || valor == "1" || valor == "sim" || valor == "não" || valor == "nao")) {
      cfg.fundo_animado = valor == "1" || valor == "sim";
    } else if (chave == "fundo_jogo" && (valor == "cena" || valor == "titulo" || valor == "título" || valor == "console")) {
      cfg.fundo_jogo = valor == "título" ? "titulo" : valor;   // Prompt L (D-593)
    } else if (chave == "tamanho_letra" && (valor == "normal" || valor == "grande")) {
      cfg.tamanho_letra = valor;
    } else if (chave == "vibracao" && (valor == "desligada" || valor == "fraca" || valor == "normal" || valor == "forte")) {
      cfg.vibracao = valor;   // Prompt 4 (D-511)
    } else if (chave == "joycon_lado" && (valor == "girar" || valor == "como_vem")) {
      cfg.joycon_lado = valor;
    } else if (chave == "trapacas" && (valor == "0" || valor == "1" || valor == "sim" || valor == "não" || valor == "nao")) {
      cfg.trapacas = valor == "1" || valor == "sim";
    } else if (chave == "patches" && (valor == "0" || valor == "1" || valor == "sim" || valor == "não" || valor == "nao")) {
      cfg.patches = valor == "1" || valor == "sim";
    } else {
      log.push_back(onde + "\"" + linha +
                    "\" ignorada (chaves: comparar=0|1, cpu=tradutor|ir|interpretador, segundos=N, cache=0|1, video3d=auto|processador, video_thread=0|1, video=auto|deko3d|opengl, "
                    "so_dock_ou_carregando=0|1, overclock=0|1, ritmo=som|tela, capas=0|1, tipo_capa=caixa|titulo|jogo, fundo_animado=0|1, fundo_jogo=cena|titulo|console, "
                    "tamanho_letra=normal|grande, vibracao=desligada|fraca|normal|forte, joycon_lado=girar|como_vem, trapacas=0|1, patches=0|1, "
                    "modo_velocidade=console|exato|equilibrado|rapido, e as otimizações, com os valores que o comentário de cada uma diz).");
    }
  }
  // Item 5 (D-379): as chaves que o arquivo não tem entram no fim, com o comentário e o valor de fábrica. O cache_mb=0 da
  // v0.3 (sem cache) vira cache=0, para a chave nova não ligar o que o dono tinha desligado.
  std::string novas, quais;
  for (const auto& [chave, bloco] : blocos_do_ini(kIniDeFabrica)) {
    if (vistas.count(chave)) continue;
    std::string b = bloco;
    if (chave == "cache" && !cfg.cache) b.replace(b.rfind("cache=1"), 7, "cache=0");
    novas += "\n" + b, quais += (quais.empty() ? "" : ", ") + chave;
  }
  if (!novas.empty()) {
    const std::string fim = texto.empty() || texto.back() == '\n' ? "" : "\n";
    const std::string t = texto + fim + novas;
    if (gravar_atomico(arq, std::vector<uint8_t>(t.begin(), t.end()), erro)) log.push_back("rhemu.ini: chaves novas acrescentadas no fim: " + quais + ".");
    else log.push_back("ERRO: não consegui acrescentar chaves ao rhemu.ini: " + erro);
  }
  log.push_back("rhemu.ini lido: comparar=" + std::string(cfg.comparar ? "1" : "0") +
                ", cpu=" + (cfg.cpu.empty() ? std::string("tradutor") : cfg.cpu) +
                ", segundos=" + num(cfg.segundos, 0) + ", cache=" + (cfg.cache ? "1" : "0") + ", video3d=" + cfg.video3d + ", video_thread=" + (cfg.video_thread ? "1" : "0") + ", video=" + cfg.video +
                ", so_dock_ou_carregando=" + (cfg.so_dock_ou_carregando ? "1" : "0") + ", capas=" + (cfg.capas ? "1" : "0") + ", tipo_capa=" + cfg.tipo_capa +
                ", fundo_animado=" + (cfg.fundo_animado ? "1" : "0") + ", fundo_jogo=" + cfg.fundo_jogo + ", tamanho_letra=" + cfg.tamanho_letra + ", vibracao=" + cfg.vibracao +
                ", joycon_lado=" + cfg.joycon_lado + ", trapacas=" + (cfg.trapacas ? "1" : "0") + ", patches=" + (cfg.patches ? "1" : "0") + [&] {

                  std::string t = ", modo_velocidade=" + (cfg.otimiza.count(otimizacoes::kModo) ? cfg.otimiza[otimizacoes::kModo] : std::string("console"));
                  for (const auto& [k, v] : cfg.otimiza) if (k != otimizacoes::kModo) t += ", " + k + "=" + v;
                  return t;
                }() + ".");
  log.push_back(cfg.overclock ? "rhemu.ini: overclock=1 (CPU a 1785 MHz no jogo, pelo Horizon OC ou pelo sys-clk; sem eles, o impulso do sistema nos 2D)."
                               : "rhemu.ini: overclock=0 (CPU no clock normal).");
  return log;
}

uint64_t Plataforma::espaco_livre(const std::string& pasta) {
  std::error_code ec;
  const auto e = std::filesystem::space(caminho_u8(pasta), ec);
  return ec ? 0 : e.available;
}

std::vector<std::string> ler_argumentos(const std::vector<std::string>& args, ConfigApp& cfg) {
  std::vector<std::string> log;
  for (size_t i = 0; i < args.size(); i++) {
    const std::string& a = args[i];
    if (a == "--segundos" && i + 1 < args.size())
      cfg.segundos = std::atof(args[++i].c_str());
    else if (a == "--comparar")
      cfg.comparar = true;
    else if (a == "--cpu" && i + 1 < args.size())
      cfg.cpu = args[++i];
    else if (a == "--nuvem")
      cfg.so_nuvem = true;
    else if (a == "--conquistas")
      cfg.so_conquistas = true;
    else if (a == "--voltar" && i + 1 < args.size())
      cfg.voltar = args[++i];
    else if (!a.empty() && a[0] != '-')
      cfg.jogo_inicial = a;
    else
      log.push_back("Argumento ignorado: " + a);
  }
  // Prompt U (D-605): só os dois que o RH Setup e o RH Launcher mandam; outro nome vira o RH Launcher.
  if (!cfg.voltar.empty() && cfg.voltar != "rhsetup" && cfg.voltar != "rhlauncher") {
    log.push_back("--voltar " + cfg.voltar + " não existe: a volta é para o RH Launcher");
    cfg.voltar = "rhlauncher";
  }
  if (cfg.so_nuvem && cfg.so_conquistas) {
    log.push_back("--nuvem e --conquistas juntos: vale só o --nuvem");
    cfg.so_conquistas = false;
  }
  if (cfg.so_conquistas) {
    log.push_back(std::string("Aberto só para as conquistas (--conquistas); ao entrar ou apertar B, volta para ") +
                  (cfg.voltar == "rhsetup" ? "o RH Setup" : "o RH Launcher") + ".");
    if (!cfg.jogo_inicial.empty()) log.push_back("Com --conquistas, o jogo " + cfg.jogo_inicial + " não abre.");
    cfg.jogo_inicial.clear();
  }
  if (cfg.so_nuvem) {
    log.push_back(std::string("Aberto só para a nuvem (--nuvem); ao entrar ou apertar B, volta para ") +
                  (cfg.voltar == "rhsetup" ? "o RH Setup" : "o RH Launcher") + ".");
    if (!cfg.jogo_inicial.empty()) log.push_back("Com --nuvem, o jogo " + cfg.jogo_inicial + " não abre.");
    cfg.jogo_inicial.clear();
  }
  return log;
}

static Volta volta_para(const std::string& voltar, const std::string& sd, const std::string& argumento) {
  if (voltar == "rhsetup") {
    const std::string nro = sd + "/switch/rhsetup/rhsetup.nro";
    if (existe(nro)) return {nro, nro + " " + argumento};
  }
  return {sd + "/hbmenu.nro", sd + "/hbmenu.nro"};
}
Volta volta_da_nuvem(const std::string& voltar, const std::string& sd) { return volta_para(voltar, sd, "--voltou-da-nuvem"); }
Volta volta_das_conquistas(const std::string& voltar, const std::string& sd) { return volta_para(voltar, sd, "--voltou-das-conquistas"); }

int rodar_app(Plataforma& p, const ConfigApp& cfg) {
  App app(p, cfg);
  return app.rodar();
}

}  // namespace rhemu::app
