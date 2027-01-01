#include "tela.hpp"

#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstring>

#include "fonte.hpp"

// As tabelas da font8x8 ficam em fonte8x8.c (em C: os valores acima de 0x7F não cabem em "char" no C++).
extern "C" {
extern char font8x8_basic[128][8];
extern char font8x8_ext_latin[96][8];
}

namespace rhemu::app {

std::u32string utf8_para_u32(const std::string& s) {
  std::u32string r;
  for (size_t i = 0; i < s.size();) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    char32_t cp;
    int n;
    if (c < 0x80) {
      cp = c;
      n = 1;
    } else if ((c & 0xE0) == 0xC0) {
      cp = c & 0x1F;
      n = 2;
    } else if ((c & 0xF0) == 0xE0) {
      cp = c & 0x0F;
      n = 3;
    } else if ((c & 0xF8) == 0xF0) {
      cp = c & 0x07;
      n = 4;
    } else {
      r.push_back(U'?');
      i++;
      continue;
    }
    if (i + n > s.size()) {
      r.push_back(U'?');
      break;
    }
    bool ok = true;
    for (int k = 1; k < n; k++) {
      unsigned char d = static_cast<unsigned char>(s[i + k]);
      if ((d & 0xC0) != 0x80) ok = false;
      cp = (cp << 6) | (d & 0x3F);
    }
    r.push_back(ok ? cp : U'?');
    i += ok ? n : 1;
  }
  return r;
}

static std::string u32_para_utf8(const std::u32string& u) {
  std::string r;
  for (char32_t c : u) {
    if (c < 0x80) {
      r += static_cast<char>(c);
    } else if (c < 0x800) {
      r += static_cast<char>(0xC0 | (c >> 6));
      r += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
      r += static_cast<char>(0xE0 | (c >> 12));
      r += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      r += static_cast<char>(0x80 | (c & 0x3F));
    } else {
      r += static_cast<char>(0xF0 | (c >> 18));
      r += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
      r += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      r += static_cast<char>(0x80 | (c & 0x3F));
    }
  }
  return r;
}

// Prompt U1: os botões do PlayStation, as setas e o sinal de menos (8×8, bit 0 = ponto da esquerda, como a font8x8).
static const char kExtras[][8] = {
    {0x00, 0x3C, 0x42, 0x42, 0x42, 0x42, 0x3C, 0x00},   // ○
    {0x00, 0x7E, 0x42, 0x42, 0x42, 0x42, 0x7E, 0x00},   // □
    {0x00, 0x18, 0x24, 0x24, 0x42, 0x42, 0x7E, 0x00},   // △
    {0x18, 0x3C, 0x7E, 0x18, 0x18, 0x18, 0x18, 0x00},   // ↑
    {0x18, 0x18, 0x18, 0x18, 0x7E, 0x3C, 0x18, 0x00},   // ↓
    {0x00, 0x04, 0x06, 0x7F, 0x06, 0x04, 0x00, 0x00},   // ←
    {0x00, 0x20, 0x60, 0x7F, 0x60, 0x20, 0x00, 0x00},   // →
    {0x00, 0x00, 0x00, 0x3E, 0x00, 0x00, 0x00, 0x00},   // −
};

static const char* glifo(char32_t cp) {
  if (cp < 128) return font8x8_basic[cp];
  if (cp >= 0xA0 && cp <= 0xFF) return font8x8_ext_latin[cp - 0xA0];
  switch (cp) {  // sinais comuns fora do Latin-1
    case U'·': return font8x8_ext_latin[0xB7 - 0xA0];
    case U'–':
    case U'—': return font8x8_basic[static_cast<int>('-')];
    case U'“':
    case U'”': return font8x8_basic[static_cast<int>('"')];
    case U'‘':
    case U'’': return font8x8_basic[static_cast<int>('\'')];
    case U'…': return font8x8_basic[static_cast<int>('.')];
    case U'○': return kExtras[0];
    case U'□': return kExtras[1];
    case U'△': return kExtras[2];
    case U'↑': return kExtras[3];
    case U'↓': return kExtras[4];
    case U'←': return kExtras[5];
    case U'→': return kExtras[6];
    case U'−': return kExtras[7];
    default: return font8x8_basic[static_cast<int>('?')];
  }
}

Tela::Tela(unsigned l, unsigned a) : largura_(l), altura_(a), px_(static_cast<size_t>(l) * a, 0) {}

void Tela::tamanho_app(unsigned l, unsigned a, Fonte* fonte, float letra) {
  app_ = true;
  fonte_ = fonte;
  letra_ = letra > 0 ? letra : 1;
  if (l != largura_ || a != altura_ || px_.size() != static_cast<size_t>(l) * a) {
    largura_ = l, altura_ = a;
    px_.assign(static_cast<size_t>(l) * a, 0);
    limpa_valida_ = false;
    faixa0_ = 0, faixa1_ = static_cast<int>(a);
  }
  k_ = static_cast<float>(a) / kLogA;
}

