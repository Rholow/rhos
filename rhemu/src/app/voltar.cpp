#include "voltar.hpp"

#include <algorithm>
#include <cstring>

#include "../core/jit/fila_traducao.hpp"
#include "registro.hpp"

namespace rhemu::app {

LimiteVoltar limite_voltar(const std::string& s) {
  LimiteVoltar l;
  if (s == "ps2") return l.motivo = "PS2: cada foto teria até 40 MB e faria o jogo engasgar", l;
  if (s == "psp") return l.motivo = "PSP: cada foto teria dezenas de MB, não cabe na memória", l;
  if (s == "n64") return l.motivo = "N64: cada foto teria mais de 8 MB e faria o jogo engasgar", l;
  if (s == "nds") return l.motivo = "DS: cada foto teria mais de 5 MB e faria o jogo engasgar", l;
  if (s == "dc") return l.motivo = "Dreamcast: cada foto teria mais de 26 MB e faria o jogo engasgar", l;
  if (s == "saturn") return l.motivo = "Saturn: cada foto teria mais de 4 MB e faria o jogo engasgar", l;
  if (s == "ps1") return l.bytes = 64u << 20, l.quadros = 60, l;  // estado de ~3,9 MB
  return l.bytes = 24u << 20, l.quadros = 30, l;                  // NES a Mega Drive e SNES: de 20 KB a 0,5 MB
}

namespace {
void por(std::vector<uint8_t>& d, size_t v) {
  for (; v >= 0x80; v >>= 7) d.push_back(static_cast<uint8_t>(v | 0x80));
  d.push_back(static_cast<uint8_t>(v));
}
bool pegar(const uint8_t*& p, const uint8_t* fim, size_t& v) {
  v = 0;
  for (int k = 0; k < 63 && p < fim; k += 7) {
    v |= static_cast<size_t>(*p & 0x7F) << k;
    if (!(*p++ & 0x80)) return true;
  }
  return false;
}
}  // namespace

// Tamanho da foto velha e, até o fim: quantos bytes iguais pular, quantos vêm a seguir, e eles (velho XOR novo).
void VoltarNoTempo::diferenca(const std::vector<uint8_t>& velho, const std::vector<uint8_t>& novo, std::vector<uint8_t>& d) {
  d.clear();
  por(d, velho.size());
  const size_t n = velho.size();
  const auto nv = [&](size_t i) { return i < novo.size() ? novo[i] : uint8_t(0); };
  size_t i = 0;
  while (i < n) {
    const size_t a = i;
    while (i + 8 <= n && i + 8 <= novo.size() && !std::memcmp(&velho[i], &novo[i], 8)) i += 8;
    while (i < n && velho[i] == nv(i)) i++;
    if (i >= n) break;
    const size_t b = i;
    size_t iguais = 0;
    for (; i < n && iguais < 8; i++) iguais = velho[i] == nv(i) ? iguais + 1 : 0;
    i -= iguais;
    por(d, b - a), por(d, i - b);
    for (size_t k = b; k < i; k++) d.push_back(velho[k] ^ nv(k));
  }
  d.shrink_to_fit();
}

bool VoltarNoTempo::aplicar(const std::vector<uint8_t>& d, std::vector<uint8_t>& e) {
  const uint8_t *p = d.data(), *fim = p + d.size();
  size_t n, pula, vem, i = 0;
  if (!pegar(p, fim, n)) return false;
  e.resize(n, 0);
  while (p < fim) {
    if (!pegar(p, fim, pula) || !pegar(p, fim, vem) || pula > n - i || vem > n - i - pula || vem > static_cast<size_t>(fim - p)) return false;
    i += pula;
    for (size_t k = 0; k < vem; k++) e[i++] ^= *p++;
  }
  return true;
}

void VoltarNoTempo::abrir(const std::string& sistema, double max_ms) {
  fechar();
  limite_ = limite_voltar(sistema);
  motivo_ = limite_.motivo;
  quadro_ = 0, lentas_ = 0, demoradas_ = 0, max_ms_ = max_ms;
  if (motivo_.empty()) t_ = std::thread([this] { laco(); });
}

void VoltarNoTempo::fechar() {
  if (t_.joinable()) {
    {
      std::lock_guard<std::mutex> t(mu_);
      parar_ = true;
    }
    cv_.notify_all();
    t_.join();
  }
  parar_ = false;
  fotos_.clear(), chegando_.clear();
  livre_ = {};
  bytes_ = 0;
  motivo_ = "nenhum jogo aberto";
}

void VoltarNoTempo::quadro(Core& c) {
  quadro_++;
  if (!motivo_.empty() || quadro_ % static_cast<uint64_t>(limite_.quadros)) return;
  std::vector<uint8_t> d;
  {
    std::lock_guard<std::mutex> t(mu_);
    if (chegando_.size() >= 2) return;  // a thread está atrasada: pula esta foto em vez de encher a memória
    d.swap(livre_);
  }
  const double t0 = agora_s();
  const bool ok = c.salvar_estado(d);
  const double ms = (agora_s() - t0) * 1000;
  lentas_ = ms > max_ms_ ? lentas_ + 1 : 0;
  // D-181: acima de 1 ms três vezes seguidas, uma foto a cada 60 quadros em vez de 30 (metade das travadinhas).
  demoradas_ = ms > 1.0 ? demoradas_ + 1 : 0;
  if (demoradas_ >= 3 && limite_.quadros < 60) {
    limite_.quadros = 60, demoradas_ = 0;
    RLOG("Voltar no tempo: cada foto leva %.1f ms; agora uma a cada 60 quadros", ms);
  }
  if (!ok || d.size() > kMaxEstado || lentas_ >= 3) {
    motivo_ = !ok                      ? "este jogo não deixou salvar o estado"
              : d.size() > kMaxEstado ? "o estado deste jogo é grande demais (" + std::to_string(d.size() >> 20) + " MB; o limite é 8)"
                                      : "salvar o estado deste jogo travaria a imagem (mais de 6 ms)";
    RLOG("Voltar no tempo desligado: %s", motivo_.c_str());
    esquecer();
    return;
  }
  {
    std::lock_guard<std::mutex> t(mu_);
    chegando_.push_back({quadro_, std::move(d)});
  }
  cv_.notify_one();
}

void VoltarNoTempo::acompanhar() {
  std::unique_lock<std::mutex> t(mu_);
  esperar_(t);
}

void VoltarNoTempo::laco() {
  jit::configurar_thread_baixa(2, "rhemu-voltar");
  std::unique_lock<std::mutex> t(mu_);
  while (true) {
    cv_.wait(t, [&] { return parar_ || !chegando_.empty(); });
    if (parar_) return;
    Foto nova = std::move(chegando_.front());
    chegando_.pop_front();
    if (!fotos_.empty()) {
      trabalhando_ = true;
      std::vector<uint8_t> velha = std::move(fotos_.back().dados), d;
      t.unlock();
      diferenca(velha, nova.dados, d);
      t.lock();
      trabalhando_ = false;
      bytes_ -= velha.size();
      bytes_ += d.size();
      fotos_.back().dados = std::move(d);
      livre_ = std::move(velha);
    }
    bytes_ += nova.dados.size();
    fotos_.push_back(std::move(nova));
    const uint64_t vale = static_cast<uint64_t>(kSegundos) * 60;
    while (fotos_.size() > 1 && (bytes_ > limite_.bytes || fotos_.back().quadro - fotos_.front().quadro > vale)) {
      bytes_ -= fotos_.front().dados.size();
      fotos_.pop_front();
    }
    if (chegando_.empty()) cv_vazia_.notify_all();
  }
}

void VoltarNoTempo::esperar_(std::unique_lock<std::mutex>& t) {
  cv_vazia_.wait(t, [&] { return chegando_.empty() && !trabalhando_; });
}

void VoltarNoTempo::esquecer() {
  std::unique_lock<std::mutex> t(mu_);
  esperar_(t);
  fotos_.clear();
  bytes_ = 0;
}

bool VoltarNoTempo::voltar(Core& c, double segundos, double& voltou) {
  std::unique_lock<std::mutex> t(mu_);
  esperar_(t);
  voltou = 0;
  if (fotos_.empty()) return false;
  const uint64_t q = static_cast<uint64_t>(segundos * 60), alvo = quadro_ > q ? quadro_ - q : 0;
  std::vector<uint8_t> e = fotos_.back().dados;
  size_t k = fotos_.size() - 1;
  while (k > 0 && fotos_[k].quadro > alvo) {
    if (!aplicar(fotos_[--k].dados, e)) return false;
  }
  if (!c.carregar_estado(e)) return false;
  voltou = static_cast<double>(quadro_ - fotos_[k].quadro) / 60;
  while (fotos_.size() > k + 1) {
    bytes_ -= fotos_.back().dados.size();
    fotos_.pop_back();
  }
  bytes_ += e.size() - fotos_.back().dados.size();
  fotos_.back().dados = std::move(e);
  quadro_ = fotos_.back().quadro;
  return true;
}

double VoltarNoTempo::segundos() const {
  std::lock_guard<std::mutex> t(mu_);
  return fotos_.empty() ? 0 : static_cast<double>(quadro_ - fotos_.front().quadro) / 60;
}
size_t VoltarNoTempo::bytes() const {
  std::lock_guard<std::mutex> t(mu_);
  return bytes_;
}
std::string VoltarNoTempo::motivo() const { return motivo_; }

}  // namespace rhemu::app
