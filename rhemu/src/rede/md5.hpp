// RH-Emu — MD5 (RFC 1321): é o resumo que o Drive dá de cada arquivo. Não serve para segurança, só para comparar.
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>

namespace rhemu::rede {

inline std::string md5(std::span<const uint8_t> d) {
  static constexpr uint8_t giro[16] = {7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21};
  static constexpr std::array<uint32_t, 64> k = {
      0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1,
      0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453,
      0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a, 0xfffa3942,
      0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05,
      0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665, 0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d,
      0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
  uint32_t h[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
  const auto bloco = [&](const uint8_t* p) {
    uint32_t a = h[0], b = h[1], c = h[2], e = h[3];
    for (uint32_t i = 0; i < 64; i++) {
      const uint32_t f = i < 16 ? (b & c) | (~b & e) : i < 32 ? (e & b) | (~e & c) : i < 48 ? b ^ c ^ e : c ^ (b | ~e);
      const uint32_t g = i < 16 ? i : i < 32 ? (5 * i + 1) & 15 : i < 48 ? (3 * i + 5) & 15 : 7 * i & 15;
      const uint32_t w = static_cast<uint32_t>(p[4 * g]) | static_cast<uint32_t>(p[4 * g + 1]) << 8 | static_cast<uint32_t>(p[4 * g + 2]) << 16 |
                         static_cast<uint32_t>(p[4 * g + 3]) << 24;
      const uint32_t s = giro[(i / 16) * 4 + i % 4], x = a + f + k[i] + w;
      a = e, e = c, c = b, b += x << s | x >> (32 - s);
    }
    h[0] += a, h[1] += b, h[2] += c, h[3] += e;
  };
  size_t i = 0;
  for (; i + 64 <= d.size(); i += 64) bloco(d.data() + i);
  uint8_t f[128] = {};
  const size_t resto = d.size() - i, total = resto < 56 ? 64 : 128;
  if (resto) std::memcpy(f, d.data() + i, resto);
  f[resto] = 0x80;
  const uint64_t bits = static_cast<uint64_t>(d.size()) * 8;
  for (int b = 0; b < 8; b++) f[total - 8 + static_cast<size_t>(b)] = static_cast<uint8_t>(bits >> 8 * b);
  bloco(f);
  if (total == 128) bloco(f + 64);
  static const char hx[] = "0123456789abcdef";
  std::string r;
  for (const uint32_t v : h)
    for (int b = 0; b < 4; b++) r += hx[v >> (8 * b + 4) & 15], r += hx[v >> 8 * b & 15];
  return r;
}

}  // namespace rhemu::rede
