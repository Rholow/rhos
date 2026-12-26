// RH-Emu — arquivos com gravação atômica e hash dos quadros.
#define XXH_INLINE_ALL
#include "rhemu/util.hpp"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <mutex>
#include <system_error>

#include "../../third_party/xxhash.h"
#include "leitor/pacote.hpp"

#if defined(_WIN32)
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace rhemu {

namespace {
std::atomic<void (*)(const char*)> g_anotar{nullptr};
std::mutex g_avisos_mu;
std::deque<std::string> g_avisos;
}  // namespace

void ao_anotar(void (*f)(const char*)) { g_anotar = f; }
void anotar(const char* fmt, ...) {
  char b[1024];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(b, sizeof b, fmt, ap);
  va_end(ap);
  if (auto* f = g_anotar.load()) f(b);
  else std::fprintf(stderr, "%s\n", b);
}
void avisar_dono(const std::string& texto) {
  anotar("AVISO: %s", texto.c_str());
  std::lock_guard<std::mutex> t(g_avisos_mu);
  if (g_avisos.size() < 8) g_avisos.push_back(texto);
}
std::string tomar_aviso() {
  std::lock_guard<std::mutex> t(g_avisos_mu);
  if (g_avisos.empty()) return {};
  std::string r = std::move(g_avisos.front());
  g_avisos.pop_front();
  return r;
}

static fs::path caminho_de(const std::string& s) {
  // Caminhos são UTF-8 em todo o RH-Emu (no Windows também).
  return fs::path(std::u8string(s.begin(), s.end()));
}

bool ler_arquivo(const std::string& caminho, std::vector<uint8_t>& dados, std::string& erro) {
  std::error_code ec;
  auto tam = fs::file_size(caminho_de(caminho), ec);
  if (ec && leitor::pacote::dentro(caminho)) return leitor::pacote::ler_inteiro(caminho, dados, erro);
  if (ec) {
    erro = "não achei " + caminho;
    return false;
  }
#if defined(_WIN32)
  FILE* f = _wfopen(caminho_de(caminho).c_str(), L"rb");
#else
  FILE* f = std::fopen(caminho.c_str(), "rb");
#endif
  if (!f) {
    erro = "não consegui abrir " + caminho;
    return false;
  }
  dados.resize(static_cast<size_t>(tam));
  size_t n = tam ? std::fread(dados.data(), 1, dados.size(), f) : 0;
  std::fclose(f);
  if (n != dados.size()) {
    erro = "leitura incompleta de " + caminho;
    return false;
  }
  return true;
}

static bool gravar_com_sync(const fs::path& p, std::span<const uint8_t> dados) {
#if defined(_WIN32)
  FILE* f = _wfopen(p.c_str(), L"wb");
#else
  FILE* f = std::fopen(p.string().c_str(), "wb");
#endif
  if (!f) return false;
  bool ok = dados.empty() || std::fwrite(dados.data(), 1, dados.size(), f) == dados.size();
  ok = ok && std::fflush(f) == 0;
#if defined(_WIN32)
  ok = ok && _commit(_fileno(f)) == 0;
#else
  // v0.4, Prompt 1 (D-233): no Switch também (a libnx faz o fsync pelo fsFileFlush); antes o .tmp podia ficar no cache.
  ok = ok && fsync(fileno(f)) == 0;
#endif
  return (std::fclose(f) == 0) && ok;
}

static void sync_pasta(const fs::path& pasta) {
#if !defined(_WIN32) && !defined(__SWITCH__)
  int fd = open(pasta.empty() ? "." : pasta.string().c_str(), O_RDONLY);
  if (fd >= 0) {
    fsync(fd);
    close(fd);
  }
#else
  (void)pasta;
#endif
}

bool gravar_atomico_duas_trocas(const std::string& caminho, std::span<const uint8_t> dados, std::string& erro, int parar_em) {
  fs::path final_ = caminho_de(caminho);
  fs::path tmp = final_, velho = final_;
  tmp += ".tmp";
  velho += ".old";
  std::error_code ec;
  if (final_.has_parent_path()) fs::create_directories(final_.parent_path(), ec);
  if (!gravar_com_sync(tmp, dados)) {
    erro = "não consegui gravar " + caminho + ".tmp";
    fs::remove(tmp, ec);
    return false;
  }
  if (parar_em == 1) return true;
  fs::remove(velho, ec);
  if (fs::exists(final_, ec)) fs::rename(final_, velho, ec);
  if (parar_em == 2) return true;
  ec.clear();
  fs::rename(tmp, final_, ec);
  if (ec) {
    erro = "não consegui trocar " + caminho;
    return false;
  }
  if (parar_em == 3) return true;
  fs::remove(velho, ec);
  sync_pasta(final_.parent_path());
  return true;
}

bool gravar_atomico(const std::string& caminho, std::span<const uint8_t> dados, std::string& erro) {
#if defined(__SWITCH__)
  return gravar_atomico_duas_trocas(caminho, dados, erro);   // o Switch não troca por cima
#else
  fs::path final_ = caminho_de(caminho);
  fs::path tmp = final_;
  tmp += ".tmp";
  std::error_code ec;
  if (final_.has_parent_path()) fs::create_directories(final_.parent_path(), ec);
  if (!gravar_com_sync(tmp, dados)) {
    erro = "não consegui gravar " + caminho + ".tmp";
    fs::remove(tmp, ec);
    return false;
  }
  fs::rename(tmp, final_, ec);  // troca por cima (MoveFileEx com substituição no Windows)
  if (ec) {
    erro = "não consegui trocar " + caminho + ": " + ec.message();
    return false;
  }
  sync_pasta(final_.parent_path());
  return true;
#endif
}

bool ler_arquivo_atomico(const std::string& caminho, std::vector<uint8_t>& dados, std::string& erro,
                         const std::function<bool(std::span<const uint8_t>)>& inteiro) {
  if (existe(caminho)) return ler_arquivo(caminho, dados, erro);
  // D-233: o final sumiu no meio da troca. O .tmp já inteiro é o mais novo; só vale se quem lê souber conferir.
  if (inteiro && existe(caminho + ".tmp")) {
    std::string e2;
    if (ler_arquivo(caminho + ".tmp", dados, e2) && inteiro(dados)) return true;
  }
  if (existe(caminho + ".old")) return ler_arquivo(caminho + ".old", dados, erro);
  erro = "não achei " + caminho;
  return false;
}

static std::atomic<uint64_t> g_espera_placa{0};
void somar_espera_placa(uint64_t ns) { g_espera_placa.fetch_add(ns, std::memory_order_relaxed); }
uint64_t espera_placa_ns() { return g_espera_placa.load(std::memory_order_relaxed); }

bool criar_pastas(const std::string& caminho) {
  std::error_code ec;
  fs::create_directories(caminho_de(caminho), ec);
  return fs::is_directory(caminho_de(caminho), ec);
}

bool existe(const std::string& caminho) {
  std::error_code ec;
  return fs::exists(caminho_de(caminho), ec) || leitor::pacote::existe(caminho);
}

std::string nome_sem_extensao(const std::string& caminho) {
  auto u = caminho_de(caminho).stem().u8string();
  return std::string(u.begin(), u.end());
}

std::string juntar(const std::string& a, const std::string& b) {
  if (a.empty()) return b;
  char ult = a.back();
  if (ult == '/' || ult == '\\') return a + b;
  return a + "/" + b;
}

uint64_t xxh3(const void* dados, size_t n) { return XXH3_64bits(dados, n); }

std::string hex64(uint64_t v) {
  char b[17];
  std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
  return b;
}

uint64_t HashQuadros::somar(const Quadro& q) {
  if (q.pixels) {
    XXH3_state_t st;
    XXH3_64bits_reset(&st);
    uint32_t cab[3] = {q.largura, q.altura, static_cast<uint32_t>(q.formato)};
    XXH3_64bits_update(&st, cab, sizeof cab);
    size_t bytes_linha = static_cast<size_t>(q.largura) * bytes_por_pixel(q.formato);
    auto* p = static_cast<const uint8_t*>(q.pixels);
    for (unsigned y = 0; y < q.altura; y++) XXH3_64bits_update(&st, p + y * q.passo, bytes_linha);
    ultimo_ = XXH3_64bits_digest(&st);
  }
  uint64_t par[2] = {acumulado_, ultimo_};
  acumulado_ = XXH3_64bits(par, sizeof par);
  n_++;
  return ultimo_;
}

}  // namespace rhemu
