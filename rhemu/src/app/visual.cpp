#include "visual.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace rhemu::app::visual {

namespace {

uint32_t mistura_cor(uint32_t a, uint32_t b, float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  uint32_t r = 0;
  for (int s = 0; s < 32; s += 8) {
    const float x = static_cast<float>((a >> s) & 255) * (1 - t) + static_cast<float>((b >> s) & 255) * t;
    r |= static_cast<uint32_t>(std::lround(x)) << s;
  }
  return r;
}

// Seno por tabela (o fundo pede um por coluna de pixels, todo quadro).
float seno(float x) {
  static const auto tab = [] {
    std::array<float, 1024> v{};
    for (size_t i = 0; i < v.size(); i++) v[i] = static_cast<float>(std::sin(static_cast<double>(i) * 6.283185307179586 / 1024.0));
    return v;
  }();
  float f = x * (1024.0f / 6.2831853f);
  f -= std::floor(f / 1024.0f) * 1024.0f;
  const int i = static_cast<int>(f) & 1023;
  const float r = f - std::floor(f);
  return tab[static_cast<size_t>(i)] * (1 - r) + tab[static_cast<size_t>((i + 1) & 1023)] * r;
}

// ---- os ícones: formas simples (retângulos arredondados, círculos, anéis), com a borda suave, numa caixa de 0 a 1.
enum class F { Ret, Circ, Anel, Elipse };
struct Forma {
  F f;
  float cx, cy, l, a, r;   // Ret: centro, largura, altura, raio do canto; Circ: centro e raio (l); Anel: raio (l) e meia espessura (a); Elipse: raios l, a e meia espessura r
  uint32_t cor;
};

std::vector<Forma> formas(const std::string& s) {
  using V = std::vector<Forma>;
  const auto cruz = [](float x, float y, float t, uint32_t c) {
    return V{{F::Ret, x, y, t, t * 0.32f, 0.01f, c}, {F::Ret, x, y, t * 0.32f, t, 0.01f, c}};
  };
  V v;
  const auto mais = [&v](const V& w) { v.insert(v.end(), w.begin(), w.end()); };
  if (s == "nes") {
    v = {{F::Ret, .5f, .52f, .92f, .44f, .04f, 0xFFD6D6D6}, {F::Ret, .5f, .52f, .84f, .32f, .02f, 0xFF2A2A2E}};
    mais(cruz(.24f, .52f, .19f, 0xFFB8B8BC));
    mais({{F::Ret, .45f, .57f, .07f, .035f, .015f, 0xFF8A8A90}, {F::Ret, .55f, .57f, .07f, .035f, .015f, 0xFF8A8A90},
          {F::Circ, .70f, .55f, .055f, 0, 0, 0xFFD03030}, {F::Circ, .84f, .55f, .055f, 0, 0, 0xFFD03030}});
  } else if (s == "snes") {
    v = {{F::Ret, .5f, .52f, .92f, .46f, .23f, 0xFFCFCFD6}};
    mais(cruz(.25f, .52f, .18f, 0xFF45454E));
    mais({{F::Circ, .76f, .40f, .05f, 0, 0, 0xFF3A5FCD}, {F::Circ, .66f, .52f, .05f, 0, 0, 0xFF3CB043},
          {F::Circ, .86f, .52f, .05f, 0, 0, 0xFFD8352A}, {F::Circ, .76f, .64f, .05f, 0, 0, 0xFFF2C12E}});
  } else if (s == "gb" || s == "gbc") {
    const bool c = s == "gbc";
    v = {{F::Ret, .5f, .5f, .58f, .88f, .07f, c ? 0xFF7A4FC8u : 0xFFC8C4BCu}, {F::Ret, .5f, .32f, .48f, .38f, .03f, 0xFF4A4A5A},
         {F::Ret, .5f, .32f, .36f, .30f, .01f, c ? 0xFF9FC7E8u : 0xFF8B9A4Au}};
    mais(cruz(.34f, .70f, .15f, 0xFF2A2A30));
    mais({{F::Circ, .62f, .72f, .05f, 0, 0, 0xFF9A2050}, {F::Circ, .72f, .65f, .05f, 0, 0, 0xFF9A2050}});
  } else if (s == "gba") {
    v = {{F::Ret, .5f, .52f, .94f, .52f, .2f, 0xFF5B4FB5}, {F::Ret, .5f, .5f, .42f, .34f, .03f, 0xFF20223A},
         {F::Ret, .5f, .5f, .34f, .26f, .01f, 0xFF8FB8D8}};
    mais(cruz(.17f, .5f, .14f, 0xFF2A2440));
    mais({{F::Circ, .80f, .46f, .045f, 0, 0, 0xFFD8D4E8}, {F::Circ, .88f, .54f, .045f, 0, 0, 0xFFD8D4E8}});
  } else if (s == "sms") {
    v = {{F::Ret, .5f, .52f, .88f, .42f, .06f, 0xFF202024}};
    mais(cruz(.26f, .52f, .2f, 0xFF707078));
    mais({{F::Circ, .68f, .55f, .065f, 0, 0, 0xFFC83030}, {F::Circ, .83f, .55f, .065f, 0, 0, 0xFFC83030}});
  } else if (s == "gg") {
    v = {{F::Ret, .5f, .52f, .94f, .52f, .22f, 0xFF202024}, {F::Ret, .5f, .5f, .38f, .32f, .03f, 0xFF3A3A44},
         {F::Ret, .5f, .5f, .30f, .24f, .01f, 0xFF6FA8DC}};
    mais(cruz(.16f, .52f, .14f, 0xFF606068));
    mais({{F::Circ, .80f, .54f, .045f, 0, 0, 0xFFD8352A}, {F::Circ, .89f, .47f, .045f, 0, 0, 0xFFD8352A}});
  } else if (s == "md") {
    v = {{F::Ret, .5f, .54f, .92f, .44f, .22f, 0xFF4A4A54}, {F::Circ, .26f, .54f, .12f, 0, 0, 0xFF5E5E68}};
    mais(cruz(.26f, .54f, .17f, 0xFF9A9AA6));
    mais({{F::Circ, .62f, .61f, .055f, 0, 0, 0xFF8A8A98}, {F::Circ, .74f, .55f, .055f, 0, 0, 0xFF8A8A98},
          {F::Circ, .86f, .49f, .055f, 0, 0, 0xFF8A8A98}});
  } else if (s == "ps1" || s == "ps2" || s == "dc") {
    const uint32_t disco = s == "ps1" ? 0xFFC4CAD4 : s == "ps2" ? 0xFF2A3466 : 0xFFE8EAEE;
    const uint32_t anel = s == "ps1" ? 0xFFE6EAF0 : s == "ps2" ? 0xFF4A5AA0 : 0xFFF08020;
    v = {{F::Circ, .5f, .5f, .43f, 0, 0, disco}, {F::Anel, .5f, .5f, .30f, .03f, 0, anel},
         {F::Circ, .5f, .5f, .11f, 0, 0, 0xFF9098A6}, {F::Circ, .5f, .5f, .06f, 0, 0, 0xFF262A34}};
  } else if (s == "saturn") {
    v = {{F::Circ, .5f, .5f, .25f, 0, 0, 0xFF6A7488}, {F::Elipse, .5f, .52f, .44f, .14f, .025f, 0xFFD8DCE6},
         {F::Circ, .44f, .42f, .07f, 0, 0, 0x30FFFFFF}};
  } else if (s == "psp") {
    v = {{F::Ret, .5f, .52f, .96f, .44f, .22f, 0xFF18181C}, {F::Ret, .5f, .52f, .52f, .34f, .02f, 0xFF3A6EA8}};
    mais(cruz(.15f, .52f, .12f, 0xFF606068));
    mais({{F::Circ, .85f, .44f, .035f, 0, 0, 0xFF8A8A94}, {F::Circ, .85f, .60f, .035f, 0, 0, 0xFF8A8A94},
          {F::Circ, .80f, .52f, .035f, 0, 0, 0xFF8A8A94}, {F::Circ, .90f, .52f, .035f, 0, 0, 0xFF8A8A94}});
  } else if (s == "n64") {
    v = {{F::Ret, .5f, .40f, .86f, .26f, .13f, 0xFF55555E}, {F::Ret, .2f, .56f, .2f, .42f, .1f, 0xFF55555E},
         {F::Ret, .5f, .58f, .2f, .46f, .1f, 0xFF55555E}, {F::Ret, .8f, .56f, .2f, .42f, .1f, 0xFF55555E},
         {F::Circ, .5f, .50f, .065f, 0, 0, 0xFF8A8A94}};
    mais(cruz(.22f, .40f, .13f, 0xFF2A2A30));
    mais({{F::Circ, .76f, .44f, .045f, 0, 0, 0xFF3A5FCD}, {F::Circ, .69f, .37f, .04f, 0, 0, 0xFF3CB043},
          {F::Circ, .84f, .34f, .03f, 0, 0, 0xFFF2C12E}});
  } else if (s == "nds") {
    v = {{F::Ret, .5f, .29f, .64f, .38f, .05f, 0xFFC8C8D0}, {F::Ret, .5f, .29f, .46f, .28f, .01f, 0xFF5A86C4},
         {F::Ret, .5f, .505f, .5f, .05f, .02f, 0xFF8A8A94}, {F::Ret, .5f, .72f, .64f, .38f, .05f, 0xFFC8C8D0},
         {F::Ret, .5f, .72f, .40f, .28f, .01f, 0xFF5A86C4}};
  } else if (s == "todos") {   // todos os jogos: quatro quadradinhos
    v = {{F::Ret, .3f, .3f, .34f, .34f, .07f, 0xFF6F8CFF}, {F::Ret, .7f, .3f, .34f, .34f, .07f, 0xFF60E0D0},
         {F::Ret, .3f, .7f, .34f, .34f, .07f, 0xFFFFA860}, {F::Ret, .7f, .7f, .34f, .34f, .07f, 0xFFA98CFF}};
  } else {
    v = {{F::Ret, .5f, .52f, .80f, .56f, .08f, 0xFF4A505C}, {F::Ret, .5f, .52f, .56f, .36f, .02f, 0xFF8090A8}};
  }
  return v;
}

float cobertura(const Forma& f, float x, float y, float px1) {   // px1 = o tamanho de um pixel na caixa de 0 a 1
  float d = 1e9f;
  switch (f.f) {
    case F::Ret: {
      const float qx = std::fabs(x - f.cx) - (f.l / 2 - f.r), qy = std::fabs(y - f.cy) - (f.a / 2 - f.r);
      const float ox = std::max(qx, 0.0f), oy = std::max(qy, 0.0f);
      d = std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - f.r;
      break;
    }
    case F::Circ: d = std::hypot(x - f.cx, y - f.cy) - f.l; break;
    case F::Anel: d = std::fabs(std::hypot(x - f.cx, y - f.cy) - f.l) - f.a; break;
    case F::Elipse: {
      const float nx = (x - f.cx) / f.l, ny = (y - f.cy) / f.a;
      d = std::fabs(std::sqrt(nx * nx + ny * ny) - 1) * std::min(f.l, f.a) - f.r;
      break;
    }
  }
  return std::clamp(0.5f - d / px1, 0.0f, 1.0f);
}

uint32_t sobre(uint32_t d, uint32_t c, float a) {   // c com alfa próprio, vezes a
  const float ca = static_cast<float>(c >> 24) / 255.0f * a;
  if (ca <= 0) return d;
  const float da = static_cast<float>(d >> 24) / 255.0f, oa = ca + da * (1 - ca);
  uint32_t r = static_cast<uint32_t>(std::lround(oa * 255)) << 24;
  for (int s = 0; s < 24; s += 8) {
    const float v = (static_cast<float>((c >> s) & 255) * ca + static_cast<float>((d >> s) & 255) * da * (1 - ca)) / std::max(oa, 1e-6f);
    r |= static_cast<uint32_t>(std::clamp(std::lround(v), 0L, 255L)) << s;
  }
  return r;
}

}  // namespace

