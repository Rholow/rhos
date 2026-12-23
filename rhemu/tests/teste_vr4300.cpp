// RH-Emu — VR4300 (CPU do Nintendo 64, S5):
//  1. cada instrução contra o gabarito do qemu (tests/dados/vr4300-ouro.c), pela referência e pelo tradutor;
//  2. o tradutor contra a referência, com programas aleatórios: desvios comuns e "likely", exceções, troca do FR,
//     FPU desligada, memória desalinhada.
// Uso: teste_vr4300 <vr4300-ouro.bin> [programas]
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <random>

#include "../src/core/mips/vr4300_cpu.hpp"
#include "casos_vr4300.h"
#include "maquina32.hpp"

using namespace rhemu;
using namespace teste;
namespace V = rhemu::vr4300;

namespace {
using Maq = Maquina32<V::Tradutor, V::Interpretador>;
constexpr uint32_t kBase = 0x80010000, kDados = 0x80200000, kVetor = 0x80000180;

// As 26 palavras do caso, na ordem do gabarito (a de cima primeiro).
void palavras(const CasoVr& c, uint32_t* w) {
    const auto dois = [&](int k, uint64_t v) { w[k] = (uint32_t)(v >> 32), w[k + 1] = (uint32_t)v; };
    for (int j = 0; j < 4; j++) dois(2 * j, c.r[j]), dois(12 + 2 * j, c.f[j]);
    dois(8, c.hi), dois(10, c.lo);
    w[20] = c.fcr, w[21] = c.inst;
    for (int j = 0; j < 4; j++) w[22 + j] = (uint32_t)c.mem[4 * j] << 24 | (uint32_t)c.mem[4 * j + 1] << 16 | (uint32_t)c.mem[4 * j + 2] << 8 | c.mem[4 * j + 3];
}
bool nan32(uint32_t v) { return (v & 0x7FFFFFFF) > 0x7F800000; }

void gabarito(const char* arquivo, jit::Motor motor) {
    std::ifstream f(arquivo, std::ios::binary);
    const std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), {});
    CONFERE(!d.empty(), "falta %s", arquivo);
    size_t p = 0;
    Maq mq(false, true, 16, motor);
    int ruins = 0, n = 0;
    for (; n < (int)kNumVr * (int)kPorInst && p < d.size(); n++) {
        CasoVr c;
        gerar_vr(n, &c);
        uint32_t antes[26], quer[26], tem[26];
        palavras(c, antes), palavras(c, quer);
        for (int q = d[p++]; q > 0; q--, p += 5) quer[d[p]] = (uint32_t)d[p + 1] << 24 | (uint32_t)d[p + 2] << 16 | (uint32_t)d[p + 3] << 8 | d[p + 4];
        V::reiniciar(mq.ctx, kBase);
        uint32_t* r = mq.ctx.regs;
        const uint32_t pc = kBase + 8 * (uint32_t)n;  // cada caso no seu lugar: o bloco não é reescrito
        mq.esc(pc, c.inst, 4), mq.esc(pc + 4, 0x1000FFFF, 4), mq.esc(pc + 8, 0, 4);
        for (int j = 0; j < 4; j++) {
            r[8 + j] = antes[2 * j + 1], r[8 + j + V::ALTO] = antes[2 * j];
            r[V::FPR + 4 * j] = antes[13 + 2 * j], r[V::FPR + 4 * j + 1] = antes[12 + 2 * j];
            mq.esc(kDados + 4 * (uint32_t)j, antes[22 + j], 4);
        }
        r[V::HI] = antes[9], r[V::HI + 1] = antes[8], r[V::LO] = antes[11], r[V::LO + 1] = antes[10];
        r[V::FCR31] = antes[20], mq.ctx.fp_modo = V::modo_fp(antes[20]);
        r[12] = kDados, r[12 + V::ALTO] = 0xFFFFFFFF;
        mq.ctx.pc = pc | V::kPcFR;
        mq.exec->rodar(mq.ctx.ciclos + 1);
        for (int j = 0; j < 4; j++) {
            tem[2 * j + 1] = r[8 + j], tem[2 * j] = r[8 + j + V::ALTO];
            tem[13 + 2 * j] = r[V::FPR + 4 * j], tem[12 + 2 * j] = r[V::FPR + 4 * j + 1];
            tem[22 + j] = (uint32_t)mq.ler(kDados + 4 * (uint32_t)j, 4);
        }
        tem[9] = r[V::HI], tem[8] = r[V::HI + 1], tem[11] = r[V::LO], tem[10] = r[V::LO + 1];
        tem[20] = r[V::FCR31] & 0x01800003, quer[20] &= 0x01800003, tem[21] = quer[21];
        std::string erro;
        for (int j = 0; j < 26; j++) {
            if (tem[j] == quer[j]) continue;
            // O NaN do R4000 é outro; aqui todo NaN de resultado é um só (D-85).
            if (j >= 12 && j < 20 && c.inst >> 26 == 0x11) {
                if ((c.inst & 0xFFE0003F) == 0x46000006 && !(j & 1)) continue;  // MOV.S: o VR4300 copia os 64 bits, o R4000 do qemu não
                if ((j & 1) && nan32(tem[j]) && nan32(quer[j])) continue;
                const int a = j & ~1;
                if ((tem[a] & 0x7FF80000) == 0x7FF80000 && (quer[a] & 0x7FF00000) == 0x7FF00000 && ((quer[a] & 0xFFFFF) | quer[a + 1])) continue;
            }
            char s[80];
            std::snprintf(s, sizeof s, " [%d] %08X, qemu %08X (era %08X)", j, (unsigned)tem[j], (unsigned)quer[j], (unsigned)antes[j]);
            erro += s;
        }
        if (!erro.empty() && ruins++ < 40) std::printf("  caso %d, %08X, FCR31 %X:%s\n", n, (unsigned)c.inst, (unsigned)c.fcr, erro.c_str());
    }
    CONFERE(!ruins && p == d.size(), "%d casos diferentes do gabarito (%s)", ruins, jit::nome_motor(motor));
    std::printf("VR4300: %d casos do gabarito (%s)\n", n, jit::nome_motor(mq.exec->motor()));
}

