#include "conquistas.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <cctype>
#include <filesystem>
#include <set>

#include "../core/leitor/disco.hpp"
#include "gancho_rc.h"
#include "rc_api_runtime.h"
#include "rc_client.h"
#include "rc_error.h"
#include "rc_hash.h"
#include "../core/dc/disco.hpp"
#include "../core/leitor/pacote.hpp"
#include "../rede/json.hpp"
#include "../rede/md5.hpp"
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
struct Lido { std::unique_ptr<leitor::Fonte> f; uint64_t pos = 0; };
constexpr double kTentarDeNovo = 60;
constexpr int64_t kAtrasoMaximo = 14 * 24 * 60 * 60;   // o site corta "o" em 14 dias (D-170)
constexpr int64_t kRelogioMinimo = 1704067200;          // 1/1/2024: antes disso o relógio do console está errado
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
bool sucesso(const std::string& corpo) {
  rhemu::rede::Json j;
  return rhemu::rede::Json::ler(corpo, j) && j["Success"].logico();
}
std::string minusculas(std::string t) {
  for (char& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return t;
}
std::string ler_texto(const std::string& c) {
  std::vector<uint8_t> d;
  std::string e;
  return rhemu::existe(c) && rhemu::ler_arquivo(c, d, e) ? std::string(d.begin(), d.end()) : std::string();
}
std::string plural(size_t n, const char* um, const char* varios) { return std::to_string(n) + " " + (n == 1 ? um : varios); }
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
  // O arquivo pode estar dentro de um .zip ou .7z (D-381).
  it.callbacks.filereader = {
      [](const char* c) -> void* {
        std::string erro;
        auto f = leitor::abrir_fonte(c, erro);
        return f ? new Lido{std::move(f)} : nullptr;
      },
      [](void* p, int64_t o, int de) {
        auto& x = *static_cast<Lido*>(p);
        x.pos = (de == SEEK_SET ? 0 : de == SEEK_CUR ? x.pos : x.f->tam) + static_cast<uint64_t>(o);
      },
      [](void* p) -> int64_t { return static_cast<int64_t>(static_cast<Lido*>(p)->pos); },
      [](void* p, void* d, size_t n) -> size_t {
        auto& x = *static_cast<Lido*>(p);
        const size_t k = x.f->ler(x.pos, d, n);
        x.pos += k;
        return k;
      },
      [](void* p) { delete static_cast<Lido*>(p); }};
  char h[33] = {};
  const bool ok = rc_hash_generate(h, c, &it) != 0;
  rc_hash_destroy_iterator(&it);
  return ok ? h : "";
}

