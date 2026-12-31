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
