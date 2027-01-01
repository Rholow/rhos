// RH-Emu — montador das nossas ROMs de N64 (teste_n64, teste_video_thread) e o programa que briga com o RDP (D-423).
#pragma once
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <random>
#include <string>
#include <vector>

namespace n64_rom {
struct Montador {
    std::vector<uint32_t> w;
    void i(uint32_t v) { w.push_back(v); }
    void li(int r, uint32_t v) { i(0x3C000000 | (uint32_t)r << 16 | v >> 16), i(0x34000000 | (uint32_t)r << 21 | (uint32_t)r << 16 | (v & 0xFFFF)); }
    void sw(int r, int off, int b) { i(0xAC000000 | (uint32_t)b << 21 | (uint32_t)r << 16 | ((uint32_t)off & 0xFFFF)); }
    void lw(int r, int off, int b) { i(0x8C000000 | (uint32_t)b << 21 | (uint32_t)r << 16 | ((uint32_t)off & 0xFFFF)); }
    size_t aqui() const { return w.size(); }
    void bne(int r, size_t para) { i(0x14000000 | (uint32_t)r << 21 | (uint32_t)(((int)para - (int)w.size() - 1) & 0xFFFF)), i(0); }
    void beq(int r, size_t para) { i(0x10000000 | (uint32_t)r << 21 | (uint32_t)(((int)para - (int)w.size() - 1) & 0xFFFF)), i(0); }
    void por(uint32_t e, uint32_t v) { li(8, e), li(9, v), sw(9, 0, 8); }
    void espera(uint32_t e, uint32_t m) {   // até os bits apagarem
        li(8, e);
        const size_t a = aqui();
        lw(9, 0, 8), i(0x31290000 | m), bne(9, a);
    }
    void bloco(uint32_t e, std::initializer_list<uint32_t> v) { for (uint32_t x : v) por(e, x), e += 4; }
    void pi(uint32_t ram, uint32_t cart, uint32_t n, bool para_cart) {
        por(0xA4600000, ram), por(0xA4600004, cart), por(para_cart ? 0xA4600008 : 0xA460000C, n - 1), espera(0xA4600010, 3);
    }
    void si(uint32_t ram, bool para_pif) { por(0xA4800000, ram), por(para_pif ? 0xA4800010 : 0xA4800004, 0x1FC007C0), espera(0xA4800018, 3); }
};

// Grava a ROM: o programa na DMEM (menos de 0x3F0 palavras) e, de 0x1000 em diante, os dados.
inline std::string gravar(const std::string& arq, const Montador& m, const std::vector<uint32_t>& dados, int save = 0) {
    std::vector<uint8_t> r(0x101000);
    const auto g = [&](size_t o, uint32_t v) { for (int k = 0; k < 4; k++) r[o + (size_t)k] = (uint8_t)(v >> (24 - 8 * k)); };
    g(0, 0x80371240), g(4, 0xF), g(8, 0x80000400);
    std::memcpy(&r[0x20], "TESTE DO RH-EMU     ", 20);
    std::memcpy(&r[0x3B], "NEDE", 4), r[0x3F] = (uint8_t)(save << 4);
    if (m.w.size() >= 0x3F0 || dados.size() * 4 > 0x100000) return {};
    for (size_t k = 0; k < m.w.size(); k++) g(0x40 + 4 * k, m.w[k]);
    for (size_t k = 0; k < dados.size(); k++) g(0x1000 + 4 * k, dados[k]);
    std::filesystem::create_directories(std::filesystem::path(arq).parent_path());
    std::ofstream(arq, std::ios::binary).write(reinterpret_cast<const char*>(r.data()), (std::streamsize)r.size());
    return arq;
}

// Oito listas de comandos sorteadas (dois quadros, profundidade, texturas lidas do próprio quadro). Sem esperar o RDP, a CPU lê e
// grava em endereços sorteados do megabyte onde ele pinta, direto e pela TLB, com DMA do cartucho e do RSP no meio. A soma do que
// ela leu fica na RAM e vai parar no estado salvo.
inline std::string rdp_disputado(const std::string& arq, uint32_t semente = 1) {
    constexpr uint32_t kListas = 8, kPalavras = 0x4000 / 4, kQuadro[2] = {0x300040, 0x340040}, kProf = 0x3A0010;
    std::mt19937 sorte(semente);
    const auto g = [&] { return (uint32_t)sorte(); };
    const auto R = [&](uint32_t n) { return (uint32_t)(g() % n); };
    std::vector<uint32_t> d(kListas * kPalavras);
    uint32_t fim[kListas];
    for (uint32_t l = 0; l < kListas; l++) {
        std::vector<uint32_t> w;
        const auto manda = [&](std::initializer_list<uint32_t> v) { w.insert(w.end(), v); };
        const uint32_t fb = kQuadro[l & 1];
        manda({0x3F000000 | 2 << 19 | 319, fb}), manda({0x3E000000, kProf}), manda({0x2D000000, (320 * 4) << 12 | 240 * 4});
        manda({0x2F000000 | 3 << 20, 0}), manda({0x37000000, g()}), manda({0x36000000 | (319 * 4) << 12 | 239 * 4, 0});
        const uint32_t formas = 8 + R(16);
        for (uint32_t k = 0; k < formas; k++) {
            if (!R(6)) {   // textura, muitas vezes do que acabou de ser pintado
                manda({0x3D000000 | 2u << 19 | 319, R(2) ? fb + R(0x20000) * 2 : 0x3E0000u});
                manda({0x35000000 | 2 << 19 | 8 << 9, 7u << 24}), manda({0x34000000, 7u << 24 | (31 << 2) << 12 | 31 << 2});
                manda({0x35000000 | R(5) << 21 | R(4) << 19 | 8 << 9, R(4) << 18 | R(7) << 14 | R(16) << 10 | R(4) << 8 | R(7) << 4 | R(16)}), manda({0x32000000, (31 << 2) << 12 | 31 << 2});
            }
            if (!R(3)) manda({0x2F000000 | R(2) << 20 | (g() & 0x000FFFF0), g()}), manda({0x3C000000 | (g() & 0xFFFFFF), g()});
            for (uint32_t c : {0x38u, 0x39u, 0x3Bu}) if (!R(4)) manda({c << 24, g()});
            if (!R(4)) manda({0x3A000000 | R(0x2000), g()});
            if (!R(12)) manda({0x3E000000, kProf + (R(2) << 12)});
            if (!R(3)) {
                const uint32_t x = R(300 * 4), y = R(230 * 4);
                manda({0x24000000u | (x + 4 + R(400)) << 12 | (y + 4 + R(200)), x << 12 | y, g(), R(4096) << 16 | R(4096)});
                continue;
            }
            uint32_t t[44] = {};
            const bool vira = R(2);
            const uint32_t yh = R(900), ym = yh + R(80), yl = ym + R(80), xm = R(320u << 16), lado = (8 + R(60)) << 16, xo = vira ? xm + lado : xm - lado;
            const auto inc = [&] { return (uint32_t)((int32_t)R(0x20000) - 0x10000) << 2; };
            t[0] = 0x0F000000 | (uint32_t)vira << 23 | yl, t[1] = ym << 16 | yh, t[2] = xo & 0x0FFFFFFF, t[3] = inc() & ~7u;
            t[4] = xm & 0x0FFFFFFF, t[5] = inc() & ~7u, t[6] = xm & 0x0FFFFFFF, t[7] = inc() & ~7u;
            for (int n = 8; n < 40; n++) t[n] = g();
            for (int n : {10, 11, 26, 27}) t[n] = (R(64) - 32) << 16 | ((R(64) - 32) & 0xFFFF);
            t[25] = (0x1000 + R(0x6000)) << 16, t[40] = R(0x7FFF0000), t[41] = (uint32_t)((int32_t)R(0x1000000) - 0x800000), t[42] = t[43] = (uint32_t)((int32_t)R(0x1000000) - 0x800000);
            if (w.size() + 60 > kPalavras) break;
            w.insert(w.end(), t, t + 44);
        }
        manda({0x29000000, 0});
        fim[l] = (uint32_t)w.size() * 4;
        std::copy(w.begin(), w.end(), d.begin() + l * kPalavras);
    }

    Montador m;
    const auto r3 = [&](uint32_t f, int rd, int rs, int rt) { m.i((uint32_t)rs << 21 | (uint32_t)rt << 16 | (uint32_t)rd << 11 | f); };
    const auto desl = [&](uint32_t f, int rd, int rt, uint32_t n) { m.i((uint32_t)rt << 16 | (uint32_t)rd << 11 | n << 6 | f); };
    const auto xorshift = [&] { desl(0, 9, 16, 13), r3(0x26, 16, 16, 9), desl(2, 9, 16, 17), r3(0x26, 16, 16, 9), desl(0, 9, 16, 5), r3(0x26, 16, 16, 9); };
    m.pi(0x400000, 0x10001000, kListas * kPalavras * 4, false);
    const uint32_t vi[14] = {0x3002, kQuadro[0], 320, 2, 0, 0x03E52239, 525, 0x0C15, 0x0C150C15, 0x006C02EC, 0x002501FF, 0x000E0204, 0x200, 0x400};
    for (uint32_t k = 0; k < 14; k++) m.por(0xA4400000 + 4 * k, vi[k]);
    // TLB 0: 0x00200000 e 0x00300000 (duas páginas de 1 MB) nos mesmos endereços físicos.
    const auto mtc0 = [&](int c, uint32_t v) { m.li(8, v), m.i(0x40800000 | 8 << 16 | (uint32_t)c << 11); };
    mtc0(0, 0), mtc0(5, 0x001FE000), mtc0(10, 0x00200000), mtc0(2, 0x200000 >> 6 | 0x1F), mtc0(3, 0x300000 >> 6 | 0x1F);
    m.i(0x42000002), m.i(0), m.i(0), m.i(0);
    m.bloco(0xA0101700, {0x80300000, 0xA0300000, 0x00300000, 0x80300000});
    for (uint32_t l = 0; l < kListas; l++) m.por(0xA0101720 + 8 * l, 0x400000 + l * kPalavras * 4), m.por(0xA0101724 + 8 * l, 0x400000 + l * kPalavras * 4 + fim[l]);
    m.li(16, 0x12345678 ^ semente), m.li(17, 0), m.li(18, 0), m.li(19, 0xA0101700), m.li(20, 0x000FFFFC);
    const size_t laco = m.aqui();
    // A lista desta volta; a tela mostra um dos dois quadros.
    m.i(0x32490007), desl(0, 9, 9, 3), r3(0x21, 9, 9, 19), m.li(8, 0xA4100000), m.lw(10, 0x20, 9), m.lw(11, 0x24, 9), m.sw(10, 0, 8), m.sw(11, 4, 8);
    m.i(0x32490002), desl(0, 9, 9, 17), m.li(10, kQuadro[0]), r3(0x21, 9, 9, 10), m.li(8, 0xA4400000), m.sw(9, 4, 8);
    m.li(21, 160);
    const size_t mexe = m.aqui();
    xorshift();
    desl(2, 9, 16, 8), r3(0x24, 9, 9, 20), desl(2, 10, 16, 26), m.i(0x314A000C), r3(0x21, 10, 10, 19), m.lw(10, 0, 10), r3(0x21, 9, 9, 10);
    m.i(0x320B0003), m.i(0x15600004), m.i(0);                                          // 1 em 4 grava (bne t3, lê)
    m.sw(16, 0, 9), m.i(0xA1300005), m.i(0x10000005);                                  // sw, sb, b fim
    m.i(0);
    m.lw(12, 0, 9), r3(0x21, 17, 17, 12), m.i(0x912C0005), r3(0x26, 17, 17, 12);       // lw, soma, lbu, xor
    m.i(0x26B5FFFF), m.bne(21, mexe);
    // Um DMA do cartucho e um do RSP (a IMEM) para o meio do quadro, e o RSP lendo de lá.
    xorshift(), desl(2, 9, 16, 8), r3(0x24, 22, 9, 20), m.li(10, 0x300000), r3(0x25, 22, 22, 10);
    m.li(8, 0xA4600000), m.sw(22, 0, 8), m.li(9, 0x10001000), m.sw(9, 4, 8), m.li(9, 255), m.sw(9, 12, 8), m.espera(0xA4600010, 3);
    m.li(8, 0xA4040000), m.li(9, 0x1000), m.sw(9, 0, 8), m.sw(22, 4, 8), m.li(9, 1023), m.sw(9, 8, 8), m.espera(0xA4040018, 1);
    xorshift(), desl(2, 9, 16, 8), r3(0x24, 22, 9, 20), m.li(10, 0x300000), r3(0x25, 22, 22, 10);
    m.li(8, 0xA4040000), m.li(9, 0x1000), m.sw(9, 0, 8), m.sw(22, 4, 8), m.li(9, 511), m.sw(9, 12, 8), m.espera(0xA4040018, 1);
    m.sw(17, -0x100, 19);
    m.li(21, 40000);   // uma pausa: umas dez listas por quadro
    const size_t pausa = m.aqui();
    m.i(0x26B5FFFF), m.bne(21, pausa);
    m.i(0x26520001), m.beq(0, laco);
    return gravar(arq, m, d);
}

// Pinta uma tela enquanto mostra a outra, um quadro novo a cada volta da TV, como fazem os jogos (Prompt O).
inline std::string duas_telas(const std::string& arq) {
    constexpr uint32_t kListas = 16, kPalavras = 32, kQuadro[2] = {0x300000, 0x340000};
    std::vector<uint32_t> d(kListas * kPalavras);
    for (uint32_t l = 0; l < kListas; l++) {
        const uint32_t x = 16 * l, v[] = {0x3F000000 | 2 << 19 | 319, kQuadro[l & 1], 0x2D000000, (320 * 4) << 12 | 240 * 4, 0x2F000000 | 3 << 20, 0,
                                         0x37000000, 0x00010001 * (l * 4 + 1), 0x36000000 | (319 * 4) << 12 | 239 * 4, 0, 0x27000000, 0,
                                         0x37000000, 0x00010001 * (0xF801 - l * 64), 0x36000000 | ((x + 47) * 4) << 12 | 99 * 4, (x * 4) << 12 | 40 * 4, 0x29000000, 0};
        std::copy(std::begin(v), std::end(v), d.begin() + l * kPalavras);
    }
    Montador m;
    m.pi(0x400000, 0x10001000, (uint32_t)d.size() * 4, false);
    const uint32_t vi[14] = {0x3002, kQuadro[0], 320, 2, 0, 0x03E52239, 525, 0x0C15, 0x0C150C15, 0x006C02EC, 0x002501FF, 0x000E0204, 0x200, 0x400};
    for (uint32_t k = 0; k < 14; k++) m.por(0xA4400000 + 4 * k, vi[k]);
    for (uint32_t k = 0; k < 2; k++) m.por(0xA0101700 + 4 * k, kQuadro[k]);
    m.li(18, 0), m.li(19, 0xA0101700);
    const size_t laco = m.aqui();
    // A lista da volta: 0x400000 + (s2 & 15) * 128.
    m.i(0x3249000F), m.i(9u << 16 | 9u << 11 | 7u << 6), m.li(10, 0x400000), m.i(9u << 21 | 10u << 16 | 9u << 11 | 0x21), m.li(8, 0xA4100000);
    m.sw(9, 0, 8), m.i(0x25290000 | 18 * 4), m.sw(9, 4, 8), m.espera(0xA410000C, 0x160);
    // Espera a volta da TV (a interrupção da VI) e mostra o que acabou de pintar.
    m.li(8, 0xA4300000);
    const size_t volta = m.aqui();
    m.lw(9, 8, 8), m.i(0x31290008), m.beq(9, volta);
    m.li(8, 0xA4400000), m.sw(0, 16, 8);
    m.i(0x32490001), m.i(9u << 16 | 9u << 11 | 2u << 6), m.i(9u << 21 | 19u << 16 | 9u << 11 | 0x21), m.lw(9, 0, 9), m.sw(9, 4, 8);
    m.i(0x26520001), m.beq(0, laco);
    return gravar(arq, m, d);
}
}  // namespace n64_rom
