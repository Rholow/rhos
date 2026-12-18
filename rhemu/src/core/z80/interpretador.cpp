#include "interpretador.hpp"

#include <cstdio>

#include "../jit/executor.hpp"
#include "z80_ponte.h"

namespace rhemu::z80 {
using jit::Barramento;
using jit::Contexto;

Interpretador::Interpretador() : cpu_(z80p_novo()) {}
Interpretador::~Interpretador() { z80p_livre(cpu_); }

void Interpretador::passo(Contexto& c, Barramento& b) {
    z80p_regs r{};
    r.pc = (uint16_t)c.pc;
    r.sp = (uint16_t)c.regs[SP];
    r.af = (uint16_t)(c.regs[A] << 8 | c.regs[F]);
    r.bc = (uint16_t)(c.regs[B] << 8 | c.regs[C]);
    r.de = (uint16_t)(c.regs[D] << 8 | c.regs[E]);
    r.hl = (uint16_t)(c.regs[H] << 8 | c.regs[L]);
    r.ix = (uint16_t)c.regs[IX];
    r.iy = (uint16_t)c.regs[IY];
    r.wz = (uint16_t)c.regs[WZ];
    r.af2 = (uint16_t)c.regs[AF2];
    r.bc2 = (uint16_t)c.regs[BC2];
    r.de2 = (uint16_t)c.regs[DE2];
    r.hl2 = (uint16_t)c.regs[HL2];
    r.i = (uint8_t)c.regs[I];
    r.r = (uint8_t)ler_r(c);
    r.im = (uint8_t)c.regs[IM];
    r.iff1 = (uint8_t)c.regs[IFF1];
    r.iff2 = (uint8_t)c.regs[IFF2];
    z80p_por(cpu_, &r);
    // O z80.h busca o opcode seguinte no último ciclo da instrução (sobreposto): o passo vai do 1º ciclo da
    // busca desta instrução até o ciclo em que a próxima busca começa, que não é atendido nem contado.
    uint64_t pinos = z80p_prefetch(cpu_, (uint16_t)c.pc);
    bool halt = false;
    uint32_t m1_bytes[8], n_m1 = 0;  // bytes buscados em M1 (prefixos e opcode): para saber se foi EI
    for (int t = 0; t < 1000; t++) {
        pinos = z80p_tick(cpu_, pinos);
        if (pinos & Z80P_HALT) halt = true;
        if (t > 0 && z80p_opdone(cpu_)) break;
        c.ciclos++;
        const uint32_t end = (uint32_t)(pinos & 0xFFFF);
        if (pinos & Z80P_MREQ) {
            if (pinos & Z80P_RD) {
                const uint64_t v = b.ler(end, 8) & 0xFF;
                pinos = (pinos & ~0xFF0000ULL) | (v << 16);
                if ((pinos & Z80P_M1) && n_m1 < 8) m1_bytes[n_m1++] = (uint32_t)v;
            } else if (pinos & Z80P_WR) {
                b.esc(end, (uint32_t)(pinos >> 16) & 0xFF, 8);
            }
        } else if ((pinos & Z80P_IORQ) && !(pinos & Z80P_M1)) {
            if (pinos & Z80P_RD) {
                const uint64_t v = b.ler(kPortas + end, 8) & 0xFF;
                pinos = (pinos & ~0xFF0000ULL) | (v << 16);
            } else if (pinos & Z80P_WR) {
                b.esc(kPortas + end, (uint32_t)(pinos >> 16) & 0xFF, 8);
            }
        }
    }
    z80p_ler(cpu_, &r);
    const uint32_t r_antes = c.regs[R];
    c.pc = (uint16_t)(r.pc - 1);  // a busca seguinte já andou o PC
    c.regs[SP] = r.sp;
    c.regs[A] = r.af >> 8;
    c.regs[F] = r.af & 0xFF;
    c.regs[B] = r.bc >> 8;
    c.regs[C] = r.bc & 0xFF;
    c.regs[D] = r.de >> 8;
    c.regs[E] = r.de & 0xFF;
    c.regs[H] = r.hl >> 8;
    c.regs[L] = r.hl & 0xFF;
    c.regs[IX] = r.ix;
    c.regs[IY] = r.iy;
    c.regs[WZ] = r.wz;
    c.regs[AF2] = r.af2;
    c.regs[BC2] = r.bc2;
    c.regs[DE2] = r.de2;
    c.regs[HL2] = r.hl2;
    c.regs[I] = r.i;
    // R: o contador anda o mesmo tanto que o do z80.h (os 7 bits de baixo), o bit 7 vem dele
    c.regs[R] = r_antes + (((uint32_t)r.r - r_antes) & 0x7F);
    c.regs[R7] = r.r & 0x80;
    c.regs[IM] = r.im;
    c.regs[IFF1] = r.iff1;
    c.regs[IFF2] = r.iff2;
    bool ei = n_m1 > 0 && m1_bytes[n_m1 - 1] == 0xFB;
    for (uint32_t k = 0; k + 1 < n_m1; k++)
        if (m1_bytes[k] != 0xDD && m1_bytes[k] != 0xFD) ei = false;
    c.regs[EI] = ei ? 1 : 0;
    if (halt) {
        c.regs[HALT] = 1;
        if (c.executor) static_cast<jit::Executor*>(c.executor)->sair();
    }
}

bool Interpretador::iguais(const Contexto& a, const Contexto& b) const {
    if ((a.pc & 0xFFFF) != (b.pc & 0xFFFF)) return false;
    for (int r = 0; r < kRegsVisiveis; r++) {
        if (r == R) {
            if ((a.regs[R] & 0x7F) != (b.regs[R] & 0x7F)) return false;
            continue;
        }
        if (a.regs[r] != b.regs[r]) return false;
    }
    return true;
}

std::string Interpretador::registradores(const Contexto& c) const {
    char t[200];
    std::snprintf(t, sizeof t,
                  "AF=%02X%02X BC=%02X%02X DE=%02X%02X HL=%02X%02X IX=%04X IY=%04X SP=%04X I=%02X R=%02X WZ=%04X IM%u "
                  "IFF=%u%u%s%s",
                  c.regs[A], c.regs[F], c.regs[B], c.regs[C], c.regs[D], c.regs[E], c.regs[H], c.regs[L], c.regs[IX],
                  c.regs[IY], c.regs[SP], c.regs[I], ler_r(c), c.regs[WZ], c.regs[IM], c.regs[IFF1], c.regs[IFF2],
                  c.regs[EI] ? " EI" : "", c.regs[HALT] ? " HALT" : "");
    return t;
}

std::string Interpretador::desmontar(uint32_t pc, Barramento& b) const {
    char t[64];
    std::snprintf(t, sizeof t, "%04X  %02X %02X %02X %02X", pc & 0xFFFF, b.espiar(pc & 0xFFFF),
                  b.espiar((pc + 1) & 0xFFFF), b.espiar((pc + 2) & 0xFFFF), b.espiar((pc + 3) & 0xFFFF));
    return t;
}

}  // namespace rhemu::z80
