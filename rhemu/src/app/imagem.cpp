#include "imagem.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "stb_image.h"
#include "stb_image_write.h"

namespace rhemu::app {

bool ler_imagem(const std::vector<uint8_t>& bytes, Imagem& img) {
  img = {};
  if (bytes.size() < 8 || bytes.size() > (64u << 20)) return false;
  int l = 0, a = 0, n = 0;
  if (!stbi_info_from_memory(bytes.data(), static_cast<int>(bytes.size()), &l, &a, &n)) return false;
  if (l <= 0 || a <= 0 || static_cast<int64_t>(l) * a > 16'000'000) return false;   // 16 megapixels é o teto (memória)
  unsigned char* p = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &l, &a, &n, 4);
  if (!p) return false;
  img.l = l, img.a = a;
  img.px.resize(static_cast<size_t>(l) * a);
  for (size_t i = 0; i < img.px.size(); i++) {
    const unsigned char* c = p + i * 4;
    img.px[i] = static_cast<uint32_t>(c[3]) << 24 | static_cast<uint32_t>(c[0]) << 16 | static_cast<uint32_t>(c[1]) << 8 | c[2];
  }
  stbi_image_free(p);
  return true;
}

Imagem caber(const Imagem& img, int l, int a, bool so_diminui) {
  Imagem r;
  if (img.vazia() || l <= 0 || a <= 0) return r;
  double k = std::min(static_cast<double>(l) / img.l, static_cast<double>(a) / img.a);
  if (so_diminui) k = std::min(k, 1.0);
  r.l = std::max(1, static_cast<int>(std::lround(img.l * k))), r.a = std::max(1, static_cast<int>(std::lround(img.a * k)));
  r.px.resize(static_cast<size_t>(r.l) * r.a);
  const double sx = static_cast<double>(img.l) / r.l, sy = static_cast<double>(img.a) / r.a;
  if (sx <= 1 && sy <= 1) {   // aumenta: bilinear
    for (int y = 0; y < r.a; y++)
      for (int x = 0; x < r.l; x++) {
        const double fx = std::clamp((x + 0.5) * sx - 0.5, 0.0, img.l - 1.0), fy = std::clamp((y + 0.5) * sy - 0.5, 0.0, img.a - 1.0);
        const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy), x1 = std::min(x0 + 1, img.l - 1), y1 = std::min(y0 + 1, img.a - 1);
        const double tx = fx - x0, ty = fy - y0;
        uint32_t c = 0;
        for (int s = 0; s < 32; s += 8) {
          const auto v = [&](int xx, int yy) { return static_cast<double>((img.px[static_cast<size_t>(yy) * img.l + xx] >> s) & 255); };
          const double m = (v(x0, y0) * (1 - tx) + v(x1, y0) * tx) * (1 - ty) + (v(x0, y1) * (1 - tx) + v(x1, y1) * tx) * ty;
          c |= static_cast<uint32_t>(std::clamp(std::lround(m), 0L, 255L)) << s;
        }
        r.px[static_cast<size_t>(y) * r.l + x] = c;
      }
    return r;
  }
  // diminui: média de cada área (com o peso da parte de cada pixel que cai dentro)
  for (int y = 0; y < r.a; y++) {
    const double y0 = y * sy, y1 = (y + 1) * sy;
    for (int x = 0; x < r.l; x++) {
      const double x0 = x * sx, x1 = (x + 1) * sx;
      double soma[4] = {0, 0, 0, 0}, peso = 0;
      for (int yy = static_cast<int>(y0); yy < std::min(img.a, static_cast<int>(std::ceil(y1))); yy++) {
        const double wy = std::min(y1, yy + 1.0) - std::max(y0, static_cast<double>(yy));
        for (int xx = static_cast<int>(x0); xx < std::min(img.l, static_cast<int>(std::ceil(x1))); xx++) {
          const double w = wy * (std::min(x1, xx + 1.0) - std::max(x0, static_cast<double>(xx)));
          const uint32_t p = img.px[static_cast<size_t>(yy) * img.l + xx];
          const double al = static_cast<double>(p >> 24) / 255.0;
          soma[0] += ((p >> 16) & 255) * w * al, soma[1] += ((p >> 8) & 255) * w * al, soma[2] += (p & 255) * w * al;
          soma[3] += al * w, peso += w;
        }
      }
      uint32_t c = 0;
      if (peso > 0 && soma[3] > 0) {
        const auto ch = [&](double v) { return static_cast<uint32_t>(std::clamp(std::lround(v / soma[3]), 0L, 255L)); };
        c = static_cast<uint32_t>(std::clamp(std::lround(soma[3] / peso * 255), 0L, 255L)) << 24 | ch(soma[0]) << 16 | ch(soma[1]) << 8 | ch(soma[2]);
      }
      r.px[static_cast<size_t>(y) * r.l + x] = c;
    }
  }
  return r;
}

