// RH-Emu — teste do caminho do som (Prompt S, D-535): do núcleo até o que as caixas de som recebem, com o próprio código do
// Switch (src/switch/som_audren.hpp) por cima de um audren de mentira (audren_falso.hpp) e um laço que imita o app.
//
// Uso: teste_som <pasta dos programas externos> [medir]
//   medir: só mostra os números (não falha).
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "audren_falso.hpp"

#include "../src/app/som.hpp"
#include "../src/switch/som_audren.hpp"
#include "medir_som.hpp"
#include "rhemu/core.hpp"

using namespace rhemu;
using namespace rhemu::app;

namespace {
int falhas = 0;

// As taxas dos nossos consoles, com os quadros por segundo de cada um.
struct Console { const char* nome; double taxa, fps; };
const Console kConsoles[] = {{"SNES 32040", 32040, 60.0988}, {"GBA e DS 32768", 32768, 59.7275}, {"PS1 44100", 44100, 59.826},
                             {"NES 48000", 48000, 60.0988}, {"MD 53267", 53267.04, 59.9227}};

double sorte(int q) {  // de 0 a 1, sempre a mesma para o mesmo quadro
  uint32_t x = static_cast<uint32_t>(q) * 2654435761u;
  x ^= x >> 15, x *= 2246822519u, x ^= x >> 13;
  return (x % 1000) / 1000.0;
}

struct PlataformaSom final : Plataforma {
  AudioAudren som;
  bool continuar() override { return true; }
  uint32_t teclas() override { return 0; }
  void video_jogo(const Quadro&) override {}
  void apresentar(bool, const Tela&, bool) override {}
  void audio(const int16_t* a, size_t n) override { som.enviar(a, n); }
  double ocupacao_audio() override { return som.ocupacao(); }
  unsigned faltas_audio() override { return som.faltas(); }
  std::string modo() override { return "teste"; }
  bool modo_applet() override { return false; }
  std::string memoria() override { return ""; }
};

struct Resultado {
  double mediana = 0, pior = 0, distorcao = -200, fmin = 1e9, fmax = 0;
  int salto = 0;
  unsigned faltas = 0;
  unsigned long long emendas = 0, seca = 0;
  int buracos = 0;   // vezes que o serviço ficou sem som
};

// O laço do app: um quadro do console por quadro da tela; custo(q) = quanto o núcleo levou, em ms.
Resultado caminho(const Console& c, double tela_hz, const std::function<double(int)>& custo, double freq = 1000, double segundos = 14) {
  AudrenFalso& a = AudrenFalso::um();
  a.zerar();
  PlataformaSom p;
  p.som.iniciar();
  SaidaApp s(p);
  s.configurar(c.taxa);
  const double t0 = 0.0012, quadro = 1 / tela_hz;
  double t = t0, resto = 0;
  uint64_t pos = 0;
  std::vector<int16_t> b;
  for (int q = 0; t < segundos; q++) {
    resto += c.taxa / c.fps;
    const int n = static_cast<int>(resto);
    resto -= n;
    b.resize(static_cast<size_t>(n) * 2);
    for (int i = 0; i < n; i++, pos++)
      b[static_cast<size_t>(i) * 2] = b[static_cast<size_t>(i) * 2 + 1] =
          static_cast<int16_t>(std::lrint(29000 * std::sin(2 * medir::kPi * freq * static_cast<double>(pos) / c.taxa)));
    const double fim = t + custo(q) / 1000;
    a.avancar_ate(fim);
    s.audio(b.data(), static_cast<size_t>(n));
    t = t0 + (std::floor((fim - t0) / quadro) + 1) * quadro;   // o vsync seguinte
    a.avancar_ate(t);
  }
  Resultado r;
  const double na_tela = freq * tela_hz / c.fps;   // o console anda no passo da tela
  std::vector<double> sr;
  constexpr size_t kJanela = 4096;
  const size_t n = a.saiu.size() / 2, de = 48000 * 4;
  for (size_t i = de; i + kJanela <= n; i += kJanela * 2) {
    const medir::Seno m = medir::seno(&a.saiu[i * 2], kJanela, 2, na_tela);
    sr.push_back(m.sinal_ruido);
    r.distorcao = std::max(r.distorcao, m.distorcao);
    r.fmin = std::min(r.fmin, m.freq), r.fmax = std::max(r.fmax, m.freq);
  }
  std::sort(sr.begin(), sr.end());
  r.mediana = sr[sr.size() / 2], r.pior = sr[0];
  r.salto = medir::maior_salto(a.saiu, de);
  r.faltas = p.som.faltas(), r.emendas = p.som.descartadas(), r.seca = a.seca_amostras;
  for (size_t i = 1; i < a.seco.size(); i++) r.buracos += a.seco[i] && !a.seco[i - 1];
  if (a.erros) std::printf("FALHOU: %d uso(s) errado(s) do audren\n", a.erros), falhas++;
  p.som.encerrar();
  return r;
}

void mostrar(const char* nome, const Resultado& r) {
  std::printf("  %-16s sinal/ruído %6.1f dB (pior %6.1f), distorção %6.1f dB, tom de %.1f a %.1f Hz, maior salto %5d (do seno: 3796), "
              "faltas contadas %u, buracos %d (%llu amostras de zero), amostras tiradas %llu\n",
              nome, r.mediana, r.pior, r.distorcao, r.fmin, r.fmax, r.salto, r.faltas, r.buracos, r.seca, r.emendas);
}

struct Gravador final : Saida {
  std::vector<int16_t> s;
  void video(const Quadro&) override {}
  void audio(const int16_t* a, size_t n) override { s.insert(s.end(), a, a + n * 2); }
};

// O Reamostrador sozinho, com a taxa parada: senos e a varredura contra a conta exata.
void reamostrador() {
  std::printf("Reamostrador com a taxa parada, contra a conta exata:\n");
  for (const Console& c : kConsoles) {
    const double passo = c.taxa / 48000, ate = std::min(20000.0, c.taxa * 0.4);
    const auto erro = [&](const std::function<double(double)>& f) {
      std::vector<int16_t> x, y;
      for (int i = 0; i < static_cast<int>(c.taxa * 3); i++) x.push_back(static_cast<int16_t>(std::lrint(f(i / c.taxa)))), x.push_back(x.back());
      Reamostrador r;
      r.configurar(c.taxa, 48000);
      for (size_t i = 0; i < x.size() / 2; i += 700) r.processar(&x[i * 2], std::min<size_t>(700, x.size() / 2 - i), y);
      std::vector<double> ref(y.size());
      for (size_t i = 0; i < y.size() / 2; i++)
        ref[i * 2] = ref[i * 2 + 1] = f((static_cast<double>(i) * passo - Reamostrador::Coeficientes / 2) / c.taxa);
      return medir::comparar(y, ref, 4800).sinal;
    };
    std::printf("  %-16s", c.nome);
    for (const double f : {100.0, 1000.0, 5000.0, ate}) std::printf(" %5.0f Hz %5.1f dB,", f, erro([f](double t) { return 29000 * std::sin(2 * medir::kPi * f * t); }));
    std::printf(" varredura 20-%.0f Hz %5.1f dB\n", ate, erro([ate](double t) {
                  return t < 0 ? 0 : 29000 * std::sin(2 * medir::kPi * 20 * 3 / std::log(ate / 20) * (std::pow(ate / 20, t / 3) - 1));
                }));
  }
}

// O som de programas livres de verdade: o Reamostrador contra o mesmo filtro em double.
void programas(const std::string& pasta) {
  std::printf("Som dos programas livres, reamostrado contra o mesmo filtro em double:\n");
  for (const auto& [nucleo, jogo] : {std::pair{"nes", "240pee.nes"}, std::pair{"snes", "snes/SPC700/Axel-F/Axel-F.sfc"}, std::pair{"gba", "gba/ucity-advance.gba"}}) {
    std::string e;
    auto n = abrir_nucleo(nucleo, Pastas(), e);
    if (!n || !n->carregar_jogo(pasta + "/" + jogo, e)) {
      std::printf("  %s: %s (pulado)\n", jogo, e.c_str());
      continue;
    }
    Gravador g;
    for (int q = 0; q < 600; q++) n->rodar_quadro(g);
    g.s.erase(g.s.begin(), g.s.begin() + static_cast<long>(g.s.size() / 2 / 2 * 2));
    double pot = 0;
    for (int16_t v : g.s) pot += v * static_cast<double>(v);
    const double taxa = n->av().taxa_audio;
    Reamostrador r;
    r.configurar(taxa, 48000);
    std::vector<int16_t> y;
    r.processar(g.s.data(), g.s.size() / 2, y);
    const medir::Erro x = medir::comparar(y, medir::referencia(g.s, taxa / 48000, Reamostrador::Coeficientes, Reamostrador::BetaKaiser, r.corte()));
    std::printf("  %-30s %.0f Hz, volume médio %6.1f: ruído a %.1f dB do fundo de escala, sinal/ruído %.1f dB\n", jogo, taxa,
                std::sqrt(pot / static_cast<double>(g.s.size())), x.fundo, x.sinal);
  }
}
}  // namespace

int main(int argc, char** argv) {
  const std::string pasta = argc > 1 ? argv[1] : "tests/externos";
  reamostrador();
  programas(pasta);
  const std::pair<const char*, std::function<double(int)>> tempos[] = {
      {"quadros normais, núcleo leve (2 a 3,5 ms)", [](int q) { return 2 + 1.5 * sorte(q); }},
      {"quadros normais, núcleo médio (6 a 12 ms)", [](int q) { return 6 + 6 * sorte(q); }},
      {"um quadro lento (20 a 40 ms) a cada 97", [](int q) { return q % 97 == 50 ? 20 + 20 * sorte(q) : 4 + 3 * sorte(q); }}};
  for (const auto& [nome, custo] : tempos) {
    std::printf("Caminho inteiro, tela a 60 Hz, %s:\n", nome);
    for (const Console& c : kConsoles) mostrar(c.nome, caminho(c, 60, custo));
  }
  std::printf("Caminho inteiro, jogo europeu (50 quadros por segundo):\n");
  mostrar("SNES europeu", caminho({"", 32040, 50.007}, 60, tempos[0].second));
  std::printf("teste do som: %s\n", falhas ? "FALHOU" : "ok (só medida)");
  return falhas ? 1 : 0;
}
