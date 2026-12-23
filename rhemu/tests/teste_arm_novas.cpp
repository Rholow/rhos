// RH-Emu — ARMv5TE (ARM946E-S do DS) e ARMv6K com VFPv2 (ARM11 do 3DS), S5:
//  1. cada instrução contra o gabarito do qemu (tests/dados/arm-ouro.c), pela referência e pelo tradutor;
//  2. troca de estado e de modo, conferidas à mão;
//  3. o tradutor contra a referência, com programas aleatórios ARM e Thumb que chamam um ao outro.
// Uso: teste_arm_novas <pasta dos gabaritos> [programas]
#include <cstdlib>
#include <random>
#include <string>

#include "../src/core/arm/interpretador.hpp"
#include "../src/core/arm/tradutor.hpp"
#include "casos_arm.h"
#include "maquina32.hpp"

using namespace rhemu;
using namespace teste;
namespace A = rhemu::arm;

namespace {
constexpr uint32_t kBase = 0x02000000, kDados = 0x02400000, kFuncA = 0x02100000, kFuncT = 0x02101000;

template <A::Variante V> struct Trad : A::Tradutor { Trad() : A::Tradutor(V) {} };
template <A::Variante V> struct Ref : A::Interpretador { Ref() : A::Interpretador(V) {} };
template <A::Variante V> using Maq = Maquina32<Trad<V>, Ref<V>>;
const char* nome(A::Variante v) { return v == A::Variante::V6K ? "ARMv6K" : "ARMv5TE"; }

void por_flags(jit::Contexto& c, uint32_t v) {
    c.regs[A::FN] = v >> 31, c.regs[A::FZ] = v >> 30 & 1, c.regs[A::FC] = v >> 29 & 1, c.regs[A::FV] = v >> 28 & 1;
    c.regs[A::CTRL] = (c.regs[A::CTRL] & ~0x080F0000u) | (v & 0x080F0000);
}

template <A::Variante V>
void gabarito(const std::string& pasta, jit::Motor motor) {
    const bool v6 = V == A::Variante::V6K;
    const std::string arq = pasta + (v6 ? "/arm-v6.txt" : "/arm-v5.txt");
    const std::vector<uint8_t> d = ler_hex(arq);
    CONFERE(!d.empty(), "falta %s", arq.c_str());
    size_t p = 0;
    Maq<V> mq(false, false, 16, motor);
    int ruins = 0, total = 0;
    for (int n = 0; n < (int)kNumArm * (int)kPorArm && p < d.size(); n++) {
        CasoArm c, q;
        if (!gerar_arm(n, v6, &c)) continue;
        total++;
        q = c;
        uint32_t *quer = reinterpret_cast<uint32_t*>(&q), *antes = reinterpret_cast<uint32_t*>(&c), tem[kPalavrasArm];
        for (int k = d[p++]; k > 0; k--, p += 5) quer[d[p]] = (uint32_t)d[p + 1] | (uint32_t)d[p + 2] << 8 | (uint32_t)d[p + 3] << 16 | (uint32_t)d[p + 4] << 24;
        const uint32_t pc = kBase + 8 * (uint32_t)n;
        const bool t = EH_THUMB(n);
        A::reiniciar(mq.ctx, pc | (t ? 1u : 0u), V);
        uint32_t* r = mq.ctx.regs;
        r[A::CTRL] = A::M_USR | (t ? A::T_BIT : 0);
        mq.esc(pc, t ? c.inst | 0xE7FE0000 : c.inst, 4), mq.esc(pc + 4, 0xEAFFFFFE, 4);
        for (int j = 0; j < 9; j++) r[j] = c.r[j];
        r[8] += kDados;
        por_flags(mq.ctx, c.cpsr);
        if (v6) A::por_fpscr(mq.ctx, c.fpscr);
        for (int j = 0; j < 8; j++) r[A::S0 + j] = c.s[j], mq.esc(kDados + 4 * (uint32_t)j, c.mem[j], 4);
        mq.exec->rodar(mq.ctx.ciclos + 1);
        for (int j = 0; j < 9; j++) tem[j] = r[j];
        tem[8] -= kDados, tem[9] = A::ler_cpsr(mq.ctx) & 0xF80F0000, tem[10] = v6 ? r[A::FPSCR] : c.fpscr;
        for (int j = 0; j < 8; j++) tem[11 + j] = r[A::S0 + j], tem[19 + j] = (uint32_t)mq.ler(kDados + 4 * (uint32_t)j, 4);
        std::string erro;
        for (int j = 0; j < kPalavrasArm; j++) {
            if (tem[j] == quer[j]) continue;
            char s[90];
            std::snprintf(s, sizeof s, " [%d] %08X, qemu %08X (era %08X)", j, (unsigned)tem[j], (unsigned)quer[j], (unsigned)antes[j]);
            erro += s;
        }
        if (!erro.empty() && ruins++ < 30) std::printf("  caso %d, %08X, FPSCR %08X:%s\n", n, (unsigned)c.inst, (unsigned)c.fpscr, erro.c_str());
    }
    CONFERE(!ruins && p == d.size(), "%s: %d casos diferentes do gabarito (%s)", nome(V), ruins, jit::nome_motor(motor));
    std::printf("%s: %d casos do gabarito (%s)\n", nome(V), total, jit::nome_motor(mq.exec->motor()));
}

// Programas curtos com o resultado sabido pelo manual.
template <A::Variante V>
void a_mao(jit::Motor motor) {
    const auto roda = [&](std::initializer_list<uint32_t> cod, auto antes, auto depois) {
        Maq<V> mq(false, false, 16, motor);
        uint32_t e = kBase;
        for (uint32_t i : cod) mq.esc(e, i, 4), e += 4;
        A::reiniciar(mq.ctx, kBase, V);
        antes(mq);
        for (int k = 0; k < 60; k++) mq.exec->rodar(mq.ctx.ciclos + 1);
        depois(mq);
    };
    const auto nada = [](auto&) {};
    // BLX imediato com H: vai para Thumb em kBase+0x12; lá, MOV r0,#5; BX LR volta para a segunda instrução.
    roda({0xFB000001, 0xE3A01007, 0xEAFFFFFE, 0, 0x20050000, 0x00004770}, nada, [](auto& m) {
        CONFERE(m.ctx.regs[0] == 5 && m.ctx.regs[1] == 7 && m.ctx.regs[14] == kBase + 4 && m.ctx.pc == kBase + 8, "%s: BLX imediato (r0 %u, r1 %u, pc %X)", nome(V), m.ctx.regs[0], m.ctx.regs[1], m.ctx.pc);
    });
    // LDR PC com o bit 0 ligado: passa para Thumb.
    roda({0xE59FF000, 0, kBase + 0x11, 0, 0xE7FE2009}, [](auto& m) { m.esc(kBase + 8, kBase + 0x11, 4); }, [](auto& m) {
        CONFERE(m.ctx.regs[0] == 9 && (m.ctx.regs[A::CTRL] & A::T_BIT) && m.ctx.pc == kBase + 0x13, "%s: LDR PC em Thumb (pc %X)", nome(V), m.ctx.pc);
    });
    if (V == A::Variante::V6K) {
        // LDREX/STREX: o primeiro STREX grava (0), o segundo falha (1). Depois um SVC.
        roda({0xE1980F9F, 0xE1881F92, 0xE1882F93, 0xEF000032, 0xEAFFFFFE}, [](auto& m) { m.ctx.regs[8] = kDados, m.ctx.regs[2] = 0x1234, m.ctx.regs[3] = 0x99, m.esc(kDados, 77, 4); }, [](auto& m) {
            CONFERE(m.ctx.regs[0] == 77 && m.ctx.regs[1] == 0 && m.ctx.regs[2] == 1 && m.ler(kDados, 4) == 0x1234 && m.ctx.regs[A::SVC_NUM] == 0x33, "LDREX/STREX/SVC");
        });
    } else {
        // SWI: modo supervisor, no vetor alto (0xFFFF0008), com o retorno em LR.
        roda({0xEF000001}, [](auto& m) { m.ctx.regs[A::CTRL] = A::M_SYS, m.esc(0xFFFF0008, 0xEAFFFFFE, 4); }, [](auto& m) {
            CONFERE(m.ctx.pc == 0xFFFF0008 && m.ctx.regs[14] == kBase + 4 && (m.ctx.regs[A::CTRL] & 31) == A::M_SVC, "SWI do ARMv5 (pc %X)", m.ctx.pc);
        });
    }
}

struct Gerador {
    std::mt19937& rng;
    bool v6;
    uint32_t a(uint32_t n) { return rng() % n; }
    const MoldeArm& molde(bool t) {
        while (true) {
            const MoldeArm& k = kMoldesArm[a(kNumArm)];
            if (!(k.tipo & T_) == !t && (v6 || !(k.tipo & V6_))) return k;
        }
    }
    uint32_t arm() {
        const uint32_t cond = a(3) ? 14 : a(14);
        const uint32_t k = a(40);
        if (k < 4) return cond << 28 | 0x028A8000 | 0xF00 | a(48) * 4;          // ADD r8,r10,#x: volta aos dados
        if (k == 4) return v6 ? cond << 28 | 0x01980F9F | a(8) << 12 : cond << 28 | 0x0E000F10 | a(8) << 12 | a(2) << 20 | a(8) << 16;  // LDREX; CP15
        if (k == 5) return v6 ? 0xE1880F90 | (8 | a(2)) << 12 | a(8) : 0xE1200070;  // STREX (r8 e r9: destino fora do dado); BKPT
        if (k == 6) return v6 ? 0xF1080000 | a(2) << 18 | a(8) << 6 : 0xEF000000 | a(256);
        if (k == 7) return cond << 28 | 0x0128F000 | a(8);                       // MSR CPSR_f
        if (k == 8 && v6) return cond << 28 | (a(2) ? 0x0EE10A10 : 0x0E1D0F70) | a(8) << 12;
        if (k == 9) return cond << 28 | 0x010F0000 | a(8) << 12;                 // MRS
        const MoldeArm& q = molde(false);
        uint32_t i = q.base | (rng() & q.livres);
        if ((q.tipo & LISTA_) && !(i & 0xFFFF)) i |= 1;
        if (q.base == 0xE0000000 || q.base == 0xE0000010 || q.base == 0xE2000000)
            if ((i >> 23 & 3) == 2) i |= 1u << 20;
        return (i & 0x0FFFFFFF) | cond << 28;
    }
    uint32_t thumb() {
        switch (a(12)) {
            case 0: return 0x4680 | (9 + a(2)) << 3;                        // MOV r8,r9/r10
            case 1: return 0x6800 | a(2) << 12 | a(2) << 11 | a(32) << 6 | a(8);  // LDR/STR [r0]
            case 2: return 0x9000 | a(2) << 11 | a(8) << 8 | (4 + a(60));
            case 3: return 0x4800 | a(8) << 8 | a(64);
            case 4: return v6 ? 0xB660 | a(2) << 4 | a(8) : 0xDF00 | a(256);
            case 5: return 0x5000 | a(4096);
            case 6: return 0x4400 | a(3) << 8 | a(2) << 6 | (a(2) ? 8 : 0) << 3 | a(8) << 3 | a(8);
            default: { const MoldeArm& q = molde(true); return q.base | (rng() & q.livres); }
        }
    }
};

template <A::Variante V>
void aleatorios(int rodadas) {
    std::mt19937 rng(V == A::Variante::V6K ? 1176 : 946);
    uint64_t instr = 0;
    int chegaram = 0;
    A::Ganchos g;  // sem estado: a comparação roda cada trecho duas vezes
    g.ler = [](void*, uint32_t i) { return i * 0x9E3779B1u; };
    g.esc = [](void*, uint32_t, uint32_t) {};
    for (int k = 0; k < rodadas && !falhas; k++) {
        const bool t = k & 1;
        Maq<V> mq(true);
        Gerador ge{rng, V == A::Variante::V6K};
        // Funções chamadas: 8 ARM (voltam com BX LR ou LDM com o PC) e 8 Thumb (PUSH {LR} ... POP {PC}).
        for (uint32_t f = 0; f < 8; f++) {
            uint32_t e = kFuncA + 64 * f;
            if (f & 1) mq.esc(e, 0xE92D4000, 4), e += 4;
            for (int j = 0; j < 6; j++) mq.esc(e, ge.arm(), 4), e += 4;
            mq.esc(e, f & 1 ? 0xE8BD8000 : 0xE12FFF1E, 4);
            e = kFuncT + 64 * f;
            mq.esc(e, 0xB500, 2), e += 2;
            for (int j = 0; j < 9; j++) mq.esc(e, ge.thumb(), 2), e += 2;
            mq.esc(e, 0xBD00, 2);
        }
        const uint32_t n = 2500, tam = t ? 2 : 4;
        uint32_t e = kBase;
        for (uint32_t j = 0; j < n; j++) {
            const uint32_t s = ge.a(6);
            const auto p = [&](uint32_t i) { mq.esc(e, i, tam), e += tam; };
            if (ge.a(10)) { p(t ? ge.thumb() : ge.arm()); continue; }
            const uint32_t f = 64 * ge.a(8);
            if (!t) {
                const uint32_t da = (kFuncA + f - e - 8) >> 2 & 0xFFFFFF, dt = (kFuncT + f - e - 8) >> 2 & 0xFFFFFF;
                switch (ge.a(4)) {
                    case 0: p((ge.a(15) << 28) | 0x0A000000 | s); break;
                    case 1: p(ge.a(15) << 28 | 0x0B000000 | da); break;
                    case 2: p(0xFA000000 | dt); break;
                    default: p(ge.a(15) << 28 | 0x012FFF3B); break;  // BLX r11
                }
            } else {
                switch (ge.a(4)) {
                    case 0:  // o desvio não pode cair no meio de um BL
                        p(0xD000 | ge.a(14) << 8 | s);
                        for (int q = 0; q < 8; q++) p(ge.thumb());
                        break;
                    case 1: { const uint32_t d = kFuncT + f - e - 4; p(0xF000 | (d >> 12 & 0x7FF)), p(0xF800 | (d >> 1 & 0x7FF)); break; }
                    case 2: { const uint32_t d = kFuncA + f - (e & ~3u) - 4; p(0xF000 | (d >> 12 & 0x7FF)), p(0xE800 | (d >> 1 & 0x7FE)); break; }
                    default: p(0x47D8); break;  // BLX r11
                }
            }
        }
        const uint32_t fim = e;
        for (int j = 0; j < 16; j++) mq.esc(e, t ? 0xE7FE : 0xEAFFFFFE, tam), e += tam;
        A::reiniciar(mq.ctx, kBase | (t ? 1u : 0u), V);
        uint32_t* r = mq.ctx.regs;
        for (uint32_t v : {r[A::VETOR] + 4, r[A::VETOR] + 8}) mq.esc(v, 0xE1B0F00E, 4);
        for (uint32_t x = 0; x < 0x600; x += 4) mq.esc(kDados + x, valor(rng), 4);
        for (int j = 0; j < 8; j++) r[j] = valor(rng);
        for (int j = 0; j < 32; j++) r[A::S0 + j] = valor(rng);
        r[8] = r[9] = r[10] = kDados + 0x100, r[11] = (k & 2 ? kFuncT | 1 : kFuncA), r[13] = kDados + 0x500;
        r[A::CTRL] = A::M_SYS | (t ? A::T_BIT : 0);
        mq.ctx.usuario = &g;
        const auto no_fim = [&] { const uint32_t p = mq.ctx.pc & ~1u; return p >= fim && p < fim + 16 * tam; };
        for (int f = 0; f < 9000 && !no_fim() && !mq.exec->diferenca(); f++) mq.exec->rodar(mq.ctx.ciclos + 1 + rng() % 200);
        if (mq.exec->diferenca()) {
            CONFERE(false, "%s, programa %d:\n%s", nome(V), k, mq.exec->relatorio().c_str());
            break;
        }
        chegaram += no_fim();
        if (!no_fim() && std::getenv("ARM_PCS")) std::printf("  programa %d parou em %X: %s\n", k, (unsigned)mq.ctx.pc, mq.ref.registradores(mq.ctx).c_str());
        instr += mq.exec->estatistica().instrucoes_comparadas;
    }
    std::printf("%s: %d programas aleatórios (%d até o fim), %llu instruções comparadas (%s)\n", nome(V), rodadas, chegaram,
                (unsigned long long)instr, jit::nome_motor(jit::motor_padrao()));
    CONFERE(chegaram * 10 >= rodadas * 8, "poucos programas chegaram ao fim");
}
}  // namespace

int main(int argc, char** argv) {
    const std::string pasta = argc > 1 ? argv[1] : "tests/dados";
    const int n = argc > 2 ? std::atoi(argv[2]) : 60;
    for (const jit::Motor m : {jit::Motor::Referencia, jit::motor_padrao()}) {
        gabarito<A::Variante::V5TE>(pasta, m), gabarito<A::Variante::V6K>(pasta, m);
        a_mao<A::Variante::V5TE>(m), a_mao<A::Variante::V6K>(m);
    }
    aleatorios<A::Variante::V5TE>(n * 2), aleatorios<A::Variante::V6K>(n * 2);
    std::printf(falhas ? "%d falha(s)\n" : "teste_arm_novas: tudo certo\n", falhas);
    return falhas != 0;
}
