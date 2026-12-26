// RH-Emu — os discos do teste do Saturn, montados na hora com o nosso programa (tests/dados/sat.c): faixa 1 de dados (setores de
// 2.352 bytes) e faixa 2 de música, em .cue/.bin; a faixa de dados sozinha também sai em .iso. Nada da Sega: o começo do disco
// (IP) tem só o cabeçalho e um salto nosso, que basta para a BIOS livre.
#pragma once
#include <algorithm>
#include <span>

#include "dados/sat.hpp"
#include "dc_disco.hpp"

namespace sat_disco {
using dc_disco::Bytes;
using dc_disco::gravar;
using dc_disco::texto;
constexpr uint32_t kPrograma = 0x06004000, kSetores1 = 300, kLba2 = kSetores1 + 150;

inline void be(uint8_t* p, uint32_t v) { for (int k = 0; k < 4; k++) p[k] = (uint8_t)(v >> (24 - 8 * k)); }
inline Bytes arquivo() { return imagens_disco::conteudo(4096, 78); }   // o DADOS.BIN, que o programa lê
inline uint32_t conta(const Bytes& d) {
    uint32_t s = 0;
    for (size_t k = 0; k + 3 < d.size(); k += 4) s = s * 31 + ((uint32_t)d[k] << 24 | d[k + 1] << 16 | d[k + 2] << 8 | d[k + 3]);
    return s;
}
// A faixa de dados em setores de 2048: IP, pasta, programa e arquivo. cena: a primeira a aparecer.
inline Bytes dados(int cena = 0, char regiao = 'U', std::span<const uint32_t> programa = kProgramaSat, const char* serial = "RH-TESTE  ") {
    Bytes prog;
    for (uint32_t w : programa) { uint8_t b[4]; be(b, w), prog.insert(prog.end(), b, b + 4); }
    const Bytes arq = arquivo();
    const uint32_t s_prog = 20, s_arq = s_prog + (uint32_t)(prog.size() + 2047) / 2048;
    Bytes d((size_t)kSetores1 * 2048);
    std::string ip = std::string("SEGA SEGASATURN SEGA ENTERPRISES") + std::string(serial) + "V1.00020261224CD-1/1  ";
    ip += regiao, ip.resize(0x50, ' '), ip += "JE", ip.resize(0x60, ' '), ip += "TESTE DO RH-EMU", ip.resize(0xD0, ' ');
    std::memcpy(d.data(), ip.data(), ip.size());
    be(&d[0xE0], 0x1000), be(&d[0xE8], 0x06002000), be(&d[0xF0], kPrograma), be(&d[0xF4], (uint32_t)prog.size());
    be(&d[0x100], (uint32_t)cena + 1), be(&d[0x104], 150 + s_arq);
    const uint8_t salto[12] = {0xD0, 0x01, 0x40, 0x2B, 0x00, 0x09, 0x00, 0x09, 0x06, 0x00, 0x40, 0x00};   // mov.l 1f,r0 / jmp @r0 / nop / nop / 1:
    std::memcpy(&d[0xE00], salto, 12);
    uint8_t* v = &d[16 * 2048];
    const auto dois = [](uint8_t* p, uint32_t x) { for (int k = 0; k < 4; k++) p[k] = (uint8_t)(x >> 8 * k), p[7 - k] = (uint8_t)(x >> 8 * k); };
    const auto entrada = [&](uint8_t* p, const std::string& nome, uint32_t setor, uint32_t tam, bool pasta) {
        const int n = 33 + (int)nome.size() + (nome.size() % 2 == 0);
        p[0] = (uint8_t)n, dois(p + 2, setor), dois(p + 10, tam), p[25] = pasta ? 2 : 0, p[28] = p[31] = 1, p[32] = (uint8_t)nome.size();
        std::memcpy(p + 33, nome.data(), nome.size());
        return n;
    };
    v[0] = 1, std::memcpy(v + 1, "CD001\1", 6), std::memset(v + 8, ' ', 64), std::memcpy(v + 40, "TESTE", 5);
    dois(v + 80, kSetores1), v[120] = v[123] = v[124] = v[127] = 1, v[129] = 8, v[130] = 8;
    entrada(v + 156, std::string(1, '\0'), 18, 2048, true);
    v += 2048, v[0] = 255, std::memcpy(v + 1, "CD001\1", 6);
    uint8_t* p = &d[18 * 2048];
    p += entrada(p, std::string(1, '\0'), 18, 2048, true), p += entrada(p, std::string(1, '\1'), 18, 2048, true);
    p += entrada(p, "0.BIN;1", s_prog, (uint32_t)prog.size(), false), entrada(p, "DADOS.BIN;1", s_arq, 4096, false);
    std::memcpy(&d[s_prog * 2048], prog.data(), prog.size()), std::memcpy(&d[s_arq * 2048], arq.data(), arq.size());
    return d;
}
inline Bytes cru(const Bytes& d) { return dc_disco::cru(d, 0); }
inline std::string cue() {
    return "FILE \"teste.bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n  TRACK 02 AUDIO\n    INDEX 00 00:04:00\n    INDEX 01 00:06:00\n";
}
inline std::string gravar_cue(const std::string& pasta, int cena = 0, char regiao = 'U', std::span<const uint32_t> programa = kProgramaSat, const char* serial = "RH-TESTE  ") {
    Bytes b = cru(dados(cena, regiao, programa, serial));
    b.resize(b.size() + 150 * 2352);
    const Bytes m = dc_disco::musica();
    b.insert(b.end(), m.begin(), m.end());
    gravar(pasta, "teste.bin", b);
    return gravar(pasta, "teste.cue", texto(cue()));
}
}  // namespace sat_disco