std::string hash_dos_dados(const std::string& sistema, const std::string& caminho, const std::vector<uint8_t>& dados) {
  const uint32_t c = console_do_site(sistema);
  if (!c || dados.empty()) return {};
  rc_hash_iterator_t it;
  rc_hash_initialize_iterator(&it, caminho.c_str(), dados.data(), dados.size());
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

Conquistas::Conquistas(std::string raiz, std::unique_ptr<rede::Http> http)
    : raiz_(std::move(raiz)), http_(std::move(http)), cartao_(juntar(raiz_, "conquistas")) {
  rc_ = rc_client_create([](uint32_t e, uint8_t* p, uint32_t n, rc_client_t* c) -> uint32_t { return eu(c).ler(e, p, n); },
                         [](const rc_api_request_t* r, rc_client_server_callback_t v, void* d, rc_client_t* c) {
                           eu(c).chamar_site(r->url, r->post_data, r->content_type, reinterpret_cast<void (*)(const void*, void*)>(v), d);
                         });
  rc_client_set_userdata(rc_, this);
  rc_client_set_hardcore_enabled(rc_, 0);   // D-116: só com aprovação do site
  rc_client_set_event_handler(rc_, [](const rc_client_event_t* e, rc_client_t* c) { eu(c).evento(e); });
  rhemu_rc_gancho_desbloqueio(rc_, [](uint32_t id, rc_client_t* c) { return eu(c).pode_mandar(id); });
  rc_client_enable_logging(rc_, RC_CLIENT_LOG_LEVEL_WARN, [](const char* t, const rc_client_t* c) { eu(const_cast<rc_client_t*>(c)).anotar(t); });
  thread_ = std::thread([this] { laco(); });
  cartao_.carregar(log_);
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
  const auto responder = [volta, dados](int codigo, const std::string& texto) {
    rc_api_server_response_t s{};
    s.http_status_code = codigo ? codigo : RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    s.body = texto.c_str();
    s.body_length = texto.size();
    volta(&s, dados);
  };
  // Sem envio: a presença "jogando agora" também fica no console.
  if (r == "ping" && sem_envio_agora_) {
    std::lock_guard t(mu_);
    voltas_.push_back([responder] { responder(200, "{\"Success\":true}"); });
    return;
  }
  // Sem internet (D-173): o login com o token, a lista do jogo e o que a conta já ganhou nele vêm do cartão. Nada disso vai ao
  // site; só deixa jogar. A senha nunca: quem entra com senha precisa do site.
  const std::string cache = cache_de(r, corpo);
  const bool login_token = r == "login2" && !campo(corpo, "t").empty() && !token_.empty();
  std::string login;
  if (login_token)
    login = "{\"Success\":true,\"User\":" + rede::aspas(usuario_) + ",\"Token\":" + rede::aspas(token_) +
            ",\"Score\":0,\"SoftcoreScore\":0,\"Messages\":0,\"Permissions\":1,\"AccountType\":\"Registered\"}";
  const uint32_t jogo = r == "startsession" ? static_cast<uint32_t>(std::strtoul(campo(corpo, "g").c_str(), nullptr, 10)) : 0;
  const std::string quem = usuario_;
  mandar([this, responder, r, cache, jogo, quem, login = std::move(login), url = std::string(url), corpo = std::move(corpo), tipo = std::move(tipo)]() mutable -> Volta {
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
    const bool caiu = !s.codigo || rhemu_rc_tentar_de_novo(s.codigo, s.corpo.data(), s.corpo.size());
    bool do_cartao = false;
    if (!caiu && s.codigo == 200 && !cache.empty() && sucesso(s.corpo)) {
      std::string e;
      gravar_atomico(cache, std::span(reinterpret_cast<const uint8_t*>(s.corpo.data()), s.corpo.size()), e);
    }
    if (caiu && !login.empty()) s = {200, std::move(login), "", {}}, do_cartao = true;
    else if (caiu && !cache.empty() && existe(cache)) s = {200, ler_texto(cache), "", {}}, do_cartao = true;
    else if (caiu && r == "startsession") s = {200, "{\"Success\":true,\"Unlocks\":[],\"HardcoreUnlocks\":[]}", "", {}}, do_cartao = true;
    apagar(login);
    return [this, responder, r, caiu, do_cartao, jogo, quem, codigo = s.codigo, texto = s.codigo ? std::move(s.corpo) : std::move(s.erro)]() mutable {
      if (do_cartao) {
        if (!sem_internet_) anotar("sem internet: a conta e o jogo vêm do cartão.");
        sem_internet_ = true;
      } else if (!caiu) {
        falou_com_o_site();
      }
      // O que está na fila conta como ganho: aconteceu aqui, só não chegou ao site ainda.
      if (r == "startsession" && codigo == 200 && sucesso(texto)) texto = sessao_com_fila(texto, quem, jogo);
      responder(codigo, texto);
    };
  });
}

std::string Conquistas::cache_de(const std::string& r, const std::string& corpo) const {
  const std::string pasta = juntar(raiz_, "conquistas/cache");
  if (r == "achievementsets") {
    const std::string h = minusculas(campo(corpo, "m"));
    if (h.size() != 32 || !std::all_of(h.begin(), h.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); })) return {};
    return juntar(pasta, "jogo-" + h + ".json");
  }
  if (r == "startsession" && !usuario_.empty()) {
    const uint32_t g = static_cast<uint32_t>(std::strtoul(campo(corpo, "g").c_str(), nullptr, 10));
    const std::string u = minusculas(usuario_);
    // O nome da conta não vai no nome do arquivo: só um resumo dele.
    return g ? juntar(pasta, "sessao-" + std::to_string(g) + "-" + rede::md5(std::span(reinterpret_cast<const uint8_t*>(u.data()), u.size())).substr(0, 12) + ".json") : "";
  }
  return {};
}

