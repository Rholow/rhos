#include "nuvem.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

#include "../rede/json.hpp"
#include "../rede/md5.hpp"
#include "rhemu/preconversao.hpp"
#include "rhemu/util.hpp"

namespace fs = std::filesystem;

namespace rhemu::nuvem {
namespace {
using rede::Json;
using rede::Pedido;
using rede::Resposta;

constexpr char kEscopo[] = "https://www.googleapis.com/auth/drive.file";   // só os arquivos que o próprio RH-Emu criou
constexpr char kPasta[] = "application/vnd.google-apps.folder";
constexpr char kCampos[] = "id,name,mimeType,md5Checksum,size,modifiedTime,appProperties";
constexpr size_t kMaxEstado = 8u << 20;       // estado maior que isto não sobe
constexpr size_t kMaxSimples = 5u << 20;      // acima disto o Google pede o envio em duas etapas
constexpr int kLimiteCurto = 20, kLimiteArquivo = 300;

fs::path cam(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string nome_de(const fs::path& p) {
  const auto u = p.filename().u8string();
  return std::string(u.begin(), u.end());
}
double relogio() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

std::time_t mudou_em(const std::string& c) {
#if defined(_WIN32)
  struct _stat64 s {};
  return _wstat64(cam(c).c_str(), &s) == 0 ? static_cast<std::time_t>(s.st_mtime) : 0;
#else
  struct stat s {};
  return stat(c.c_str(), &s) == 0 ? s.st_mtime : 0;
#endif
}
std::time_t mudou_em(const Item& i) {
  if (!i.pasta) return mudou_em(i.local);
  std::time_t t = 0;
  std::error_code ec;
  for (fs::recursive_directory_iterator k(cam(i.local), ec), f; !ec && k != f; k.increment(ec)) {
    const auto u = k->path().u8string();
    if (k->is_regular_file()) t = std::max(t, mudou_em(std::string(u.begin(), u.end())));
  }
  return t;
}
// "2026-12-24T10:32:11.000Z" -> segundos desde 1970.
std::time_t ler_data(const std::string& t) {
  int a = 0, m = 0, d = 0, h = 0, mi = 0, s = 0;
  if (std::sscanf(t.c_str(), "%d-%d-%dT%d:%d:%d", &a, &m, &d, &h, &mi, &s) != 6) return 0;
  a -= m <= 2;
  const int era = a / 400, ano = a - era * 400, dia = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const long long dias = era * 146097LL + ano * 365 + ano / 4 - ano / 100 + dia - 719468;
  return static_cast<std::time_t>(dias * 86400 + h * 3600 + mi * 60 + s);
}
bool ler_item(const Item& i, std::vector<uint8_t>& d) {
  std::string erro;
  if (i.pasta) return !(d = fechar_pasta(i.local)).empty();
  return existe(i.local) && ler_arquivo(i.local, d, erro) && !d.empty();
}
bool gravar_item(const Item& i, const std::vector<uint8_t>& d, std::string& erro) {
  if (i.pasta) return abrir_pasta(d, i.local, erro);
  criar_pastas(cam(i.local).parent_path().generic_string());
  return gravar_atomico(i.local, d, erro);
}
std::vector<std::string> linhas(const std::string& arq) {
  std::vector<std::string> r;
  std::vector<uint8_t> d;
  std::string erro, l;
  if (!existe(arq) || !ler_arquivo(arq, d, erro)) return r;
  for (const uint8_t c : d) {
    if (c == '\n') r.push_back(l), l.clear();
    else l += static_cast<char>(c);
  }
  if (!l.empty()) r.push_back(l);
  return r;
}
bool gravar_texto(const std::string& arq, const std::string& t) {
  std::string erro;
  criar_pastas(cam(arq).parent_path().generic_string());
  return gravar_atomico(arq, std::span(reinterpret_cast<const uint8_t*>(t.data()), t.size()), erro);
}
std::string marca(const std::string& rel) { return hex64(xxh3(rel.data(), rel.size())); }
// Prompt N (D-582): o que dizer quando o Google recusa o cliente ou a conta, em palavras simples.
constexpr char kProducao[] = "o app do Google precisa estar \"Em produção\" (Google Cloud, projeto RhOS: Tela de consentimento OAuth > Publicar app)";
bool nome_bom(const std::string& n) {
  return !n.empty() && n != "." && n != ".." && n.find_first_of("/\\:") == std::string::npos;
}
uint64_t tamanho(const Item& i) {
  std::error_code ec;
  if (!i.pasta) {
    const auto t = fs::file_size(cam(i.local), ec);
    return ec ? 0 : t;
  }
  uint64_t t = 0;
  for (fs::recursive_directory_iterator k(cam(i.local), ec), f; !ec && k != f; k.increment(ec))
    if (k->is_regular_file()) t += k->file_size(ec);
  return t;
}
bool mesmo(const LocalJogo& a, const LocalJogo& b) { return a.sistema == b.sistema && a.jogo == b.jogo; }
}  // namespace

Nuvem::Nuvem(std::string raiz, std::unique_ptr<rede::Http> http, Enderecos e) : raiz_(std::move(raiz)), end_(std::move(e)), http_(std::move(http)) {
  std::string aviso;
  if (!http_) {
    sit_.texto = "Nuvem desligada: este RH-Emu foi feito sem internet";
    return;
  }
  // Prompt N (D-581): o nuvem.ini do cartão vale primeiro (troca o cliente); senão, o embutido no build.
  const Cliente emb = end_.embutido ? *end_.embutido : cliente_embutido();
  const bool tem_emb = conferir_cliente(emb).empty();
  Cliente ini;
  if (ler_cliente(raiz_, ini, aviso, !tem_emb)) {
    cliente_ = ini, do_ini_ = true;
    log_.push_back("Nuvem: cliente do Google: o do nuvem.ini do cartão");
  } else if (tem_emb) {
    cliente_ = emb;
    log_.push_back("Nuvem: cliente do Google: o embutido no RH-Emu" + (aviso.empty() ? std::string() : " (o nuvem.ini do cartão ficou de fora: " + aviso + ")"));
  } else {
    sit_.texto = "Nuvem desligada: falta configurar";
    if (!aviso.empty()) sit_.texto += " (" + aviso + ")";
    log_.push_back("Nuvem: nenhum cliente do Google (nem nuvem.ini no cartão, nem embutido neste RH-Emu)");
    return;
  }
  for (const std::string& l : linhas(juntar(raiz_, "nuvem/conta.txt")))
    if (l.rfind("renovar=", 0) == 0) renovar_ = l.substr(8);
  if (renovar_.empty()) {
    sit_.fase = Fase::Desligada, sit_.texto = "Nuvem desligada: entre com a sua conta do Google";
  } else {
    sit_.fase = Fase::EmDia, sit_.texto = "Nuvem ligada";
    for (const std::string& l : linhas(juntar(raiz_, "nuvem/base.txt")))
      if (const size_t p = l.find('\t'); p == 32) base_[l.substr(33)] = {l.substr(0, 32)};
    for (const std::string& l : linhas(juntar(raiz_, "nuvem/fila.txt")))
      if (const size_t p = l.find('\t'); p != std::string::npos) fila_.push_back({raiz_, l.substr(0, p), l.substr(p + 1)});
    sit_.na_fila = fila_.size();
  }
  t_ = std::thread([this] { laco(); });
}

Nuvem::~Nuvem() {
  {
    std::lock_guard l(mu_);
    parar_ = true, cancelar_ = true;
  }
  cv_.notify_all();
  if (t_.joinable()) t_.join();
}

// ---------------------------------------------------------------- o que o app chama
Situacao Nuvem::situacao() const {
  std::lock_guard l(mu_);
  return sit_;
}
void Nuvem::opcoes(const Opcoes& o) {
  std::lock_guard l(mu_);
  op_ = o;
}
void Nuvem::entrar() {
  std::lock_guard l(mu_);
  if (sit_.fase != Fase::Desligada && sit_.fase != Fase::Erro) return;
  if (!renovar_.empty()) return;
  sit_.fase = Fase::Entrando, sit_.texto = "Pedindo um código ao Google...", sit_.url.clear(), sit_.codigo.clear();
  quer_entrar_ = true;
  cv_.notify_all();
}
void Nuvem::desistir_de_entrar() {
  std::lock_guard l(mu_);
  if (sit_.fase != Fase::Entrando) return;
  quer_entrar_ = false;
  if (ocupada_) cancelar_ = true;
  sit_ = {Fase::Desligada, "Nuvem desligada: entre com a sua conta do Google", "", "", 0};
  cv_.notify_all();
}
void Nuvem::sair_da_conta() {
  std::lock_guard l(mu_);
  if (renovar_.empty()) return;
  if (ocupada_) cancelar_ = true;
  quer_sair_ = true;
  cv_.notify_all();
}
void Nuvem::antes_de_abrir(const LocalJogo& j) {
  std::lock_guard l(mu_);
  abrir_ = Abrir::Nada, conflitos_.clear(), aviso_.clear(), escolha_ = -1;
  if (renovar_.empty()) return;
  jogo_ = j, abrir_ = Abrir::Buscando;
  cv_.notify_all();
}
Nuvem::Abrir Nuvem::abrir() const {
  std::lock_guard l(mu_);
  return abrir_;
}
std::vector<Conflito> Nuvem::conflitos() const {
  std::lock_guard l(mu_);
  return conflitos_;
}
void Nuvem::escolher(bool console) {
  std::lock_guard l(mu_);
  if (abrir_ != Abrir::Escolher) return;
  escolha_ = console ? 0 : 1, abrir_ = Abrir::Buscando;
  cv_.notify_all();
}
void Nuvem::desistir_de_abrir() {
  std::lock_guard l(mu_);
  if (abrir_ == Abrir::Nada) return;
  // Os arquivos só são trocados com mu_ preso e sem cancelar_: daqui em diante, nada muda neste jogo.
  if (ocupada_) cancelar_ = true;
  abrir_ = Abrir::Nada;
  cv_.notify_all();
}
std::string Nuvem::aviso_ao_abrir() const {
  std::lock_guard l(mu_);
  return aviso_;
}
void Nuvem::jogando(bool sim) {
  std::lock_guard l(mu_);
  jogando_ = sim;
  if (sim && ocupada_) cancelar_ = true;
  if (sim) abrir_ = Abrir::Nada;
  cv_.notify_all();
}
void Nuvem::depois_de_fechar(const LocalJogo& j) {
  std::lock_guard l(mu_);
  if (renovar_.empty()) return;
  if (std::none_of(fila_.begin(), fila_.end(), [&](const LocalJogo& f) { return mesmo(f, j); })) fila_.push_back(j);
  else if (mesmo(fila_.front(), j)) de_novo_ = true;   // a thread pode já ter lido o save antigo (o Desfazer durante a subida)
  sit_.na_fila = fila_.size();
  tentar_de_novo_ = 0;
  if (abrir_ == Abrir::Pronto) abrir_ = Abrir::Nada;
  gravar_fila();
  cv_.notify_all();
}
bool Nuvem::parada() const {
  std::lock_guard l(mu_);
  return !ocupada_ && !quer_sair_ && (pedidos_.empty() || jogando_ || renovar_.empty()) &&
         (fila_.empty() || relogio() < tentar_de_novo_ || jogando_ || renovar_.empty());
}
std::string Nuvem::cliente() const {
  if (cliente_.id.empty()) return "";
  return do_ini_ ? "o nuvem.ini do cartão" : "o cliente embutido";
}
std::string Nuvem::nome_do_cliente() const { return do_ini_ ? "o cliente do nuvem.ini" : "o cliente do Google do RH-Emu"; }
void Nuvem::pedir(Acao a, const std::string& rel) {
  std::lock_guard l(mu_);
  if (renovar_.empty()) return;
  if (a == Acao::Listar && std::any_of(pedidos_.begin(), pedidos_.end(), [](const auto& p) { return p.first == Acao::Listar; })) return;
  pedidos_.emplace_back(a, rel);
  cv_.notify_all();
}
std::vector<Arquivo> Nuvem::arquivos() const {
  std::lock_guard l(mu_);
  return lista_;
}
bool Nuvem::listando() const {
  std::lock_guard l(mu_);
  return pedido_correndo_ || !pedidos_.empty();
}
bool Nuvem::tem_na_nuvem(const std::string& rel) const {
  std::lock_guard l(mu_);
  return remotos_.count(rel) != 0;
}
std::vector<std::string> Nuvem::pegar_log() {
  std::lock_guard l(mu_);
  return std::exchange(log_, {});
}

// ---------------------------------------------------------------- desfazer
std::string Nuvem::caminho_antes(const Item& i) const { return juntar(raiz_, "nuvem/antes/" + i.rel); }

bool Nuvem::guardar_antes(const Item& i, const std::vector<uint8_t>& d) {
  std::string erro;
  criar_pastas(cam(caminho_antes(i)).parent_path().generic_string());
  return gravar_atomico(caminho_antes(i), d, erro);
}
void Nuvem::limpar_antes(const std::vector<Item>& v) {
  std::error_code ec;
  for (const Item& i : v) fs::remove(cam(caminho_antes(i)), ec);
}
bool Nuvem::pode_desfazer(const LocalJogo& j) const {
  for (const Item& i : itens(j, {true, true, false}))
    if (existe(caminho_antes(i))) return true;
  return false;
}
bool Nuvem::desfazer(const LocalJogo& j, std::string& erro) {
  const std::vector<Item> v = itens(j, {true, true, false});
  bool mudou = false;
  {
    std::lock_guard l(mu_);   // a thread não troca arquivos no meio
    for (const Item& i : v) {
      if (!existe(caminho_antes(i))) continue;
      std::vector<uint8_t> antes, agora;
      if (!ler_arquivo(caminho_antes(i), antes, erro)) return false;
      const bool tinha = ler_item(i, agora);
      if (!gravar_item(i, antes, erro)) return false;
      if (tinha) guardar_antes(i, agora);   // desfazer de novo volta ao que estava
      else limpar_antes({i});
      mudou = true;
    }
    if (mudou) log_.push_back("Nuvem: desfeita a última troca de " + j.jogo);
  }
  if (!mudou) { erro = "não há nada para desfazer neste jogo"; return false; }
  depois_de_fechar(j);
  return true;
}

// ---------------------------------------------------------------- a thread
void Nuvem::fase(Fase f, const std::string& texto) {
  std::lock_guard l(mu_);
  if (f == Fase::Trabalhando && cancelar_) return;
  sit_.fase = f, sit_.texto = texto;
}
void Nuvem::log(const std::string& t) {
  std::lock_guard l(mu_);
  log_.push_back("Nuvem: " + t);
}
void Nuvem::gravar_base() {
  std::string t;
  for (const auto& [rel, b] : base_) t += b.md5 + "\t" + rel + "\n";
  gravar_texto(juntar(raiz_, "nuvem/base.txt"), t);
}
void Nuvem::gravar_fila() {
  std::string t;
  for (const LocalJogo& j : fila_) t += j.sistema + "\t" + j.jogo + "\n";
  gravar_texto(juntar(raiz_, "nuvem/fila.txt"), t);
}

void Nuvem::laco() {
  preparar_thread_de_fundo();
  bool primeira = !renovar_.empty();
  std::unique_lock l(mu_);
  for (;;) {
    const auto pode_fila = [&] { return !fila_.empty() && !jogando_ && !renovar_.empty() && abrir_ == Abrir::Nada; };
    const auto pode_pedido = [&] { return !pedidos_.empty() && !jogando_ && !renovar_.empty() && abrir_ == Abrir::Nada; };
    while (!parar_ && !quer_entrar_ && !quer_sair_ && abrir_ != Abrir::Buscando && !(primeira && !jogando_) && !pode_pedido() &&
           !(pode_fila() && relogio() >= tentar_de_novo_)) {
      if (pode_fila()) cv_.wait_for(l, std::chrono::duration<double>(std::max(0.05, tentar_de_novo_ - relogio())));
      else cv_.wait(l);
    }
    if (parar_) return;
    ocupada_ = true, cancelar_ = false, falha_ = {};
    const bool sair = std::exchange(quer_sair_, false), entrar = !sair && std::exchange(quer_entrar_, false), abre = !sair && !entrar && abrir_ == Abrir::Buscando;
    const bool pede = !sair && !entrar && !abre && pode_pedido();
    std::pair<Acao, std::string> pedido;
    if (pede) pedido = pedidos_.front(), pedidos_.pop_front(), pedido_correndo_ = true;
    l.unlock();
    if (sair) fazer_saida();
    else if (entrar) fazer_entrada();
    else if (abre) fazer_abrir();
    else if (pede) fazer_pedido(pedido.first, pedido.second);
    else if (std::exchange(primeira, false)) {   // ao abrir o app: a lista do que há na nuvem
      if (token() && listar()) fase(Fase::EmDia, "Nuvem em dia");
    } else fazer_fila();
    if (abre) primeira = false;
    l.lock();
    if (sit_.fase == Fase::Trabalhando) sit_.fase = Fase::EmDia, sit_.texto = "Nuvem ligada";   // largada no meio
    ocupada_ = false, cancelar_ = false, pedido_correndo_ = false;
  }
}

void Nuvem::falhou(const Resposta& r, const std::string& o_que) {
  if (cancelado()) { falha_ = {true, "cancelado"}; return; }
  Json j;
  Json::ler(r.corpo, j);
  const std::string motivo = j["error"]["errors"].lista().empty() ? j["error"]["status"].texto() : j["error"]["errors"].lista()[0]["reason"].texto();
  if (r.codigo == 0) falha_ = {true, r.erro.empty() ? "sem internet" : r.erro};
  else if (motivo == "storageQuotaExceeded") falha_ = {false, "o seu Google Drive está cheio"};
  else if (motivo == "accessNotConfigured") falha_ = {false, "falta ativar a Google Drive API no projeto do Google Cloud"};
  else if (r.codigo == 429 || r.codigo >= 500 || motivo == "rateLimitExceeded" || motivo == "userRateLimitExceeded") falha_ = {true, "o Google pediu para esperar"};
  else falha_ = {false, o_que + ": o Google respondeu " + std::to_string(r.codigo) + (motivo.empty() ? "" : " (" + motivo + ")")};
  log("não deu certo (" + o_que + "): " + falha_.texto);
  fase(r.codigo == 0 ? Fase::SemInternet : Fase::Erro, "Nuvem: " + falha_.texto);
}

void Nuvem::perdeu_a_conta(const std::string& motivo) {
  std::error_code ec;
  fs::remove(cam(juntar(raiz_, "nuvem/conta.txt")), ec);
  std::lock_guard l(mu_);
  renovar_.clear();
  acesso_.clear();
  falha_ = {false, motivo};
  sit_.fase = Fase::Desligada, sit_.texto = "Nuvem desligada: " + motivo;
  log_.push_back("Nuvem: " + motivo);
}

bool Nuvem::token() {
  if (!acesso_.empty() && std::time(nullptr) < acesso_ate_) return true;
  std::string renovar;
  {
    std::lock_guard l(mu_);
    renovar = renovar_;
  }
  Pedido p{"POST", end_.conta + "/token", {"Content-Type: application/x-www-form-urlencoded"},
           rede::formulario({{"client_id", cliente_.id}, {"client_secret", cliente_.segredo}, {"refresh_token", renovar}, {"grant_type", "refresh_token"}}),
           kLimiteCurto, &cancelar_};
  const Resposta r = http_->pedir(p);
  Json j;
  if (r.ok() && Json::ler(r.corpo, j) && !j["access_token"].texto().empty()) {
    acesso_ = j["access_token"].texto();
    acesso_ate_ = std::time(nullptr) + static_cast<std::time_t>(j["expires_in"].numero(3600)) - 60;
    return true;
  }
  Json::ler(r.corpo, j);
  if (j["error"].texto() == "invalid_grant")
    perdeu_a_conta(std::string("o Google encerrou o acesso; entre de novo. Se isso acontece a cada 7 dias, ") + kProducao);
  else if (j["error"].texto() == "invalid_client" || j["error"].texto() == "unauthorized_client") {
    falha_ = {false, "o Google não reconheceu " + nome_do_cliente() + "; " + kProducao};
    fase(Fase::Erro, "Nuvem: " + falha_.texto);
  } else falhou(r, "renovar o acesso");
  return false;
}

Resposta Nuvem::api(Pedido p) {
  p.cancelar = &cancelar_;
  for (int k = 0;; k++) {
    if (!token()) return {};
    Pedido q = p;
    q.cabecalhos.push_back("Authorization: Bearer " + acesso_);
    Resposta r = http_->pedir(q);
    if (r.codigo != 401 || k) return r;
    acesso_.clear();   // venceu antes da hora: renova uma vez
  }
}

void Nuvem::fazer_entrada() {
  const Pedido p{"POST", end_.conta + "/device/code", {"Content-Type: application/x-www-form-urlencoded"},
                 rede::formulario({{"client_id", cliente_.id}, {"scope", kEscopo}}), kLimiteCurto, &cancelar_};
  const auto acabou = [&](const std::string& t) {
    if (cancelado()) return;
    log("o login não terminou: " + t);
    fase(Fase::Desligada, "Nuvem desligada: " + t);
  };
  Resposta r = http_->pedir(p);
  Json j;
  Json::ler(r.corpo, j);
  if (!r.ok()) {
    const std::string e = j["error"].tipo() == Json::Texto ? j["error"].texto() : j["error_code"].texto();
    return acabou(r.codigo == 0 ? r.erro
                  : e == "invalid_client" || e == "unauthorized_client" ? "o Google não reconheceu " + nome_do_cliente() + ": " + kProducao +
                                                                              ", e o cliente, do tipo \"TVs e dispositivos de entrada limitada\""
                                          : "o Google respondeu " + std::to_string(r.codigo) + (e.empty() ? "" : " (" + e + ")"));
  }
  const std::string aparelho = j["device_code"].texto();
  const std::string url = j["verification_url"].texto().empty() ? j["verification_uri"].texto() : j["verification_url"].texto();
  double intervalo = std::max(1.0, j["interval"].numero(5));
  const double fim = relogio() + j["expires_in"].numero(1800);
  {
    std::lock_guard l(mu_);
    if (sit_.fase != Fase::Entrando) return;
    sit_.url = url, sit_.codigo = j["user_code"].texto(), sit_.texto = "Esperando você confirmar no celular";
  }
  while (relogio() < fim) {
    {
      std::unique_lock l(mu_);
      cv_.wait_for(l, std::chrono::duration<double>(intervalo), [&] { return cancelado(); });
    }
    if (cancelado()) return;
    r = http_->pedir({"POST", end_.conta + "/token", {"Content-Type: application/x-www-form-urlencoded"},
                      rede::formulario({{"client_id", cliente_.id}, {"client_secret", cliente_.segredo}, {"device_code", aparelho},
                                        {"grant_type", "urn:ietf:params:oauth:grant-type:device_code"}}), kLimiteCurto, &cancelar_});
    if (cancelado()) return;
    if (r.codigo == 0) continue;   // a internet caiu: o código ainda vale
    Json::ler(r.corpo, j);
    const std::string e = j["error"].texto();
    if (r.ok() && !j["refresh_token"].texto().empty()) {
      if (const std::string& s = j["scope"].texto(); !s.empty() && s.find("drive.file") == std::string::npos)
        return acabou("faltou marcar a permissão do Google Drive; tente de novo");
      acesso_ = j["access_token"].texto();
      acesso_ate_ = std::time(nullptr) + static_cast<std::time_t>(j["expires_in"].numero(3600)) - 60;
      const std::string novo = j["refresh_token"].texto(), arq = juntar(raiz_, "nuvem/conta.txt");
      if (!gravar_texto(arq, "renovar=" + novo + "\n")) return acabou("não consegui gravar no cartão");
#if !defined(_WIN32)
      chmod(arq.c_str(), 0600);
#endif
      {
        std::lock_guard l(mu_);
        renovar_ = novo;
        sit_ = {Fase::Trabalhando, "Conta ligada: lendo o que há na nuvem", "", "", fila_.size()};
        log_.push_back("Nuvem: conta ligada");
      }
      base_.clear(), pastas_.clear();
      if (listar()) fase(Fase::EmDia, "Nuvem em dia");
      return;
    }
    if (e == "authorization_pending") continue;
    if (e == "slow_down") { intervalo += 5; continue; }
    if (e == "access_denied") return acabou(std::string("o pedido foi recusado. Se você não recusou no celular, ") + kProducao);
    if (e == "org_internal" || e == "admin_policy_enforced" || e == "unauthorized_client" || e == "invalid_client")
      return acabou("o Google não deixou esta conta usar " + nome_do_cliente() + ": " + kProducao);
    if (e == "expired_token" || e == "invalid_grant") break;
    return acabou("o Google respondeu " + std::to_string(r.codigo) + (e.empty() ? "" : " (" + e + ")"));
  }
  acabou("o código venceu; tente de novo");
}

void Nuvem::fazer_saida() {
  std::string t;
  {
    std::lock_guard l(mu_);
    t = std::exchange(renovar_, "");
    fila_.clear(), remotos_.clear(), pedidos_.clear(), lista_.clear();
    abrir_ = Abrir::Nada;
    sit_ = {Fase::Desligada, "Nuvem desligada: entre com a sua conta do Google", "", "", 0};
    log_.push_back("Nuvem: conta desligada");
  }
  // O que está no Drive fica lá. A base some, para outra conta não parecer a mesma.
  acesso_.clear(), base_.clear(), pastas_.clear();
  std::error_code ec;
  for (const char* a : {"nuvem/conta.txt", "nuvem/base.txt", "nuvem/fila.txt"}) fs::remove(cam(juntar(raiz_, a)), ec);
  http_->pedir({"POST", end_.conta + "/revoke", {"Content-Type: application/x-www-form-urlencoded"}, rede::formulario({{"token", t}}), kLimiteCurto, &cancelar_});
}

// ---------------------------------------------------------------- Drive
bool Nuvem::listar() {
  std::map<std::string, Remoto> m;
  std::string pagina;
  pastas_.clear();
  do {
    std::string u = end_.api + "/drive/v3/files?spaces=drive&pageSize=1000&q=" +
                    rede::codificar_url("trashed=false and appProperties has { key='rhemu' and value='1' }") +
                    "&fields=" + rede::codificar_url(std::string("nextPageToken,files(") + kCampos + ")");
    if (!pagina.empty()) u += "&pageToken=" + rede::codificar_url(pagina);
    const Resposta r = api({"GET", u, {}, "", kLimiteCurto, nullptr});
    Json j;
    if (!r.ok() || !Json::ler(r.corpo, j)) {
      if (falha_.texto.empty()) falhou(r, "ler a lista");
      return false;
    }
    for (const Json& f : j["files"].lista()) {
      const Json& a = f["appProperties"];
      const std::string tipo = a["tipo"].texto();
      if (tipo == "pasta") {
        pastas_.emplace(a["c"].texto(), f["id"].texto());
        continue;
      }
      // Renomeado ou de outra versão: a marca não confere e o arquivo fica de fora (e intocado).
      const std::string rel = tipo + "/" + f["name"].texto();
      if (a["c"].texto() != marca(rel)) continue;
      const Remoto x{f["id"].texto(), f["md5Checksum"].texto(), ler_data(f["modifiedTime"].texto()), std::strtoull(f["size"].texto().c_str(), nullptr, 10)};
      auto [k, novo] = m.emplace(rel, x);
      if (!novo && x.mudou > k->second.mudou) k->second = x;   // dois consoles criaram ao mesmo tempo: vale o mais novo
    }
    pagina = j["nextPageToken"].texto();
  } while (!pagina.empty() && !cancelado());
  std::lock_guard l(mu_);
  remotos_ = std::move(m);
  return true;
}

bool Nuvem::pasta_de(const std::string& nome, std::string& id) {
  if (const auto i = pastas_.find(nome); i != pastas_.end()) { id = i->second; return true; }
  std::string pai;
  if (nome != "raiz" && !pasta_de("raiz", pai)) return false;
  const std::string corpo = "{\"name\":" + rede::aspas(nome == "raiz" ? "RH-Emu" : nome) + ",\"mimeType\":\"" + kPasta + "\"" +
                            (pai.empty() ? "" : ",\"parents\":[" + rede::aspas(pai) + "]") +
                            ",\"appProperties\":{\"rhemu\":\"1\",\"tipo\":\"pasta\",\"c\":" + rede::aspas(nome) + "}}";
  const Resposta r = api({"POST", end_.api + "/drive/v3/files?fields=id", {"Content-Type: application/json; charset=UTF-8"}, corpo, kLimiteCurto, nullptr});
  Json j;
  if (!r.ok() || !Json::ler(r.corpo, j) || j["id"].texto().empty()) {
    if (falha_.texto.empty()) falhou(r, "criar a pasta");
    return false;
  }
  id = pastas_[nome] = j["id"].texto();
  return true;
}

// Troca o arquivo do console pelo da nuvem. `so_copia` = o do console ficou valendo: o da nuvem vai só para o Desfazer.
bool Nuvem::baixar(const Passo& p, bool so_copia) {
  Remoto x;
  {
    std::lock_guard l(mu_);
    x = remotos_[p.item.rel];
  }
  const Resposta r = api({"GET", end_.api + "/drive/v3/files/" + rede::codificar_url(x.id) + "?alt=media", {}, "", kLimiteArquivo, nullptr});
  if (!r.ok()) {
    if (falha_.texto.empty()) falhou(r, "baixar " + p.item.rel);
    return false;
  }
  const std::vector<uint8_t> d(r.corpo.begin(), r.corpo.end());
  if (rede::md5(d) != x.md5) {
    falha_ = {true, "o arquivo chegou incompleto"};
    log(p.item.rel + ": " + falha_.texto);
    return false;
  }
  {
    std::lock_guard l(mu_);
    if (cancelado()) { falha_ = {true, "cancelado"}; return false; }
    std::string erro;
    if (!p.item.ajuste && (so_copia || p.tem_local) && !guardar_antes(p.item, so_copia ? d : p.local)) {
      falha_ = {false, "o cartão não deixou guardar a cópia do save"};   // sem a cópia, não troca
      return false;
    }
    if (!so_copia && !gravar_item(p.item, d, erro)) { falha_ = {false, erro}; return false; }
    log_.push_back("Nuvem: " + p.item.rel + (so_copia ? " ficou o do console" : " baixado") + " (" + std::to_string(d.size()) + " bytes)");
  }
  base_[p.item.rel] = {x.md5};
  return true;
}

bool Nuvem::subir(Passo& p) {
  const std::string tipo = p.item.rel.substr(0, p.item.rel.find('/')), nome = p.item.rel.substr(tipo.size() + 1);
  std::string id, pai;
  {
    std::lock_guard l(mu_);
    if (const auto i = remotos_.find(p.item.rel); i != remotos_.end()) id = i->second.id;
  }
  for (int volta = 0; volta < 2; volta++) {
    if (id.empty() && !pasta_de(tipo, pai)) return false;
    const std::string dados = id.empty() ? "{\"name\":" + rede::aspas(nome) + ",\"parents\":[" + rede::aspas(pai) + "],\"appProperties\":{\"rhemu\":\"1\",\"tipo\":" +
                                               rede::aspas(tipo) + ",\"c\":" + rede::aspas(marca(p.item.rel)) + "}}"
                                         : "{}";
    const std::string url = end_.api + "/upload/drive/v3/files" + (id.empty() ? "" : "/" + rede::codificar_url(id)) + "?fields=" + rede::codificar_url(kCampos) + "&uploadType=";
    Pedido q;
    q.metodo = id.empty() ? "POST" : "PATCH";
    q.limite_s = kLimiteArquivo;
    Resposta r;
    if (p.local.size() <= kMaxSimples) {
      const std::string risca = "rhemu-" + p.md5_local;
      q.url = url + "multipart";
      q.cabecalhos = {"Content-Type: multipart/related; boundary=" + risca};
      q.corpo = "--" + risca + "\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n" + dados + "\r\n--" + risca + "\r\nContent-Type: application/octet-stream\r\n\r\n";
      q.corpo.append(p.local.begin(), p.local.end());
      q.corpo += "\r\n--" + risca + "--\r\n";
      r = api(q);
    } else {
      q.url = url + "resumable";
      q.cabecalhos = {"Content-Type: application/json; charset=UTF-8", "X-Upload-Content-Type: application/octet-stream",
                      "X-Upload-Content-Length: " + std::to_string(p.local.size())};
      q.corpo = dados;
      r = api(q);
      if (r.ok()) {
        const std::string para = r.cabecalho("location");
        q = {"PUT", para, {"Content-Type: application/octet-stream"}, std::string(p.local.begin(), p.local.end()), kLimiteArquivo, nullptr};
        r = para.empty() ? Resposta{} : api(q);
      }
    }
    if (r.codigo == 404 && !id.empty()) { id.clear(); continue; }        // foi apagado lá: cria de novo
    if (r.codigo == 404 && !volta) { pastas_.clear(); continue; }        // a pasta foi apagada
    Json j;
    if (!r.ok() || !Json::ler(r.corpo, j)) {
      if (falha_.texto.empty()) falhou(r, "subir " + p.item.rel);
      return false;
    }
    if (j["md5Checksum"].texto() != p.md5_local) {
      falha_ = {true, "o Google recebeu o arquivo incompleto"};
      return false;
    }
    base_[p.item.rel] = {p.md5_local};
    std::lock_guard l(mu_);
    remotos_[p.item.rel] = {j["id"].texto(), p.md5_local, ler_data(j["modifiedTime"].texto()), p.local.size()};
    log_.push_back("Nuvem: " + p.item.rel + " subiu (" + std::to_string(p.local.size()) + " bytes)");
    return true;
  }
  falha_ = {true, "não consegui criar o arquivo no Drive"};
  return false;
}

// ---------------------------------------------------------------- um jogo
std::vector<Item> Nuvem::itens(const LocalJogo& j, const Opcoes& o) const {
  std::vector<Item> v;
  const auto pasta_inteira = [&](const std::string& rel, const std::string& local) {
    std::map<std::string, bool> nomes;
    std::error_code ec;
    for (fs::directory_iterator i(cam(local), ec), f; !ec && i != f; i.increment(ec)) {
      const std::string n = nome_de(i->path());
      if (i->is_directory() && !n.ends_with(".nuvem") && !n.ends_with(".antes")) nomes[n] = true;
    }
    {
      std::lock_guard l(mu_);
      for (const auto& [r, x] : remotos_)
        if (r.rfind(rel, 0) == 0 && r.ends_with(".pasta")) {
          const std::string n = r.substr(rel.size(), r.size() - rel.size() - 6);
          if (!n.empty() && n != "." && n != ".." && n.find_first_of("/\\:") == std::string::npos) nomes[n] = true;
        }
    }
    for (const auto& [n, _] : nomes) v.push_back({rel + n + ".pasta", juntar(local, n), true, false});
  };
  if (j.sistema == "ps2") pasta_inteira("saves/ps2/cartao/", juntar(raiz_, "saves/ps2/cartao"));
  else if (j.sistema == "psp") pasta_inteira("saves/psp/SAVEDATA/", juntar(raiz_, "dados/psp/ms/PSP/SAVEDATA"));
  else v.push_back({"saves/" + j.sistema + "/" + j.jogo + ".srm", caminho_save(j), false, false});
  for (int s = 0; s <= 4; s++)
    if (s == SlotAuto ? o.auto_estado : o.slots) {
      const std::string c = caminho_estado(j, s);
      v.push_back({"estados/" + j.sistema + "/" + nome_de(cam(c)), c, false, false});
    }
  if (o.ajustes) {
    v.push_back({"ajustes/geral.conf", juntar(raiz_, "config/geral.conf"), false, true});
    v.push_back({"ajustes/" + j.sistema + "/.sistema.conf", juntar(raiz_, "config/" + j.sistema + "/.sistema.conf"), false, true});
    v.push_back({"ajustes/" + j.sistema + "/" + j.jogo + ".conf", juntar(raiz_, "config/" + j.sistema + "/" + j.jogo + ".conf"), false, true});
  }
  return v;
}

bool Nuvem::decidir(const std::vector<Item>& v, std::vector<Passo>& r) {
  r.clear();
  bool conflito = false;
  for (const Item& i : v) {
    if (cancelado()) return false;
    Passo p;
    p.item = i;
    p.tem_local = ler_item(i, p.local);
    if (p.tem_local) p.md5_local = rede::md5(p.local);
    std::string la;
    {
      std::lock_guard l(mu_);
      if (const auto x = remotos_.find(i.rel); x != remotos_.end()) la = x->second.md5;
    }
    const auto b = base_.find(i.rel);
    const std::string base = b == base_.end() ? "" : b->second.md5;
    if (!p.tem_local && la.empty()) continue;
    if (p.md5_local == la) {
      base_[i.rel] = {la};
      continue;
    }
    if (la.empty()) p.d = Decisao::Subir;
    else if (!p.tem_local || base == p.md5_local) p.d = Decisao::Baixar;
    else if (base == la || i.ajuste) p.d = Decisao::Subir;
    else p.d = Decisao::Conflito, conflito = true;
    if (p.d == Decisao::Subir && i.rel.rfind("estados/", 0) == 0 && p.local.size() > kMaxEstado) {
      log(i.rel + " não sobe: passa de 8 MB");
      continue;
    }
    r.push_back(std::move(p));
  }
  return conflito;
}

void Nuvem::fazer_abrir() {
  LocalJogo j;
  Opcoes o;
  int escolha;
  {
    std::lock_guard l(mu_);
    j = jogo_, o = op_, escolha = escolha_;
  }
  const auto fim = [&](const std::string& aviso) {
    gravar_base();
    std::lock_guard l(mu_);
    if (cancelar_ || abrir_ != Abrir::Buscando) return;
    aviso_ = aviso, abrir_ = Abrir::Pronto;
  };
  if (escolha < 0) {
    fase(Fase::Trabalhando, "Nuvem: buscando " + j.jogo);
    if (!token() || !listar()) return fim("Nuvem: " + falha_.texto + ". Vale o save do console");
    const bool conflito = decidir(itens(j, o), passos_);
    if (cancelado()) return;
    if (conflito) {
      std::lock_guard l(mu_);
      if (abrir_ != Abrir::Buscando) return;
      conflitos_.clear();
      for (const Passo& p : passos_)
        if (p.d == Decisao::Conflito) {
          const Remoto& x = remotos_[p.item.rel];
          conflitos_.push_back({p.item.rel.rfind("saves/", 0) == 0 ? "save" : "estado", mudou_em(p.item), x.mudou, p.local.size(), x.bytes});
        }
      sit_.fase = Fase::Conflito, sit_.texto = "Nuvem: escolha qual save vale";
      abrir_ = Abrir::Escolher;
      return;
    }
  }
  // Primeiro as cópias de uma troca anterior saem: o Desfazer volta só a última.
  std::vector<Item> v;
  for (const Item& i : itens(j, {true, true, false})) v.push_back(i);
  const bool troca = std::any_of(passos_.begin(), passos_.end(), [](const Passo& p) { return !p.item.ajuste && p.d != Decisao::Subir; });
  if (troca) limpar_antes(v);
  std::string aviso;
  std::time_t mais_novo = 0;
  for (const Passo& p : passos_) {
    if (p.d == Decisao::Subir) continue;   // sobe quando o jogo fechar
    if (!baixar(p, p.d == Decisao::Conflito && escolha == 0)) {
      if (cancelado()) return;
      if (aviso.empty()) aviso = "Nuvem: " + falha_.texto;
      continue;
    }
    if (p.item.ajuste) continue;
    std::lock_guard l(mu_);
    mais_novo = std::max(mais_novo, remotos_[p.item.rel].mudou);
  }
  passos_.clear();
  if (aviso.empty() && escolha == 0) aviso = "Ficou o save do console";
  else if (aviso.empty() && mais_novo) aviso = "Save da nuvem: " + quando(mais_novo);
  fase(falha_.texto.empty() ? Fase::EmDia : Fase::Erro, falha_.texto.empty() ? "Nuvem em dia" : "Nuvem: " + falha_.texto);
  fim(aviso);
}

bool Nuvem::fazer_fila() {
  LocalJogo j;
  Opcoes o;
  {
    std::lock_guard l(mu_);
    if (fila_.empty()) return false;
    j = fila_.front(), o = op_, de_novo_ = false;
  }
  fase(Fase::Trabalhando, "Nuvem: subindo " + j.jogo);
  bool conflito = false, ok = token() && listar();
  if (ok) {
    std::vector<Passo> v;
    conflito = decidir(itens(j, o), v);
    for (Passo& p : v)
      if (ok && p.d == Decisao::Subir && (!conflito || p.item.ajuste)) ok = !cancelado() && subir(p);
    gravar_base();
  }
  std::lock_guard l(mu_);
  if (cancelado()) {   // um jogo abriu no meio: continua depois que ele fechar
    sit_.fase = Fase::EmDia, sit_.texto = "Nuvem: " + std::to_string(fila_.size()) + " jogo(s) para subir";
    return true;
  }
  if (!ok) {
    tentar_de_novo_ = relogio() + std::min(600.0, 30.0 * (1 << std::min(tentativas_++, 5)));
    if (!renovar_.empty()) {
      sit_.fase = falha_.rede ? Fase::SemInternet : Fase::Erro;
      sit_.texto = "Nuvem: " + falha_.texto + "; tenta de novo sozinho";
    }
    return true;
  }
  tentativas_ = 0;
  if (std::exchange(de_novo_, false)) return true;
  std::erase_if(fila_, [&](const LocalJogo& f) { return mesmo(f, j); });
  sit_.na_fila = fila_.size();
  gravar_fila();
  if (conflito) sit_.fase = Fase::Conflito, sit_.texto = "Nuvem: " + j.jogo + " mudou nos dois lugares; abra o jogo para escolher";
  else sit_.fase = Fase::EmDia, sit_.texto = "Nuvem em dia";
  return true;
}


// ---------------------------------------------------------------- a página Arquivos (Prompt N, D-583)
// O nome na nuvem diz onde o arquivo fica no cartão. Só saves, estados e as pastas do cartão do PS2 e dos dados do PSP;
// os ajustes ficam de fora (sobem sozinhos). Nome com barra, "..", dois pontos ou outra coisa fora disto é recusado.
bool Nuvem::item_de(const std::string& rel, Item& i) const {
  const auto pasta_de_save = [&](const std::string& antes, const std::string& local) {
    if (rel.rfind(antes, 0) != 0 || !rel.ends_with(".pasta")) return false;
    const std::string n = rel.substr(antes.size(), rel.size() - antes.size() - 6);
    if (!nome_bom(n)) return false;
    i = {rel, juntar(juntar(raiz_, local), n), true, false};
    return true;
  };
  if (pasta_de_save("saves/ps2/cartao/", "saves/ps2/cartao") || pasta_de_save("saves/psp/SAVEDATA/", "dados/psp/ms/PSP/SAVEDATA")) return true;
  const size_t a = rel.find('/'), b = a == std::string::npos ? a : rel.find('/', a + 1);
  if (b == std::string::npos) return false;
  const std::string tipo = rel.substr(0, a), sis = rel.substr(a + 1, b - a - 1), nome = rel.substr(b + 1);
  if (!nome_bom(sis) || !nome_bom(nome)) return false;
  if ((tipo == "saves" && nome.ends_with(".srm")) || (tipo == "estados" && nome.ends_with(".state"))) {
    i = {rel, juntar(juntar(juntar(raiz_, tipo), sis), nome), false, false};   // o mesmo de caminho_save e caminho_estado
    return true;
  }
  return false;
}

// A lista junta. Roda na thread: lê o cartão (o md5 só quando os dois têm o mesmo tamanho).
void Nuvem::montar_lista() {
  std::map<std::string, Arquivo> m;
  std::error_code ec;
  const auto do_cartao = [&](const std::string& rel) {
    Item i;
    if (!item_de(rel, i)) return;
    Arquivo& a = m[rel];
    a.rel = rel, a.pasta = i.pasta, a.no_cartao = true, a.bytes_cartao = tamanho(i), a.cartao = mudou_em(i);
  };
  const auto pastas = [&](const std::string& local, const std::string& rel) {
    for (fs::directory_iterator k(cam(juntar(raiz_, local)), ec), f; !ec && k != f; k.increment(ec)) {
      const std::string n = nome_de(k->path());
      if (k->is_directory() && !n.ends_with(".nuvem") && !n.ends_with(".antes") && !fs::is_empty(k->path(), ec)) do_cartao(rel + n + ".pasta");
    }
    ec.clear();
  };
  for (const char* tipo : {"saves", "estados"}) {
    for (fs::directory_iterator s(cam(juntar(raiz_, tipo)), ec), f; !ec && s != f; s.increment(ec)) {
      if (!s->is_directory()) continue;
      const std::string sis = nome_de(s->path());
      std::error_code e2;
      for (fs::directory_iterator k(s->path(), e2), g; !e2 && k != g; k.increment(e2))
        if (k->is_regular_file()) do_cartao(std::string(tipo) + "/" + sis + "/" + nome_de(k->path()));
    }
    ec.clear();
  }
  pastas("saves/ps2/cartao", "saves/ps2/cartao/");
  pastas("dados/psp/ms/PSP/SAVEDATA", "saves/psp/SAVEDATA/");
  {
    std::lock_guard l(mu_);
    for (const auto& [rel, x] : remotos_) {
      Item i;
      if (!item_de(rel, i)) continue;
      Arquivo& a = m[rel];
      a.rel = rel, a.pasta = i.pasta, a.na_nuvem = true, a.bytes_nuvem = x.bytes, a.nuvem = x.mudou;
    }
  }
  for (auto& [rel, a] : m) {
    if (!a.no_cartao || !a.na_nuvem) continue;
    std::string md5;
    {
      std::lock_guard l(mu_);
      md5 = remotos_[rel].md5;
    }
    Item i;
    std::vector<uint8_t> d;
    // A pasta vira um arquivo só (com nomes e tamanhos), então o tamanho dela no cartão não é o da nuvem: lê sempre.
    if ((a.pasta || a.bytes_cartao == a.bytes_nuvem) && item_de(rel, i) && ler_item(i, d)) a.iguais = rede::md5(d) == md5;
  }
  std::vector<Arquivo> v;
  for (auto& [rel, a] : m) v.push_back(std::move(a));
  std::lock_guard l(mu_);
  lista_ = std::move(v);
}

void Nuvem::fazer_pedido(Acao a, const std::string& rel) {
  const std::string nome = rel.substr(rel.rfind('/') + 1);
  const auto pronto = [&](const std::string& t) {
    montar_lista();
    log(t);
    fase(Fase::EmDia, "Nuvem: " + t);
  };
  fase(Fase::Trabalhando, a == Acao::Listar ? "Nuvem: lendo o que há na nuvem" : "Nuvem: " + nome + "...");
  if (!token() || !listar()) {
    montar_lista();   // o que há no cartão aparece mesmo sem internet
    return;
  }
  if (a == Acao::Listar) {
    montar_lista();
    fase(Fase::EmDia, "Nuvem em dia");
    return;
  }
  Item i;
  if (!item_de(rel, i)) return pronto("nome recusado: " + nome);
  Passo p;
  p.item = i;
  p.tem_local = ler_item(i, p.local);
  if (p.tem_local) p.md5_local = rede::md5(p.local);
  std::string id, md5;
  {
    std::lock_guard l(mu_);
    if (const auto x = remotos_.find(rel); x != remotos_.end()) id = x->second.id, md5 = x->second.md5;
  }
  switch (a) {
    case Acao::Enviar:
      if (!p.tem_local) return pronto(nome + " não está no cartão");
      if (md5 == p.md5_local) { base_[rel] = {md5}; gravar_base(); return pronto(nome + " já está igual na nuvem"); }
      if (!subir(p)) { if (falha_.texto.empty()) falha_ = {false, "não deu certo"}; break; }
      gravar_base();
      return pronto(nome + (id.empty() ? " enviado" : " enviado, no lugar do que estava na nuvem"));
    case Acao::Baixar:
      if (id.empty()) return pronto(nome + " não está na nuvem");
      if (md5 == p.md5_local) { base_[rel] = {md5}; gravar_base(); return pronto(nome + " já está igual no cartão"); }
      if (!baixar(p, false)) { if (falha_.texto.empty()) falha_ = {false, "não deu certo"}; break; }
      gravar_base();
      return pronto(nome + (p.tem_local ? " baixado, no lugar do que estava no cartão (o de antes fica para o Desfazer)" : " baixado"));
    case Acao::ApagarNuvem: {
      if (id.empty()) return pronto(nome + " já não está na nuvem");
      // Vai para a lixeira do Drive (30 dias lá), não some de vez.
      const Resposta r = api({"PATCH", end_.api + "/drive/v3/files/" + rede::codificar_url(id) + "?fields=id", {"Content-Type: application/json; charset=UTF-8"},
                              "{\"trashed\":true}", kLimiteCurto, nullptr});
      if (!r.ok() && r.codigo != 404) { if (falha_.texto.empty()) falhou(r, "apagar " + nome); break; }
      {
        std::lock_guard l(mu_);
        remotos_.erase(rel);
      }
      base_.erase(rel), gravar_base();
      return pronto(nome + " apagado da nuvem (fica 30 dias na lixeira do Drive)");
    }
    case Acao::ApagarCartao: {
      if (!p.tem_local) return pronto(nome + " já não está no cartão");
      std::lock_guard l(mu_);   // como no baixar: a troca de arquivos com mu_ preso
      if (!guardar_antes(i, p.local)) { falha_ = {false, "o cartão não deixou guardar a cópia; nada foi apagado"}; break; }
      std::error_code ec;
      if (i.pasta) fs::remove_all(cam(i.local), ec);
      else fs::remove(cam(i.local), ec);
      if (ec) { falha_ = {false, "o cartão não deixou apagar " + nome}; break; }
      log_.push_back("Nuvem: " + rel + " apagado do cartão (cópia em nuvem/antes)");
      break;
    }
    case Acao::Listar: break;
  }
  if (a == Acao::ApagarCartao && falha_.texto.empty()) return pronto(nome + " apagado do cartão (a cópia fica para o Desfazer)");
  montar_lista();
  if (a == Acao::ApagarCartao) log("não deu certo (" + nome + "): " + falha_.texto);   // os outros o falhou() já anotou
  fase(falha_.rede ? Fase::SemInternet : Fase::Erro, "Nuvem: " + falha_.texto);
}

}  // namespace rhemu::nuvem