void Tela::tamanho_livre(unsigned l, unsigned a, float k, Fonte* fonte, float letra) {
  tamanho_app(l, a, fonte, letra);
  k_ = k > 0 ? k : 1;
}

bool Tela::fonte_lisa() const { return app_ && fonte_ && fonte_->aberta(); }
int Tela::px(float p) const { return static_cast<int>(std::lround(p * k_)); }

void Tela::marcar(int x0, int y0, int x1, int y1) {
  x0 = std::max(x0, 0), y0 = std::max(y0, 0);
  x1 = std::min(x1, static_cast<int>(largura_)), y1 = std::min(y1, static_cast<int>(altura_));
  if (x0 >= x1 || y0 >= y1) return;
  if (s0x_ >= s1x_ || s0y_ >= s1y_) s0x_ = x0, s0y_ = y0, s1x_ = x1, s1y_ = y1;
  else s0x_ = std::min(s0x_, x0), s0y_ = std::min(s0y_, y0), s1x_ = std::max(s1x_, x1), s1y_ = std::max(s1y_, y1);
  if (faixa0_ >= faixa1_) faixa0_ = y0, faixa1_ = y1;
  else faixa0_ = std::min(faixa0_, y0), faixa1_ = std::max(faixa1_, y1);
}

void Tela::limpar(uint32_t argb) {
  if (diario) diario->clear();
  if (!app_) {
    std::fill(px_.begin(), px_.end(), argb);
    return;
  }
  // D-456: com a mesma cor de antes, só o que foi desenhado desde então precisa voltar (o resto já está nela).
  if (limpa_valida_ && argb == limpa_) {
    if (s0x_ < s1x_ && s0y_ < s1y_) {
      for (int y = s0y_; y < s1y_; y++) encher(px_.data() + static_cast<size_t>(y) * largura_ + s0x_, static_cast<size_t>(s1x_ - s0x_), argb);
      if (faixa0_ >= faixa1_) faixa0_ = s0y_, faixa1_ = s1y_;
      else faixa0_ = std::min(faixa0_, s0y_), faixa1_ = std::max(faixa1_, s1y_);
    }
  } else {
    std::fill(px_.begin(), px_.end(), argb);
    faixa0_ = 0, faixa1_ = static_cast<int>(altura_);
  }
  limpa_ = argb, limpa_valida_ = true;
  s0x_ = s0y_ = s1x_ = s1y_ = 0;
}

void Tela::ponto(int x, int y, uint32_t argb) {
  if (x < 0 || y < 0 || x >= static_cast<int>(largura_) || y >= static_cast<int>(altura_)) return;
  px_[static_cast<size_t>(y) * largura_ + x] = argb;
}

void Tela::retangulo(int x, int y, int l, int a, uint32_t argb) {
  int x0, y0, x1, y1;
  if (app_) x0 = px(static_cast<float>(x)), y0 = px(static_cast<float>(y)), x1 = px(static_cast<float>(x + l)), y1 = px(static_cast<float>(y + a));
  else x0 = x, y0 = y, x1 = x + l, y1 = y + a;
  x0 = std::max(x0, 0), y0 = std::max(y0, 0);
  x1 = std::min(x1, static_cast<int>(largura_)), y1 = std::min(y1, static_cast<int>(altura_));
  if (app_) marcar(x0, y0, x1, y1);
  for (int yy = y0; yy < y1; yy++)
    std::fill(px_.begin() + static_cast<size_t>(yy) * largura_ + x0,
              px_.begin() + static_cast<size_t>(yy) * largura_ + std::max(x0, x1), argb);
}

// ---------------------------------------------------------------- mistura
// A cor por cima do que há, pelo alfa (a 0..255). Onde o de baixo é opaco, é a mistura comum; onde é transparente (a tela
// por cima do jogo), o alfa soma e a cor é a média pelos dois alfas.
static inline uint32_t sobre(uint32_t d, uint32_t c, unsigned a) {
  if (a >= 255) return c | 0xFF000000u;
  const unsigned da = d >> 24;
  if (da == 255) {
    const unsigned ia = 255 - a;
    const unsigned r = (((c >> 16) & 255) * a + ((d >> 16) & 255) * ia + 127) / 255;
    const unsigned g = (((c >> 8) & 255) * a + ((d >> 8) & 255) * ia + 127) / 255;
    const unsigned b = ((c & 255) * a + (d & 255) * ia + 127) / 255;
    return 0xFF000000u | r << 16 | g << 8 | b;
  }
  const unsigned oa = a + da * (255 - a) / 255;
  if (!oa) return d;
  const unsigned wd = da * (255 - a) / 255;
  const unsigned r = (((c >> 16) & 255) * a + ((d >> 16) & 255) * wd) / oa;
  const unsigned g = (((c >> 8) & 255) * a + ((d >> 8) & 255) * wd) / oa;
  const unsigned b = ((c & 255) * a + (d & 255) * wd) / oa;
  return oa << 24 | r << 16 | g << 8 | b;
}

