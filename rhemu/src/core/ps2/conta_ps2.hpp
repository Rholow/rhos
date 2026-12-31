// RH-Emu — as contas de ponto flutuante do PS2 bit a bit, com inteiros (D-447). O console não segue a IEEE 754: não há infinito nem NaN (o
// expoente 255 é um número como os outros), número pequeno demais é zero, e o último bit sai do jeito que os circuitos dele cortam a conta:
//   soma: os bits do número menor que passam do bit de guarda se perdem;
//   multiplicação: Booth de base 4 com as oito parcelas de baixo somadas em árvore, sem os 15 bits de baixo. Pode dar um a menos, e a
//     ordem dos fatores importa;
//   divisão e raiz: SRT de base 2, com o resto em duas partes (soma e vai-um) e sem o acerto do fim.
// É caro para o caminho comum (as VUs e a FPU usam a conta do processador, D-101): serve à EFU, que é rara e se confere no
// ps2autotests (vu/lower/efu). Que o multiplicador é de Booth com árvore cortada está anotado no PCSX2 (iFPU.cpp); o modelo é o que a
// comunidade dele levantou, escrito aqui de novo e conferido contra os resultados do console.
#pragma once
#include <cstdint>
#include <utility>

namespace rhemu::ps2::conta {

constexpr uint32_t kSinal = 0x80000000u, kMaior = 0x7FFFFFFFu, kUm = 0x3F800000u;
constexpr int expoente(uint32_t a) { return (int)(a >> 23 & 255); }
constexpr uint32_t mantissa(uint32_t a) { return (a & 0x7FFFFF) | 0x800000; }
constexpr uint32_t montar(uint32_t sinal, int e, uint32_t m) { return e <= 0 ? sinal : e > 255 ? sinal | kMaior : sinal | (uint32_t)e << 23 | (m & 0x7FFFFF); }

constexpr uint32_t soma(uint32_t a, uint32_t b) {
    if (!expoente(a) || !expoente(b)) return expoente(a) ? a : expoente(b) ? b : a & b & kSinal;
    if (expoente(a) < expoente(b)) std::swap(a, b);
    int e = expoente(a);
    const int d = e - expoente(b);
    if (d >= 25) return a;
    // Um bit de guarda: o menor perde o que fica abaixo dele.
    const int64_t x = (int64_t)mantissa(a) << 1, y = (int64_t)(mantissa(b) << 1 >> d), s = (a & kSinal ? -x : x) + (b & kSinal ? -y : y);
    if (!s) return 0;
    const uint32_t sinal = s < 0 ? kSinal : 0;
    uint32_t m = (uint32_t)(s < 0 ? -s : s);
    const int alto = 31 - __builtin_clz(m);   // 24 = nada a acertar
    e += alto - 24;
    m = alto >= 23 ? m >> (alto - 23) : m << (23 - alto);
    return montar(sinal, e, m);
}
constexpr uint32_t menos(uint32_t a, uint32_t b) { return soma(a, b ^ kSinal); }

struct Par { uint32_t s, v; };   // um número em duas partes: soma e vai-um
constexpr Par somar3(uint32_t a, uint32_t b, uint32_t c) { const uint32_t u = a ^ b; return {u ^ c, ((u & c) | (a & b)) << 1}; }
constexpr uint32_t vezes(uint32_t a, uint32_t b) {
    const uint32_t sinal = (a ^ b) & kSinal;
    if (!expoente(a) || !expoente(b)) return sinal;
    const uint32_t ma = mantissa(a), mb = mantissa(b);
    uint32_t p[8] = {}, n[8] = {};   // as parcelas de Booth dos 16 bits de baixo de `b`: 0, ±a e ±2a
    for (uint32_t k = 0; k < 8; k++) {
        const uint32_t t = (k ? mb >> (2 * k - 1) : mb << 1) & 7, um = 1u << 2 * k, nega = t >= 4 && t <= 6 ? ~0u : 0;
        uint32_t x = ma << 2 * k;
        if (t == 3 || t == 4) x += x;
        x ^= nega & (0u - um);
        p[k] = t >= 1 && t <= 6 ? x : 0, n[k] = nega & um;
    }
    const Par a0 = somar3(p[1], p[2], p[3]);
    Par a1 = somar3(p[4] & ~0x7FFu, p[5] & ~0xFFFu, p[6]);
    a1.v |= n[6], a1.s |= p[5] & 0x800;
    p[7] |= (p[5] & 0x400) + n[5];
    const Par b0 = somar3(p[0], a0.s, a0.v), b1 = somar3(p[7], a1.s, a1.v), c = somar3(b0.v, b1.s, b1.v), d = somar3(b0.s, c.s, c.v);
    const uint32_t baixo = (d.s & ~0x7FFFu) + ((d.v + n[7]) & ~0x7FFFu);
    uint64_t r = (uint64_t)ma * mb;
    r -= (baixo ^ (uint32_t)r) & 0x8000;
    const int passa = (int)(r >> 47);
    return montar(sinal, expoente(a) + expoente(b) - 127 + passa, (uint32_t)(r >> (23 + passa)));
}

// O próximo algarismo (-1, 0 ou 1), olhando só o alto do resto.
constexpr int algarismo(Par r) {
    constexpr uint32_t m = (1u << 24) - 1;
    const int32_t t = (int32_t)(((r.s & ~m) + r.v) | (r.s & m));
    return t >= 1 << 23 ? 1 : t < -(1 << 24) ? -1 : 0;
}
constexpr void passo(Par& r, int& d, uint32_t tira) {   // resto = 2 * (resto - d * tira)
    r.v += d > 0;
    const Par n = somar3(r.s, r.v, d > 0 ? ~tira : d < 0 ? tira : 0);
    d = algarismo(d ? n : r);
    r = {n.s << 1, n.v << 1};
}
constexpr uint32_t dividir(uint32_t a, uint32_t b) {
    const uint32_t sinal = (a ^ b) & kSinal;
    if (!expoente(b)) return sinal | kMaior;
    if (!expoente(a)) return sinal;
    Par r{mantissa(a) << 2, 0};
    const uint32_t mb = mantissa(b) << 2;
    uint32_t q = 0;
    int d = 1;
    for (int i = 0; i < 25; i++) q = (q << 1) + (uint32_t)d, passo(r, d, mb);
    const uint32_t passa = q >> 24;
    return montar(sinal, expoente(a) - expoente(b) + 126 + (int)passa, q >> passa);
}
constexpr uint32_t raiz(uint32_t a) {   // o sinal não conta
    const int e = expoente(a);
    if (!e) return 0;
    Par r{mantissa(a) << (e & 1 ? 1 : 2), 0};
    uint32_t q = 0;
    int d = 1;
    for (int i = 0; i < 25; i++) {
        const uint32_t tira = q + ((uint32_t)d << (24 - i));
        q += (uint32_t)d << (25 - i);
        passo(r, d, tira);
    }
    return montar(0, (e + 127) >> 1, q >> 2);
}

}  // namespace rhemu::ps2::conta
