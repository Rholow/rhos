// RH-Emu — os discos do teste do Dreamcast, montados na hora com o nosso programa (tests/dados/dc.c): GD-ROM em .gdi e em .chd
// (as faixas 1 e 2 na área comum e a 3 na de alta densidade, em 45000) e CD comum em .iso, com o programa embaralhado.
#pragma once
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "dados/dc.hpp"
#include "imagens_disco.hpp"

namespace dc_disco {
using Bytes = std::vector<uint8_t>;

inline void por(Bytes& d, size_t o, const void* p, size_t n) { if (d.size() < o + n) d.resize(o + n); std::memcpy(&d[o], p, n); }
inline void le(Bytes& d, size_t o, uint32_t v, int n = 4) { for (int k = 0; k < n; k++) d[o + (size_t)k] = (uint8_t)(v >> 8 * k); }
inline Bytes programa() { Bytes d; por(d, 0, kProgramaDc, sizeof kProgramaDc); return d; }
// O programa sozinho, para rodar sem disco.
inline Bytes elf(const void* prog = kProgramaDc, size_t tam = sizeof kProgramaDc) {
    Bytes d(84);
    const uint8_t id[7] = {0x7F, 'E', 'L', 'F', 1, 1, 1};
    std::memcpy(d.data(), id, 7);
    le(d, 16, 2, 2), le(d, 18, 42, 2), le(d, 20, 1), le(d, 24, 0x8C010000), le(d, 28, 52), le(d, 36, 9), le(d, 40, 52, 2), le(d, 42, 32, 2), le(d, 44, 1, 2), le(d, 46, 40, 2);
    le(d, 52, 1), le(d, 56, 84), le(d, 60, 0x8C010000), le(d, 64, 0x8C010000), le(d, 68, (uint32_t)tam), le(d, 72, 0x20000), le(d, 76, 7), le(d, 80, 4);
    por(d, 84, prog, (uint32_t)tam);
    return d;
}
inline uint32_t conta(const Bytes& d) { uint32_t s = 0; for (size_t k = 0; k + 3 < d.size(); k += 4) s = s * 31 + (d[k] | d[k + 1] << 8 | d[k + 2] << 16 | (uint32_t)d[k + 3] << 24); return s; }
inline Bytes arquivo() { return imagens_disco::conteudo(4096, 77); }   // o DADOS.BIN, que o programa lê

// Num CD o programa vem embaralhado em pedaços de 32 bytes, como a BIOS espera: conferido com o "scramble" do KallistiOS.
inline Bytes embaralhar(const Bytes& p) {
    Bytes r;
    uint32_t s = (uint32_t)p.size() & 0xFFFF;
    size_t o = 0;
    for (size_t bloco = 2048 * 1024; bloco >= 32; bloco >>= 1) while (p.size() - o >= bloco) {
        std::vector<uint32_t> i(bloco / 32);
        for (size_t k = 0; k < i.size(); k++) i[k] = (uint32_t)k;
        for (size_t k = i.size(); k-- > 0;) {
            s = (s * 2109 + 9273) & 0x7FFF;
            const uint32_t x = (((s + 0xC000) & 0xFFFF) * (uint32_t)k) >> 16;
            std::swap(i[k], i[x]);
            r.insert(r.end(), &p[o + i[k] * 32], &p[o + i[k] * 32] + 32);
        }
        o += bloco;
    }
    r.insert(r.end(), p.begin() + (std::ptrdiff_t)o, p.end());
    return r;
}
// A faixa de dados em setores de 2048: IP.BIN, pasta, programa e arquivo. lba = onde ela começa.
inline Bytes dados(uint32_t lba, bool gd, const Bytes& cru = programa(), const Bytes& arq = arquivo()) {
    const Bytes prog = gd ? cru : embaralhar(cru);
    const uint32_t s_prog = 20, s_arq = s_prog + (uint32_t)(prog.size() + 2047) / 2048, fim = s_arq + 2;
    Bytes d((size_t)std::max(fim, 302u) * 2048);
    const std::string ip = std::string("SEGA SEGAKATANA SEGA ENTERPRISES") + (gd ? "0000 GD-ROM1/1  " : "0000 CD-ROM1/1  ") + "JUE     E000F10RHEMU-TESTEV1.00020261224        1ST_READ.BIN    RH-EMU          TESTE DO RH-EMU";
    std::memset(d.data(), ' ', 256), std::memcpy(d.data(), ip.data(), ip.size());
    le(d, 0x100, lba + 150 + s_arq);   // o programa olha aqui onde está o arquivo
    // Em 0x300, o salto para o programa: mov.l @(1,pc),r0 / jmp @r0 / nop / nop / 0x8C010000
    const uint16_t salto[6] = {0xD001, 0x402B, 0x0009, 0x0009, 0x0000, 0x8C01};
    std::memcpy(&d[0x300], salto, 12);
    uint8_t* v = &d[16 * 2048];
    const auto dois = [&](uint8_t* p, uint32_t x) { for (int k = 0; k < 4; k++) p[k] = (uint8_t)(x >> 8 * k), p[7 - k] = (uint8_t)(x >> 8 * k); };
    const auto entrada = [&](uint8_t* p, const std::string& nome, uint32_t setor, uint32_t tam, bool pasta) {
        const int n = 33 + (int)nome.size() + (nome.size() % 2 == 0);
        p[0] = (uint8_t)n, dois(p + 2, lba + setor), dois(p + 10, tam), p[25] = pasta ? 2 : 0, p[28] = p[31] = 1, p[32] = (uint8_t)nome.size();
        std::memcpy(p + 33, nome.data(), nome.size());
        return n;
    };
    v[0] = 1, std::memcpy(v + 1, "CD001\1", 6), std::memset(v + 8, ' ', 64), std::memcpy(v + 40, "TESTE", 5);
    dois(v + 80, (uint32_t)(d.size() / 2048)), v[120] = v[123] = v[124] = v[127] = 1, v[129] = 8, v[130] = 8;
    entrada(v + 156, std::string(1, '\0'), 18, 2048, true);
    v += 2048, v[0] = 255, std::memcpy(v + 1, "CD001\1", 6);
    uint8_t* p = &d[18 * 2048];
    p += entrada(p, std::string(1, '\0'), 18, 2048, true), p += entrada(p, std::string(1, '\1'), 18, 2048, true);
    p += entrada(p, "1ST_READ.BIN;1", s_prog, (uint32_t)prog.size(), false), entrada(p, "DADOS.BIN;1", s_arq, 4096, false);
    std::memcpy(&d[s_prog * 2048], prog.data(), prog.size()), std::memcpy(&d[s_arq * 2048], arq.data(), arq.size());
    return d;
}
// 4 segundos: 735 Hz à esquerda e silêncio à direita.
inline Bytes musica(int setores = 300) {
    Bytes d((size_t)setores * 2352);
    for (size_t k = 0; k < d.size() / 4; k++) le(d, k * 4, (uint32_t)(uint16_t)(int16_t)std::lround(9000 * std::sin(double(k % 60) * 3.14159265358979 / 30)), 2);
    return d;
}
inline Bytes cru(const Bytes& d, uint32_t lba) {   // setores de 2352, modo 1 (sem o código de correção)
    Bytes r;
    for (size_t k = 0; k < d.size() / 2048; k++) {
        uint8_t s[2352] = {};
        std::memset(s + 1, 0xFF, 10);
        const uint32_t f = lba + 150 + (uint32_t)k;
        const auto bcd = [](uint32_t v) { return (uint8_t)(v / 10 << 4 | v % 10); };
        s[12] = bcd(f / 4500 % 100), s[13] = bcd(f / 75 % 60), s[14] = bcd(f % 75), s[15] = 1;
        std::memcpy(s + 16, &d[k * 2048], 2048);
        r.insert(r.end(), s, s + 2352);
    }
    return r;
}
constexpr uint32_t kLba2 = 450;
inline std::string gdi(bool aspas = true) { return "3\n1 0 4 2048 faixa01.iso 0\n2 " + std::to_string(kLba2) + " 0 2352 faixa02.raw 0\n3 45000 4 2352 " + (aspas ? "\"faixa03.bin\"" : "faixa03.bin") + " 0\n"; }
inline Bytes faixa1() { return dados(0, true); }   // 302 setores
inline Bytes texto(const std::string& s) { return {s.begin(), s.end()}; }
inline std::string gravar(const std::string& pasta, const std::string& nome, const Bytes& d) {
    std::filesystem::create_directories(pasta);
    std::ofstream(pasta + "/" + nome, std::ios::binary).write(reinterpret_cast<const char*>(d.data()), (std::streamsize)d.size());
    return pasta + "/" + nome;
}
inline Bytes de_base64(const char* const* linhas, size_t n) {   // base64
    Bytes r;
    uint32_t v = 0;
    int b = 0;
    static const std::string t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t k = 0; k < n; k++)
        for (const char* p = linhas[k]; *p; p++) {
            const size_t i = t.find(*p);
            if (i == t.npos) continue;
            v = v << 6 | (uint32_t)i, b += 6;
            if (b >= 8) b -= 8, r.push_back((uint8_t)(v >> b));
        }
    return r;
}
inline void gravar_gdi(const std::string& pasta, bool aspas = true) {
    gravar(pasta, "faixa01.iso", faixa1()), gravar(pasta, "faixa02.raw", musica()), gravar(pasta, "faixa03.bin", cru(dados(45000, true), 45000));
    gravar(pasta, "teste.gdi", texto(gdi(aspas)));
}
}  // namespace dc_disco