void Tela::encher(uint32_t* p, size_t n, uint32_t c) {
#if defined(__GNUC__)
  typedef uint32_t V4 __attribute__((vector_size(16), aligned(4)));
  const V4 v = {c, c, c, c};
  size_t i = 0;
  for (; i + 16 <= n; i += 16) {
    V4* q = reinterpret_cast<V4*>(p + i);
    q[0] = v, q[1] = v, q[2] = v, q[3] = v;
  }
  for (; i < n; i++) p[i] = c;
#else
  std::fill_n(p, n, c);
#endif
}

// Prompt V (D-457): a mistura das telas do app em inteiros, dois canais por conta (vermelho e azul juntos, verde e alfa
// juntos), com a + ia = 256: sem divisão e sem ponto flutuante, e o compilador põe o laço em SIMD.
static inline uint32_t mistura_rapida(uint32_t d, uint32_t c, uint32_t a2) {   // a2 de 0 a 256; c com alfa 0xFF
  const uint32_t ia = 256 - a2;
  const uint32_t rb = (((d & 0x00FF00FFu) * ia + (c & 0x00FF00FFu) * a2) >> 8) & 0x00FF00FFu;
  const uint32_t ag = (((d >> 8) & 0x00FF00FFu) * ia + ((c >> 8) & 0x00FF00FFu) * a2) & 0xFF00FF00u;
  return rb | ag;
}
static inline uint32_t a256(unsigned a) { return a + (a >> 7); }   // 0..255 -> 0..256
// No app: o destino quase sempre opaco vai pela conta rápida; o resto (a tela transparente por cima do jogo), pela inteira.
static inline uint32_t sobre_app(uint32_t d, uint32_t c, unsigned a) {
  if (a >= 255) return c | 0xFF000000u;
  if ((d >> 24) == 255) return mistura_rapida(d, c | 0xFF000000u, a256(a));
  return sobre(d, c, a);
}

// Um trecho de uma linha, com alfa fixo (todo canal, inclusive o do alfa, vai de d para c).
static void misturar_trecho(uint32_t* p, int n, uint32_t c, unsigned a) {
  if (n <= 0 || !a) return;
  if (a >= 255) return Tela::encher(p, static_cast<size_t>(n), c | 0xFF000000u);
  const uint32_t cc = (c & 0x00FFFFFFu) | 0xFF000000u, a2 = a256(a);
  int i = 0;
#if defined(__aarch64__) && defined(__ARM_NEON)
  // 16 pixels por volta, byte a byte: d·(255−a) + c·a, dividido por 255 com arredondamento.
  const uint8x16_t c8 = vreinterpretq_u8_u32(vdupq_n_u32(cc));
  const uint8x8_t ia8 = vdup_n_u8(static_cast<uint8_t>(255 - a));
  const uint16x8_t ca = vmull_u8(vget_low_u8(c8), vdup_n_u8(static_cast<uint8_t>(a)));
  const auto quatro = [&](uint32_t* q) {
    const uint8x16_t d = vld1q_u8(reinterpret_cast<const uint8_t*>(q));
    const uint16x8_t lo = vmlal_u8(ca, vget_low_u8(d), ia8), hi = vmlal_u8(ca, vget_high_u8(d), ia8);
    const uint8x8_t rl = vraddhn_u16(lo, vrshrq_n_u16(lo, 8)), rh = vraddhn_u16(hi, vrshrq_n_u16(hi, 8));
    vst1q_u8(reinterpret_cast<uint8_t*>(q), vcombine_u8(rl, rh));
  };
  for (; i + 8 <= n; i += 8) quatro(p + i), quatro(p + i + 4);
  for (; i + 4 <= n; i += 4) quatro(p + i);
#endif
  // O resto (e fora do ARM) com a mesma conta, byte a byte: o resultado é igual no PC e no Switch.
  (void)a2;
  uint8_t cb[4];
  std::memcpy(cb, &cc, 4);
  uint8_t* b = reinterpret_cast<uint8_t*>(p);
  for (int k = i * 4; k < n * 4; k++) {
    const unsigned v = static_cast<unsigned>(b[k]) * (255 - a) + static_cast<unsigned>(cb[k & 3]) * a;
    b[k] = static_cast<uint8_t>((v + ((v + 128) >> 8) + 128) >> 8);
  }
}

void Tela::misturar(float x, float y, float l, float a, uint32_t argb) {
  if (!app_) return retangulo(static_cast<int>(x), static_cast<int>(y), static_cast<int>(l), static_cast<int>(a), argb);
  int x0 = px(x), y0 = px(y), x1 = px(x + l), y1 = px(y + a);
  x0 = std::max(x0, 0), y0 = std::max(y0, 0);
  x1 = std::min(x1, static_cast<int>(largura_)), y1 = std::min(y1, static_cast<int>(altura_));
  if (x0 >= x1 || y0 >= y1 || !(argb >> 24)) return;
  marcar(x0, y0, x1, y1);
  for (int yy = y0; yy < y1; yy++) misturar_trecho(px_.data() + static_cast<size_t>(yy) * largura_ + x0, x1 - x0, argb, argb >> 24);
}