namespace {

// Uma passada de caixa numa linha (ou coluna: `passo`), com a borda repetida. Soma corrida, em inteiros.
void caixa(uint32_t* p, int n, int passo, int r, std::vector<uint32_t>& tmp) {
  if (n <= 1 || r <= 0) return;
  tmp.resize(static_cast<size_t>(n));
  for (int i = 0; i < n; i++) tmp[static_cast<size_t>(i)] = p[static_cast<size_t>(i) * passo];
  const auto em = [&](int i) { return tmp[static_cast<size_t>(std::clamp(i, 0, n - 1))]; };
  uint32_t s[3] = {0, 0, 0};
  for (int i = -r; i <= r; i++) {
    const uint32_t v = em(i);
    s[0] += (v >> 16) & 255, s[1] += (v >> 8) & 255, s[2] += v & 255;
  }
  const uint32_t d = static_cast<uint32_t>(2 * r + 1), meio = d / 2;
  for (int i = 0; i < n; i++) {
    p[static_cast<size_t>(i) * passo] = 0xFF000000u | ((s[0] + meio) / d) << 16 | ((s[1] + meio) / d) << 8 | ((s[2] + meio) / d);
    const uint32_t sai = em(i - r), entra = em(i + r + 1);
    s[0] += ((entra >> 16) & 255) - ((sai >> 16) & 255);
    s[1] += ((entra >> 8) & 255) - ((sai >> 8) & 255);
    s[2] += (entra & 255) - ((sai & 255));
  }
}

}  // namespace

