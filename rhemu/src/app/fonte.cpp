#include "fonte.hpp"

#include <cmath>
#include <cstring>

#include "stb_truetype.h"

namespace rhemu::app {

struct Fonte::Face {
  stbtt_fontinfo info{};
  int subida = 0, descida = 0;   // unidades da fonte
};

Fonte::Fonte() = default;
Fonte::~Fonte() = default;

bool Fonte::abrir(const unsigned char* normal, size_t n_normal, const unsigned char* forte, size_t n_forte) {
  ok_ = false;
  cache_.clear();
  kern_[0].clear(), kern_[1].clear();
  const unsigned char* d[2] = {normal, forte ? forte : normal};
  const size_t n[2] = {n_normal, forte ? n_forte : n_normal};
  for (int k = 0; k < 2; k++) {
    if (!d[k] || n[k] < 12) return false;
    auto f = std::make_unique<Face>();
    const int ofs = stbtt_GetFontOffsetForIndex(d[k], 0);
    if (ofs < 0 || !stbtt_InitFont(&f->info, d[k], ofs)) return false;
    int linha = 0;
    stbtt_GetFontVMetrics(&f->info, &f->subida, &f->descida, &linha);
    if (f->subida - f->descida <= 0) return false;
    f_[k] = std::move(f);
  }
  ok_ = stbtt_FindGlyphIndex(&f_[0]->info, 'A') != 0;
  return ok_;
}

float Fonte::subida(bool forte, int px) const {
  const Face& f = *f_[forte];
  return static_cast<float>(f.subida) * static_cast<float>(px) / static_cast<float>(f.subida - f.descida);
}

const Fonte::Glifo& Fonte::glifo(char32_t cp, bool forte, int px) {
  const uint64_t chave = static_cast<uint64_t>(cp) | static_cast<uint64_t>(forte) << 32 | static_cast<uint64_t>(px & 0xFFFF) << 33;
  if (auto it = cache_.find(chave); it != cache_.end()) return it->second;
  if (cache_.size() > 6000) cache_.clear();   // tamanhos trocados muitas vezes (portátil e TV): recomeça
  Face& f = *f_[forte];
  const float e = stbtt_ScaleForPixelHeight(&f.info, static_cast<float>(px));
  Glifo g;
  g.indice = stbtt_FindGlyphIndex(&f.info, static_cast<int>(cp));
  int gi = g.indice ? g.indice : stbtt_FindGlyphIndex(&f.info, '?');
  int av = 0, esq = 0;
  stbtt_GetGlyphHMetrics(&f.info, gi, &av, &esq);
  g.avanco = static_cast<float>(av) * e;
  int x0, y0, x1, y1;
  stbtt_GetGlyphBitmapBox(&f.info, gi, e, e, &x0, &y0, &x1, &y1);
  g.x0 = x0, g.y0 = y0, g.l = std::max(0, x1 - x0), g.a = std::max(0, y1 - y0);
  if (g.l && g.a) {
    g.cob.assign(static_cast<size_t>(g.l) * g.a, 0);
    stbtt_MakeGlyphBitmap(&f.info, g.cob.data(), g.l, g.a, g.l, e, e, gi);
    // Linhas e colunas vazias nas bordas saem (menos pontos para olhar ao desenhar).
    int topo = 0, base = g.a;
    const auto vazia = [&](int y) {
      for (int x = 0; x < g.l; x++)
        if (g.cob[static_cast<size_t>(y) * g.l + x]) return false;
      return true;
    };
    while (topo < base && vazia(topo)) topo++;
    while (base > topo && vazia(base - 1)) base--;
    if (topo || base != g.a) {
      std::vector<uint8_t> c(g.cob.begin() + static_cast<long>(topo) * g.l, g.cob.begin() + static_cast<long>(base) * g.l);
      g.cob.swap(c);
      g.y0 += topo, g.a = base - topo;
    }
    if (!g.a) g.l = 0, g.cob.clear();
    // A curva da cobertura já vai no cache (Prompt V, D-457): a Tela não olha a tabela por pixel.
    const uint8_t* curva = curva_cobertura();
    for (auto& v : g.cob) v = curva[v];
  }
  return cache_.emplace(chave, std::move(g)).first->second;
}

float Fonte::kern(int ia, int ib, bool forte, int px) {
  if (!ia || !ib) return 0;
  Face& f = *f_[forte];
  const uint64_t chave = static_cast<uint64_t>(static_cast<uint32_t>(ia)) << 32 | static_cast<uint32_t>(ib);
  auto& m = kern_[forte];
  auto it = m.find(chave);
  if (it == m.end()) {
    if (m.size() > 20000) m.clear();
    it = m.emplace(chave, static_cast<int16_t>(stbtt_GetGlyphKernAdvance(&f.info, ia, ib))).first;
  }
  return static_cast<float>(it->second) * stbtt_ScaleForPixelHeight(&f.info, static_cast<float>(px));
}

float Fonte::largura(const std::u32string& t, bool forte, int px) {
  float x = 0;
  int ant = 0;
  for (char32_t c : t) {
    const Glifo& g = glifo(c, forte, px);
    x += kern(ant, g.indice, forte, px) + g.avanco;
    ant = g.indice;
  }
  return x;
}

const uint8_t* curva_cobertura() {
  static const auto t = [] {
    std::vector<uint8_t> v(256);
    for (int i = 0; i < 256; i++) v[static_cast<size_t>(i)] = static_cast<uint8_t>(std::lround(255.0 * std::pow(i / 255.0, 0.82)));
    return v;
  }();
  return t.data();
}

}  // namespace rhemu::app
