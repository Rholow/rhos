// RH-Emu — unidades vetoriais do PS2 (S6): o tradutor contra a referência, com microprogramas aleatórios (contas, marcas,
// Q e P atrasados, desvios, memória, XGKICK, I e E). O gabarito do chip de verdade são os programas do ps2autotests.
// Uso: teste_vu [programas]
#include <cstdlib>
#include <random>

#include "../src/core/ps2/vu.hpp"
#include "maquina32.hpp"

using namespace rhemu;
using namespace teste;

namespace {
struct Maq {
    jit::Mapa mapa;
    jit::Contexto ctx;
    vu::Tradutor trad;
    vu::Interpretador ref;
    std::vector<uint8_t> micro = std::vector<uint8_t>(0x4000), dados = std::vector<uint8_t>(0x4000);
    std::unique_ptr<jit::Executor> exec;
    vu::GanchosVu g;
    bool fim = false;
    int kicks = 0;
    Maq() {
        vu::preparar_mapa(mapa, micro.data(), dados.data(), 0x4000, this, [](void* d, uint32_t, uint32_t, uint32_t) { static_cast<Maq*>(d)->kicks++; });
        jit::OpcoesExecutor o;
        o.memoria = 8u << 20;
        g.dono = this;
        g.fim = [](void* d) { auto* m = static_cast<Maq*>(d); m->fim = true, m->exec->sair(); };
        ctx.usuario = &g;
        exec = std::make_unique<jit::Executor>(trad, ref, ctx, mapa, o);
        exec->comparar(true);
    }
};

struct Gerador {
    std::mt19937& rng;
    uint32_t a(uint32_t n) { return rng() % n; }
    uint32_t vf() { return a(3) ? a(8) : a(32); }     // poucos registradores: mais esperas e dependências
    uint32_t vi() { return a(8); }
    uint32_t dest() { return a(3) ? 15 : a(16); }
    uint32_t C(uint32_t d, uint32_t t, uint32_t s, uint32_t f, uint32_t fn) { return d << 21 | t << 16 | s << 11 | f << 6 | fn; }
    uint32_t cima() {
        if (a(5) == 0) return C(0, 0, 0, 0xB, 0x3F);  // NOP
        if (a(3)) return C(dest(), vf(), vf(), vf(), a(0x30));
        uint32_t n;
        do n = a(0x30); while (n == 0x2B);
        return C(dest(), vf(), vf(), n >> 2, 0x3C | (n & 3));
    }
    uint32_t baixo() {
        switch (a(14)) {
            case 0: return C(dest(), vf(), vi(), 0, 0) | a(0x7FF);                      // LQ
            case 1: return 1u << 25 | C(dest(), vi(), vf(), 0, 0) | a(0x7FF);           // SQ
            case 2: return (4u + a(2)) << 25 | C(1u << a(4), vi(), vi(), 0, 0) | a(0x7FF);
            case 3: return (8u + a(2)) << 25 | C(a(16), vi(), vi(), 0, 0) | a(0x7FF);
            case 4: return (0x10u + a(4)) << 25 | (rng() & 0xFFFFFF);
            case 5: return (0x14u + a(4)) << 25 | C(a(2), vi(), 0, 0, 0) | a(0x7FF);
            case 6: { static const uint32_t o[4] = {0x18, 0x1A, 0x1B, 0x1C}; return o[a(4)] << 25 | C(0, vi(), vi(), 0, 0); }
            case 7: { static const uint32_t o[5] = {0x30, 0x31, 0x32, 0x34, 0x35}; return 0x40u << 25 | C(0, vi(), vi(), vi(), o[a(5)]); }
            default: {
                static const uint8_t o[] = {0x30, 0x31, 0x34, 0x35, 0x36, 0x37, 0x38, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43,
                                            0x64, 0x64, 0x68, 0x69, 0x6C, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x78, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7E};
                const uint32_t n = o[a(sizeof o)];
                uint32_t t = vf(), s = vf(), d = dest();
                if (n == 0x34 || n == 0x36 || n == 0x3D || n == 0x6C) s = vi();
                if (n == 0x35 || n == 0x37 || n == 0x3C || n == 0x68 || n == 0x69) t = vi();
                if (n == 0x3E || n == 0x3F) t = vi(), s = vi(), d = 1u << a(4);
                return 0x40u << 25 | C(d, t, s, n >> 2, 0x3C | (n & 3));
            }
        }
    }
    uint32_t desvio(int pares) {
        static const uint32_t o[8] = {0x20, 0x21, 0x28, 0x29, 0x2C, 0x2D, 0x2E, 0x2F};
        return o[a(8)] << 25 | C(0, 8 + a(4), vi(), 0, 0) | (uint32_t)pares;
    }
};

void aleatorios(int rodadas) {
    std::mt19937 rng(5901);
    uint64_t instr = 0;
    int kicks = 0;
    for (int k = 0; k < rodadas && !falhas; k++) {
        Maq mq;
        Gerador g{rng};
        const auto par = [&](uint32_t n, uint32_t baixo, uint32_t cima) { std::memcpy(&mq.micro[8 * n], &baixo, 4), std::memcpy(&mq.micro[8 * n + 4], &cima, 4); };
        uint32_t n = 0;
        while (n < 1000) {
            if (g.a(12) == 0 && n + 12 < 1000) { par(n++, g.desvio(1 + (int)g.a(6)), g.cima()); par(n++, g.baixo(), g.cima()); continue; }
            if (g.a(40) == 0) { par(n++, valor(rng), g.cima() | 1u << 31); continue; }
            par(n++, g.baixo(), g.cima());
        }
        for (; n < 1020; n++) par(n, 0x8000033C, 0x2FF | (n == 1010 ? 1u << 30 : 0));
        for (size_t e = 0; e < mq.dados.size(); e += 4) { const uint32_t v = valor(rng); std::memcpy(&mq.dados[e], &v, 4); }
        vu::reiniciar(mq.ctx);
        uint32_t* r = mq.ctx.regs;
        for (int j = vu::VF + 4; j < vu::VI; j++) r[j] = valor(rng);
        for (int j = 1; j < 16; j++) r[vu::VI + j] = rng() & 0xFFFF;
        r[vu::TOP] = 0x123, r[vu::ITOP] = 0x45;
        const uint32_t todos = vu::leitores(mq.micro.data(), 0x4000);
        CONFERE(todos == 7, "leitores: %u", (unsigned)todos);
        mq.ctx.pc = todos;
        for (int f = 0; f < 4000 && !mq.fim && !mq.exec->diferenca(); f++) mq.exec->rodar(mq.ctx.ciclos + 1 + rng() % 200);
        if (mq.exec->diferenca()) { CONFERE(false, "programa %d:\n%s", k, mq.exec->relatorio().c_str()); break; }
        CONFERE(mq.fim, "programa %d não terminou (PC %X)", k, (unsigned)mq.ctx.pc);
        instr += mq.exec->estatistica().instrucoes_comparadas;
        kicks += mq.kicks;
    }
    std::printf("VU: %d microprogramas aleatórios, %llu pares comparados, %d XGKICK (%s)\n", rodadas, (unsigned long long)instr, kicks, jit::nome_motor(jit::motor_padrao()));
}
}  // namespace

int main(int argc, char** argv) {
    aleatorios((argc > 1 ? std::atoi(argv[1]) : 60) * 4);
    std::printf(falhas ? "%d falha(s)\n" : "teste_vu: tudo certo\n", falhas);
    return falhas != 0;
}
