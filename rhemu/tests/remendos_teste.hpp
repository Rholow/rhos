// Prompt 4: patches feitos aqui, para os testes (IPS, BPS, UPS, xdelta sem compressão e PPF 3). Nenhum patch de fora.
#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace remendo_teste {

inline uint32_t crc32(const std::vector<uint8_t>& d) {
  uint32_t c = 0xFFFFFFFFu;
  for (const uint8_t b : d) {
    c ^= b;
    for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
  }
  return c ^ 0xFFFFFFFFu;
}
inline void por32(std::vector<uint8_t>& p, uint32_t v) {
  for (int k = 0; k < 4; k++) p.push_back(static_cast<uint8_t>(v >> (8 * k)));
}
inline void por_num(std::vector<uint8_t>& p, uint64_t v) {   // BPS e UPS
  for (;;) {
    const uint8_t x = v & 0x7F;
    v >>= 7;
    if (!v) return p.push_back(0x80 | x);
    p.push_back(x);
    v--;
  }
}

// IPS: os trechos diferentes (e o que cresce), com um RLE quando o trecho é um byte só repetido.
inline std::vector<uint8_t> ips(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
  std::vector<uint8_t> p = {'P', 'A', 'T', 'C', 'H'};
  for (size_t i = 0; i < b.size();) {
    if (i < a.size() && a[i] == b[i]) {
      i++;
      continue;
    }
    size_t f = i;
    while (f < b.size() && f - i < 0xFFFF && !(f < a.size() && a[f] == b[f])) f++;
    if (i == 0x454F46) i--;   // o "EOF"
    p.push_back(static_cast<uint8_t>(i >> 16)), p.push_back(static_cast<uint8_t>(i >> 8)), p.push_back(static_cast<uint8_t>(i));
    bool igual = f - i >= 4;
    for (size_t k = i; k < f && igual; k++) igual = b[k] == b[i];
    const size_t n = f - i;
    if (igual) {
      p.insert(p.end(), {0, 0, static_cast<uint8_t>(n >> 8), static_cast<uint8_t>(n), b[i]});
    } else {
      p.push_back(static_cast<uint8_t>(n >> 8)), p.push_back(static_cast<uint8_t>(n));
      p.insert(p.end(), b.begin() + static_cast<ptrdiff_t>(i), b.begin() + static_cast<ptrdiff_t>(f));
    }
    i = f;
  }
  p.insert(p.end(), {'E', 'O', 'F'});
  if (b.size() < a.size()) p.push_back(static_cast<uint8_t>(b.size() >> 16)), p.push_back(static_cast<uint8_t>(b.size() >> 8)), p.push_back(static_cast<uint8_t>(b.size()));
  return p;
}

// BPS: SourceRead onde é igual; TargetCopy nas repetições de um byte; SourceCopy quando o trecho está noutro lugar da
// origem (procura simples); TargetRead no resto.
inline std::vector<uint8_t> bps(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
  std::vector<uint8_t> p = {'B', 'P', 'S', '1'};
  por_num(p, a.size()), por_num(p, b.size()), por_num(p, 0);
  int64_t rs = 0, rt = 0;
  const auto acao = [&](unsigned tipo, size_t n) { por_num(p, ((n - 1) << 2) | tipo); };
  const auto rel = [&](int64_t& r, int64_t alvo) {
    const int64_t d = alvo - r;
    por_num(p, static_cast<uint64_t>(d < 0 ? -d : d) << 1 | (d < 0));
    r = alvo;
  };
  for (size_t i = 0; i < b.size();) {
    size_t n = 0;
    while (i + n < b.size() && i + n < a.size() && a[i + n] == b[i + n]) n++;
    if (n) {
      acao(0, n), i += n;
      continue;
    }
    while (i + n + 1 < b.size() && i > 0 && b[i + n] == b[i - 1]) n++;
    if (n >= 4) {
      acao(3, n), rel(rt, static_cast<int64_t>(i - 1)), rt += static_cast<int64_t>(n), i += n;
      continue;
    }
    size_t melhor = 0, onde = 0;
    for (size_t s = 0; s + 8 <= a.size(); s++) {
      size_t k = 0;
      while (s + k < a.size() && i + k < b.size() && a[s + k] == b[i + k]) k++;
      if (k > melhor) melhor = k, onde = s;
    }
    if (melhor >= 8) {
      acao(2, melhor), rel(rs, static_cast<int64_t>(onde)), rs += static_cast<int64_t>(melhor), i += melhor;
      continue;
    }
    n = 1;
    while (i + n < b.size() && !(i + n < a.size() && a[i + n] == b[i + n])) n++;
    acao(1, n), p.insert(p.end(), b.begin() + static_cast<ptrdiff_t>(i), b.begin() + static_cast<ptrdiff_t>(i + n)), i += n;
  }
  por32(p, crc32(a)), por32(p, crc32(b));
  por32(p, crc32(p));
  return p;
}

