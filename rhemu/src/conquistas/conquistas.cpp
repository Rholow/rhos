#include "conquistas.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>

#include "../core/leitor/disco.hpp"
#include "rc_client.h"
#include "rc_hash.h"
#include "../core/dc/disco.hpp"
#include "rhemu/util.hpp"

// O rcheevos lê os discos por aqui: é o leitor do RH-Emu (.cue, .iso, .img, .cso), não o dele.
// No GD-ROM o programa costuma estar na última faixa: aí quem lê é o disco do núcleo do Dreamcast, que tem todas.
namespace {
struct DiscoAberto {
  rhemu::leitor::Disco d;
  std::unique_ptr<rhemu::dc::Disco> gd;
  bool ler(uint32_t setor, uint8_t* s) { return gd ? gd->dados(setor + 150, s) : d.ler_setor(setor, s); }
};
}  // namespace
extern "C" void rc_hash_get_default_cdreader(struct rc_hash_cdreader* r) {
  std::memset(r, 0, sizeof *r);
  r->open_track = [](const char* caminho, uint32_t) -> void* {
    auto x = std::make_unique<DiscoAberto>();
    std::string erro;
    if (!x->d.abrir(caminho, erro)) return nullptr;
    uint8_t s[2048];
    if (x->d.ler_setor(x->d.base_lba(), s) && !std::memcmp(s, "SEGA SEGAKATANA ", 16)) {
      x->gd = std::make_unique<rhemu::dc::Disco>();
      if (!x->gd->abrir(caminho, erro)) return nullptr;
    }
    return x.release();
  };
  r->read_sector = [](void* d, uint32_t setor, void* para, size_t n) -> size_t {
    uint8_t s[2048];
    size_t lido = 0;
    for (; lido < n && static_cast<DiscoAberto*>(d)->ler(setor, s); setor++) {
      const size_t k = std::min<size_t>(n - lido, sizeof s);
      std::memcpy(static_cast<uint8_t*>(para) + lido, s, k);
      lido += k;
    }
    return lido;
  };
  r->close_track = [](void* d) { delete static_cast<DiscoAberto*>(d); };
  r->first_track_sector = [](void* d) -> uint32_t {
    auto& x = *static_cast<DiscoAberto*>(d);
    return x.gd ? x.gd->base() - 150 : x.d.base_lba();
  };
}