void Tela::arredondado(float x, float y, float l, float a, float raio, uint32_t argb) {
  if (!app_) return retangulo(static_cast<int>(x), static_cast<int>(y), static_cast<int>(l), static_cast<int>(a), argb);
  const float fx0 = x * k_, fy0 = y * k_, fx1 = (x + l) * k_, fy1 = (y + a) * k_;
  const float r = std::min({raio * k_, (fx1 - fx0) / 2, (fy1 - fy0) / 2});
  const int x0 = std::max(0, static_cast<int>(std::floor(fx0))), x1 = std::min(static_cast<int>(largura_), static_cast<int>(std::ceil(fx1)));
  const int y0 = std::max(0, static_cast<int>(std::floor(fy0))), y1 = std::min(static_cast<int>(altura_), static_cast<int>(std::ceil(fy1)));
  if (x0 >= x1 || y0 >= y1 || !(argb >> 24)) return;
  marcar(x0, y0, x1, y1);
  const unsigned alfa = argb >> 24;
  for (int yy = y0; yy < y1; yy++) {
    uint32_t* p = px_.data() + static_cast<size_t>(yy) * largura_;
    const float cy = static_cast<float>(yy) + 0.5f;
    // Cobertura vertical da linha (bordas de cima e de baixo fora do pixel inteiro).
    const float cobv = std::clamp(std::min(cy + 0.5f - fy0, fy1 - (cy - 0.5f)), 0.0f, 1.0f);
    const bool canto = cy < fy0 + r || cy > fy1 - r;
    if (!canto) {
      const unsigned av = static_cast<unsigned>(static_cast<float>(alfa) * cobv + 0.5f);
      // as pontas da linha com a borda suave; o meio de uma vez
      const float cx0 = static_cast<float>(x0) + 0.5f, cx1 = static_cast<float>(x1 - 1) + 0.5f;
      const unsigned a0 = static_cast<unsigned>(static_cast<float>(av) * std::clamp(cx0 + 0.5f - fx0, 0.0f, 1.0f) + 0.5f);
      const unsigned a1 = static_cast<unsigned>(static_cast<float>(av) * std::clamp(fx1 - (cx1 - 0.5f), 0.0f, 1.0f) + 0.5f);
      p[x0] = sobre_app(p[x0], argb, a0);
      if (x1 - 1 > x0) p[x1 - 1] = sobre_app(p[x1 - 1], argb, a1);
      if (x1 - x0 > 2) misturar_trecho(p + x0 + 1, x1 - x0 - 2, argb, av);
      continue;
    }
    const float ccy = cy < fy0 + r ? fy0 + r : fy1 - r;
    const int xa = std::min(x1, static_cast<int>(std::ceil(fx0 + r)) + 1), xb = std::max(xa, static_cast<int>(std::floor(fx1 - r)) - 1);
    const auto ponta = [&](int xx) {
      const float cx = static_cast<float>(xx) + 0.5f;
      float cob;
      if (cx < fx0 + r || cx > fx1 - r) {
        const float ccx = cx < fx0 + r ? fx0 + r : fx1 - r;
        const float d = std::sqrt((cx - ccx) * (cx - ccx) + (cy - ccy) * (cy - ccy));
        cob = std::clamp(r - d + 0.5f, 0.0f, 1.0f);
      } else {
        cob = cobv;
      }
      if (cob > 0) p[xx] = sobre_app(p[xx], argb, static_cast<unsigned>(static_cast<float>(alfa) * cob + 0.5f));
    };
    for (int xx = x0; xx < xa; xx++) ponta(xx);
    if (xb > xa) misturar_trecho(p + xa, xb - xa, argb, static_cast<unsigned>(static_cast<float>(alfa) * cobv + 0.5f));
    for (int xx = std::max(xa, xb); xx < x1; xx++) ponta(xx);
  }
}

void Tela::gradiente(float fy0, float fy1, uint32_t c0, uint32_t c1) {
  if (!app_) return retangulo(0, static_cast<int>(fy0), static_cast<int>(largura_), static_cast<int>(fy1 - fy0), c0);
  const int y0 = std::max(0, px(fy0)), y1 = std::min(static_cast<int>(altura_), px(fy1));
  if (y0 >= y1) return;
  marcar(0, y0, static_cast<int>(largura_), y1);
  const int n = std::max(1, y1 - y0 - 1);
  for (int y = y0; y < y1; y++) {
    const unsigned t = static_cast<unsigned>((y - y0) * 256 / n);
    uint32_t c = 0;
    for (int s = 0; s < 32; s += 8) {
      const unsigned a = (c0 >> s) & 255, b = (c1 >> s) & 255;
      c |= ((a * (256 - t) + b * t) >> 8) << s;
    }
    encher(px_.data() + static_cast<size_t>(y) * largura_, largura_, c);
  }
}