uint32_t R(uint32_t rs, uint32_t rt, uint32_t rd, uint32_t sa, uint32_t fn) { return rs << 21 | rt << 16 | rd << 11 | sa << 6 | fn; }
uint32_t I(uint32_t op, uint32_t rs, uint32_t rt, uint32_t im) { return op << 26 | rs << 21 | rt << 16 | (im & 0xFFFF); }

struct Gerador {
    std::mt19937& rng;
    uint32_t a(uint32_t n) { return rng() % n; }
    uint32_t reg() { return a(20); }
    uint32_t alu() {
        switch (a(8)) {
            case 0: { static const uint8_t f[] = {0, 2, 3, 0x38, 0x3A, 0x3B, 0x3C, 0x3E, 0x3F}; return R(0, reg(), reg(), a(32), f[a(9)]); }
            case 1: { static const uint8_t f[] = {4, 6, 7, 0x14, 0x16, 0x17}; return R(reg(), reg(), reg(), 0, f[a(6)]); }
            case 2: { static const uint8_t f[] = {0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F}; return R(reg(), reg(), 0, 0, f[a(8)]); }
            case 3: { static const uint8_t f[] = {0x10, 0x12}; return R(0, 0, reg(), 0, f[a(2)]); }
            case 4: case 5: { static const uint8_t f[] = {0x20, 0x21, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F}; return R(reg(), reg(), reg(), 0, f[a(15)]); }
            case 6: { static const uint8_t f[] = {8, 9, 10, 11, 12, 13, 14, 0x18, 0x19}; return I(f[a(9)], reg(), reg(), rng()); }
            default: return a(3) ? I(0x0F, 0, reg(), rng()) : a(2) ? R(reg(), reg(), 0, 0, 0x30 + a(5)) : I(1, reg(), 8 + a(5), rng());
        }
    }
    uint32_t fpu() {
        switch (a(8)) {
            case 0: { static const uint8_t f[] = {0, 1, 2, 4, 5}; return 0x11u << 26 | R(f[a(5)], reg(), a(31), 0, 0); }
            case 1: return a(6) ? 0x11u << 26 | R(16 + a(2), a(32), a(32), 0, 48 + a(16)) : 0x11u << 26 | R(6, reg(), 31, 0, 0);
            case 2: return 0x11u << 26 | R(20 + a(2), 0, a(32), a(32), 32 + a(2));
            default: { static const uint8_t f[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 13, 14, 15, 32, 33, 36, 37}; return 0x11u << 26 | R(16 + a(2), a(32), a(32), a(32), f[a(18)]); }
        }
    }
    uint32_t mem() {
        static const uint8_t ops[] = {0x1A, 0x1B, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x30, 0x31, 0x35, 0x37, 0x38, 0x39, 0x3D, 0x3F};
        const uint32_t o = ops[a(25)];
        uint32_t off = a(0x1000);
        if (o == 0x21 || o == 0x25 || o == 0x29) off &= ~1u;
        if (o == 0x23 || o == 0x27 || o == 0x2B || o == 0x30 || o == 0x31 || o == 0x38 || o == 0x39) off &= ~3u;
        if (o == 0x35 || o == 0x37 || o == 0x3D || o == 0x3F) off &= ~7u;
        return I(o, 28, usa_f(o) ? a(32) : reg(), off);
    }
    static bool usa_f(uint32_t o) { return o == 0x31 || o == 0x35 || o == 0x39 || o == 0x3D; }
    uint32_t cop0() {
        switch (a(4)) {
            case 0: return 0x10u << 26 | R(4, 24, 12, 0, 0);  // MTC0 $24,Status
            case 1: return 0x10u << 26 | R(0, reg(), 9, 0, 0);  // MFC0 Count
            case 2: return 0x10u << 26 | R(0, reg(), 12 + a(3), 0, 0);
            default: return 0x10u << 26 | R(4, reg(), a(2) ? 9 : 11, 0, 0);
        }
    }
    uint32_t simples() { const uint32_t k = a(20); return k < 9 ? alu() : k < 13 ? mem() : k < 19 ? fpu() : cop0(); }
    std::vector<uint32_t> programa(size_t n) {
        std::vector<uint32_t> p;
        const uint32_t st[4] = {0x24000000, 0x20000000, 0x04000000, 0x24000000};
        while (p.size() < n) {
            const uint32_t pc = kBase + 4 * (uint32_t)p.size(), s = 2 + a(5);
            if (a(60) == 0) p.push_back(I(0x0F, 0, 24, st[a(4)] >> 16));  // Status do próximo MTC0
            if (a(9)) { p.push_back(simples()); continue; }
            switch (a(6)) {
                case 0: case 1: p.push_back(I(4 + a(4) + (a(2) ? 0x10 : 0), reg(), reg(), s)); break;
                case 2: p.push_back(I(1, reg(), a(4) | (a(2) ? 0x10 : 0), s)); break;
                case 3: p.push_back((a(2) ? 0x08000000u : 0x0C000000u) | (((pc + 4 + 4 * s) >> 2) & 0x03FFFFFF)); break;
                case 4: p.push_back(0x11u << 26 | 8u << 21 | a(4) << 16 | s); break;
                default: {
                    for (int q = 0; q < 8; q++) p.push_back(alu());
                    const uint32_t d = kBase + 4 * (uint32_t)p.size() + 4 * (4 + a(4));
                    p.push_back(I(0x0F, 0, 25, d >> 16)), p.push_back(I(0x0D, 25, 25, d)), p.push_back(a(2) ? R(25, 0, 0, 0, 8) : R(25, 0, 31, 0, 9));
                }
            }
            p.push_back(simples());
        }
        for (int q = 0; q < 8; q++) p.push_back(0);
        p.push_back(0x1000FFFF), p.push_back(0);
        return p;
    }
};

