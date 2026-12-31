#include "relatorio.hpp"

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sys/stat.h>

#include "rhemu/util.hpp"

namespace rhemu::app::relatorio {
namespace fs = std::filesystem;
namespace {
constexpr const char* kMarca = "rhemu.nro na memória: ";

std::string aparado(const std::string& s) {
  const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
std::vector<std::string> linhas(const std::string& s) {
  std::vector<std::string> v;
  for (size_t i = 0; i < s.size();) {
    const size_t f = std::min(s.find('\n', i), s.size());
    v.push_back(s.substr(i, f - i));
    i = f + 1;
  }
  return v;
}
// "0000001234567890 (nome + 0x12)" -> "rhemu.nro + 0x..."; fora do rhemu.nro fica como o Atmosphère escreveu.
std::string endereco(const std::string& texto, const Modulo& m) {
  char* fim = nullptr;
  const uint64_t a = std::strtoull(texto.c_str(), &fim, 16);
  if (fim == texto.c_str() || !m.ini || a < m.ini || a >= m.fim) return texto;
  char b[48];
  std::snprintf(b, sizeof b, "rhemu.nro + 0x%" PRIx64, a - m.ini);
  return b;
}
bool ler(const std::string& c, std::string& s) {
  std::vector<uint8_t> d;
  std::string e;
  if (!ler_arquivo(c, d, e)) return false;
  s.assign(d.begin(), d.end());
  return true;
}
}  // namespace

std::string linha_do_modulo(const Modulo& m) {
  char b[160];
  std::snprintf(b, sizeof b, "%s0x%" PRIx64 " a 0x%" PRIx64 ", programa %016" PRIx64 ", hora %" PRId64, kMarca, m.ini, m.fim, m.programa, m.hora);
  return b;
}
bool ler_modulo(const std::string& log, Modulo& m) {
  const size_t i = log.find(kMarca);
  if (i == std::string::npos) return false;
  return std::sscanf(log.c_str() + i + std::strlen(kMarca), "0x%" SCNx64 " a 0x%" SCNx64 ", programa %" SCNx64 ", hora %" SCNd64, &m.ini, &m.fim, &m.programa, &m.hora) == 4;
}

std::vector<std::string> resumir(const std::string& relatorio, const Modulo& m) {
  std::vector<std::string> r;
  // Só até a lista das outras threads: a que caiu vem antes, e os registradores e a memória dela não interessam aqui.
  const auto ls = linhas(relatorio.substr(0, relatorio.find("\nThread Report:")));
  if (ls.empty() || ls[0].find("Crash Report") == std::string::npos) return r;
  std::string motivo, resultado, detalhe, thread, pc, lr;
  std::vector<std::string> pilha;
  bool excecao = false;
  for (const auto& l : ls) {
    const std::string t = aparado(l);
    const size_t d = t.find(':');
    if (d == std::string::npos) continue;
    const std::string k = t.substr(0, d), v = aparado(t.substr(d + 1));
    if (k == "Exception Info") excecao = true;
    else if (k == "Crashed Thread Info") excecao = false;
    else if (k == "Result") resultado = v;
    else if (excecao && k == "Type") motivo = v;
    else if (excecao && (k == "Fault Address" || k == "Opcode" || k == "Svc Id" || k == "Break Reason")) detalhe += ", " + k + " " + endereco(v, m);
    else if (k == "Thread Name" && thread.empty()) thread = v;
    else if (k == "PC" && pc.empty()) pc = endereco(v, m);
    else if (k == "LR" && lr.empty()) lr = endereco(v, m);
    else if (k.rfind("ReturnAddress[", 0) == 0 && pilha.size() < 10) pilha.push_back(endereco(v, m));
  }
  r.push_back("Motivo: " + (motivo.empty() ? std::string("não dito") : motivo) + detalhe + "; resultado " + (resultado.empty() ? "não dito" : resultado) + (thread.empty() ? "" : "; thread " + thread));
  r.push_back("PC: " + pc);
  r.push_back("LR: " + lr);
  for (size_t k = 0; k < pilha.size(); k++) r.push_back("pilha " + std::to_string(k) + ": " + pilha[k]);
  if (!m.ini) r.push_back("O log de antes não diz onde o rhemu.nro estava: os endereços ficam como o Atmosphère escreveu.");
  return r;
}

std::string achar(const std::string& pasta, int64_t desde, uint64_t programa) {
  std::error_code ec;
  std::string melhor;
  int64_t quando = desde;
  for (fs::directory_iterator i(pasta, ec), f; !ec && i != f; i.increment(ec)) {
    const std::string nome = i->path().filename().string();
    if (nome.size() < 32 || nome[11] != '_' || nome.substr(nome.size() - 4) != ".log") continue;
    char* fim = nullptr;
    const int64_t t = std::strtoll(nome.c_str(), &fim, 10);
    if (fim != nome.c_str() + 11) continue;
    const uint64_t p = std::strtoull(nome.c_str() + 12, &fim, 16);
    if ((programa && p != programa) || t < quando) continue;
    quando = t, melhor = juntar(pasta, nome);
  }
  return melhor;
}

std::vector<std::string> contar(const std::string& anterior, const std::string& pasta) {
  std::vector<std::string> r;
  std::string log, texto;
  struct stat st {};
  if (::stat(anterior.c_str(), &st) || !ler(anterior, log)) return r;
  Modulo m;
  if (!ler_modulo(log, m)) m = {};
  const std::string arq = achar(pasta, m.hora ? m.hora : static_cast<int64_t>(st.st_mtime) - 5, m.programa);
  std::vector<std::string> resumo;
  if (!arq.empty() && ler(arq, texto)) resumo = resumir(texto, m);
  if (!resumo.empty()) {
    r.push_back("Da última vez o RH-Emu caiu. O relatório do Atmosphère (" + arq + "):");
    for (auto& l : resumo) r.push_back("  " + l);
  } else if (m.ini && log.find("Saindo (rc ") == std::string::npos) {
    r.push_back("Da última vez o RH-Emu não fechou pelo caminho normal, e não há relatório do Atmosphère dessa hora em " + pasta + ".");
  } else {
    return r;
  }
  // As últimas linhas do log daquela vez: assim um log.txt só já conta a história.
  auto ls = linhas(log);
  while (!ls.empty() && aparado(ls.back()).empty()) ls.pop_back();
  for (size_t k = ls.size() > 5 ? ls.size() - 5 : 0; k < ls.size(); k++) r.push_back("  log de antes: " + aparado(ls[k]));
  return r;
}

}  // namespace rhemu::app::relatorio