void Tela::imagem(int xp, int yp, const uint32_t* img, int l, int a, bool alfa, unsigned mult) {
  const int x0 = std::max(xp, 0), y0 = std::max(yp, 0);
  const int x1 = std::min(xp + l, static_cast<int>(largura_)), y1 = std::min(yp + a, static_cast<int>(altura_));
  if (x0 >= x1 || y0 >= y1) return;
  if (app_) marcar(x0, y0, x1, y1);
  for (int y = y0; y < y1; y++) {
    const uint32_t* s = img + static_cast<size_t>(y - yp) * l + (x0 - xp);
    uint32_t* d = px_.data() + static_cast<size_t>(y) * largura_ + x0;
    if (!alfa) {
      std::memcpy(d, s, static_cast<size_t>(x1 - x0) * 4);
      continue;
    }
    if (mult >= 255) {
      // De 4 em 4: os quatro opacos são copiados e os quatro transparentes pulados (a maior parte de um ícone ou de uma
      // capa); só a borda passa pela mistura.
      const int n = x1 - x0;
      int x = 0;
      for (; x + 4 <= n; x += 4) {
        const uint32_t e = s[x] & s[x + 1] & s[x + 2] & s[x + 3], o = s[x] | s[x + 1] | s[x + 2] | s[x + 3];
        if ((e >> 24) == 255) {
          std::memcpy(d + x, s + x, 16);
          continue;
        }
        if (!(o >> 24)) continue;
        for (int k = x; k < x + 4; k++) {
          const uint32_t v = s[k];
          const unsigned av = v >> 24;
          if (av == 255) d[k] = v;
          else if (av) d[k] = app_ ? sobre_app(d[k], v, av) : sobre(d[k], v, av);
        }
      }
      for (; x < n; x++) {
        const uint32_t v = s[x];
        const unsigned av = v >> 24;
        if (av == 255) d[x] = v;
        else if (av) d[x] = app_ ? sobre_app(d[x], v, av) : sobre(d[x], v, av);
      }
    } else {
      const unsigned m2 = a256(mult);
      for (int x = 0; x < x1 - x0; x++) {
        const unsigned av = ((s[x] >> 24) * m2) >> 8;
        if (av) d[x] = app_ ? sobre_app(d[x], s[x], av) : sobre(d[x], s[x], av);
      }
    }
  }
}

// Prompt L: d·(255−a) + s·a, dividido por 255 com arredondamento, byte a byte (a mesma conta do misturar_trecho).
static void misturar_linha(uint32_t* p, const uint32_t* s, size_t n, unsigned a) {
  size_t i = 0;
#if defined(__aarch64__) && defined(__ARM_NEON)
  const uint8x8_t a8 = vdup_n_u8(static_cast<uint8_t>(a)), ia8 = vdup_n_u8(static_cast<uint8_t>(255 - a));
  for (; i + 4 <= n; i += 4) {
    const uint8x16_t d = vld1q_u8(reinterpret_cast<const uint8_t*>(p + i)), c = vld1q_u8(reinterpret_cast<const uint8_t*>(s + i));
    const uint16x8_t lo = vmlal_u8(vmull_u8(vget_low_u8(c), a8), vget_low_u8(d), ia8);
    const uint16x8_t hi = vmlal_u8(vmull_u8(vget_high_u8(c), a8), vget_high_u8(d), ia8);
    const uint8x8_t rl = vraddhn_u16(lo, vrshrq_n_u16(lo, 8)), rh = vraddhn_u16(hi, vrshrq_n_u16(hi, 8));
    vst1q_u8(reinterpret_cast<uint8_t*>(p + i), vcombine_u8(rl, rh));
  }
#endif
  uint8_t* b = reinterpret_cast<uint8_t*>(p);
  const uint8_t* c = reinterpret_cast<const uint8_t*>(s);
  for (size_t k = i * 4; k < n * 4; k++) {
    const unsigned v = static_cast<unsigned>(b[k]) * (255 - a) + static_cast<unsigned>(c[k]) * a;
    b[k] = static_cast<uint8_t>((v + ((v + 128) >> 8) + 128) >> 8);
  }
}

void Tela::cobrir(const uint32_t* img, unsigned alfa) {
  if (!alfa) return;
  const size_t n = static_cast<size_t>(largura_) * altura_;
  if (app_) marcar(0, 0, static_cast<int>(largura_), static_cast<int>(altura_));
  if (alfa >= 255) return static_cast<void>(std::memcpy(px_.data(), img, n * 4));
  misturar_linha(px_.data(), img, n, alfa);
}

uint32_t* Tela::linha_px(int yp, int x0p, int x1p) {
  if (yp < 0 || yp >= static_cast<int>(altura_)) return nullptr;
  if (app_) marcar(x0p, yp, x1p, yp + 1);
  return px_.data() + static_cast<size_t>(yp) * largura_;
}

// ---------------------------------------------------------------- texto
int Tela::texto_8x8(int x, int y, const std::string& utf8, uint32_t argb, int escala) {
  int cx = x, cy = y, maior = 0;
  for (char32_t cp : utf8_para_u32(utf8)) {
    if (cp == U'\n') {
      maior = std::max(maior, cx - x);
      cx = x;
      cy += 10 * escala;
      continue;
    }
    const char* g = glifo(cp);
    for (int linha = 0; linha < 8; linha++) {
      unsigned bits = static_cast<unsigned char>(g[linha]);
      for (int col = 0; col < 8; col++)
        if (bits & (1u << col))
          for (int ey = 0; ey < escala; ey++)
            for (int ex = 0; ex < escala; ex++) ponto(cx + col * escala + ex, cy + linha * escala + ey, argb);
    }
    cx += 8 * escala;
  }
  return std::max(maior, cx - x);
}