void aleatorios(int rodadas) {
    std::mt19937 rng(4300);
    uint64_t instr = 0;
    int chegaram = 0;
    for (int k = 0; k < rodadas && !falhas; k++) {
        Maq mq(true, true);
        Gerador g{rng};
        const auto p = g.programa(3000);
        for (size_t j = 0; j < p.size(); j++) mq.esc(kBase + 4 * (uint32_t)j, p[j], 4);
        for (uint32_t e = 0; e < 0x1100; e += 4) mq.esc(kDados + e, valor(rng), 4);
        // Exceção: liga a FPU, pula a instrução e volta.
        const uint32_t t[] = {0x401A7000, 0x275A0004, 0x409A7000, 0x401A6000, 0x3C1B2000, 0x035BD025, 0x409A6000, 0x42000018};
        for (uint32_t j = 0; j < 8; j++) mq.esc(kVetor + 4 * j, t[j], 4);
        V::reiniciar(mq.ctx, kBase);
        uint32_t* r = mq.ctx.regs;
        r[V::C0 + V::C0Status] = 0x24000000, mq.ctx.pc = kBase | V::kPcFR;
        for (int j = 1; j < 20; j++) r[j] = valor(rng), r[j + V::ALTO] = rng() % 2 ? (uint32_t)((int32_t)r[j] >> 31) : valor(rng);
        for (int j = 0; j < 64; j++) r[V::FPR + j] = valor(rng);
        r[24] = 0x24000000, r[28] = kDados, r[28 + V::ALTO] = ~0u;
        const uint32_t fim = kBase + 4 * (uint32_t)(p.size() - 2);
        for (int f = 0; f < 9000 && (mq.ctx.pc & ~3u) != fim && !mq.exec->diferenca(); f++) mq.exec->rodar(mq.ctx.ciclos + 1 + rng() % 300);
        if (mq.exec->diferenca()) {
            CONFERE(false, "programa %d:\n%s", k, mq.exec->relatorio().c_str());
            break;
        }
        chegaram += (mq.ctx.pc & ~3u) == fim;
        if ((mq.ctx.pc & ~3u) != fim) std::printf("  programa %d parou em %X (EPC %X)\n", k, (unsigned)mq.ctx.pc, (unsigned)r[V::C0 + V::C0EPC]);
        instr += mq.exec->estatistica().instrucoes_comparadas;
    }
    std::printf("VR4300: %d programas aleatórios (%d até o fim), %llu instruções comparadas (%s)\n", rodadas, chegaram,
                (unsigned long long)instr, jit::nome_motor(jit::motor_padrao()));
    CONFERE(chegaram == rodadas, "nem todo programa chegou ao fim");
}
}  // namespace

int main(int argc, char** argv) {
    gabarito(argc > 1 ? argv[1] : "tests/dados/vr4300-ouro.bin", jit::Motor::Referencia);
    gabarito(argc > 1 ? argv[1] : "tests/dados/vr4300-ouro.bin", jit::motor_padrao());
    aleatorios((argc > 2 ? std::atoi(argv[2]) : 60) * 3);
    std::printf(falhas ? "%d falha(s)\n" : "teste_vr4300: tudo certo\n", falhas);
    return falhas != 0;
}