Tema tema(const std::string& s) {
  // Cores escuras, uma família por fabricante, para o texto claro ficar sempre legível.
  if (s == "nes" || s == "snes" || s == "n64") return {0xFF1B2440, 0xFF0A0E1C, 0xFF6F8CFF};
  if (s == "gb" || s == "gbc" || s == "gba" || s == "nds") return {0xFF2A1F45, 0xFF0E0A1C, 0xFFA98CFF};
  if (s == "sms" || s == "gg" || s == "md") return {0xFF10283A, 0xFF060E18, 0xFF5CC8FF};
  if (s == "saturn" || s == "dc") return {0xFF3A2414, 0xFF140A06, 0xFFFFA860};
  if (s == "ps1" || s == "ps2" || s == "psp") return {0xFF102A30, 0xFF050F12, 0xFF60E0D0};
  return {0xFF1A2230, 0xFF0A0E14, 0xFF8AB4FF};
}


// As ondas são desenhadas uma vez (por tema e tamanho de tela) numa faixa com a largura da tela, com um número inteiro de
// voltas na largura: a faixa se repete na horizontal, e andar é só copiar as linhas com um deslocamento. O quadro inteiro
// sai a cópia de memória (a meta é 4 ms por quadro a 1080p no Switch, D-457).
void Fundo::desenhar(Tela& t, const Tema& c, long quadro, bool anda) {
  t.novo_quadro();
  if (!t.modo_app()) return t.gradiente(0, Tela::kLogA, c.topo, c.baixo);
  const int W = static_cast<int>(t.largura()), H = static_cast<int>(t.altura());
  const float k = t.k();
  struct Onda { float base, amp, voltas, meia, forca, amp2, voltas2, desloc; };
  // Em pontos: o meio da onda, a amplitude, as voltas na largura, a meia espessura, a força e uma segunda onda somada.
  static const Onda ondas[3] = {{236, 20, 1, 2.2f, 0.34f, 8, 3, 0.0f}, {254, 26, 1, 3.4f, 0.20f, 10, 2, 2.1f}, {272, 16, 2, 1.6f, 0.26f, 6, 5, 4.0f}};
  if (W != w_ || H != h_ || c.topo != tema_.topo || c.baixo != tema_.baixo || c.onda != tema_.onda) {
    w_ = W, h_ = H, tema_ = c;
    y0_ = std::max(0, static_cast<int>((236 - 20 - 8 - 4) * k));
    y1_ = std::min(H, static_cast<int>((272 + 16 + 6 + 4) * k) + 1);
    // A faixa começa com o degradê da tela inteira nessas linhas.
    faixa_.assign(static_cast<size_t>(y1_ - y0_) * W, 0);
    const int n = std::max(1, H - 1);
    const auto cor_y = [&](int y) {
      const unsigned u = static_cast<unsigned>(y * 256 / n);
      uint32_t r = 0;
      for (int s = 0; s < 32; s += 8) r |= ((((c.topo >> s) & 255) * (256 - u) + ((c.baixo >> s) & 255) * u) >> 8) << s;
      return r;
    };
    for (int y = y0_; y < y1_; y++) Tela::encher(faixa_.data() + static_cast<size_t>(y - y0_) * W, static_cast<size_t>(W), cor_y(y));
    const unsigned wr = (c.onda >> 16) & 255, wg = (c.onda >> 8) & 255, wb = c.onda & 255;
    for (const Onda& o : ondas) {
      const int meia = std::max(2, static_cast<int>(std::lround(o.meia * k)));
      std::vector<unsigned> peso(static_cast<size_t>(2 * meia + 1));
      for (int d = -meia; d <= meia; d++) {
        const float u = static_cast<float>(d) / static_cast<float>(meia);
        peso[static_cast<size_t>(d + meia)] = static_cast<unsigned>(std::lround(256.0f * o.forca * (1 - u * u) * (1 - u * u)));
      }
      const float dx = 6.2831853f * o.voltas / static_cast<float>(W), dx2 = 6.2831853f * o.voltas2 / static_cast<float>(W);
      for (int x = 0; x < W; x++) {
        const float yc = (o.base + o.amp * seno(static_cast<float>(x) * dx + o.desloc) + o.amp2 * seno(static_cast<float>(x) * dx2 - o.desloc)) * k;
        const int yi = static_cast<int>(std::lround(yc));
        for (int d = -meia; d <= meia; d++) {
          const int y = yi + d;
          if (y < y0_ || y >= y1_) continue;
          uint32_t& p = faixa_[static_cast<size_t>(y - y0_) * W + x];
          const unsigned a = peso[static_cast<size_t>(d + meia)];
          const unsigned r = std::min(255u, ((p >> 16) & 255) + ((wr * a) >> 8));
          const unsigned g = std::min(255u, ((p >> 8) & 255) + ((wg * a) >> 8));
          const unsigned b = std::min(255u, (p & 255) + ((wb * a) >> 8));
          p = (p & 0xFF000000u) | r << 16 | g << 8 | b;
        }
      }
    }
  }
  // Acima e abaixo da faixa, o degradê; na faixa, a cópia deslocada (uma volta da tela a cada ~40 s).
  t.gradiente(0, static_cast<float>(y0_) / k, c.topo, mistura_cor(c.topo, c.baixo, static_cast<float>(y0_) / static_cast<float>(std::max(1, H - 1))));
  const int desl = anda ? static_cast<int>((quadro * static_cast<long>(W)) / 2400 % W) : 0;
  for (int y = y0_; y < y1_; y++) {
    uint32_t* d = t.linha_px(y, 0, W);
    const uint32_t* s = faixa_.data() + static_cast<size_t>(y - y0_) * W;
    std::memcpy(d, s + desl, static_cast<size_t>(W - desl) * 4);
    std::memcpy(d + (W - desl), s, static_cast<size_t>(desl) * 4);
  }
  const int n = std::max(1, H - 1);
  for (int y = y1_; y < H; y++) {
    const unsigned u = static_cast<unsigned>(y * 256 / n);
    uint32_t r = 0;
    for (int s = 0; s < 32; s += 8) r |= ((((c.topo >> s) & 255) * (256 - u) + ((c.baixo >> s) & 255) * u) >> 8) << s;
    uint32_t* d = t.linha_px(y, 0, W);
    Tela::encher(d, static_cast<size_t>(W), r);
  }
}

