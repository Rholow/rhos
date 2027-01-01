// RH-Emu — teste da vibração de cada console (Prompt 4, D-503 e D-504): o motor do DualShock no PS1 (pelo 0x4D e do jeito
// antigo) e no PS2 (SIO2), o Rumble Pak do N64 no lugar do Controller Pak, o Puru Puru do Dreamcast (com o tempo para parar
// sozinho) e o pino 3 do GPIO nos cartuchos de GBA com motor. Tudo com pedidos montados aqui, sem jogo de fora.
// Uso: teste_vibracao <pasta temporária>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

#include "../src/core/dc/maple.hpp"
#include "../src/core/n64/cartucho.hpp"
#include "../src/core/ps1/sio.hpp"
#include "../src/core/ps2/sio2.hpp"
#include "consoles.hpp"

namespace {
using consoles::falhas;

// ---- PS1: a porta dos controles, byte a byte, como a BIOS faz
struct Ps1 {
    rhemu::ps1::Irq irq;
    std::unique_ptr<rhemu::ps1::Sio> s = std::make_unique<rhemu::ps1::Sio>(irq);
    uint64_t t = 0;
    Ps1() {
        s->reiniciar();
        s->escrever(0x08, 0x0D, t), s->escrever(0x0E, 0x88, t);
    }
    std::vector<uint8_t> troca(int porta, std::initializer_list<uint8_t> b) {
        std::vector<uint8_t> r;
        s->escrever(0x0A, (uint16_t)(0x1003 | porta << 13), t);
        for (const uint8_t x : b) {
            s->escrever(0x00, x, t);
            t += 100000;
            r.push_back((uint8_t)s->ler(0x00, t));
        }
        s->escrever(0x0A, 0, t);
        return r;
    }
};
void ps1() {
    Ps1 p;
    // Jogo antigo (sem o 0x4D): o byte 1 = 0x4X e o bit 0 do byte 2 ligam os dois motores.
    p.troca(0, {0x01, 0x42, 0x00, 0x40, 0x01});
    CONFERE(p.s->motor[0][0] == 1 && p.s->motor[0][1] == 255, "PS1 antigo: motores %u %u", p.s->motor[0][0], p.s->motor[0][1]);
    p.troca(0, {0x01, 0x42, 0x00, 0x40, 0x00});
    CONFERE(!p.s->motor[0][0] && !p.s->motor[0][1], "PS1 antigo: não parou");
    // DualShock configurado: byte 1 = o pequeno, byte 2 = o grande. Só no segundo controle.
    p.troca(1, {0x01, 0x43, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00});
    p.troca(1, {0x01, 0x4D, 0x00, 0x00, 0x01, 0xFF, 0xFF, 0xFF, 0xFF});
    p.troca(1, {0x01, 0x43, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
    p.troca(1, {0x01, 0x42, 0x00, 0x01, 0x80, 0x00, 0x00, 0x00, 0x00});
    CONFERE(p.s->motor[1][0] == 1 && p.s->motor[1][1] == 0x80, "PS1 DualShock: motores %u %u", p.s->motor[1][0], p.s->motor[1][1]);
    CONFERE(!p.s->motor[0][0] && !p.s->motor[0][1], "PS1: o primeiro controle vibrou junto");
    p.troca(1, {0x01, 0x42, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
    CONFERE(!p.s->motor[1][0] && !p.s->motor[1][1], "PS1 DualShock: não parou");
}

// ---- PS2: o SIO2, um pedido por vez na fila
void ps2() {
    rhemu::ps2::Sio2 s;
    s.reiniciar();
    s.controle = [](int) { rhemu::ps2::Sio2::Lido l; l.ligado = true; return l; };
    const auto pedido = [&](int porta, std::initializer_list<uint8_t> b) {
        s.escrever(0x68, 0xC);
        s.escrever(0x00, (uint32_t)(b.size() << 8 | b.size() << 18 | (size_t)porta));
        for (const uint8_t x : b) s.escrever(0x60, x);
        s.escrever(0x68, 1);
    };
    pedido(0, {0x01, 0x42, 0x00, 0xFF, 0xFF});
    CONFERE(!s.motor[0][0] && !s.motor[0][1], "PS2: vibrou sem o 0x4D");
    pedido(0, {0x01, 0x43, 0x00, 0x01, 0x00});
    pedido(0, {0x01, 0x4D, 0x00, 0x00, 0x01, 0xFF, 0xFF, 0xFF, 0xFF});
    pedido(0, {0x01, 0x43, 0x00, 0x00, 0x00});
    pedido(0, {0x01, 0x42, 0x00, 0x01, 0xC0});
    CONFERE(s.motor[0][0] == 1 && s.motor[0][1] == 0xC0, "PS2: motores %u %u", s.motor[0][0], s.motor[0][1]);
    pedido(0, {0x01, 0x42, 0x00, 0x00, 0x00});
    CONFERE(!s.motor[0][0] && !s.motor[0][1], "PS2: não parou");
}

// ---- N64: o Rumble Pak pelo PIF
uint8_t crc_endereco(uint32_t a) {
    uint32_t c = 0;
    for (int k = 0; k < 16; k++, a <<= 1) c = ((c << 1 | (a >> 15 & 1)) ^ (c & 0x10 ? 0x15 : 0)) & 31;
    return (uint8_t)c;
}
void n64() {
    auto saves = std::make_unique<rhemu::n64::Saves>();
    rhemu::n64::Pif pif;
    pif.saves = saves.get();
    pif.reiniciar();
    pif.controle[0].ligado = true;
    const auto gravar = [&](uint32_t a, uint8_t v) {
        std::memset(pif.e.ram, 0, 64);
        uint8_t* r = pif.e.ram;
        r[0] = 35, r[1] = 1, r[2] = 0x03, r[3] = (uint8_t)(a >> 8), r[4] = (uint8_t)(a | crc_endereco(a));
        std::memset(r + 5, v, 32);
        r[38] = 0xFE, r[63] = 1;
        pif.escreveu(true), pif.vai_ler();
    };
    const auto ler = [&](uint32_t a) {
        std::memset(pif.e.ram, 0, 64);
        uint8_t* r = pif.e.ram;
        r[0] = 3, r[1] = 33, r[2] = 0x02, r[3] = (uint8_t)(a >> 8), r[4] = (uint8_t)(a | crc_endereco(a));
        r[38] = 0xFE, r[63] = 1;
        pif.escreveu(true), pif.vai_ler();
        return r[5];
    };
    gravar(0xC000, 1);
    CONFERE(!pif.motor[0], "N64: vibrou com o Controller Pak");
    pif.rumble = true;
    CONFERE(ler(0x8000) == 0x80, "N64: o Rumble Pak não se apresentou (%02X)", ler(0x8000));
    gravar(0x8000, 0x80);
    CONFERE(!pif.motor[0], "N64: a procura do Rumble Pak ligou o motor");
    gravar(0xC000, 1);
    CONFERE(pif.motor[0] == 1, "N64: o Rumble Pak não ligou");
    gravar(0xC000, 0);
    CONFERE(!pif.motor[0], "N64: o Rumble Pak não parou");
}

// ---- Dreamcast: o Puru Puru no segundo encaixe
void dc() {
    rhemu::dc::Maple m;
    uint32_t r[300] = {};
    const auto pedir = [&](uint32_t cmd, uint32_t sub, std::initializer_list<uint32_t> d) {
        std::vector<uint32_t> p{cmd | sub << 8 | 0x00u << 16 | (uint32_t)d.size() << 24};
        p.insert(p.end(), d.begin(), d.end());
        return m.atender(p.data(), (uint32_t)p.size(), r);
    };
    CONFERE(!pedir(1, 0x02, {}), "DC: o Puru Puru respondeu sem estar encaixado");
    m.com_puru = true;
    CONFERE(pedir(1, 0x02, {}) && r[1] == 0x00010000, "DC: o Puru Puru não se apresentou (%08X)", r[1]);
    CONFERE(pedir(1, 0x20, {}) && (r[0] >> 16 & 0x3F) == 0x23, "DC: o controle não diz que tem VMU e Puru Puru (%08X)", r[0]);
    pedir(12, 0x02, {0x00010000, 0, 3u << 16});   // para sozinho em 1 s
    pedir(14, 0x02, {0x00010000, 7u << 8});
    CONFERE(m.puru[0].forca == 1.0f, "DC: força %.2f", m.puru[0].forca);
    m.andar_puru(500);
    CONFERE(m.puru[0].forca == 1.0f, "DC: parou cedo");
    m.andar_puru(600);
    CONFERE(m.puru[0].forca == 0.0f, "DC: não parou sozinho");
    pedir(14, 0x42, {0x00010000, 2u << 8 | 1u << 12 | 1});   // o segundo controle, contínuo, 3/7
    m.andar_puru(5000);
    CONFERE(m.puru[1].forca > 0.42f && m.puru[1].forca < 0.44f, "DC: contínuo %.2f", m.puru[1].forca);
    pedir(14, 0x42, {0x00010000, 0});
    CONFERE(m.puru[1].forca == 0.0f, "DC: não parou");
}

// ---- GBA: um programa nosso que liga o pino 3 como saída e põe 1 nele
void gba(const std::string& tmp) {
    const auto rom = [&](const char* codigo) {
        std::vector<uint8_t> r(0x400, 0);
        const uint32_t prog[] = {0xEA00003E,                                             // b 0x100
                                 0xE3A00302, 0xE28000C4, 0xE3A01008, 0xE1C010B2, 0xE1C010B0, 0xEAFFFFFE};
        std::memcpy(r.data(), prog, 4);
        std::memcpy(r.data() + 0x100, prog + 1, sizeof prog - 4);
        std::memcpy(r.data() + 0xA0, "RHEMU TESTE", 11);
        std::memcpy(r.data() + 0xAC, codigo, 4);
        r[0xB2] = 0x96;
        uint8_t soma = 0;
        for (int k = 0xA0; k < 0xBD; k++) soma = (uint8_t)(soma - r[k]);
        r[0xBD] = (uint8_t)(soma - 0x19);
        const std::string c = tmp + "/motor-" + codigo + ".gba";
        std::ofstream(c, std::ios::binary).write(reinterpret_cast<const char*>(r.data()), (std::streamsize)r.size());
        return c;
    };
    for (const char* codigo : {"V49E", "ABCD"}) {
        consoles::Jogo j;
        if (!j.abrir("gba", rom(codigo), {})) continue;
        j.rodar(300);
        float forte = 0, fraco = 0;
        j.n->vibracao(0, forte, fraco);
        const bool quer = codigo[0] == 'V';
        CONFERE((forte == 1.0f) == quer && (fraco == 1.0f) == quer, "GBA %s: vibração %.1f %.1f", codigo, forte, fraco);
        j.n->vibracao(1, forte, fraco);
        CONFERE(forte == 0 && fraco == 0, "GBA %s: o jogador 2 vibrou", codigo);
    }
}
}  // namespace

int main(int argc, char** argv) {
    const std::string tmp = argc > 1 ? argv[1] : "tmp-vibracao";
    std::filesystem::create_directories(tmp);
    ps1();
    ps2();
    n64();
    dc();
    gba(tmp);
    if (falhas) {
        std::printf("vibracao: %d falha(s)\n", falhas);
        return 1;
    }
    std::printf("vibracao ok\n");
    return 0;
}