std::string Conquistas::sessao_com_fila(const std::string& corpo, const std::string& usuario, uint32_t jogo) const {
  bool tem = false;
  for (const Desbloqueio& d : cartao_.itens()) tem |= d.jogo == jogo && mesmo_usuario(d.usuario, usuario);
  rede::Json j;
  if (!tem || !rede::Json::ler(corpo, j)) return corpo;
  std::set<uint32_t> ja;
  std::string u, h;
  for (const rede::Json& x : j["Unlocks"].lista()) {
    ja.insert(static_cast<uint32_t>(x["ID"].numero()));
    u += (u.empty() ? "" : ",") + ("{\"ID\":" + std::to_string(static_cast<uint32_t>(x["ID"].numero()))) + ",\"When\":" + std::to_string(static_cast<int64_t>(x["When"].numero())) + "}";
  }
  for (const Desbloqueio& d : cartao_.itens())
    if (d.jogo == jogo && mesmo_usuario(d.usuario, usuario) && ja.insert(d.conquista).second)
      u += (u.empty() ? "" : ",") + ("{\"ID\":" + std::to_string(d.conquista)) + ",\"When\":" + std::to_string(d.quando) + "}";
  for (const rede::Json& x : j["HardcoreUnlocks"].lista())
    h += (h.empty() ? "" : ",") + ("{\"ID\":" + std::to_string(static_cast<uint32_t>(x["ID"].numero()))) + ",\"When\":" + std::to_string(static_cast<int64_t>(x["When"].numero())) + "}";
  std::string t = "{\"Success\":true,\"Unlocks\":[" + u + "],\"HardcoreUnlocks\":[" + h + "]";
  if (j["ServerNow"].tipo() == rede::Json::Numero) t += ",\"ServerNow\":" + std::to_string(static_cast<int64_t>(j["ServerNow"].numero()));
  return t + "}";
}

// ---------------------------------------------------------------------------------------------- a fila (D-171, D-172)
int Conquistas::pode_mandar(uint32_t id) {
  if (fechando_ || sem_envio_agora_) return 0;   // sem envio: nada entra na fila
  const rc_client_achievement_t* a = rc_client_get_achievement_info(rc_, id);
  const rc_client_game_t* g = rc_client_get_game_info(rc_);
  const rc_client_user_t* u = rc_client_get_user_info(rc_);
  if (!a || !g || !u || !g->hash || a->category != RC_CLIENT_ACHIEVEMENT_CATEGORY_PROMOTED) return 0;
  const std::time_t t = std::time(nullptr);
  if (t < kRelogioMinimo) {
    anotar("o relógio do console está errado: a conquista " + std::to_string(id) + " não foi guardada (o site precisa da hora certa).");
    avisos_.push_back({"Relógio do console errado: a conquista não vai para o site", 5});
    return 0;
  }
  Desbloqueio d;
  d.usuario = u->username, d.jogo = g->id, d.hash = g->hash, d.conquista = id, d.quando = t;
  if (cartao_.adicionar(d)) {
    std::string e;
    if (!cartao_.gravar(e)) {
      anotar("a conquista não foi guardada no cartão: " + e);
      avisos_.push_back({"Não deu para guardar a conquista no cartão: ela vai só se a internet ajudar", 5});
    }
  }
  novo_ = true;
  return 0;   // quem manda é a fila
}

void Conquistas::enviar_agora(bool forcar) {
  forcar_ = forcar_ || forcar;
  falhas_ = 0, fila_em_ = 0;
  login_recusado_ = login_recusado_ && !forcar;
  tentar_fila();
}

void Conquistas::falou_com_o_site() {
  if (sem_internet_) anotar("internet de volta.");
  sem_internet_ = false;
  if (fila_em_ > 0) fila_em_ = 0, falhas_ = 0, tentar_fila();   // estava esperando a internet
}

