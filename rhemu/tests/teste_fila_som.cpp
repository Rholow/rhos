// RH-Emu — teste da fila de som (Prompt 9B, D-179): cheia tira só o excesso, com a emenda sem pulo; atrasada desce
// até zero e o som novo sobe do zero.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../src/app/fila_som.hpp"

using rhemu::app::FilaSom;

static int falhas = 0;
#define CONFERE(c) do { if (!(c)) std::printf("FALHOU linha %d: %s\n", __LINE__, #c), falhas++; } while (0)

namespace {
constexpr int B = 512, N = 10;

// A fila do sistema, de mentira: guarda tudo o que tocaria, na ordem; "tocar" tira buffers da frente.
struct Falsa {
  std::vector<std::vector<int16_t>> fila;
  std::vector<int16_t> tocado;
  void tocar(int k) {
    for (int i = 0; i < k && !fila.empty(); i++) tocado.insert(tocado.end(), fila[0].begin(), fila[0].end()), fila.erase(fila.begin());
  }
  void descarregar(FilaSom& f) {
    f.descarregar([&] { return static_cast<int>(fila.size()) < N ? static_cast<int>(fila.size()) : -1; },
                  [&](int, const int16_t* d) { fila.emplace_back(d, d + B * 2); }, [&] { return static_cast<int>(fila.size()); });
  }
};

// Uma senoide contínua: "pos" segue de uma chamada para a outra.
std::vector<int16_t> seno(size_t n, size_t& pos) {
  std::vector<int16_t> v(n * 2);
  for (size_t i = 0; i < n; i++, pos++) v[i * 2] = v[i * 2 + 1] = static_cast<int16_t>(12000 * std::sin(pos * 0.02));
  return v;
}

// O maior pulo entre duas amostras seguidas (um canal). Uma senoide de 12000 a 0,02 rad por amostra pula até ~240.
int maior_pulo(const std::vector<int16_t>& v) {
  int m = 0;
  for (size_t i = 2; i < v.size(); i += 2) m = std::max(m, std::abs(v[i] - v[i - 2]));
  return m;
}
}  // namespace

int main() {
  // 1. Fila cheia: o som chega mais rápido do que toca. Sai só o excesso, e a onda não pula.
  {
    FilaSom f(B, N);
    Falsa s;
    size_t pos = 0;
    for (int q = 0; q < 400; q++) {
      auto a = seno(800, pos);  // 800 amostras por quadro, mas só toca 1 buffer (512) por quadro
      f.entrar(a.data(), 800);
      s.descarregar(f);
      CONFERE(f.pendente() <= static_cast<size_t>(3 * B));
      s.tocar(1);
    }
    CONFERE(f.descartadas() > 0);
    CONFERE(f.silencios() == 0);
    CONFERE(maior_pulo(s.tocado) < 400);
    CONFERE(f.ocupacao(N) == 1.0);
  }
  // 2. O jogo atrasa: a fila seca. O som desce até zero e volta subindo do zero, sem pulo.
  {
    FilaSom f(B, N);
    Falsa s;
    size_t pos = 0;
    for (int q = 0; q < 300; q++) {
      const bool atrasou = q >= 100 && q < 140;  // 40 quadros sem som do núcleo
      if (!atrasou) {
        const int n = q == 0 || q == 140 ? 5 * B : B;  // a fila começa (e recomeça) com 5 buffers, como no jogo
        auto a = seno(n, pos);
        f.entrar(a.data(), n);
      }
      s.descarregar(f);
      s.tocar(1);
    }
    CONFERE(f.silencios() == 1);
    CONFERE(maior_pulo(s.tocado) < 400);
    // No meio do atraso, silêncio.
    bool zero = false;
    for (size_t i = 0; i + 1 < s.tocado.size(); i += 2) zero |= s.tocado[i] == 0 && s.tocado[i + 2 < s.tocado.size() ? i + 2 : i] == 0;
    CONFERE(zero);
  }
  // 3. O começo, com a fila vazia e sem som ainda, não conta como falta.
  {
    FilaSom f(B, N);
    Falsa s;
    for (int q = 0; q < 10; q++) s.descarregar(f);
    CONFERE(f.silencios() == 0);
    CONFERE(f.ocupacao(0) == 0.0);
  }
  std::printf("fila de som: %s\n", falhas ? "FALHOU" : "ok");
  return falhas ? 1 : 0;
}