const std::vector<uint32_t>& Icones::base(const std::string& s, int n) {
  auto& img = feitos_[{s, n}];
  if (img.empty()) {
    img.assign(static_cast<size_t>(n) * n, 0);
    const float p1 = 1.0f / static_cast<float>(n);
    const auto fs = formas(s);
    for (int y = 0; y < n; y++)
      for (int x = 0; x < n; x++) {
        const float fx = (static_cast<float>(x) + 0.5f) * p1, fy = (static_cast<float>(y) + 0.5f) * p1;
        uint32_t c = 0;
        for (const Forma& f : fs)
          if (const float a = cobertura(f, fx, fy, p1); a > 0) c = sobre(c, f.cor, a);
        img[static_cast<size_t>(y) * n + x] = c;
      }
  }
  return img;
}

void Icones::desenhar(Tela& t, const std::string& s, float cx, float cy, float lado, unsigned alfa) {
  const int n = std::max(4, t.px(lado));
  if (feitos_.size() + claros_.size() + caixas_.size() > 512) feitos_.clear(), claros_.clear(), caixas_.clear();   // tamanhos demais: recomeça
  const int x = t.px(cx) - n / 2, y = t.px(cy) - n / 2;
  if (alfa >= 255) {
    const auto& img = base(s, n);
    return t.imagem(x, y, img.data(), n, n, true);
  }
  // O brilho vem pronto (de 8 em 8): o pixel opaco do ícone apagado é copiado, sem conta.
  const unsigned q = std::min(255u, (alfa + 4) / 8 * 8);
  auto& v = claros_[{s, n, q}];
  if (v.empty()) {
    v = base(s, n);
    for (auto& p : v) p = (p & 0x00FFFFFFu) | ((p >> 24) * q / 255) << 24;
    // O ícone apagado vai sobre o fundo escuro: o que era opaco fica opaco, misturado com o fundo médio da lista.
    for (auto& p : v)
      if ((p >> 24) == q && q < 255) {
        const unsigned a = q, ia = 255 - a;
        const uint32_t f = 0xFF141A2A;
        const unsigned r = (((p >> 16) & 255) * a + ((f >> 16) & 255) * ia) / 255, g = (((p >> 8) & 255) * a + ((f >> 8) & 255) * ia) / 255,
                       b = ((p & 255) * a + (f & 255) * ia) / 255;
        p = 0xFF000000u | r << 16 | g << 8 | b;
      }
  }
  t.imagem(x, y, v.data(), n, n, true);
}