void Conquistas::tentar_fila() {
  if (fila_no_ar_ || fechando_ || login_recusado_ || token_.empty()) return;
  const rc_client_user_t* u = rc_client_get_user_info(rc_);
  if (!u || !mesmo_usuario(u->username, usuario_)) return;
  auto& v = cartao_.itens();
  const auto it = std::find_if(v.begin(), v.end(), [&](const Desbloqueio& d) { return mesmo_usuario(d.usuario, usuario_); });
  if (it == v.end()) {
    forcar_ = false;
    if (enviadas_) avisos_.push_back({plural(enviadas_, "conquista guardada foi enviada", "conquistas guardadas foram enviadas") + " ao site", 4, true});
    enviadas_ = 0;
    return;
  }
  if (sem_envio_ && !forcar_) return;   // "Enviar ao site: Não": a fila espera, a menos que a pessoa peça (D-172)
  const Desbloqueio d = *it;
  int64_t o = static_cast<int64_t>(std::time(nullptr)) - d.quando;
  if (o < 0 && o > -120) o = 0;   // o relógio foi acertado uns segundos para trás
  if (o < 0 || o > kAtrasoMaximo) {
    // Nada de hora inventada (D-170): sem a hora certa ela não vai.
    anotar("a conquista " + std::to_string(d.conquista) + " do jogo " + std::to_string(d.jogo) + " saiu da fila sem ir ao site: " +
           (o < 0 ? "o relógio do console está antes da hora dela." : "passou de 14 dias, e o site não aceita a hora certa."));
    avisos_.push_back({o < 0 ? "Relógio do console atrasado: uma conquista guardada não foi enviada" : "Uma conquista guardada passou de 14 dias e não foi enviada", 5, true});
    cartao_.tirar(d.usuario, d.conquista);
    std::string e;
    if (!cartao_.gravar(e)) anotar(e);
    return tentar_fila();
  }
  rc_api_award_achievement_request_t a{};
  a.username = u->username;
  a.api_token = token_.c_str();
  a.achievement_id = d.conquista;
  a.hardcore = 0;
  a.game_hash = d.hash.c_str();
  a.seconds_since_unlock = static_cast<uint32_t>(o);
  rc_api_request_t q;
  if (rc_api_init_award_achievement_request(&q, &a) != RC_OK) {
    rc_api_destroy_request(&q);
    anotar("não deu para montar o envio da conquista " + std::to_string(d.conquista) + ".");
    return;
  }
  rede::Pedido p;
  p.url = q.url, p.metodo = "POST", p.corpo = q.post_data, p.limite_s = 30, p.cancelar = &parar_;
  p.cabecalhos = {"Content-Type: " + std::string(q.content_type && *q.content_type ? q.content_type : "application/x-www-form-urlencoded")};
  rc_api_destroy_request(&q);
  fila_no_ar_ = true;
  mandar([this, d, p = std::move(p)]() mutable -> Volta {
    rede::Resposta s = http_->pedir(p);
    apagar(p.corpo);   // tem o token
    return [this, d, codigo = s.codigo, texto = std::move(s.corpo)] { resposta_fila(d, codigo, texto); };
  });
}