Imagem preparar_fundo(const Imagem& base, int L, int A, uint32_t tom, bool de_cima) {
  Imagem r;
  if (base.vazia() || L <= 0 || A <= 0) return r;
  // O recorte da imagem com a proporção da tela (em inteiros).
  int bx = 0, by = 0, bl = base.l, ba = base.a;
  if (de_cima && ba > bl) ba /= 2;   // o DS: a tela de cima
  if (static_cast<int64_t>(bl) * A > static_cast<int64_t>(ba) * L) {   // mais larga que a tela: corta os lados
    const int nl = std::max(1, static_cast<int>(static_cast<int64_t>(ba) * L / A));
    bx = (bl - nl) / 2, bl = nl;
  } else {
    const int na = std::max(1, static_cast<int>(static_cast<int64_t>(bl) * A / L));
    by += (ba - na) / 2, ba = na;
  }
  // Um quarto do tamanho: a média de cada área (pelo menos um ponto).
  const int l = std::max(8, L / 4), a = std::max(8, A / 4);
  std::vector<uint32_t> p(static_cast<size_t>(l) * a);
  for (int y = 0; y < a; y++) {
    const int y0 = by + static_cast<int>(static_cast<int64_t>(y) * ba / a);
    const int y1 = std::max(y0 + 1, by + static_cast<int>(static_cast<int64_t>(y + 1) * ba / a));
    for (int x = 0; x < l; x++) {
      const int x0 = bx + static_cast<int>(static_cast<int64_t>(x) * bl / l);
      const int x1 = std::max(x0 + 1, bx + static_cast<int>(static_cast<int64_t>(x + 1) * bl / l));
      uint32_t s[3] = {0, 0, 0}, n = 0;
      for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) {
          const uint32_t v = base.px[static_cast<size_t>(yy) * base.l + xx];
          s[0] += (v >> 16) & 255, s[1] += (v >> 8) & 255, s[2] += v & 255, n++;
        }
      p[static_cast<size_t>(y) * l + x] = 0xFF000000u | ((s[0] + n / 2) / n) << 16 | ((s[1] + n / 2) / n) << 8 | ((s[2] + n / 2) / n);
    }
  }
  // O desfoque: três passadas de caixa (quase um gaussiano), nas linhas e nas colunas.
  const int raio = std::max(1, l / 128);   // 2 no portátil, 3 na TV: a cena ainda se reconhece
  std::vector<uint32_t> tmp;
  for (int vez = 0; vez < 3; vez++) {
    for (int y = 0; y < a; y++) caixa(p.data() + static_cast<size_t>(y) * l, l, 1, raio, tmp);
    for (int x = 0; x < l; x++) caixa(p.data() + x, a, l, raio, tmp);
  }
  // Escurecer: 40% da imagem mais 8% do tom do console; o alto (até 30%) e o pé (os últimos 22%) descem até 60% disso.
  const uint32_t tr = (tom >> 16) & 255, tg = (tom >> 8) & 255, tb = tom & 255;
  for (int y = 0; y < a; y++) {
    uint32_t f = 256;   // 256 = 1
    const int alto = a * 30 / 100, pe = a - a * 22 / 100;
    if (y < alto) f = 154 + static_cast<uint32_t>(102 * y / std::max(1, alto));
    else if (y >= pe) f = 256 - static_cast<uint32_t>(102 * (y - pe) / std::max(1, a - pe));
    for (int x = 0; x < l; x++) {
      uint32_t& v = p[static_cast<size_t>(y) * l + x];
      const uint32_t c[3] = {(v >> 16) & 255, (v >> 8) & 255, v & 255}, t[3] = {tr, tg, tb};
      uint32_t o = 0xFF000000u;
      for (int k = 0; k < 3; k++) {
        const uint32_t m = (c[k] * 102 + t[k] * 20) >> 8;   // 0,40 e 0,08
        o |= ((m * f) >> 8) << (16 - 8 * k);
      }
      v = o;
    }
  }
  // De volta ao tamanho da tela, bilinear em ponto fixo (16 bits de fração).
  r.l = L, r.a = A;
  r.px.resize(static_cast<size_t>(L) * A);
  std::vector<int> xi(static_cast<size_t>(L));
  std::vector<uint32_t> xf(static_cast<size_t>(L));
  for (int x = 0; x < L; x++) {
    const int64_t f = std::clamp<int64_t>(((2 * static_cast<int64_t>(x) + 1) * l * 65536) / (2 * L) - 32768, 0, static_cast<int64_t>(l - 1) * 65536);
    xi[static_cast<size_t>(x)] = static_cast<int>(f >> 16), xf[static_cast<size_t>(x)] = static_cast<uint32_t>(f & 65535) >> 8;
  }
  for (int y = 0; y < A; y++) {
    const int64_t f = std::clamp<int64_t>(((2 * static_cast<int64_t>(y) + 1) * a * 65536) / (2 * A) - 32768, 0, static_cast<int64_t>(a - 1) * 65536);
    const int y0 = static_cast<int>(f >> 16), y1 = std::min(y0 + 1, a - 1);
    const uint32_t ty = static_cast<uint32_t>(f & 65535) >> 8;
    const uint32_t* l0 = p.data() + static_cast<size_t>(y0) * l;
    const uint32_t* l1 = p.data() + static_cast<size_t>(y1) * l;
    uint32_t* d = r.px.data() + static_cast<size_t>(y) * L;
    for (int x = 0; x < L; x++) {
      const int x0 = xi[static_cast<size_t>(x)], x1 = std::min(x0 + 1, l - 1);
      const uint32_t tx = xf[static_cast<size_t>(x)];
      uint32_t o = 0xFF000000u;
      for (int s = 0; s < 24; s += 8) {
        const uint32_t a0 = ((l0[x0] >> s) & 255) * (256 - tx) + ((l0[x1] >> s) & 255) * tx;
        const uint32_t a1 = ((l1[x0] >> s) & 255) * (256 - tx) + ((l1[x1] >> s) & 255) * tx;
        o |= (((a0 * (256 - ty) + a1 * ty) + 32768) >> 16) << s;
      }
      d[x] = o;
    }
  }
  return r;
}

static void juntar_bytes(void* ctx, void* dados, int n) {
  auto* v = static_cast<std::vector<uint8_t>*>(ctx);
  const auto* b = static_cast<const uint8_t*>(dados);
  v->insert(v->end(), b, b + n);
}

std::vector<uint8_t> png(const Imagem& img) {
  std::vector<uint8_t> r;
  if (img.vazia()) return r;
  std::vector<unsigned char> rgba(img.px.size() * 4);
  for (size_t i = 0; i < img.px.size(); i++) {
    const uint32_t p = img.px[i];
    rgba[i * 4] = static_cast<unsigned char>(p >> 16), rgba[i * 4 + 1] = static_cast<unsigned char>(p >> 8);
    rgba[i * 4 + 2] = static_cast<unsigned char>(p), rgba[i * 4 + 3] = static_cast<unsigned char>(p >> 24);
  }
  if (!stbi_write_png_to_func(juntar_bytes, &r, img.l, img.a, 4, rgba.data(), img.l * 4)) r.clear();
  return r;
}

}  // namespace rhemu::app