// O tamanho de cada escala de antes na fonte nova (a 8×8 tinha 8 pontos por escala; a linha nova tem um pouco mais).
static float tam_da_escala(int escala) { return escala <= 1 ? 11.0f : escala == 2 ? 20.0f : 9.5f * static_cast<float>(escala); }

int Tela::texto(int x, int y, const std::string& utf8, uint32_t argb, int escala) {
  if (!app_) {
    if (diario) diario->push_back({x, y, argb, utf8, static_cast<float>(largura_texto(utf8, escala)), static_cast<float>(8 * escala),
                                   static_cast<float>(x), static_cast<float>(y), static_cast<float>(8 * escala), 1});
    return texto_8x8(x, y, utf8, argb, escala);
  }
  Letra l;
  l.tam = tam_da_escala(escala);
  // o meio da linha nova no meio da célula de 8 pontos de antes
  const float dy = (l.tam * letra_ - 8.0f * static_cast<float>(escala)) / 2;
  const size_t antes = diario ? diario->size() : 0;
  escrever(static_cast<float>(x), static_cast<float>(y) - dy, utf8, argb, l);
  if (diario && diario->size() > antes) return static_cast<int>(std::ceil(diario->back().l));
  return static_cast<int>(std::ceil(medir(utf8, l.tam)));
}

int Tela::texto_sombra(int x, int y, const std::string& utf8, uint32_t argb, int escala) {
  if (!app_) {
    texto(x + 1, y + 1, utf8, cor::Sombra, escala);
    return texto(x, y, utf8, argb, escala);
  }
  Letra l;
  l.tam = tam_da_escala(escala);
  l.sombra = true;
  const float dy = (l.tam * letra_ - 8.0f * static_cast<float>(escala)) / 2;
  escrever(static_cast<float>(x), static_cast<float>(y) - dy, utf8, argb, l);
  return static_cast<int>(std::ceil(medir(utf8, l.tam)));
}

int Tela::largura_texto(const std::string& utf8, int escala) {
  int maior = 0, atual = 0;
  for (char32_t cp : utf8_para_u32(utf8)) {
    if (cp == U'\n') {
      maior = std::max(maior, atual);
      atual = 0;
    } else {
      atual += 8 * escala;
    }
  }
  return std::max(maior, atual);
}

float Tela::altura_linha(float tam) const {
  if (!app_) return tam;
  return tam * letra_;
}

// Um "tamanho" em pixels: na fonte lisa, a altura da linha; na 8×8 de reserva, o tamanho do ponto da letra.
float Tela::linha_px_(const std::u32string& u, int px, bool forte) {
  if (fonte_lisa()) return fonte_->largura(u, forte, px);
  return static_cast<float>(u.size()) * 8.0f * static_cast<float>(px);
}

void Tela::desenhar_linha(float x, float y, const std::u32string& u, uint32_t argb, int px, bool forte) {
  const unsigned alfa = argb >> 24;
  if (!alfa) return;
  const int W = static_cast<int>(largura_), H = static_cast<int>(altura_);
  if (!fonte_lisa()) {   // a reserva: a 8×8 com cada ponto de px × px pixels
    int cx = static_cast<int>(std::lround(x)), cy = static_cast<int>(std::lround(y)) + px;   // uma linha de 10: 1 em cima
    marcar(cx, cy, cx + static_cast<int>(u.size()) * 8 * px, cy + 8 * px);
    for (char32_t cp : u) {
      const char* g = glifo(cp);
      for (int linha = 0; linha < 8; linha++) {
        const unsigned bits = static_cast<unsigned char>(g[linha]);
        for (int col = 0; col < 8; col++)
          if (bits & (1u << col))
            for (int ey = 0; ey < px; ey++) {
              const int yy = cy + linha * px + ey;
              if (yy < 0 || yy >= H) continue;
              uint32_t* p = px_.data() + static_cast<size_t>(yy) * largura_;
              for (int ex = 0; ex < px; ex++) {
                const int xx = cx + col * px + ex;
                if (xx >= 0 && xx < W) p[xx] = sobre(p[xx], argb, alfa);
              }
            }
      }
      cx += 8 * px;
    }
    return;
  }
  const int base = static_cast<int>(std::lround(y + fonte_->subida(forte, px)));
  const uint32_t a2 = a256(alfa), cor_op = argb | 0xFF000000u;
  float pena = x;
  int ant = 0;
  for (char32_t cp : u) {
    const Fonte::Glifo& g = fonte_->glifo(cp, forte, px);
    pena += fonte_->kern(ant, g.indice, forte, px);
    ant = g.indice;
    const int gx = static_cast<int>(std::lround(pena)) + g.x0, gy = base + g.y0;
    pena += g.avanco;
    if (!g.l) continue;
    const int c0 = std::max(0, -gx), c1 = std::min(g.l, W - gx), l0 = std::max(0, -gy), l1 = std::min(g.a, H - gy);
    if (c0 >= c1 || l0 >= l1) continue;
    marcar(gx + c0, gy + l0, gx + c1, gy + l1);
    for (int r = l0; r < l1; r++) {
      const uint8_t* cob = g.cob.data() + static_cast<size_t>(r) * g.l;
      uint32_t* p = px_.data() + static_cast<size_t>(gy + r) * largura_ + gx;
      for (int c = c0; c < c1; c++) {
        const unsigned v = cob[c];
        if (!v) continue;
        const uint32_t d = p[c];
        if ((d >> 24) == 255) {   // o normal: a tela opaca (a lista, a barra); a conta rápida, sem divisão
          const uint32_t av = (a256(v) * a2) >> 8;
          p[c] = av >= 256 ? cor_op : mistura_rapida(d, cor_op, av);
        } else {
          p[c] = sobre(d, argb, alfa == 255 ? v : v * alfa / 255);
        }
      }
    }
  }
}