void Conquistas::resposta_fila(const Desbloqueio& d, int codigo, const std::string& corpo) {
  fila_no_ar_ = false;
  if (fechando_) return;
  std::string e;
  if (!codigo || rhemu_rc_tentar_de_novo(codigo, corpo.data(), corpo.size())) {
    // Sem internet ou site ocupado: espera 1, 2, 4... até 120 s, como o rc_client, e tenta antes se o site responder outra coisa.
    falhas_++;
    fila_em_ = agora() + std::min(120, 1 << std::min(falhas_ - 1, 7));
    for (Desbloqueio& x : cartao_.itens()) if (x.conquista == d.conquista && mesmo_usuario(x.usuario, d.usuario)) x.esperou = true;
    if (!codigo) sem_internet_ = true;
    if (!avisou_sem_internet_) {
      avisou_sem_internet_ = true;
      const size_t n = cartao_.de(usuario_);
      anotar(codigo ? "o site está ocupado (" + std::to_string(codigo) + "): " + plural(n, "conquista guardada", "conquistas guardadas") + " no cartão."
                    : "sem internet: " + plural(n, "conquista guardada", "conquistas guardadas") + " no cartão.");
      avisos_.push_back({"Sem internet: " + plural(n, "conquista guardada", "conquistas guardadas") + " no microSD, vão quando ela voltar", 4});
    }
    return;
  }
  sem_internet_ = false, avisou_sem_internet_ = false, falhas_ = 0, fila_em_ = 0;
  char erro[256];
  const int r = rhemu_rc_resposta_desbloqueio(codigo, corpo.data(), corpo.size(), erro, sizeof erro);
  if (r == RC_INVALID_CREDENTIALS || r == RC_EXPIRED_TOKEN) {
    // O login não vale mais: a fila fica, e sobe quando esta conta entrar de novo.
    login_recusado_ = true;
    const size_t n = cartao_.de(usuario_);
    anotar("o site não aceitou o login ao enviar a fila; " + plural(n, "conquista fica guardada", "conquistas ficam guardadas") + " até entrar de novo.");
    avisos_.push_back({"O login venceu: entre de novo para enviar " + plural(n, "conquista guardada", "conquistas guardadas"), 5, true});
    return;
  }
  bool esperou = false;
  for (const Desbloqueio& x : cartao_.itens()) if (x.conquista == d.conquista && mesmo_usuario(x.usuario, d.usuario)) esperou = x.esperou;
  cartao_.tirar(d.usuario, d.conquista);
  if (!cartao_.gravar(e)) anotar(e);
  if (r == RC_OK) {
    if (esperou) enviadas_++;
    anotar("conquista " + std::to_string(d.conquista) + " do jogo " + std::to_string(d.jogo) + " confirmada pelo site.");
  } else {
    // Recusa de vez (a conquista ou o jogo não existe mais, a conta não tem acesso...): sai da fila e fica no log.
    anotar("o site recusou a conquista " + std::to_string(d.conquista) + " do jogo " + std::to_string(d.jogo) + " (" + erro + "); ela saiu da fila.");
    avisos_.push_back({"O site recusou uma conquista guardada (veja o log)", 5, true});
  }
  tentar_fila();
}

// ---------------------------------------------------------------------------------------------- conta
void Conquistas::anotar(const std::string& t) {
  if (!token_.empty() && t.find(token_) != std::string::npos) return;
  // Prompt R (D-647): o nome da conta só aparece na tela; no log, no lugar dele, "<usuário>".
  std::string l = t;
  for (const std::string* u : {&usuario_, &tentando_})
    for (size_t i; !u->empty() && (i = l.find(*u)) != std::string::npos;) l.replace(i, u->size(), "<usuário>");
  log_.push_back("Conquistas: " + l);
}

void Conquistas::falhou(const std::string& texto, const std::string& log) {
  fase_ = Fase::Erro;
  texto_ = texto;
  tentar_em_ = agora() + kTentarDeNovo;
  anotar(log.empty() ? texto : log);
}

// Prompt R (D-646): as mensagens do login, em português; o texto do site (em inglês) vai só para o log.
const char* const kMsgSenhaErrada = "O site não aceitou o usuário ou a senha. Confira o nome de usuário (não o e-mail) e a senha.";
const char* const kMsgSemSite = "Sem conversa com o RetroAchievements. Confira a internet e tente de novo.";
const char* const kMsgRecusada = "O site recusou esta conta. Confira o e-mail de confirmação do retroachievements.org.";
const char* const kMsgEmail = "Isso é um e-mail. Use o nome de usuário da conta (o do seu perfil no retroachievements.org), não o e-mail.";

static std::string aparar(const std::string& t) {
  const size_t a = t.find_first_not_of(" \t\r\n"), b = t.find_last_not_of(" \t\r\n");
  return a == std::string::npos ? std::string() : t.substr(a, b - a + 1);
}

void Conquistas::entrar(const std::string& usuario_digitado, std::string& senha) {
  const std::string usuario = aparar(usuario_digitado);
  erro_.clear();
  // Prompt R (D-646): o que dá para saber sem o site. O nome de usuário do site tem só letras e números (de 4 a 20): com "@" é
  // um e-mail, e a senha nem sai do console.
  if (usuario.empty() || senha.empty() || usuario.find('@') != std::string::npos) {
    erro_ = usuario.empty() ? "Falta o usuário." : senha.empty() ? "Falta a senha." : kMsgEmail;
    if (fase_ == Fase::Entrando || fase_ == Fase::Erro) fase_ = Fase::Desligada;
    texto_ = erro_;
    anotar(usuario.find('@') != std::string::npos ? "login não tentado: o usuário digitado é um e-mail." : "login não tentado: falta o usuário ou a senha.");
    apagar(senha);
    return;
  }
  fase_ = Fase::Entrando;
  tentando_ = usuario;
  texto_ = "Entrando como " + usuario + "...";
  usuario_.clear();
  anotar("entrando com usuário e senha.");
  rc_client_begin_login_with_password(rc_, usuario.c_str(), senha.c_str(),
      [](int r, const char* e, rc_client_t* c, void*) { eu(c).entrou(r, e); }, nullptr);
  apagar(senha);
}