void Icones::sem_capa(Tela& t, const std::string& sistema, const std::string& nome_console, float x, float y, float lado, bool grande, unsigned alfa) {
  if (!t.modo_app()) return;
  const int n = std::max(8, t.px(lado));
  auto& v = caixas_[{sistema, n, grande}];
  if (v.empty()) {
    Tela o(1, 1);
    o.tamanho_livre(static_cast<unsigned>(n), static_cast<unsigned>(n), t.k(), t.fonte(), t.letra());
    o.limpar(0);
    const float l = static_cast<float>(n) / t.k();
    o.arredondado(0, 0, l, l, grande ? 5 : 3, 0xFF262C38);
    o.arredondado(1.0f / t.k() * std::max(1.0f, std::round(t.k() * 0.5f)), 1.0f / t.k() * std::max(1.0f, std::round(t.k() * 0.5f)),
                  l - 2.0f / t.k() * std::max(1.0f, std::round(t.k() * 0.5f)), l - 2.0f / t.k() * std::max(1.0f, std::round(t.k() * 0.5f)),
                  grande ? 4.5f : 2.5f, 0xFF1C212B);
    const float ld = l * (grande ? 0.5f : 0.66f);
    desenhar(o, sistema, l / 2, grande ? l * 0.40f : l / 2, ld, 220);
    if (grande) {
      Tela::Letra le;
      le.tam = 8.5f;
      le.alinhar = 1;
      le.largura_max = l - 6;
      le.linhas_max = 2;
      o.escrever(l / 2, l * 0.70f, nome_console, cor::Apagado, le);
    }
    v.assign(o.pixels(), o.pixels() + static_cast<size_t>(n) * n);
  }
  t.imagem(t.px(x), t.px(y), v.data(), n, n, true, alfa);
}

