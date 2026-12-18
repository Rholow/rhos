#include "z80.hpp"

#include "../jit/executor.hpp"

namespace rhemu::z80 {
using jit::Contexto;

namespace {
uint32_t aj_sair(Contexto* c, uint32_t, uint32_t) {
    if (c->executor) static_cast<jit::Executor*>(c->executor)->sair();
    return 0;
}
}  // namespace

void instalar_ajudas(Contexto& ctx) { ctx.ajudas[AjSair] = aj_sair; }

void reiniciar(Contexto& c) {
    for (int r = 0; r < kRegsVisiveis; r++) c.regs[r] = 0;
    c.regs[A] = c.regs[F] = 0xFF;
    c.regs[B] = c.regs[C] = c.regs[D] = c.regs[E] = c.regs[H] = c.regs[L] = 0xFF;
    c.regs[IX] = c.regs[IY] = c.regs[SP] = 0xFFFF;
    c.regs[AF2] = c.regs[BC2] = c.regs[DE2] = c.regs[HL2] = 0xFFFF;
    c.pc = 0;
}

uint32_t interromper(Contexto& c, jit::Barramento& b, bool nmi, uint8_t dado) {
    if (c.regs[HALT]) {
        c.pc = (c.pc + 1) & 0xFFFF;
        c.regs[HALT] = 0;
    }
    c.regs[R] = c.regs[R] + 1;
    c.regs[EI] = 0;
    auto empilhar = [&](uint32_t v) {
        c.regs[SP] = (c.regs[SP] - 1) & 0xFFFF;
        b.esc(c.regs[SP], v & 0xFF, 8);
    };
    uint32_t ciclos;
    uint32_t destino;
    if (nmi) {
        c.regs[IFF1] = 0;
        destino = 0x66;
        ciclos = 11;
        empilhar(c.pc >> 8);
        empilhar(c.pc);
    } else {
        c.regs[IFF1] = c.regs[IFF2] = 0;
        empilhar(c.pc >> 8);
        empilhar(c.pc);
        if (c.regs[IM] == 2) {
            const uint32_t v = (c.regs[I] << 8 | dado) & 0xFFFF;
            destino = b.ler(v, 8) | b.ler((v + 1) & 0xFFFF, 8) << 8;
            ciclos = 19;
        } else {
            destino = c.regs[IM] == 0 ? (dado & 0x38) : 0x38;  // IM 0: só RST n no barramento
            ciclos = 13;
        }
    }
    c.pc = destino & 0xFFFF;
    c.regs[WZ] = c.pc;
    c.ciclos += ciclos;
    return ciclos;
}

}  // namespace rhemu::z80