float Tela::medir(const std::string& utf8, float tam, bool forte) {
  if (!app_) return static_cast<float>(largura_texto(utf8, std::max(1, static_cast<int>(std::lround(tam / 11)))));
  const bool lisa = fonte_lisa();
  const int p = lisa ? std::max(6, static_cast<int>(std::lround(tam * letra_ * k_))) : std::max(1, static_cast<int>(std::lround(tam * letra_ / 11 * k_)));
  float maior = 0;
  std::u32string linha;
  for (char32_t c : utf8_para_u32(utf8) + U'\n') {
    if (c != U'\n') {
      linha.push_back(c);
      continue;
    }
    maior = std::max(maior, linha_px_(linha, p, forte));
    linha.clear();
  }
  return maior / k_;
}

int Tela::medir_t(const std::string& utf8, int escala) {
  if (!app_) return largura_texto(utf8, escala);
  return static_cast<int>(std::ceil(medir(utf8, tam_da_escala(escala))));
}

// Quebra uma linha (sem "\n") por palavra, para caber em `lim` pixels no tamanho `p`.
template <class Medir>
static std::vector<std::u32string> quebrar_px(const std::u32string& u, float lim, Medir&& medir) {
  std::vector<std::u32string> r;
  std::u32string linha, palavra;
  const auto fecha = [&] {
    if (palavra.empty()) return;
    std::u32string junto = linha.empty() ? palavra : linha + U' ' + palavra;
    if (!linha.empty() && medir(junto) > lim) {
      r.push_back(linha);
      linha = palavra;
    } else {
      linha = junto;
    }
    palavra.clear();
  };
  for (char32_t c : u) {
    if (c == U' ') fecha();
    else palavra.push_back(c);
  }
  fecha();
  if (!linha.empty() || r.empty()) r.push_back(linha);
  return r;
}

std::vector<std::string> Tela::quebrar_l(const std::string& utf8, float largura, float tam, bool forte) {
  if (!app_) return quebrar(utf8, static_cast<size_t>(std::max(1.0f, largura / 8)));
  const bool lisa = fonte_lisa();
  const int p = lisa ? std::max(6, static_cast<int>(std::lround(tam * letra_ * k_))) : std::max(1, static_cast<int>(std::lround(tam * letra_ / 11 * k_)));
  std::vector<std::string> r;
  std::u32string par;
  for (char32_t c : utf8_para_u32(utf8) + U'\n') {
    if (c != U'\n') {
      par.push_back(c);
      continue;
    }
    for (auto& l : quebrar_px(par, largura * k_, [&](const std::u32string& t) { return linha_px_(t, p, forte); })) r.push_back(u32_para_utf8(l));
    par.clear();
  }
  return r;
}

