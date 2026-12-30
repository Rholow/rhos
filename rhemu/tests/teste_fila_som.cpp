// RH-Emu — teste da fila de som (D-179, refeita no Prompt S, D-536): cheia tira só o excesso, com a emenda sem pulo; seca
// desce até zero e o som novo sobe do zero; o aperto usa o que houver antes de descer.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../src/app/fila_som.hpp"

using rhemu::app::FilaSom;

static int falhas = 0;
#define CONFERE(c) do { if (!(c)) std::printf("FALHOU linha %d: %s\n", __LINE__, #c), falhas++; } while (0)

namespace {
constexpr int B = 480;

// O serviço de som, de mentira: até 4 blocos na mão, toca 240 amostras por passo de 5 ms.
struct Servico {
  std::vector<int16_t> tem, tocado;
  int secas = 0;
  std::vector<int> blocos;
  void passo(FilaSom& f) {
    const size_t n = std::min<size_t>(FilaSom::kPasso * 2, tem.size());
    secas += !tocado.empty() && n < FilaSom::kPasso * 2;
    tocado.insert(tocado.end(), tem.begin(), tem.begin() + static_cast<long>(n)), tem.erase(tem.begin(), tem.begin() + static_cast<long>(n));
    std::vector<int16_t> b(B * 2);
    while (tem.size() / 2 <= 3 * B) {
      const int k = f.tirar(b.data(), B, static_cast<int>(tem.size() / 2));
      if (!k) break;
      CONFERE(k > 0 && k <= B);
      tem.insert(tem.end(), b.begin(), b.begin() + k * 2);
    }
    f.no_servico(static_cast<int>(tem.size() / 2));
  }
};

// Uma senoide contínua: "pos" segue de uma chamada para a outra.
std::vector<int16_t> seno(size_t n, size_t& pos) {
  std::vector<int16_t> v(n * 2);
  for (size_t i = 0; i < n; i++, pos++) v[i * 2] = v[i * 2 + 1] = static_cast<int16_t>(12000 * std::sin(static_cast<double>(pos) * 0.02));
  return v;
}
void entrar(FilaSom& f, size_t n, size_t& pos) {
  const auto a = seno(n, pos);
  f.entrar(a.data(), n);
}

// O maior pulo entre duas amostras seguidas (um canal). Uma senoide de 12000 a 0,02 rad por amostra pula até ~240.
int maior_pulo(const std::vector<int16_t>& v) {
  int m = 0;
  for (size_t i = 2; i < v.size(); i += 2) m = std::max(m, std::abs(v[i] - v[i - 2]));
  return m;
}
}  // namespace

int main() {
  // 1. No ritmo certo (240 por passo), tudo o que entrou sai igual depois da subida, sem falta nem emenda.
  {
    FilaSom f;
    Servico s;
    size_t pos = 0;
    entrar(f, 1200, pos);
    for (int q = 0; q < 400; q++) {
      if (q % 10 == 0) entrar(f, 2400, pos);   // o som vem de 50 em 50 ms: a fila cobre
      s.passo(f);
    }
    CONFERE(f.faltas() == 0 && f.medida().emendas == 0 && s.secas == 0);
    CONFERE(maior_pulo(s.tocado) < 260);
    size_t p2 = 0;
    const auto certo = seno(s.tocado.size() / 2, p2);
    CONFERE(std::equal(s.tocado.begin() + FilaSom::kRampa * 2, s.tocado.end(), certo.begin() + FilaSom::kRampa * 2));
  }
  // 2. Fila cheia: o som chega mais rápido do que toca. Sai só o excesso, e a onda não pula.
  {
    FilaSom f;
    Servico s;
    size_t pos = 0;
    for (int q = 0; q < 400; q++) {
      entrar(f, 270, pos);
      s.passo(f);
      CONFERE(f.na_fila() <= FilaSom::kMaxima);
    }
    CONFERE(f.medida().emendas > 0 && f.medida().emendas < 6);   // volta à meta de uma vez, não um pouco por quadro
    CONFERE(f.faltas() == 0 && s.secas == 0);
    CONFERE(maior_pulo(s.tocado) < 400);
    CONFERE(f.medida(true).max == 1.0 && f.medida().max < 1.0);
  }
  // 3. O jogo para de mandar som: o que resta toca inteiro, desce até zero, e a volta sobe do zero. Uma falta só.
  {
    FilaSom f;
    Servico s;
    size_t pos = 0;
    for (int q = 0; q < 300; q++) {
      if (q < 100 || q >= 180) entrar(f, q == 0 || q == 180 ? 2400 : 240, pos);
      s.passo(f);
    }
    CONFERE(f.faltas() == 1 && s.secas == 0);
    CONFERE(maior_pulo(s.tocado) < 400);
    const auto meio = s.tocado.begin() + 150 * 480;
    CONFERE(std::all_of(meio, meio + 480, [](int16_t v) { return v == 0; }));
  }
  // 4. O começo sem som, e o silêncio que acaba, não contam como falta; e silêncio é zero exato.
  {
    FilaSom f;
    Servico s;
    for (int q = 0; q < 10; q++) s.passo(f);
    const std::vector<int16_t> zeros(3000 * 2);
    f.entrar(zeros.data(), 3000);
    for (int q = 0; q < 60; q++) s.passo(f);
    CONFERE(f.faltas() == 0 && s.secas == 0);
    CONFERE(std::all_of(s.tocado.begin(), s.tocado.end(), [](int16_t v) { return v == 0; }));
  }
  // 5. O serviço secou por conta da thread: só conta quando havia som.
  {
    FilaSom f;
    f.secou();
    CONFERE(f.faltas() == 0);
    size_t pos = 0;
    Servico s;
    entrar(f, 4000, pos), s.passo(f);
    f.secou();
    CONFERE(f.faltas() == 1);
  }
  std::printf("fila de som: %s\n", falhas ? "FALHOU" : "ok");
  return falhas ? 1 : 0;
}
