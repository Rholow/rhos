// RH-Emu — tradutor do Allegrex (PSP, S5) contra o interpretador de referência: programas aleatórios com desvios comuns
// e "likely", FPU, VFPU com prefixos, memória e código que se reescreve. Os programas livres do pspautotests, com o
// resultado do PSP de verdade, rodam no teste "psp".
// Uso: teste_allegrex [programas]
#include <cstdlib>
#include <random>

#include "../src/core/mips/allegrex_interp.hpp"
#include "../src/core/mips/allegrex_tradutor.hpp"
#include "maquina32.hpp"

using namespace rhemu;
using namespace teste;
namespace A = rhemu::allegrex;

namespace {
using Maq = Maquina32<A::Tradutor, A::Interpretador>;
constexpr uint32_t kBase = 0x08804000, kDados = 0x08A00000;

uint32_t R(uint32_t rs, uint32_t rt, uint32_t rd, uint32_t sa, uint32_t fn) { return rs << 21 | rt << 16 | rd << 11 | sa << 6 | fn; }
uint32_t I(uint32_t op, uint32_t rs, uint32_t rt, uint32_t im) { return op << 26 | rs << 21 | rt << 16 | (im & 0xFFFF); }

struct Gerador {
    std::mt19937& rng;
    uint32_t reg() { return rng() % 24; }
    uint32_t tam() { static const uint32_t t[4] = {0, 0x80, 0x8000, 0x8080}; return t[rng() % 4]; }
    uint32_t v7() { return rng() & 127; }
    uint32_t vfpu() {
        const uint32_t base = v7() | v7() << 8 | v7() << 16 | tam();
        switch (rng() % 16) {
            case 0: { const uint32_t f[] = {0, 1, 2, 7}; return 0x18u << 26 | f[rng() % 4] << 23 | base; }
            case 1: case 2: { const uint32_t f[] = {0, 1, 2, 4, 6}; return 0x19u << 26 | f[rng() % 5] << 23 | base; }
            case 3: return 0x19u << 26 | 5u << 23 | (base & ~0x8080u) | 0x8000u;
            case 4: { const uint32_t f[] = {2, 3, 5, 6, 7}; return 0x1Bu << 26 | f[rng() % 5] << 23 | base; }
            case 5: return 0x1Bu << 26 | (base & ~0x70u) | (rng() & 15);
            case 6: case 7: {
                const uint32_t f[] = {0, 1, 2, 3, 4, 5, 6, 7, 16, 17, 18, 19, 20, 21, 22, 23, 24, 26, 28};
                return 0x34u << 26 | f[rng() % 19] << 16 | (base & 0xFFFF);
            }
            case 8: { const uint32_t f[] = {4, 6, 7, 10}; return 0x34u << 26 | 2u << 21 | f[rng() % 4] << 16 | (base & 0xFFFF); }
            case 9: return 0x34u << 26 | (rng() % 2 ? 16 + rng() % 5 : 3) << 21 | (rng() % 20) << 16 | (base & 0xFFFF);
            case 10: return 0x34u << 26 | 21u << 21 | (rng() % 16) << 16 | (base & 0xFFFF);
            case 11: {  // matrizes
                const uint32_t t[3] = {0x80, 0x8000, 0x8080}, z = t[rng() % 3], q = rng() % 5, b = v7() | v7() << 8;
                if (q == 0) return 0x3Cu << 26 | v7() << 16 | z | b;
                if (q == 1) return 0x3Cu << 26 | 16u << 21 | v7() << 16 | z | b;
                if (q == 2) return 0x3Cu << 26 | 28u << 21 | (const uint32_t[]){0, 3, 6, 7}[rng() % 4] << 16 | z | b;
                if (q == 3) return 0x3Cu << 26 | 20u << 21 | v7() << 16 | (rng() % 2 ? 0x8000u : 0x8080u) | b;
                const uint32_t l = 1 + rng() % 3;  // vtfm / vhtfm
                return 0x3Cu << 26 | 4 * l << 21 | v7() << 16 | t[l - 1 - (l > 1 && rng() % 2)] | b;
            }
            case 12: return 0x3Cu << 26 | 29u << 21 | (rng() & 31) << 16 | (base & 0xFFFF);
            case 13: return 0xDF000000u | (rng() & 1) << 23 | v7() << 16 | (rng() & 0xFFFF);
            default: return 0xDC000000u | (rng() % 3) << 24 | (rng() & (rng() % 2 ? 0xF0FFFu : 0xFFFFFu));  // prefixo
        }
    }
    uint32_t mem() {
        const uint32_t ops[] = {0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x28, 0x29, 0x2A, 0x2B, 0x2E, 0x31, 0x39, 0x32, 0x3A, 0x36, 0x3E, 0x35, 0x3D, 0x30};
        const uint32_t o = ops[rng() % 21];
        uint32_t off = 16 + rng() % 0x1000;
        if (o == 0x21 || o == 0x25 || o == 0x29) off &= ~1u;
        if (o == 0x23 || o == 0x2B || o == 0x31 || o == 0x39 || o == 0x30) off &= ~3u;
        if (o == 0x32 || o == 0x3A || o == 0x35 || o == 0x3D) off = (off & ~3u) | (rng() & 3);
        if (o == 0x36 || o == 0x3E) off = (off & ~15u) | (rng() & 1);
        return I(o, 28, o >= 0x30 && o != 0x30 ? rng() % 32 : reg(), off);
    }
    uint32_t alu() {
        switch (rng() % 18) {
            case 0: return R(rng() % 4 == 0, reg(), reg(), rng() % 32, 2);
            case 1: return R(0, reg(), reg(), rng() % 32, rng() % 2 ? 0 : 3);
            case 2: { const uint32_t f[] = {4, 6, 7}; return R(reg(), reg(), reg(), rng() % 2, f[rng() % 3]); }
            case 3: { const uint32_t f[] = {10, 11, 44, 45, 42, 43}; return R(reg(), reg(), reg(), 0, f[rng() % 6]); }
            case 4: { const uint32_t f[] = {22, 23}; return R(reg(), 0, reg(), 0, f[rng() % 2]); }
            case 5: { const uint32_t f[] = {24, 25, 26, 27, 28, 29, 46, 47}; return R(reg(), reg(), 0, 0, f[rng() % 8]); }
            case 6: return R(0, 0, reg(), 0, rng() % 2 ? 16 : 18);
            case 7: return R(reg(), reg(), reg(), 0, 32 + rng() % 8);
            case 8: return I(0x08 + rng() % 7, reg(), reg(), rng());
            case 9: return I(0x0F, 0, reg(), rng());
            case 10: { const uint32_t p = rng() % 32, n = rng() % (32 - p); return 0x1Fu << 26 | R(reg(), reg(), n, p, 0); }
            case 11: { const uint32_t p = rng() % 32, q = p + rng() % (32 - p); return 0x1Fu << 26 | R(reg(), reg(), q, p, 4); }
            case 12: { const uint32_t f[] = {2, 3, 16, 20, 24}; return 0x1Fu << 26 | R(0, reg(), reg(), f[rng() % 5], 0x20); }
            case 13: return 0x11u << 26 | R(rng() % 2 ? 0 : 4, reg(), rng() % 32, 0, 0);
            case 14: return 0x12u << 26 | (rng() % 2 ? 3u : 7u) << 21 | reg() << 16 | (rng() % 128);
            default: {
                const uint32_t f[] = {0, 1, 2, 3, 4, 5, 6, 7, 12, 13, 14, 15, 36};
                if (rng() % 4 == 0) return 0x11u << 26 | R(16, rng() % 32, rng() % 32, 0, 48 + rng() % 16);
                if (rng() % 5 == 0) return 0x11u << 26 | R(20, 0, rng() % 32, rng() % 32, 32);
                return 0x11u << 26 | R(16, rng() % 32, rng() % 32, rng() % 32, f[rng() % 13]);
            }
        }
    }
    uint32_t simples() { const uint32_t k = rng() % 10; return k < 4 ? alu() : k < 6 ? mem() : vfpu(); }
    std::vector<uint32_t> programa(size_t n) {
        std::vector<uint32_t> p;
        while (p.size() < n) {
            const uint32_t pc = kBase + 4 * (uint32_t)p.size();
            if (rng() % 9 == 0 && p.size() + 20 < n) {
                const uint32_t salto = 2 + rng() % 5;
                switch (rng() % 7) {
                    case 0: case 1: p.push_back(I(0x04 + rng() % 4 + (rng() % 2 ? 0x10 : 0), reg(), reg(), salto)); break;
                    case 2: p.push_back(I(0x01, reg(), (rng() & 3) | (rng() % 2 ? 0x10 : 0), salto)); break;
                    case 3: p.push_back((rng() % 2 ? 0x08000000u : 0x0C000000u) | (((pc + 4 + 4 * salto) >> 2) & 0x03FFFFFF)); break;
                    case 4: p.push_back(0x11u << 26 | 8u << 21 | (rng() & 3) << 16 | salto); break;
                    case 5: p.push_back(0x12u << 26 | 8u << 21 | (rng() % 6) << 18 | (rng() & 3) << 16 | salto); break;
                    default: {
                        // nenhum desvio de antes pode cair no meio do trio lui/ori/jr
                        for (int q = 0; q < 7; q++) p.push_back(alu());
                        const uint32_t pc = kBase + 4 * (uint32_t)p.size(), d = pc + 4 * (4 + rng() % 4);
                        p.push_back(I(0x0F, 0, 25, d >> 16)), p.push_back(I(0x0D, 25, 25, d));
                        p.push_back(rng() % 2 ? R(25, 0, 0, 0, 8) : R(25, 0, 31, 0, 9));
                    }
                }
                uint32_t s;
                do s = simples(); while (s >> 26 == 0x35 || s >> 26 == 0x3D);
                p.push_back(s);
            } else p.push_back(simples());
        }
        p.push_back(I(4, 0, 0, (uint32_t)-1)), p.push_back(0);
        return p;
    }
};

}  // namespace