void Conquistas::entrar_com_token() {
  fase_ = Fase::Entrando;
  texto_ = "Entrando como " + usuario_ + "...";
  rc_client_begin_login_with_token(rc_, usuario_.c_str(), token_.c_str(),
      [](int r, const char* e, rc_client_t* c, void*) { eu(c).entrou(r, e); }, nullptr);
}

void Conquistas::entrou(int r, const char* erro) {
  if (fechando_ || r == RC_ABORTED) return;
  const std::string arq = juntar(raiz_, "conquistas/conta.txt");
  const std::string site = erro && *erro ? erro : "sem resposta";
  if (r == RC_OK) {
    const rc_client_user_t* u = rc_client_get_user_info(rc_);
    usuario_ = u->username;
    token_ = u->token;
    fase_ = Fase::Pronta;
    texto_.clear(), erro_.clear();
    std::error_code ec;
    std::filesystem::create_directories(juntar(raiz_, "conquistas"), ec);
    const std::string t = usuario_ + "\n" + token_ + "\n";
    std::string e;
    if (ler_texto(arq) != t && !gravar_atomico(arq, std::span(reinterpret_cast<const uint8_t*>(t.data()), t.size()), e)) anotar("login não gravado: " + e);
    anotar(sem_internet_ ? "conta ligada (sem internet: pelo cartão)." : "conta ligada.");
    tentando_.clear();
    // A fila desta conta sobe agora; a de outra conta fica guardada até ela entrar (D-172).
    login_recusado_ = false, falhas_ = 0, fila_em_ = 0;
    if (const size_t n = cartao_.outros(usuario_)) anotar(plural(n, "conquista guardada é", "conquistas guardadas são") + " de outra conta e ficam esperando ela entrar.");
    tentar_fila();
    if (core_) procurar();
    return;
  }
  const bool com_senha = token_.empty();
  if (r == RC_INVALID_CREDENTIALS || r == RC_EXPIRED_TOKEN || r == RC_ACCESS_DENIED) {
    std::error_code ec;
    if (!com_senha) std::filesystem::remove(arq, ec);
    // RC_ACCESS_DENIED no login2 é o "access_denied" do site: a conta ainda sem o e-mail confirmado (RAWeb, LoginAction).
    texto_ = r == RC_ACCESS_DENIED ? kMsgRecusada : com_senha ? kMsgSenhaErrada : "O login venceu: entre de novo.";
    erro_ = texto_;
    token_.clear(), usuario_.clear();
    fase_ = Fase::Desligada;
    anotar(std::string(com_senha ? "o site recusou o login" : "o site recusou a autorização guardada") + " (" + site + ").");
    tentando_.clear();
    return;
  }
  if (com_senha) {   // era com senha: só a pessoa tenta de novo
    fase_ = Fase::Desligada;
    texto_ = erro_ = kMsgSemSite;
    anotar("login sem resposta do site (" + site + ").");
    tentando_.clear();
  } else {
    falhou(kMsgSemSite, "sem conversa com o site ao entrar com a autorização guardada (" + site + ").");
  }
}

void Conquistas::sair_da_conta() {
  rc_client_unload_game(rc_);
  rc_client_logout(rc_);
  std::error_code ec;
  std::filesystem::remove(juntar(raiz_, "conquistas/conta.txt"), ec);
  apagar(token_);
  usuario_.clear(), texto_.clear(), erro_.clear();
  login_recusado_ = false, forcar_ = false, fila_em_ = 0, falhas_ = 0, enviadas_ = 0;   // a fila fica: sobe quando a conta entrar de novo
  fase_ = Fase::Desligada;
  tentar_em_ = 0;
  anotar("conta desligada.");
}

