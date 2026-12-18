#include "sm83.hpp"

#include "../jit/executor.hpp"

namespace rhemu::sm83 {
using jit::Contexto;

namespace {
uint32_t aj_sair(Contexto* c, uint32_t, uint32_t) {
    if (c->executor) static_cast<jit::Executor*>(c->executor)->sair();
    return 0;
}
}  // namespace

void instalar_ajudas(Contexto& ctx) { ctx.ajudas[AjSair] = aj_sair; }

void reiniciar(Contexto& c, bool cor) {
    for (int r = 0; r < kRegsVisiveis; r++) c.regs[r] = 0;
    if (cor) {
        c.regs[A] = 0x11, c.regs[F] = 0x80;
        c.regs[B] = 0x00, c.regs[C] = 0x00, c.regs[D] = 0xFF, c.regs[E] = 0x56, c.regs[H] = 0x00, c.regs[L] = 0x0D;
    } else {
        c.regs[A] = 0x01, c.regs[F] = 0xB0;
        c.regs[B] = 0x00, c.regs[C] = 0x13, c.regs[D] = 0x00, c.regs[E] = 0xD8, c.regs[H] = 0x01, c.regs[L] = 0x4D;
    }
    c.regs[SP] = 0xFFFE;
    c.pc = 0x0100;
}

uint32_t interromper(Contexto& c, jit::Barramento& b, uint32_t bit) {
    c.regs[HALT] = 0;
    c.regs[IME] = 0;
    c.regs[EI] = 0;
    uint32_t sp = c.regs[SP];
    sp = (sp - 1) & 0xFFFF;
    b.esc(sp, (c.pc >> 8) & 0xFF, 8);
    sp = (sp - 1) & 0xFFFF;
    b.esc(sp, c.pc & 0xFF, 8);
    c.regs[SP] = sp;
    c.pc = 0x40 + 8 * bit;
    c.ciclos += 20;
    return 20;
}

}  // namespace rhemu::sm83