int main(int argc, char** argv) {
    const int rodadas = argc > 1 ? std::atoi(argv[1]) : 60;
    std::mt19937 rng(20261223);
    uint64_t instr = 0, fatias = 0;
    int chegaram = 0;
    for (int k = 0; k < rodadas; k++) {
        Maq mq(true);
        Gerador g{rng};
        const auto p = g.programa(3000);
        for (size_t j = 0; j < p.size(); j++) mq.esc(kBase + 4 * (uint32_t)j, p[j], 4);
        for (uint32_t a = 0; a < 0x1100; a += 4) mq.esc(kDados + a, valor(rng), 4);
        A::reiniciar(mq.ctx, kBase);
        for (int j = 1; j < 24; j++) mq.ctx.regs[j] = valor(rng);
        mq.ctx.regs[28] = kDados;
        for (int j = 0; j < 32; j++) mq.ctx.regs[A::F0 + j] = valor(rng);
        for (int j = 0; j < 128; j++) mq.ctx.regs[A::V0 + j] = valor(rng);
        mq.ctx.regs[A::FCR31] = k & 3;
        mq.ctx.fp_modo = A::modo_fp(k & 3);
        const uint32_t fim = kBase + 4 * (uint32_t)(p.size() - 2);
        for (int f = 0; f < 6000 && mq.ctx.pc != fim && !mq.exec->diferenca(); f++) mq.exec->rodar(mq.ctx.ciclos + 1 + rng() % 200);
        if (mq.exec->diferenca()) {
            CONFERE(false, "programa %d:\n%s", k, mq.exec->relatorio().c_str());
            break;
        }
        chegaram += mq.ctx.pc == fim;
        instr += mq.exec->estatistica().instrucoes_comparadas;
        fatias += mq.exec->estatistica().janelas;
    }
    std::printf("Allegrex: %d programas aleatórios (%d até o fim), %llu fatias e %llu instruções comparadas (%s)\n", rodadas, chegaram,
                (unsigned long long)fatias, (unsigned long long)instr, jit::nome_motor(jit::motor_padrao()));
    CONFERE(chegaram == rodadas, "nem todo programa chegou ao fim");
    std::printf(falhas ? "%d falha(s)\n" : "teste_allegrex: tudo certo\n", falhas);
    return falhas != 0;
}