namespace rhemu::conquistas {

namespace {
constexpr double kTentarDeNovo = 60;
double agora() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
std::string campo(const std::string& corpo, const std::string& nome) {
  for (size_t i = 0; i < corpo.size();) {
    const size_t f = std::min(corpo.find('&', i), corpo.size());
    if (corpo.compare(i, nome.size() + 1, nome + "=") == 0) return corpo.substr(i + nome.size() + 1, f - i - nome.size() - 1);
    i = f + 1;
  }
  return {};
}
void apagar(std::string& s) {
  for (volatile char& c : s) c = 0;
  s.clear();
}
Conquistas& eu(rc_client_t* c) { return *static_cast<Conquistas*>(rc_client_get_userdata(c)); }
std::string pontos(uint32_t n) { return std::to_string(n) + (n == 1 ? " ponto" : " pontos"); }
}  // namespace

uint32_t console_do_site(const std::string& s) {
  static const std::pair<const char*, uint32_t> t[] = {
      {"nes", RC_CONSOLE_NINTENDO}, {"snes", RC_CONSOLE_SUPER_NINTENDO}, {"gb", RC_CONSOLE_GAMEBOY}, {"gbc", RC_CONSOLE_GAMEBOY_COLOR},
      {"gba", RC_CONSOLE_GAMEBOY_ADVANCE}, {"sms", RC_CONSOLE_MASTER_SYSTEM}, {"gg", RC_CONSOLE_GAME_GEAR}, {"md", RC_CONSOLE_MEGA_DRIVE},
      {"ps1", RC_CONSOLE_PLAYSTATION}, {"ps2", RC_CONSOLE_PLAYSTATION_2}, {"psp", RC_CONSOLE_PSP}, {"n64", RC_CONSOLE_NINTENDO_64},
      {"nds", RC_CONSOLE_NINTENDO_DS}, {"dc", RC_CONSOLE_DREAMCAST}, {"saturn", RC_CONSOLE_SATURN}};
  for (const auto& [n, v] : t) if (s == n) return v;
  return 0;
}

std::string hash_do_jogo(const std::string& sistema, const std::string& caminho) {
  const uint32_t c = console_do_site(sistema);
  if (!c) return {};
  rc_hash_iterator_t it;
  rc_hash_initialize_iterator(&it, caminho.c_str(), nullptr, 0);
  char h[33] = {};
  const bool ok = rc_hash_generate(h, c, &it) != 0;
  rc_hash_destroy_iterator(&it);
  return ok ? h : "";
}

std::string agente_rcheevos() {
  char b[64] = {};
  rc_client_t* c = rc_client_create([](uint32_t, uint8_t*, uint32_t, rc_client_t*) -> uint32_t { return 0; },
                                    [](const rc_api_request_t*, rc_client_server_callback_t, void*, rc_client_t*) {});
  rc_client_get_user_agent_clause(c, b, sizeof b);
  rc_client_destroy(c);
  return b;
}

Conquistas::Conquistas(std::string raiz, std::unique_ptr<rede::Http> http) : raiz_(std::move(raiz)), http_(std::move(http)) {
  rc_ = rc_client_create([](uint32_t e, uint8_t* p, uint32_t n, rc_client_t* c) -> uint32_t { return eu(c).ler(e, p, n); },
                         [](const rc_api_request_t* r, rc_client_server_callback_t v, void* d, rc_client_t* c) {
                           eu(c).chamar_site(r->url, r->post_data, r->content_type, reinterpret_cast<void (*)(const void*, void*)>(v), d);
                         });
  rc_client_set_userdata(rc_, this);
  rc_client_set_hardcore_enabled(rc_, 0);   // D-116: só com aprovação do site
  rc_client_set_event_handler(rc_, [](const rc_client_event_t* e, rc_client_t* c) { eu(c).evento(e); });
  rc_client_enable_logging(rc_, RC_CLIENT_LOG_LEVEL_WARN, [](const char* t, const rc_client_t* c) { eu(const_cast<rc_client_t*>(c)).anotar(t); });
  thread_ = std::thread([this] { laco(); });
  std::vector<uint8_t> d;
  std::string erro;
  const std::string arq = juntar(raiz_, "conquistas/conta.txt");
  if (existe(arq) && ler_arquivo(arq, d, erro)) {
    const std::string t(d.begin(), d.end());
    const size_t n = t.find('\n');
    if (n != std::string::npos) usuario_ = t.substr(0, n), token_ = t.substr(n + 1, t.find('\n', n + 1) - n - 1);
  }
  if (!token_.empty()) entrar_com_token();
  else usuario_.clear();
}

Conquistas::~Conquistas() {
  fechando_ = true;
  parar_ = true;
  {
    std::lock_guard t(mu_);
    fila_.clear();
  }
  cv_.notify_all();
  thread_.join();
  core_ = nullptr;
  memoria_.clear();
  rc_client_destroy(rc_);
}

// ---------------------------------------------------------------------------------------------- a thread da internet
void Conquistas::laco() {
  std::unique_lock t(mu_);
  while (!parar_) {
    if (fila_.empty()) {
      cv_.wait(t);
      continue;
    }
    auto f = std::move(fila_.front());
    fila_.pop_front();
    t.unlock();
    Volta v = f();
    f = nullptr;
    t.lock();
    voltas_.push_back(std::move(v));
  }
}

void Conquistas::mandar(std::function<Volta()> f) {
  {
    std::lock_guard t(mu_);
    fila_.push_back(std::move(f));
  }
  cv_.notify_all();
}

void Conquistas::receber() {
  for (;;) {
    Volta v;
    {
      std::lock_guard t(mu_);
      if (voltas_.empty()) return;
      v = std::move(voltas_.front());
      voltas_.pop_front();
    }
    v();
  }
}

void Conquistas::chamar_site(const char* url, const char* corpo_c, const char* tipo_c, void (*volta)(const void*, void*), void* dados) {
  std::string corpo = corpo_c ? corpo_c : "", tipo = tipo_c && *tipo_c ? tipo_c : "application/x-www-form-urlencoded";
  const std::string r = campo(corpo, "r");
  const uint32_t ganha = r == "awardachievement" ? static_cast<uint32_t>(std::strtoul(campo(corpo, "a").c_str(), nullptr, 10)) : 0;
  if (ganha) a_enviar_.insert(ganha);
  const auto responder = [this, volta, dados, ganha](int codigo, const std::string& texto) {
    rc_api_server_response_t s{};
    s.http_status_code = codigo ? codigo : RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    s.body = texto.c_str();
    s.body_length = texto.size();
    if (ganha && codigo == 200) a_enviar_.erase(ganha);
    volta(&s, dados);
  };
  // Sem envio: a presença "jogando agora" também fica no console.
  if (r == "ping" && sem_envio_agora_) {
    std::lock_guard t(mu_);
    voltas_.push_back([responder] { responder(200, "{\"Success\":true}"); });
    return;
  }
  mandar([this, responder, url = std::string(url), corpo = std::move(corpo), tipo = std::move(tipo)]() mutable -> Volta {
    rede::Pedido p;
    p.url = url;
    p.limite_s = 30;
    p.cancelar = &parar_;
    if (!corpo.empty()) {
      p.metodo = "POST";
      p.cabecalhos = {"Content-Type: " + tipo};
      p.corpo = corpo;
      apagar(corpo);   // pode ter a senha
    }
    rede::Resposta s = http_->pedir(p);
    apagar(p.corpo);
    return [responder, codigo = s.codigo, texto = s.codigo ? std::move(s.corpo) : std::move(s.erro)] { responder(codigo, texto); };
  });
}

// ---------------------------------------------------------------------------------------------- conta
void Conquistas::anotar(const std::string& t) {
  if (!token_.empty() && t.find(token_) != std::string::npos) return;
  log_.push_back("Conquistas: " + t);
}

void Conquistas::falhou(const std::string& texto) {
  fase_ = Fase::Erro;
  texto_ = texto;
  tentar_em_ = agora() + kTentarDeNovo;
  anotar(texto);
}

void Conquistas::entrar(const std::string& usuario, std::string& senha) {
  fase_ = Fase::Entrando;
  texto_ = "Entrando no RetroAchievements...";
  usuario_.clear();
  rc_client_begin_login_with_password(rc_, usuario.c_str(), senha.c_str(),
      [](int r, const char* e, rc_client_t* c, void*) { eu(c).entrou(r, e); }, nullptr);
  apagar(senha);
}

void Conquistas::entrar_com_token() {
  fase_ = Fase::Entrando;
  texto_ = "Entrando no RetroAchievements...";
  rc_client_begin_login_with_token(rc_, usuario_.c_str(), token_.c_str(),
      [](int r, const char* e, rc_client_t* c, void*) { eu(c).entrou(r, e); }, nullptr);
}

void Conquistas::entrou(int r, const char* erro) {
  if (fechando_ || r == RC_ABORTED) return;
  const std::string arq = juntar(raiz_, "conquistas/conta.txt");
  if (r == RC_OK) {
    const rc_client_user_t* u = rc_client_get_user_info(rc_);
    usuario_ = u->username;
    token_ = u->token;
    fase_ = Fase::Pronta;
    texto_.clear();
    std::error_code ec;
    std::filesystem::create_directories(juntar(raiz_, "conquistas"), ec);
    const std::string t = usuario_ + "\n" + token_ + "\n";
    std::string e;
    if (!gravar_atomico(arq, std::span(reinterpret_cast<const uint8_t*>(t.data()), t.size()), e)) anotar("login não gravado: " + e);
    anotar("conta ligada.");
    if (core_) procurar();
    return;
  }
  if (r == RC_INVALID_CREDENTIALS || r == RC_EXPIRED_TOKEN || r == RC_ACCESS_DENIED) {
    std::error_code ec;
    if (!token_.empty()) std::filesystem::remove(arq, ec);
    texto_ = r == RC_INVALID_CREDENTIALS && token_.empty() ? "Usuário ou senha errados." : "O login venceu: entre de novo.";
    if (r == RC_ACCESS_DENIED) texto_ = "O site recusou esta conta.";
    token_.clear(), usuario_.clear();
    fase_ = Fase::Desligada;
    anotar(texto_);
    return;
  }
  if (token_.empty()) {   // era com senha: só a pessoa tenta de novo
    fase_ = Fase::Desligada;
    texto_ = "Não entrou: " + std::string(erro ? erro : "sem internet") + ".";
    anotar(texto_);
  } else {
    falhou("Sem conversa com o RetroAchievements (" + std::string(erro ? erro : "sem internet") + ").");
  }
}

void Conquistas::sair_da_conta() {
  rc_client_unload_game(rc_);
  rc_client_logout(rc_);
  std::error_code ec;
  std::filesystem::remove(juntar(raiz_, "conquistas/conta.txt"), ec);
  apagar(token_);
  usuario_.clear(), texto_.clear();
  fase_ = Fase::Desligada;
  tentar_em_ = 0;
  anotar("conta desligada.");
}

// ---------------------------------------------------------------------------------------------- jogo
void Conquistas::abriu(Core& c, const std::string& sistema, const std::string& caminho, const std::string& a_mao) {
  fechou();
  core_ = &c;
  sistema_ = sistema, caminho_ = caminho, a_mao_ = a_mao;
  memoria_ = c.memoria_conquistas();
  if (!rc_client_get_user_info(rc_)) {
    if (!token_.empty() && fase_ != Fase::Entrando) entrar_com_token();   // entrou() chama procurar()
    return;
  }
  procurar();
}

void Conquistas::procurar() {
  tentar_em_ = 0;
  if (memoria_.empty() || !console_do_site(sistema_)) {
    fase_ = Fase::NaoReconhecido, texto_ = "Este console ainda não tem conquistas no RH-Emu.";
    return;
  }
  fase_ = Fase::Procurando;
  texto_ = "Procurando o jogo no RetroAchievements...";
  if (!a_mao_.empty()) return carregar(a_mao_);
  if (!hash_.empty()) return carregar(hash_);
  mandar([this, n = partida_, s = sistema_, c = caminho_]() -> Volta {
    return [this, n, h = hash_do_jogo(s, c)] {
      if (n != partida_ || !core_) return;
      hash_ = h;
      if (!h.empty()) return carregar(h);
      fase_ = Fase::NaoReconhecido, texto_ = "Não deu para ler este jogo como o RetroAchievements pede.";
      anotar(texto_);
    };
  });
}

void Conquistas::carregar(const std::string& hash) {
  sem_envio_agora_ = sem_envio_ || !a_mao_.empty();
  rc_client_set_spectator_mode_enabled(rc_, sem_envio_agora_);
  rc_client_begin_load_game(rc_, hash.c_str(), [](int r, const char* e, rc_client_t* c, void*) { eu(c).carregou(r, e); }, nullptr);
}

void Conquistas::carregou(int r, const char* erro) {
  if (fechando_ || r == RC_ABORTED || !core_) return;
  if (r == RC_NO_GAME_LOADED) {
    fase_ = Fase::NaoReconhecido;
    texto_ = "O RetroAchievements não reconheceu este arquivo.";
    anotar(texto_);
    return;
  }
  if (r != RC_OK) return falhou("O jogo não carregou no RetroAchievements (" + std::string(erro ? erro : "sem internet") + ").");
  const rc_client_game_t* g = rc_client_get_game_info(rc_);
  if (!rc_client_has_achievements(rc_)) {
    fase_ = Fase::SemConquistas, texto_ = std::string(g->title) + ": ainda sem conquistas no site.";
    anotar(texto_);
    return;
  }
  fase_ = Fase::Jogando, texto_.clear();
  const Situacao s = situacao();
  avisos_.push_back({s.texto, 4});
  anotar("jogo reconhecido, " + std::to_string(s.total) + " conquistas" + (s.sem_envio ? ", sem envio." : "."));
}

void Conquistas::fechou() {
  partida_++;
  rc_client_unload_game(rc_);
  core_ = nullptr;
  memoria_.clear();
  hash_.clear(), a_mao_.clear();
  jogos_.clear(), jogos_s_ = Jogos::Nada;
  sem_envio_agora_ = false;
  if (fase_ > Fase::Pronta && rc_client_get_user_info(rc_)) fase_ = Fase::Pronta, texto_.clear(), tentar_em_ = 0;
}

void Conquistas::quadro() {
  if (fase_ == Fase::Jogando) rc_client_do_frame(rc_);
}

void Conquistas::parado() {
  receber();
  rc_client_idle(rc_);   // os envios que falharam tentam de novo por aqui; com o jogo parado, também a presença
  if (tentar_em_ > 0 && agora() >= tentar_em_) {
    tentar_em_ = 0;
    if (!rc_client_get_user_info(rc_)) { if (!token_.empty()) entrar_com_token(); }
    else if (core_) procurar();
  }
}

void Conquistas::reiniciou() { rc_client_reset(rc_); }
void Conquistas::memoria_mudou() { if (core_) memoria_ = core_->memoria_conquistas(); }

std::vector<uint8_t> Conquistas::progresso() const {
  if (fase_ != Fase::Jogando) return {};
  std::vector<uint8_t> d(rc_client_progress_size(rc_));
  if (d.empty() || rc_client_serialize_progress_sized(rc_, d.data(), d.size()) != RC_OK) return {};
  return d;
}
void Conquistas::progresso(std::span<const uint8_t> d) {
  memoria_mudou();
  // Um progresso que não é deste conjunto é recusado pelo rcheevos, que então recomeça as contagens.
  if (fase_ == Fase::Jogando && (d.empty() || rc_client_deserialize_progress_sized(rc_, d.data(), d.size()) != RC_OK))
    rc_client_deserialize_progress_sized(rc_, nullptr, 0);
}

uint32_t Conquistas::ler(uint32_t end, uint8_t* p, uint32_t n) const {
  for (const TrechoMemoria& t : memoria_) {
    if (end < t.inicio || end - t.inicio >= t.tamanho) continue;
    const uint32_t o = end - t.inicio, k = std::min(n, t.tamanho - o);
    if (t.ler) for (uint32_t i = 0; i < k; i++) p[i] = t.ler(o + i);
    else if (t.troca) for (uint32_t i = 0; i < k; i++) p[i] = t.p[(o + i) ^ t.troca];
    else std::memcpy(p, t.p + o, k);
    return k < n ? k + ler(end + k, p + k, n - k) : k;   // um valor de 32 bits pode cruzar dois trechos
  }
  return 0;
}

// ---------------------------------------------------------------------------------------------- o que a tela mostra
void Conquistas::evento(const rc_client_event_t* e) {
  if (fechando_) return;
  switch (e->type) {
    case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED:
      avisos_.push_back({std::string(sem_envio_agora_ ? "Conquista (sem envio): " : "Conquista: ") + e->achievement->title + " · " + pontos(e->achievement->points), 5});
      break;
    case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_SHOW:
    case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_UPDATE:
      avisos_.push_back({std::string(e->achievement->title) + ": " + e->achievement->measured_progress, 2});
      break;
    case RC_CLIENT_EVENT_GAME_COMPLETED:
      avisos_.push_back({"Todas as conquistas deste jogo!", 6});
      break;
    case RC_CLIENT_EVENT_SERVER_ERROR:
      if (e->server_error) {
        a_enviar_.erase(e->server_error->related_id);
        avisos_.push_back({"O site recusou: " + std::string(e->server_error->error_message ? e->server_error->error_message : "erro"), 5});
      }
      break;
    case RC_CLIENT_EVENT_DISCONNECTED:
      avisos_.push_back({"Sem internet: a conquista vai ser enviada quando ela voltar", 4});
      break;
    case RC_CLIENT_EVENT_RECONNECTED:
      avisos_.push_back({"As conquistas pendentes foram enviadas", 3});
      break;
    default: break;
  }
}

Situacao Conquistas::situacao() const {
  Situacao s;
  s.fase = fase_, s.texto = texto_, s.usuario = usuario_;
  s.a_mao = !a_mao_.empty(), s.sem_envio = core_ ? sem_envio_agora_ : sem_envio_;
  if (fase_ == Fase::Desligada && s.texto.empty()) s.texto = "Sem conta do RetroAchievements.";
  if (fase_ == Fase::Pronta) s.texto = "Conta de " + usuario_ + ".";
  if (fase_ == Fase::Jogando) {
    rc_client_user_game_summary_t r;
    rc_client_get_user_game_summary(rc_, &r);
    s.jogo = rc_client_get_game_info(rc_)->title;
    s.total = r.num_promoted_achievements, s.ganhas = r.num_unlocked_achievements;
    s.pontos_total = r.points_available, s.pontos = r.points_unlocked;
    s.texto = s.jogo + ": " + std::to_string(s.ganhas) + " de " + std::to_string(s.total) + " conquistas" + (s.sem_envio ? " (sem envio)" : "");
  }
  return s;
}

std::vector<Conquista> Conquistas::lista() const {
  std::vector<Conquista> v;
  if (fase_ != Fase::Jogando) return v;
  auto* l = rc_client_create_achievement_list(rc_, RC_CLIENT_ACHIEVEMENT_CATEGORY_PROMOTED, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
  if (!l) return v;
  for (uint32_t b = 0; b < l->num_buckets; b++)
    for (uint32_t i = 0; i < l->buckets[b].num_achievements; i++) {
      const rc_client_achievement_t* a = l->buckets[b].achievements[i];
      v.push_back({a->id, a->points, a->title, a->description, a->measured_progress, a->state == RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED,
                   a->state == RC_CLIENT_ACHIEVEMENT_STATE_DISABLED});
    }
  rc_client_destroy_achievement_list(l);
  return v;
}

void Conquistas::pedir_jogos() {
  if (jogos_s_ == Jogos::Buscando || jogos_s_ == Jogos::Prontos || !core_) return;
  jogos_s_ = Jogos::Buscando;
  auto* n = new uint64_t(partida_);
  rc_client_begin_fetch_game_list(rc_, console_do_site(sistema_), [](int r, const char*, rc_client_game_list_t* l, rc_client_t* c, void* d) {
    Conquistas& q = eu(c);
    const std::unique_ptr<uint64_t> n(static_cast<uint64_t*>(d));
    if (*n == q.partida_) {
      q.jogos_s_ = r == RC_OK && l ? Jogos::Prontos : Jogos::Falhou;
      for (uint32_t i = 0; r == RC_OK && l && i < l->num_entries; i++) {
        const auto& j = l->entries[i];
        if (j.num_achievements && j.num_supported_hashes) q.jogos_.push_back({j.id, j.num_achievements, j.name, j.supported_hashes[0]});
      }
      std::sort(q.jogos_.begin(), q.jogos_.end(), [](const JogoDoSite& a, const JogoDoSite& b) { return a.nome < b.nome; });
    }
    if (l) rc_client_destroy_game_list(l);
  }, n);
}

}  // namespace rhemu::conquistas