float Tela::escrever(float x, float y, const std::string& utf8, uint32_t argb, const Letra& le) {
  if (!app_) {
    const int e = std::max(1, static_cast<int>(std::lround(le.tam / 11)));
    const int w = largura_texto(utf8, e);
    const int xi = le.alinhar == 1 ? static_cast<int>(x) - w / 2 : le.alinhar == 2 ? static_cast<int>(x) - w : static_cast<int>(x);
    if (le.sombra) texto_8x8(xi + 1, static_cast<int>(y) + 1, utf8, cor::Sombra, e);
    texto(xi, static_cast<int>(y), utf8, argb, e);
    return static_cast<float>(10 * e);
  }
  const bool lisa = fonte_lisa();
  // O tamanho de pixel: na fonte lisa a altura da linha; na reserva, o ponto da 8×8 (uma linha de 10 pontos dela).
  const auto px_de = [&](float tam) {
    return lisa ? std::max(6, static_cast<int>(std::lround(tam * letra_ * k_))) : std::max(1, static_cast<int>(std::lround(tam * letra_ / 11 * k_)));
  };
  const auto alt_px = [&](int p) { return lisa ? static_cast<float>(p) : 10.0f * static_cast<float>(p); };
  // Quanto cabe, em pontos: até a margem segura (do lado em que o texto cresce) e até a largura pedida.
  const float dir = kLogL - kMargemX, esq = kMargemX;
  float lim = le.alinhar == 0 ? dir - x : le.alinhar == 2 ? x - esq : 2 * std::min(x - esq, dir - x);
  if (le.largura_max > 0) lim = std::min(lim, le.largura_max);
  lim = std::max(lim, 1.0f);
  const float lim_px = lim * k_;

  std::vector<std::u32string> pars;
  {
    std::u32string par;
    for (char32_t c : utf8_para_u32(utf8) + U'\n') {
      if (c == U'\n') pars.push_back(par), par.clear();
      else par.push_back(c);
    }
  }
  const int p0 = px_de(le.tam);
  int p = p0;
  const auto maior = [&](int pp, const std::vector<std::u32string>& ls) {
    float m = 0;
    for (const auto& l : ls) m = std::max(m, linha_px_(l, pp, le.forte));
    return m;
  };
  std::vector<std::u32string> linhas = pars;
  // 1) diminui a letra até `encolher`; 2) se ainda não cabe, quebra a linha nesse tamanho; 3) uma palavra sozinha
  //    maior que tudo diminui mais (até a metade); 4) nunca corta: só passando de linhas_max a sobra vira "…".
  const int pmin = std::max(lisa ? 6 : 1, static_cast<int>(std::floor(static_cast<float>(p0) * le.encolher)));
  while (p > pmin && maior(p, linhas) > lim_px) p--;
  if (maior(p, linhas) > lim_px) {
    linhas.clear();
    for (const auto& par : pars)
      for (auto& l : quebrar_px(par, lim_px, [&](const std::u32string& t) { return linha_px_(t, p, le.forte); })) linhas.push_back(std::move(l));
    const int pmin2 = std::max(lisa ? 6 : 1, p0 / 2);
    while (p > pmin2 && maior(p, linhas) > lim_px) p--;
    if (static_cast<int>(linhas.size()) > std::max(1, le.linhas_max)) {
      linhas.resize(static_cast<size_t>(std::max(1, le.linhas_max)));
      linhas.back() += U'…';
      while (linhas.back().size() > 1 && linha_px_(linhas.back(), p, le.forte) > lim_px) linhas.back().erase(linhas.back().size() - 2, 1);
    }
  }
  const float lh = alt_px(p);
  float largura = 0;
  for (size_t i = 0; i < linhas.size(); i++) {
    const float w = linha_px_(linhas[i], p, le.forte);
    largura = std::max(largura, w);
    float xp = x * k_;
    if (le.alinhar == 1) xp -= w / 2;
    else if (le.alinhar == 2) xp -= w;
    xp = std::round(xp);
    const float yp = std::round(y * k_ + static_cast<float>(i) * lh);
    if (le.sombra) {
      const float d = std::max(1.0f, std::round(k_ * 0.5f));
      desenhar_linha(xp + d, yp + d, linhas[i], (cor::Sombra & 0xFF000000u) | 0x000000u, p, le.forte);
    }
    desenhar_linha(xp, yp, linhas[i], argb, p, le.forte);
  }
  const float altura = lh * static_cast<float>(linhas.size()) / k_;
  if (diario) {
    const float lp = largura / k_;
    const float x0 = le.alinhar == 1 ? x - lp / 2 : le.alinhar == 2 ? x - lp : x;
    diario->push_back({static_cast<int>(std::lround(x0)), static_cast<int>(std::lround(y)), argb, utf8, lp, altura, x0, y,
                       (lisa ? static_cast<float>(p) : static_cast<float>(p) * 11.0f) / k_ / letra_, static_cast<int>(linhas.size())});
  }
  return altura;
}

std::vector<std::string> Tela::quebrar(const std::string& utf8, size_t colunas) {
  std::vector<std::string> linhas;
  std::string linha, palavra;
  size_t tam_linha = 0, tam_palavra = 0;
  auto fecha_palavra = [&] {
    if (palavra.empty()) return;
    if (tam_linha && tam_linha + 1 + tam_palavra > colunas) {
      linhas.push_back(linha);
      linha.clear();
      tam_linha = 0;
    }
    if (tam_linha) {
      linha += ' ';
      tam_linha++;
    }
    linha += palavra;
    tam_linha += tam_palavra;
    palavra.clear();
    tam_palavra = 0;
  };
  for (size_t i = 0; i < utf8.size(); i++) {
    char c = utf8[i];
    if (c == ' ' || c == '\n') {
      fecha_palavra();
      if (c == '\n') {
        linhas.push_back(linha);
        linha.clear();
        tam_linha = 0;
      }
      continue;
    }
    palavra += c;
    if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) tam_palavra++;  // conta caracteres, não bytes
  }
  fecha_palavra();
  if (!linha.empty()) linhas.push_back(linha);
  return linhas;
}

}  // namespace rhemu::app