void sem_capa(Tela& t, Icones& ic, const std::string& sistema, const std::string& nome_console, float x, float y, float l, float a, bool grande,
              unsigned alfa) {
  const float lado = std::min(l, a);
  ic.sem_capa(t, sistema, nome_console, x + (l - lado) / 2, y + (a - lado) / 2, lado, grande, alfa);
}

void Faixa::desenhar(Tela& t, float x, float y, float l, float a, float raio, uint32_t miolo, uint32_t borda, float esp) {
  if (!t.modo_app()) return t.misturar(x, y, l, a, miolo);
  const int x0 = t.px(x), y0 = t.px(y), w = std::max(4, t.px(x + l) - x0), h = std::max(4, t.px(y + a) - y0);
  // O miolo: por dentro da borda, pela mistura rápida da Tela.
  const float e = std::max(esp, 1.0f / t.k());
  t.arredondado(x + e, y + e, l - 2 * e, a - 2 * e, std::max(0.0f, raio - e), miolo);
  if (w != w_ || h != h_ || borda != borda_ || raio != raio_ || esp != esp_) {
    w_ = w, h_ = h, borda_ = borda, raio_ = raio, esp_ = esp;
    moldura_.assign(static_cast<size_t>(w) * h, 0);
    const float r = raio * t.k(), ep = e * t.k();
    const auto dist = [&](float px, float py, float rr, float inset) {   // a distância até a borda do retângulo arredondado
      const float hx = static_cast<float>(w) / 2 - inset, hy = static_cast<float>(h) / 2 - inset, rc = std::max(0.0f, rr);
      const float qx = std::fabs(px - static_cast<float>(w) / 2) - (hx - rc), qy = std::fabs(py - static_cast<float>(h) / 2) - (hy - rc);
      const float ox = std::max(qx, 0.0f), oy = std::max(qy, 0.0f);
      return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - rc;
    };
    const unsigned ab = borda >> 24;
    for (int yy = 0; yy < h; yy++)
      for (int xx = 0; xx < w; xx++) {
        const float cx = static_cast<float>(xx) + 0.5f, cy = static_cast<float>(yy) + 0.5f;
        const float fora = std::clamp(0.5f - dist(cx, cy, r, 0), 0.0f, 1.0f);
        const float dentro = std::clamp(0.5f - dist(cx, cy, r - ep, ep), 0.0f, 1.0f);
        const float cob = std::max(0.0f, fora - dentro);
        const unsigned av = static_cast<unsigned>(static_cast<float>(ab) * cob + 0.5f);
        if (av) moldura_[static_cast<size_t>(yy) * w + xx] = av << 24 | (borda & 0xFFFFFFu);
      }
  }
  t.imagem(x0, y0, moldura_.data(), w, h, true);
}