// ---------------------------------------------------------------------------------------------- jogo
void Conquistas::abriu(Core& c, const std::string& sistema, const std::string& caminho, const std::string& a_mao, const std::string& hash_pronto,
                       bool com_patch) {
  fechou();
  core_ = &c;
  hash_ = hash_pronto, com_patch_ = com_patch;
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
    texto_ = com_patch_ ? "Com patch: o RetroAchievements não conhece este jogo assim. Conquistas desligadas nesta partida."
                        : "O RetroAchievements não reconheceu este arquivo.";
    if (com_patch_) avisos_.push_back({"Com patch: conquistas desligadas nesta partida (o site não conhece este jogo assim)", 6});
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
  novo_ = false, completou_ = false;
  if (fase_ > Fase::Pronta && rc_client_get_user_info(rc_)) fase_ = Fase::Pronta, texto_.clear(), tentar_em_ = 0;
}

// O site quer saber qual disco entrou. Um disco que ele não conhece não desliga as conquistas (só o hardcore, que é regra dele).
void Conquistas::trocou_disco(const std::string& caminho) {
  caminho_ = caminho;
  if (fase_ != Fase::Jogando) return void(hash_.clear());
  mandar([this, n = partida_, s = sistema_, c = caminho]() -> Volta {
    return [this, n, h = hash_do_jogo(s, c)] {
      if (n != partida_ || !core_ || fase_ != Fase::Jogando || h.empty()) return;
      hash_ = h;
      rc_client_begin_change_media(rc_, h.c_str(), [](int r, const char* e, rc_client_t* c, void*) {
        if (r != RC_OK) eu(c).anotar("troca de disco nas conquistas: " + std::string(e ? e : rc_error_str(r)));
      }, nullptr);
    };
  });
}

void Conquistas::quadro() {
  if (fase_ != Fase::Jogando) return;
  rc_client_do_frame(rc_);
  if (!novo_) return;
  novo_ = false;
  // O rc_client só avisa do jogo completo pela resposta do site; quem manda agora é a fila.
  rc_client_user_game_summary_t r;
  rc_client_get_user_game_summary(rc_, &r);
  if (!completou_ && r.num_promoted_achievements && r.num_unlocked_achievements >= r.num_promoted_achievements) {
    completou_ = true;
    avisos_.push_back({"Todas as conquistas deste jogo!", 6});
  }
  tentar_fila();
}

void Conquistas::parado() {
  receber();
  rc_client_idle(rc_);   // com o jogo parado, a presença
  if (fila_em_ > 0 && agora() >= fila_em_) fila_em_ = 0, tentar_fila();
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
      if (e->server_error) avisos_.push_back({"O site recusou: " + std::string(e->server_error->error_message ? e->server_error->error_message : "erro"), 5});
      break;
    default: break;
  }
}

Situacao Conquistas::situacao() const {
  Situacao s;
  s.fase = fase_, s.texto = texto_, s.usuario = usuario_;
  s.a_mao = !a_mao_.empty(), s.sem_envio = core_ ? sem_envio_agora_ : sem_envio_;
  s.sem_internet = sem_internet_;
  s.guardadas = usuario_.empty() ? 0 : cartao_.de(usuario_);
  s.de_outros = cartao_.itens().size() - s.guardadas;
  if (fase_ == Fase::Desligada && s.texto.empty()) s.texto = "Sem conta do RetroAchievements.";
  if (fase_ == Fase::Pronta) s.texto = "Conectado como " + usuario_ + (sem_internet_ ? ". Sem internet." : ".");
  s.erro = erro_;
  if (fase_ == Fase::Jogando) {
    rc_client_user_game_summary_t r;
    rc_client_get_user_game_summary(rc_, &r);
    s.jogo = rc_client_get_game_info(rc_)->title;
    s.total = r.num_promoted_achievements, s.ganhas = r.num_unlocked_achievements;
    s.pontos_total = r.points_available, s.pontos = r.points_unlocked;
    s.texto = s.jogo + ": " + std::to_string(s.ganhas) + " de " + std::to_string(s.total) + " conquistas" + (s.sem_envio ? " (sem envio)" : "") + (sem_internet_ ? " · sem internet" : "");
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

void Conquistas::sem_envio_nesta_partida() {
  if (sem_envio_agora_ || !core_) return;
  sem_envio_agora_ = true;
  if (rc_) rc_client_set_spectator_mode_enabled(rc_, true);
}

}  // namespace rhemu::conquistas
