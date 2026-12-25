#include "tela.hpp"

#include <algorithm>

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

void Tela::limpar(uint32_t argb) {
  std::fill(px_.begin(), px_.end(), argb);
  if (diario) diario->clear();
}

void Tela::ponto(int x, int y, uint32_t argb) {
  if (x < 0 || y < 0 || x >= static_cast<int>(largura_) || y >= static_cast<int>(altura_)) return;
  px_[static_cast<size_t>(y) * largura_ + x] = argb;
}

void Tela::retangulo(int x, int y, int l, int a, uint32_t argb) {
  int x0 = std::max(x, 0), y0 = std::max(y, 0);
  int x1 = std::min(x + l, static_cast<int>(largura_)), y1 = std::min(y + a, static_cast<int>(altura_));
  for (int yy = y0; yy < y1; yy++)
    std::fill(px_.begin() + static_cast<size_t>(yy) * largura_ + x0,
              px_.begin() + static_cast<size_t>(yy) * largura_ + std::max(x0, x1), argb);
}

int Tela::texto(int x, int y, const std::string& utf8, uint32_t argb, int escala) {
  int cx = x, cy = y, maior = 0;
  if (diario) diario->push_back({x, y, argb, utf8});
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

int Tela::texto_sombra(int x, int y, const std::string& utf8, uint32_t argb, int escala) {
  texto(x + 1, y + 1, utf8, cor::Sombra, escala);
  return texto(x, y, utf8, argb, escala);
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
