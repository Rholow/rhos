// RH-Emu — as contas do teste de som (Prompt S, D-535): quanto do que saiu é o som pedido e quanto é ruído.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace medir {
constexpr double kPi = 3.14159265358979323846;

inline double db(double sinal, double ruido) { return ruido <= 0 ? 200.0 : 10 * std::log10(std::max(sinal, 1e-30) / ruido); }

// Sistema linear pequeno (eliminação com pivô); a matriz vem por linhas.
inline bool resolver(std::vector<double> m, std::vector<double> b, std::vector<double>& x) {
  const int n = static_cast<int>(b.size());
  for (int c = 0; c < n; c++) {
    int p = c;
    for (int l = c + 1; l < n; l++) if (std::fabs(m[l * n + c]) > std::fabs(m[p * n + c])) p = l;
    if (std::fabs(m[p * n + c]) < 1e-14) return false;
    if (p != c) { for (int k = 0; k < n; k++) std::swap(m[c * n + k], m[p * n + k]); std::swap(b[c], b[p]); }
    for (int l = 0; l < n; l++) {
      if (l == c) continue;
      const double f = m[l * n + c] / m[c * n + c];
      for (int k = c; k < n; k++) m[l * n + k] -= f * m[c * n + k];
      b[l] -= f * b[c];
    }
  }
  x.resize(static_cast<size_t>(n));
  for (int c = 0; c < n; c++) x[c] = b[c] / m[c * n + c];
  return true;
}

struct Seno {
  double sinal_ruido = 0;      // dB: o seno contra tudo o que não é ele
  double distorcao = 0;        // dB: as harmônicas de 2 a 8 contra o seno (negativo)
  double freq = 0, amplitude = 0;
};
// Ajusta um seno à janela (um canal, `passo` entre amostras) e mede o que sobra. A frequência pode andar devagar dentro da
// janela (fase até o cubo do tempo): um tom que sobe ou desce aos poucos não é ruído, um que treme é.
inline Seno seno(const int16_t* v, size_t n, size_t passo, double f_esperada, double hz = 48000) {
  Seno r;
  std::vector<double> x(n);
  double media = 0;
  for (size_t i = 0; i < n; i++) media += x[i] = v[i * passo];
  media /= static_cast<double>(n);
  // Começo: a frequência com mais energia em volta da esperada (janela de Hann).
  const auto energia = [&](double f) {
    double a = 0, b = 0;
    for (size_t i = 0; i < n; i++) {
      const double w = 0.5 - 0.5 * std::cos(2 * kPi * (static_cast<double>(i) + 0.5) / static_cast<double>(n)), t = 2 * kPi * f * static_cast<double>(i) / hz;
      a += w * (x[i] - media) * std::cos(t), b += w * (x[i] - media) * std::sin(t);
    }
    return a * a + b * b;
  };
  double f = f_esperada, larg = f_esperada * 0.02 + hz / static_cast<double>(n);
  for (int volta = 0; volta < 4; volta++) {
    double melhor = -1, onde = f;
    for (int k = -4; k <= 4; k++)
      if (const double e = energia(f + larg * k / 4); e > melhor) melhor = e, onde = f + larg * k / 4;
    f = onde, larg /= 4;
  }
  // t de -1 a 1; fase = 2 pi f i / hz + c1 t + c2 t² + c3 t³; parâmetros: a, b, dc, c1, c2, c3 (Gauss-Newton).
  double c1 = 0, c2 = 0, c3 = 0, a = 0, b = 0, dc = media;
  std::vector<double> sol, fase(n);
  const auto t_de = [&](size_t i) { return (static_cast<double>(i) - static_cast<double>(n) / 2) / (static_cast<double>(n) / 2); };
  for (int volta = 0; volta < 8; volta++) {
    const int np = volta == 0 ? 3 : 6;
    std::vector<double> m(static_cast<size_t>(np * np)), d(static_cast<size_t>(np));
    for (size_t i = 0; i < n; i++) {
      const double t = t_de(i), th = 2 * kPi * f * static_cast<double>(i) / hz + c1 * t + c2 * t * t + c3 * t * t * t;
      const double c = std::cos(th), s = std::sin(th), dth = -a * s + b * c;
      const double g[6] = {c, s, 1, dth * t, dth * t * t, dth * t * t * t};
      const double res = x[i] - (volta == 0 ? 0 : a * c + b * s + dc);
      for (int p = 0; p < np; p++) {
        d[p] += g[p] * res;
        for (int q = 0; q < np; q++) m[p * np + q] += g[p] * g[q];
      }
    }
    if (!resolver(m, d, sol)) break;
    if (volta == 0) a = sol[0], b = sol[1], dc = sol[2];
    else a += sol[0], b += sol[1], dc += sol[2], c1 += sol[3], c2 += sol[4], c3 += sol[5];
  }
  double soma = 0;
  std::vector<double> resto(n);
  for (size_t i = 0; i < n; i++) {
    const double t = t_de(i);
    fase[i] = 2 * kPi * f * static_cast<double>(i) / hz + c1 * t + c2 * t * t + c3 * t * t * t;
    resto[i] = x[i] - (a * std::cos(fase[i]) + b * std::sin(fase[i]) + dc);
    soma += resto[i] * resto[i];
  }
  const double pot = (a * a + b * b) / 2;
  r.amplitude = std::sqrt(2 * pot);
  r.freq = f + c1 / (static_cast<double>(n) / 2) * hz / (2 * kPi);
  r.sinal_ruido = db(pot, soma / static_cast<double>(n));
  double harm = 0;
  for (int h = 2; h <= 8 && f * h < hz / 2; h++) {
    double ca = 0, sa = 0;
    for (size_t i = 0; i < n; i++) ca += resto[i] * std::cos(h * fase[i]), sa += resto[i] * std::sin(h * fase[i]);
    ca *= 2 / static_cast<double>(n), sa *= 2 / static_cast<double>(n);
    harm += (ca * ca + sa * sa) / 2;
  }
  r.distorcao = -db(pot, harm);
  return r;
}