float botao(Tela& t, float x, float y, const std::string& nome, float alto) {
  Tela::Letra le;
  le.tam = alto * 0.72f;
  le.forte = true;
  le.alinhar = 1;
  le.largura_max = 40;
  const float w = std::max(alto, t.medir(nome, le.tam, true) + alto * 0.55f);
  t.arredondado(x, y, w, alto, alto / 2, 0xFFE3E7ED);
  t.escrever(x + w / 2, y + (alto - t.altura_linha(le.tam)) / 2, nome, 0xFF12151B, le);
  return w;
}

float dicas(Tela& t, const std::vector<Dica>& d, float y_fundo) {
  if (d.empty()) return y_fundo;
  const float esq = Tela::kMargemX + 4, dir = Tela::kLogL - Tela::kMargemX - 4, cabe = dir - esq;
  // Mede tudo num tamanho; se não couber em uma linha, reparte em duas; se nem assim, diminui.
  for (float f = 1.0f;; f -= 0.06f) {
    const float alto = 13.5f * f, tam = 10.5f * f, entre = 4 * f, vao = 13 * f;
    std::vector<float> larg;
    for (const Dica& x : d) {
      const float wb = x.botao.empty() ? 0 : std::max(alto, t.medir(x.botao, alto * 0.72f, true) + alto * 0.55f) + entre;
      larg.push_back(wb + t.medir(x.texto, tam));
    }
    std::vector<std::vector<size_t>> linhas(1);
    float w = 0;
    bool coube = true;
    for (size_t i = 0; i < d.size(); i++) {
      const float precisa = (linhas.back().empty() ? 0 : vao) + larg[i];
      if (w + precisa > cabe && !linhas.back().empty()) linhas.emplace_back(), w = 0;
      w += (linhas.back().empty() ? 0 : vao) + larg[i];
      if (w > cabe) coube = false;
      linhas.back().push_back(i);
    }
    if ((!coube || linhas.size() > 2) && f > 0.7f) continue;
    const float passo = alto + 4 * f;
    float y = y_fundo - passo * static_cast<float>(linhas.size()) + 4 * f;
    const float topo = y;
    for (const auto& l : linhas) {
      float x = esq;
      for (size_t i : l) {
        if (!d[i].botao.empty()) x += botao(t, x, y, d[i].botao, alto) + entre;
        Tela::Letra le;
        le.tam = tam;
        le.largura_max = cabe;
        t.escrever(x, y + (alto - t.altura_linha(tam)) / 2, d[i].texto, cor::Texto, le);
        x += t.medir(d[i].texto, tam) + vao;
      }
      y += passo;
    }
    return topo;
  }
}

}  // namespace rhemu::app::visual
