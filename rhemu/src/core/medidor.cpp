// RH-Emu — medidor por quadro e regras de nome de thread.
#include "rhemu/medidor.hpp"

#include <algorithm>
#include <cctype>
#include <cinttypes>
#include <cstdio>
#include <sstream>

namespace rhemu {

void Medidor::definir_partes(const std::vector<std::string>& partes) {
  partes_ = partes;
  partes_.push_back("outros");
  partes_.push_back("frontend");
  linhas_.clear();
  aberto_ = false;
}

int Medidor::indice(const std::string& parte) const {
  for (size_t i = 0; i < partes_.size(); i++)
    if (partes_[i] == parte) return static_cast<int>(i);
  return -1;
}

void Medidor::comecar_quadro() {
  atual_.assign(partes_.size(), 0.0);
  inicio_ = std::chrono::steady_clock::now();
  aberto_ = true;
}

void Medidor::somar(int parte, double ms) {
  if (!aberto_ || parte < 0 || parte >= static_cast<int>(atual_.size())) return;
  atual_[parte] += ms;
}

void Medidor::somar(const std::string& parte, double ms) { somar(indice(parte), ms); }

void Medidor::fechar_quadro(uint64_t hash_quadro) {
  if (!aberto_) return;
  auto fim = std::chrono::steady_clock::now();
  double parede = std::chrono::duration<double, std::milli>(fim - inicio_).count();
  linhas_.push_back({parede, atual_, hash_quadro});
  aberto_ = false;
}

double Medidor::soma(int parte) const {
  double s = 0;
  for (auto& l : linhas_)
    if (parte >= 0 && parte < static_cast<int>(l.ms.size())) s += l.ms[parte];
  return s;
}

double Medidor::parede_total_ms() const {
  double s = 0;
  for (auto& l : linhas_) s += l.parede_ms;
  return s;
}

Medidor::Trecho::~Trecho() {
  if (!m_) return;
  auto fim = std::chrono::steady_clock::now();
  m_->somar(parte_, std::chrono::duration<double, std::milli>(fim - t0_).count());
}

bool Medidor::gravar_csv(const std::string& caminho, std::string& erro) const {
  FILE* f = std::fopen(caminho.c_str(), "wb");
  if (!f) {
    erro = "não consegui criar " + caminho;
    return false;
  }
  std::fprintf(f, "quadro,quadro_ms");
  for (auto& p : partes_) std::fprintf(f, ",%s_ms", p.c_str());
  std::fprintf(f, ",hash\n");
  for (size_t i = 0; i < linhas_.size(); i++) {
    auto& l = linhas_[i];
    std::fprintf(f, "%zu,%.3f", i, l.parede_ms);
    for (double v : l.ms) std::fprintf(f, ",%.3f", v);
    std::fprintf(f, ",%016" PRIx64 "\n", l.hash);
  }
  bool ok = std::fclose(f) == 0;
  if (!ok) erro = "erro ao gravar " + caminho;
  return ok;
}

namespace {
struct Estat {
  double media = 0, mediana = 0, p99 = 0, pior = 0;
};
Estat estatistica(std::vector<double> v) {
  Estat e;
  if (v.empty()) return e;
  double s = 0;
  for (double x : v) s += x;
  e.media = s / v.size();
  std::sort(v.begin(), v.end());
  e.mediana = v[v.size() / 2];
  e.p99 = v[std::min(v.size() - 1, (v.size() * 99) / 100)];
  e.pior = v.back();
  return e;
}
}  // namespace

std::string Medidor::resumo() const {
  std::ostringstream o;
  char buf[256];
  o << "Quadros medidos: " << linhas_.size() << "\n";
  if (linhas_.empty()) return o.str();
  double parede = parede_total_ms();
  std::snprintf(buf, sizeof buf, "Tempo total: %.1f s (%.1f quadros/s sem limite)\n", parede / 1000.0,
                linhas_.size() / (parede / 1000.0));
  o << buf;
  o << "\nms por quadro      média   mediana       p99      pior   % do quadro\n";
  auto linha = [&](const std::string& nome, std::vector<double> v, double total) {
    Estat e = estatistica(std::move(v));
    double soma = e.media * linhas_.size();
    std::snprintf(buf, sizeof buf, "%-12s %10.3f %9.3f %9.3f %9.3f   %9.1f%%\n", nome.c_str(), e.media,
                  e.mediana, e.p99, e.pior, parede > 0 ? 100.0 * soma / total : 0.0);
    o << buf;
  };
  std::vector<double> v;
  for (auto& l : linhas_) v.push_back(l.parede_ms);
  linha("quadro", v, parede);
  for (size_t p = 0; p < partes_.size(); p++) {
    v.clear();
    for (auto& l : linhas_) v.push_back(l.ms[p]);
    linha(partes_[p], v, parede);
  }
  o << "(Tempo de CPU por parte. Partes em threads diferentes rodam juntas, então a soma pode\n"
       " passar de 100% do quadro.)\n";
  for (auto& n : notas_) o << "\n" << n;
  return o.str();
}

// ---- regras de nome de thread ----

bool casa_padrao(const std::string& padrao, const std::string& nome) {
  // Glob simples com '*' (qualquer sequência), sem diferença de maiúsculas.
  size_t p = 0, n = 0, estrela = std::string::npos, volta = 0;
  auto igual = [](char a, char b) {
    return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
  };
  while (n < nome.size()) {
    if (p < padrao.size() && padrao[p] == '*') {
      estrela = p++;
      volta = n;
    } else if (p < padrao.size() && igual(padrao[p], nome[n])) {
      p++;
      n++;
    } else if (estrela != std::string::npos) {
      p = estrela + 1;
      n = ++volta;
    } else {
      return false;
    }
  }
  while (p < padrao.size() && padrao[p] == '*') p++;
  return p == padrao.size();
}

static std::string aparar(const std::string& s) {
  size_t a = s.find_first_not_of(" \t\r\n");
  if (a == std::string::npos) return {};
  size_t b = s.find_last_not_of(" \t\r\n");
  return s.substr(a, b - a + 1);
}

bool ler_regras(const std::string& texto, std::vector<RegraThread>& regras, std::string& erro) {
  std::istringstream in(texto);
  std::string linha;
  int num = 0;
  while (std::getline(in, linha)) {
    num++;
    auto c = linha.find('#');
    if (c != std::string::npos) linha.resize(c);
    linha = aparar(linha);
    if (linha.empty()) continue;
    auto eq = linha.find('=');
    if (eq == std::string::npos) {
      erro = "linha " + std::to_string(num) + ": falta '=' (formato: PARTE = padrão, padrão)";
      return false;
    }
    std::string parte = aparar(linha.substr(0, eq));
    std::string resto = linha.substr(eq + 1);
    if (parte.empty() || parte == "outros" || parte == "frontend") {
      erro = "linha " + std::to_string(num) + ": nome de parte inválido";
      return false;
    }
    std::istringstream ps(resto);
    std::string pad;
    bool algum = false;
    while (std::getline(ps, pad, ',')) {
      pad = aparar(pad);
      if (pad.empty()) continue;
      regras.push_back({parte, pad});
      algum = true;
    }
    if (!algum) regras.push_back({parte, ""});  // parte sem thread (ex.: medida só pelo front-end)
  }
  return true;
}

std::vector<RegraThread> regras_de_fabrica(const std::string& nome_nucleo) {
  std::string n = nome_nucleo;
  for (auto& ch : n) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  std::vector<RegraThread> r;
  std::string erro;
  if (n.find("pcsx2") != std::string::npos || n.find("lrps2") != std::string::npos ||
      n.find("ps2") != std::string::npos || n.find("armsx2") != std::string::npos) {
    // LRPS2 (libretro/ps2) com o patch patches/lrps2/0001: a thread da CPU chama-se "EE" (EE + IOP +
    // VU0, e o SPU2 mistura o som nela), "MTVU" é o VU1 e "GS-SW" são as threads do GS em software.
    // O GS em si roda na thread que chama retro_run (@principal). Nomes do PCSX2 de mesa também.
    ler_regras(
        "EE    = EE*, CPU Thread*, EE Core*\n"
        "VU1   = MTVU*, VU1*, Vector Unit*\n"
        "GS    = GS*, MTGS*, SW Thread*, @principal\n"
        "audio = SPU*, Audio*, Cubeb*, SDL Audio*\n",
        r, erro);
  } else {
    ler_regras(
        "nucleo = @principal\n"
        "audio  = Audio*, SPU*, APU*\n",
        r, erro);
  }
  return r;
}

std::vector<std::string> partes_das_regras(const std::vector<RegraThread>& regras) {
  std::vector<std::string> partes;
  for (auto& r : regras)
    if (std::find(partes.begin(), partes.end(), r.parte) == partes.end()) partes.push_back(r.parte);
  return partes;
}

}  // namespace rhemu