// O mesmo filtro do Reamostrador (sinc com janela de Kaiser), em double e com os coeficientes calculados na posição exata de
// cada amostra: sem tabela de fases, sem float. `passo` fixo. Devolve em unidades de 16 bits, sem arredondar.
inline std::vector<double> referencia(const std::vector<int16_t>& x, double passo, int coefs, double beta, double corte) {
  const auto i0 = [](double v) {
    double soma = 1, t = 1;
    for (int k = 1; k < 60; k++) t *= (v / (2.0 * k)) * (v / (2.0 * k)), soma += t;
    return soma;
  };
  const double i0b = i0(beta);
  const long n = static_cast<long>(x.size() / 2);
  std::vector<double> s, c(static_cast<size_t>(coefs));
  // A posição p da saída usa as entradas de p - coefs + 1 a p, com o histórico zerado antes do começo: atraso de coefs / 2.
  for (double p = 0; static_cast<long>(p) + 1 <= n; p += passo) {
    const long base = static_cast<long>(p);
    const double frac = p - static_cast<double>(base);
    double soma = 0, v[2] = {};
    for (int k = 0; k < coefs; k++) {
      const double d = (k - (coefs / 2 - 1)) - frac, r = d / (coefs / 2.0);
      const double sc = std::fabs(d) < 1e-12 ? 1 : std::sin(2 * kPi * corte * d) / (2 * kPi * corte * d);
      soma += c[static_cast<size_t>(k)] = sc * (std::fabs(r) >= 1 ? 0 : i0(beta * std::sqrt(1 - r * r)) / i0b);
    }
    for (int k = 0; k < coefs; k++)
      if (const long i = base - coefs + 1 + k; i >= 0 && i < n)
        for (size_t l = 0; l < 2; l++) v[l] += c[static_cast<size_t>(k)] * x[static_cast<size_t>(i) * 2 + l];
    s.push_back(v[0] / soma), s.push_back(v[1] / soma);
  }
  return s;
}
// Potência da diferença contra o fundo de escala de um seno (dBFS, negativo) e contra o próprio sinal (dB).
struct Erro { double fundo = 0, sinal = 0; };
inline Erro comparar(const std::vector<int16_t>& v, const std::vector<double>& ref, size_t de = 0) {
  double e = 0, s = 0;
  size_t n = 0;
  for (size_t i = de * 2; i < std::min(v.size(), ref.size()); i++, n++) e += (v[i] - ref[i]) * (v[i] - ref[i]), s += ref[i] * ref[i];
  if (!n) return {};
  return {-db(32767.0 * 32767.0 / 2, e / static_cast<double>(n)), db(s / static_cast<double>(n), e / static_cast<double>(n))};
}

inline int maior_salto(const std::vector<int16_t>& v, size_t de = 0, size_t ate = SIZE_MAX) {  // em amostras por canal
  int m = 0;
  for (size_t i = de + 1; i < std::min(ate, v.size() / 2); i++)
    for (size_t k = 0; k < 2; k++) m = std::max(m, std::abs(v[i * 2 + k] - v[i * 2 - 2 + k]));
  return m;
}
}  // namespace medir