inline std::vector<uint8_t> ups(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
  std::vector<uint8_t> p = {'U', 'P', 'S', '1'};
  por_num(p, a.size()), por_num(p, b.size());
  const size_t n = std::max(a.size(), b.size());
  const auto x = [&](size_t i) -> uint8_t { return (i < a.size() ? a[i] : 0) ^ (i < b.size() ? b[i] : 0); };
  size_t ultimo = 0;
  for (size_t i = 0; i < n;) {
    if (!x(i)) {
      i++;
      continue;
    }
    por_num(p, i - ultimo);
    while (i < n && x(i)) p.push_back(x(i++));
    p.push_back(0), ultimo = ++i;
  }
  por32(p, crc32(a)), por32(p, crc32(b));
  por32(p, crc32(p));
  return p;
}

// xdelta (VCDIFF) numa janela só: COPY da origem onde é igual, ADD no resto, com o Adler-32 do xdelta3.
inline void por_vint(std::vector<uint8_t>& p, uint64_t v) {
  uint8_t t[10];
  int n = 0;
  do t[n++] = v & 0x7F, v >>= 7;
  while (v);
  while (n--) p.push_back(static_cast<uint8_t>(t[n] | (n ? 0x80 : 0)));
}
inline std::vector<uint8_t> xdelta(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
  std::vector<uint8_t> dados, ins, ends;
  for (size_t i = 0; i < b.size();) {
    size_t n = 0;
    while (i + n < b.size() && i + n < a.size() && a[i + n] == b[i + n]) n++;
    if (n >= 4) {
      ins.push_back(19), por_vint(ins, n), por_vint(ends, i), i += n;   // COPY, tamanho a seguir, modo 0 (VCD_SELF)
      continue;
    }
    n = 1;
    while (i + n < b.size() && !(i + n + 3 < a.size() && i + n + 3 < b.size() && !std::memcmp(&a[i + n], &b[i + n], 4))) n++;
    ins.push_back(1), por_vint(ins, n), dados.insert(dados.end(), b.begin() + static_cast<ptrdiff_t>(i), b.begin() + static_cast<ptrdiff_t>(i + n)), i += n;
  }
  uint32_t s1 = 1, s2 = 0;
  for (const uint8_t x : b) s1 = (s1 + x) % 65521, s2 = (s2 + s1) % 65521;
  std::vector<uint8_t> corpo;
  por_vint(corpo, b.size()), corpo.push_back(0);
  por_vint(corpo, dados.size()), por_vint(corpo, ins.size()), por_vint(corpo, ends.size());
  const uint32_t soma = s2 << 16 | s1;
  for (int k = 3; k >= 0; k--) corpo.push_back(static_cast<uint8_t>(soma >> (8 * k)));
  corpo.insert(corpo.end(), dados.begin(), dados.end()), corpo.insert(corpo.end(), ins.begin(), ins.end()), corpo.insert(corpo.end(), ends.begin(), ends.end());
  std::vector<uint8_t> p = {0xD6, 0xC3, 0xC4, 0, 0, 1 | 4};
  por_vint(p, a.size()), por_vint(p, 0), por_vint(p, corpo.size());
  p.insert(p.end(), corpo.begin(), corpo.end());
  return p;
}

// PPF 3 com o bloco de conferência (os 1024 bytes em 0x9320, como numa imagem BIN) quando a origem é grande o bastante.
inline std::vector<uint8_t> ppf3(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
  std::vector<uint8_t> p = {'P', 'P', 'F', '3', '0', 2};
  std::string d = "patch de teste do RH-Emu";
  d.resize(50, ' ');
  p.insert(p.end(), d.begin(), d.end());
  const bool bloco = a.size() >= 0x9320 + 1024;
  p.insert(p.end(), {0, static_cast<uint8_t>(bloco), 0, 0});
  if (bloco) p.insert(p.end(), a.begin() + 0x9320, a.begin() + 0x9320 + 1024);
  for (size_t i = 0; i < b.size();) {
    if (i < a.size() && a[i] == b[i]) {
      i++;
      continue;
    }
    size_t n = 0;
    while (i + n < b.size() && n < 255 && !(i + n < a.size() && a[i + n] == b[i + n])) n++;
    for (int k = 0; k < 8; k++) p.push_back(static_cast<uint8_t>(static_cast<uint64_t>(i) >> (8 * k)));
    p.push_back(static_cast<uint8_t>(n));
    p.insert(p.end(), b.begin() + static_cast<ptrdiff_t>(i), b.begin() + static_cast<ptrdiff_t>(i + n));
    i += n;
  }
  return p;
}

}  // namespace remendo_teste
