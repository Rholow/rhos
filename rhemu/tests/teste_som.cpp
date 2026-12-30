// RH-Emu — teste do caminho do som (Prompt S, D-535): do núcleo até o que as caixas de som recebem, com o próprio código do
// Switch (src/switch/som_audren.hpp) por cima de um audren de mentira (audren_falso.hpp) e um laço que imita o app.
//
// Uso: teste_som <pasta dos programas externos> [caso]
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "audren_falso.hpp"

#include "../src/app/medir_som.hpp"
#include "../src/app/ritmo.hpp"
#include "../src/app/rom_som.hpp"
#include "../src/app/som.hpp"
#include "../src/switch/som_audren.hpp"
#include "rhemu/core.hpp"

using namespace rhemu;
using namespace rhemu::app;

namespace {
int falhas = 0;

// As taxas dos nossos consoles, com os quadros por segundo de cada um.
struct Console { const char* nome; double taxa, fps; };
const Console kConsoles[] = {{"SNES 32040", 32040, 60.0988}, {"GBA e DS 32768", 32768, 59.7275}, {"PS1 44100", 44100, 59.826},
                             {"NES 48000", 48000, 60.0988}, {"MD 53267", 53267.04, 59.9227}, {"SNES europeu", 32040, 50.007}};

double sorte(int q) {  // de 0 a 1, sempre a mesma para o mesmo quadro
  uint32_t x = static_cast<uint32_t>(q) * 2654435761u;
  x ^= x >> 15, x *= 2246822519u, x ^= x >> 13;
  return (x % 1000) / 1000.0;
}

struct PlataformaSom final : Plataforma {
  AudioAudren som;
  std::vector<int16_t> mandado;   // tudo o que o app mandou
  bool continuar() override { return true; }
  uint32_t teclas() override { return 0; }
  void video_jogo(const Quadro&) override {}
  void apresentar(bool, const Tela&, bool) override {}
  void audio(const int16_t* a, size_t n) override { mandado.insert(mandado.end(), a, a + n * 2), som.enviar(a, n); }
  double ocupacao_audio() override { return som.ocupacao(); }
  unsigned faltas_audio() override { return som.faltas(); }
  std::string modo() override { return "teste"; }
  bool modo_applet() override { return false; }
  std::string memoria() override { return ""; }
};

void exigir(bool ok, const std::string& o_que) {
  if (!ok) std::printf("FALHOU: %s\n", o_que.c_str()), falhas++;
}

struct Resultado {
  double mediana = 0, pior = 0, distorcao = -200, fmin = 1e9, fmax = 0;
  int salto = 0;
  unsigned faltas = 0, emendas = 0, a_mais = 0;
  unsigned long long seca = 0;
  int buracos = 0;   // vezes que o serviço ficou sem som
  double omin = 0, omax = 0, amin = 1, amax = 1;   // ocupação da fila e ajuste da taxa
  bool inteiro = false;    // o que o app mandou saiu igual, amostra por amostra
  double atraso = 0;       // segundos de jogo a menos do que de tela
  uint64_t de = 0;
};

// O que acontece antes do quadro q, além de rodar o jogo.
enum Evento { Nada, Pausa, SemFoco, VoltarNoTempo };
struct Laco {
  double tela_hz = 60;
  std::function<double(int)> custo;                    // ms do núcleo em cada quadro do console
  bool pelo_som = true;                                // ritmo=som
  int vezes = 1;                                       // a velocidade escolhida
  std::function<Evento(int)> evento;
  int atraso_fio = 0;                                  // a cada tantos passos, a thread do som perde dois
  double tela_ms = 0;                                  // o que desenhar e trocar a imagem leva, além do vsync
  double segundos = 14, medir_de = 4;
  double freq = 1000;
};

AudioAudren* fio_som = nullptr;
int fio_passo = 0, fio_atraso = 0;

// O laço do app (App::quadro_jogo): os mesmos SaidaApp e Ritmo, a tela com vsync e a thread do som a cada 5 ms do serviço.
// fonte(b, n) = o som de um quadro do console. No núcleo de verdade ela escolhe o n; no de mentira, vem pronto.
using Fonte = std::function<void(std::vector<int16_t>&, int)>;
// O que o Reamostrador fez em cada quadro, para a conta exata: quanto entrou e o passo no começo e no fim.
struct Trecho { size_t n; double de, ate; };
struct Gravado { std::vector<int16_t> entrou, mandado; std::vector<Trecho> trechos; double corte = 0; };

Resultado caminho(const Console& c, const Laco& l, const Fonte& fonte, Gravado* g = nullptr) {
  AudrenFalso& a = AudrenFalso::um();
  a.zerar();
  PlataformaSom p;
  p.som.com_fio = true;
  p.som.iniciar();
  fio_som = &p.som, fio_passo = 0, fio_atraso = l.atraso_fio;
  a.acordar = [] {
    if (fio_atraso && ++fio_passo % fio_atraso < 2) return;
    fio_som->passo();
  };
  SaidaApp s(p);
  Ritmo ritmo;
  ritmo.pelo_som(l.pelo_som);
  s.configurar(c.taxa, Ritmo::base(c.fps));
  const double t0 = 0.0012, quadro = 1 / l.tela_hz;
  double t = t0, antes = t0 - quadro, resto = 0, andou = 1, jogo = 0;
  std::vector<int16_t> b;
  int rodados = 0;
  Resultado r;
  bool mediu = false;
  // A troca de imagens de video_deko.cpp, com 3 imagens: o quadro que acabou entra na fila da tela e o seguinte começa logo,
  // desde que haja imagem livre (a do antepenúltimo volta quando o seguinte a ela aparece).
  double na_tela[3] = {t0 - 3 * quadro, t0 - 2 * quadro, t0 - quadro};
  const auto vsync = [&](double fim) {
    const double p = std::max(fim, na_tela[1]);
    const double v = std::max(t0 + (std::floor((p - t0) / quadro + 1e-9) + 1) * quadro, na_tela[2] + quadro);
    na_tela[0] = na_tela[1], na_tela[1] = na_tela[2], na_tela[2] = v;
    t = p;
    a.avancar_ate(t);
  };
  for (int q = 0; t < l.segundos; q++) {
    if (!mediu && t >= l.medir_de) p.som.medida(true), s.ajuste_usado(), mediu = true, r.atraso = t - jogo;
    const Evento ev = l.evento ? l.evento(q) : Nada;
    if (ev == Pausa || ev == SemFoco) {
      s.parar();
      for (int i = 0; i < 40; i++) {
        if (ev == Pausa) s.silencio();                 // sem o foco o app não faz nada: só a thread do som anda
        vsync(t + 0.001);
      }
      if (ev == SemFoco) s.recomecar();
      antes = t - quadro, jogo += 41 * quadro;
    } else if (ev == VoltarNoTempo) {
      s.recomecar();
    }
    const bool atrasou = s.quadro(t - antes, andou, ritmo.divida(c.fps), l.vezes == 1 && ritmo.pode());
    if (std::getenv("TR")) std::printf("T %d t %.3f dt %.1f oc %.0f vel %.3f est %.3f l %d f %u e %u\n", q, t, (t-antes)*1000, p.som.ocupacao()*6144-3072, s.ajuste().velocidade(), s.ajuste().esticar(), s.ajuste().lento(), p.som.medida(false).faltas, p.som.medida(false).emendas);
    antes = t;
    const int n = ritmo.quadros(c.fps, l.vezes, atrasou);
    double fim = t;
    for (int k = 0; k < n; k++) {
      resto += c.taxa / c.fps;
      const int m = static_cast<int>(resto);
      resto -= m;
      fonte(b, m);
      const double ms = l.custo(rodados++);
      fim += ms / 1000;
      ritmo.custou(ms);
      a.avancar_ate(fim);
      const double de = s.reamostrador().passo();
      s.audio(b.data(), b.size() / 2);
      if (g) g->entrou.insert(g->entrou.end(), b.begin(), b.end()), g->trechos.push_back({b.size() / 2, de, s.reamostrador().passo()});
    }
    andou = Ritmo::andou(c.fps, n) / l.vezes;
    jogo += andou / 60;
    if (l.vezes > 1) s.velocidade(l.vezes, l.vezes);
    vsync(fim + l.tela_ms / 1000);
  }
  r.atraso = t - jogo - r.atraso;
  r.de = static_cast<uint64_t>(l.medir_de * 48000);
  r.salto = medir::maior_salto(a.saiu, 4800);
  const auto m = p.som.medida(false);
  r.faltas = m.faltas, r.emendas = m.emendas, r.seca = a.seca_amostras, r.omin = m.min, r.omax = m.max;
  std::tie(r.amin, r.amax) = s.ajuste_usado();
  r.a_mais = ritmo.a_mais();
  for (size_t i = 1; i < a.seco.size(); i++) r.buracos += a.seco[i] && !a.seco[i - 1];
  // Depois da subida da fila (256 amostras), a primeira diferença entre o mandado e o que saiu.
  {
    size_t i = 0;
    while (i < a.saiu.size() && !a.saiu[i]) i++;
    size_t j = 0;
    while (j < p.mandado.size() && !p.mandado[j]) j++;
    // A subida da fila cobre a do app: procura o encaixe pelo miolo.
    const size_t miolo = i + 4000 - i % 2;
    for (size_t d = 0; d < 4000 && !r.inteiro; d += 2)
      if (const size_t k = (j & ~size_t(1)) + 4000 - 2000 + d; k + 2000 < p.mandado.size() && miolo + 2000 < a.saiu.size())
        r.inteiro = std::equal(a.saiu.begin() + static_cast<long>(miolo), a.saiu.end() - static_cast<long>(std::min<size_t>(a.saiu.size() - miolo - 2000, a.saiu.size() - miolo > p.mandado.size() - k ? a.saiu.size() - miolo - (p.mandado.size() - k) : 0)),
                               p.mandado.begin() + static_cast<long>(k));
  }
  if (g) g->mandado = p.mandado, g->corte = s.reamostrador().corte();
  if (a.erros) std::printf("FALHOU: %d uso(s) errado(s) do audren\n", a.erros), falhas++;
  p.som.encerrar();
  a.acordar = nullptr;
  return r;
}

// Um seno pelo caminho inteiro: quanto do que saiu é o seno (que pode andar devagar) e quanto é ruído.
Resultado seno(const Console& c, const Laco& l) {
  uint64_t pos = 0;
  Resultado r = caminho(c, l, [&](std::vector<int16_t>& b, int n) {
    b.resize(static_cast<size_t>(n) * 2);
    for (size_t i = 0; i < b.size(); i += 2, pos++)
      b[i] = b[i + 1] = static_cast<int16_t>(std::lrint(29000 * std::sin(2 * medir::kPi * l.freq * static_cast<double>(pos) / c.taxa)));
  });
  const AudrenFalso& a = AudrenFalso::um();
  double na_tela = l.freq * l.vezes * (Ritmo::diferente(c.fps) ? l.tela_hz / 60 : l.tela_hz / c.fps);
  if (r.amax < 0.97) na_tela = l.freq * (r.amin + r.amax) / 2;   // o jogo não acompanha: o som esticado
  std::vector<double> sr;
  constexpr size_t kJanela = 4096;
  for (size_t i = r.de; i + kJanela <= a.saiu.size() / 2; i += kJanela * 2) {
    const medir::Seno m = medir::seno(&a.saiu[i * 2], kJanela, 2, na_tela);
    sr.push_back(m.sinal_ruido);
    r.distorcao = std::max(r.distorcao, m.distorcao);
    r.fmin = std::min(r.fmin, m.freq), r.fmax = std::max(r.fmax, m.freq);
  }
  std::sort(sr.begin(), sr.end());
  r.mediana = sr[sr.size() / 2], r.pior = sr[0];
  return r;
}

void mostrar(const char* nome, const Resultado& r) {
  std::printf("  %-16s sinal/ruído %5.1f dB (pior %5.1f), distorção %6.1f dB, tom %.2f-%.2f Hz, salto %5d; faltas %u, buracos %d, emendas %u; "
              "fila %.0f-%.0f%%, taxa %.4f-%.4f, quadros a mais %u, atraso %.0f ms\n",
              nome, r.mediana, r.pior, r.distorcao, r.fmin, r.fmax, r.salto, r.faltas, r.buracos, r.emendas, r.omin * 100, r.omax * 100,
              r.amin, r.amax, r.a_mais, r.atraso * 1000);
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

// O que o app mandou contra a conta exata em double, com o passo que o Reamostrador usou em cada amostra.
medir::Erro contra_a_conta(const Gravado& g, size_t de, size_t quantas) {
  std::vector<double> pos;
  double p = 0;
  size_t tem = Reamostrador::Coeficientes - 1;
  for (const Trecho& t : g.trechos) {
    tem += t.n;
    double passo = t.de;
    const double degrau = (t.ate - t.de) / std::max(1.0, static_cast<double>(t.n) / ((t.de + t.ate) / 2));
    while (static_cast<size_t>(p) + Reamostrador::Coeficientes <= tem) {
      pos.push_back(p), p += passo, passo += degrau;
      if ((degrau > 0 && passo > t.ate) || (degrau < 0 && passo < t.ate)) passo = t.ate;
    }
  }
  pos.resize(std::min(pos.size(), g.mandado.size() / 2));
  const size_t fim = std::min(pos.size(), de + quantas);
  const std::vector<double> onde(pos.begin() + static_cast<long>(std::min(de, fim)), pos.begin() + static_cast<long>(fim));
  const std::vector<int16_t> saiu(g.mandado.begin() + static_cast<long>(std::min(de, fim)) * 2, g.mandado.begin() + static_cast<long>(fim) * 2);
  return medir::comparar(saiu, medir::referencia(g.entrou, onde, Reamostrador::Coeficientes, Reamostrador::BetaKaiser, g.corte));
}

// Os programas de verdade e a varredura pelo caminho inteiro.
void programas(const std::string& pasta) {
  std::printf("Som de verdade pelo caminho inteiro (tela a 60 Hz), contra a conta exata em double:\n");
  Laco l;
  l.custo = [](int q) { return 3 + 2 * sorte(q); };
  l.segundos = 9;
  const auto medir_um = [&](const char* nome, const Console& c, const Fonte& f, double de_s) {
    Gravado g;
    const Resultado r = caminho(c, l, f, &g);
    const medir::Erro x = contra_a_conta(g, static_cast<size_t>(de_s * 48000), 48000 * 2);
    double pot = 0;
    for (const int16_t v : g.entrou) pot += v * static_cast<double>(v);
    const double vol = std::sqrt(pot / static_cast<double>(g.entrou.size()));
    std::printf("  %-26s %.1f Hz, volume médio %6.1f: ruído a %.1f dB do fundo de escala, sinal/ruído %.1f dB; %s; faltas %u, buracos %d, emendas %u\n",
                nome, c.taxa, vol, x.fundo, x.sinal, r.inteiro ? "saiu igual ao mandado" : "SAIU DIFERENTE DO MANDADO", r.faltas, r.buracos, r.emendas);
    exigir(x.fundo < -90 && r.inteiro && !r.faltas && !r.buracos && !r.emendas && vol > 50, nome);
  };
  for (const Console& c : kConsoles) {
    const double ate = std::min(20000.0, c.taxa * 0.4);
    uint64_t pos = 0;
    medir_um((std::string("varredura, ") + c.nome).c_str(), c, [&](std::vector<int16_t>& b, int n) {
      b.resize(static_cast<size_t>(n) * 2);
      for (size_t i = 0; i < b.size(); i += 2, pos++) {
        const double t = std::fmod(static_cast<double>(pos) / c.taxa, 2.0);   // de 20 Hz ao alto em 2 s
        b[i] = b[i + 1] = static_cast<int16_t>(std::lrint(29000 * std::sin(2 * medir::kPi * 20 * 2 / std::log(ate / 20) * (std::pow(ate / 20, t / 2) - 1))));
      }
    }, 4);
  }
  const std::string nes = "som.nes";
  const auto rom = rom_som_nes();
  std::ofstream(nes, std::ios::binary).write(reinterpret_cast<const char*>(rom.data()), static_cast<std::streamsize>(rom.size()));
  const std::pair<const char*, std::string> jogos[] = {
      {"nes", nes}, {"snes", pasta + "/snes/SPC700/Axel-F/Axel-F.sfc"}, {"gba", pasta + "/gba/ucity-advance.gba"}};
  for (const auto& [nucleo, jogo] : jogos) {
    std::string e;
    auto n = abrir_nucleo(nucleo, Pastas(), e);
    if (n && std::string(nucleo) == "snes") n->definir_opcao("som_nativo", "1");
    if (!n || !n->carregar_jogo(jogo, e)) {
      std::printf("FALHOU: %s: %s\n", jogo.c_str(), e.c_str()), falhas++;
      continue;
    }
    Gravador s;
    for (int q = 0; q < 240; q++) n->rodar_quadro(s);
    medir_um(nucleo, {nucleo, n->av().taxa_audio, n->av().fps}, [&](std::vector<int16_t>& b, int) {
      s.s.clear();
      n->rodar_quadro(s);
      b = s.s;
    }, 3);
  }
}
}  // namespace

int main(int argc, char** argv) {
  const std::string pasta = argc > 1 ? argv[1] : "tests/externos";
  // Sem o 2º argumento, tudo. O ctest divide em "fontes" (o reamostrador e os programas de verdade) e "caminho" (os casos
  // com o seno), que rodam ao mesmo tempo; um número roda só aquele caso, para medir.
  const std::string parte = argc > 2 ? argv[2] : "";
  const int so = parte.empty() || parte == "fontes" || parte == "caminho" ? -1 : std::atoi(parte.c_str());
  if (parte.empty() || parte == "fontes") reamostrador(), programas(pasta);
  const auto leve = [](int q) { return 2 + 1.5 * sorte(q); };
  const auto medio = [](int q) { return 6 + 6 * sorte(q); };
  const auto tranco = [](int q) { return q % 97 == 50 ? 20 + 20 * sorte(q) : 4 + 3 * sorte(q); };
  // Metas do Prompt S. "ruido" = a pior janela de um seno tem de passar disto, em dB; "faltas" = quantas cabem (cada uma é uma
  // descida e uma subida suaves); o som nunca pula mais do que o próprio seno pularia.
  struct Caso { const char* nome; double ruido; unsigned faltas; Laco l; };
  Caso casos[] = {{"tela a 60 Hz, núcleo leve (2 a 3,5 ms)", 90, 0, {}},
                  {"tela a 59,94 Hz (TV), núcleo médio (6 a 12 ms)", 90, 0, {}},
                  {"thread do som perde 2 de cada 37 passos", 90, 0, {}},
                  {"a 2x", 85, 0, {}},
                  {"pausa, sem foco, foto e voltar no tempo", -1, 0, {}},
                  {"ritmo=som, um quadro lento (20 a 40 ms) a cada 97", 75, 0, {}},
                  {"ritmo=tela, um quadro lento a cada 97", 75, 0, {}},
                  {"no limite: todo quadro leva 14 a 19 ms", 80, 0, {}},
                  {"jogo pesado: todo quadro leva 18 a 21 ms", 45, 0, {}},
                  {"pesado (19 a 23 ms) em 3 de cada 6 segundos", -1, 1, {}},
                  {"ritmo=som, um tranco de 90 ms a cada 97 quadros", -1, 9, {}},
                  {"ritmo=som, a tela demora: 24 ms por quadro da tela", 60, 0, {}},
                  {"ritmo=tela, a tela demora", 40, 1, {}}};
  const auto l = [&](int i) -> Laco& { return casos[i].l; };
  l(0).custo = l(2).custo = l(3).custo = leve;
  l(1).custo = medio, l(1).tela_hz = 59.94;
  l(2).atraso_fio = 37;
  l(3).vezes = 2;
  l(4).custo = [&](int q) { return leve(q) + (q % 60 == 59 ? 7 : 0); };   // a foto do voltar no tempo, uma por segundo
  l(4).evento = [](int q) { return q % 200 == 199 ? Pausa : q % 200 == 99 ? SemFoco : q % 200 == 49 ? VoltarNoTempo : Nada; };
  l(5).custo = l(6).custo = tranco;
  l(7).custo = [](int q) { return 14 + 5 * sorte(q); };
  l(8).custo = [](int q) { return 18 + 3 * sorte(q); };
  l(9).custo = [](int q) { return q / 180 % 2 ? 19 + 4 * sorte(q) : 7 + 3 * sorte(q); };
  l(10).custo = [](int q) { return q % 97 == 50 ? 90 : 4 + 3 * sorte(q); };
  l(11).custo = l(12).custo = leve, l(11).tela_ms = l(12).tela_ms = 21;
  l(6).pelo_som = l(12).pelo_som = false;
  for (const Caso& k : casos) {
    if (parte == "fontes" || (so >= 0 && &k != &casos[so])) continue;
    std::printf("Caminho inteiro, %s:\n", k.nome);
    for (const Console& c : kConsoles) {
      if (&k >= &casos[2] && &c != &kConsoles[0] && &c != &kConsoles[5]) continue;   // depois dos primeiros, a taxa não muda nada
      const Resultado r = seno(c, k.l);
      mostrar(c.nome, r);
      const double pulo = 29000 * 2 * std::sin(medir::kPi * k.l.freq * k.l.vezes * 1.03 / 48000) + 29000.0 / FilaSom::kRampa + 2;
      const std::string onde = std::string(k.nome) + ", " + c.nome + ": ";
      exigir(k.ruido < 0 || r.pior >= k.ruido, onde + "sinal/ruído abaixo de " + std::to_string(static_cast<int>(k.ruido)) + " dB");
      exigir(r.faltas <= k.faltas && !r.buracos && !r.emendas, onde + "faltas, buracos ou emendas");
      exigir(r.salto <= pulo, onde + "um estalo (salto maior que o do som)");
      exigir(k.ruido < 90 || r.inteiro, onde + "o que saiu não é o que o app mandou");
    }
  }
  std::printf("teste do som: %s\n", falhas ? "FALHOU" : "ok");
  return falhas ? 1 : 0;
}
