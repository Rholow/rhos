#include "m68k.hpp"

#include "../jit/executor.hpp"
#include "m68k_ponte.h"

namespace rhemu::m68k {
using jit::Contexto;

namespace {
uint32_t aj_sair(Contexto* c, uint32_t, uint32_t) {
    if (c->executor) static_cast<jit::Executor*>(c->executor)->sair();
    return 0;
}
// Deslocamento genérico (tipo: 0 AS, 1 LS, 2 ROX, 3 RO), bit a bit, como no 68000.
uint32_t deslocar(uint32_t tipo, bool esq, uint32_t bits, uint32_t v, uint32_t n, uint32_t& sr) {
    const uint32_t mask = bits == 32 ? 0xFFFFFFFFu : (1u << bits) - 1, msb = 1u << (bits - 1);
    v &= mask;
    uint32_t x = (sr & XF) ? 1 : 0, c = 0;
    bool estouro = false;
    if (n == 0) {
        c = tipo == 2 ? x : 0;
    } else {
        for (uint32_t i = 0; i < n; i++) {
            const uint32_t antes = v;
            if (esq) {
                c = (v & msb) ? 1 : 0;
                v = (v << 1) & mask;
                if (tipo == 2) v |= x;
                if (tipo == 3) v |= c;
                if (tipo == 0 && ((v ^ antes) & msb)) estouro = true;
            } else {
                c = v & 1;
                v >>= 1;
                if (tipo == 0) v |= antes & msb;
                if (tipo == 2 && x) v |= msb;
                if (tipo == 3 && c) v |= msb;
            }
            if (tipo != 3) x = c;
        }
    }
    uint32_t f = sr & 0xFFE0;
    f |= (n == 0 || tipo == 3) ? (sr & XF) : (x ? XF : 0);
    if (v & msb) f |= NF;
    if (v == 0) f |= ZF;
    if (estouro) f |= VF;
    if (c) f |= CF;
    sr = f;
    return v;
}

uint32_t aj_deslocar_reg(Contexto* c, uint32_t op, uint32_t n) {
    static const uint32_t bits_de[3] = {8, 16, 32};
    const uint32_t tam = (op >> 6) & 3, reg = op & 7;
    const uint32_t bits = bits_de[tam];
    const uint32_t mask = bits == 32 ? 0xFFFFFFFFu : (1u << bits) - 1;
    uint32_t sr = c->regs[SR];
    const uint32_t r = deslocar((op >> 3) & 3, (op >> 8) & 1, bits, c->regs[D0 + reg], n, sr);
    c->regs[D0 + reg] = (c->regs[D0 + reg] & ~mask) | r;
    c->regs[SR] = sr;
    m68kp_extras e;
    m68kp_ler_extras(&e);
    return n ? n << e.shift : 0;
}

uint32_t aj_deslocar_mem(Contexto* c, uint32_t op, uint32_t v) {
    uint32_t sr = c->regs[SR];
    const uint32_t r = deslocar((op >> 9) & 3, (op >> 8) & 1, 16, v, 1, sr);
    c->regs[SR] = sr;
    return r;
}

uint32_t aj_ciclos_mul(Contexto*, uint32_t com_sinal, uint32_t fonte) {
    uint32_t c = 0;
    if (com_sinal) {
        uint32_t f = 0;
        for (uint32_t y = (uint32_t)(int32_t)(int16_t)fonte; y; y >>= 1)
            if ((y & 1) != f) {
                c += 2;
                f = 1 - f;
            }
    } else {
        for (uint32_t y = fonte & 0xFFFF; y; y >>= 1)
            if (y & 1) c += 2;
    }
    return c;
}

uint32_t ler32(jit::Barramento& b, uint32_t a) {
    const uint32_t hi = b.ler(a & 0xFFFFFF, 16) & 0xFFFF;
    return hi << 16 | (b.ler((a + 2) & 0xFFFFFF, 16) & 0xFFFF);
}
}  // namespace

void instalar_ajudas(Contexto& ctx) {
    ctx.ajudas[AjSair] = aj_sair;
    ctx.ajudas[AjDeslocarReg] = aj_deslocar_reg;
    ctx.ajudas[AjDeslocarMem] = aj_deslocar_mem;
    ctx.ajudas[AjCiclosMul] = aj_ciclos_mul;
}

void reiniciar(Contexto& c, jit::Barramento& b) {
    for (int r = 0; r < kRegsVisiveis; r++) c.regs[r] = 0;
    c.regs[SR] = 0x2700;
    c.regs[A7] = ler32(b, 0);
    c.pc = ler32(b, 4) & 0xFFFFFF;
}

uint32_t interromper(Contexto& c, jit::Barramento& b, uint32_t nivel) {
    const uint32_t sr = c.regs[SR];
    if (!(sr & SF)) {  // entra no supervisor: troca a pilha
        const uint32_t usp = c.regs[A7];
        c.regs[A7] = c.regs[OUTRO_SP];
        c.regs[OUTRO_SP] = usp;
    }
    c.regs[SR] = (sr & ~0x8700u) | SF | (nivel << 8);
    c.regs[PARADO] = 0;
    uint32_t sp = c.regs[A7];
    sp -= 4;
    b.esc(sp & 0xFFFFFF, (c.pc >> 16) & 0xFFFF, 16);
    b.esc((sp + 2) & 0xFFFFFF, c.pc & 0xFFFF, 16);
    sp -= 2;
    b.esc(sp & 0xFFFFFF, sr & 0xFFFF, 16);
    c.regs[A7] = sp;
    c.pc = ler32(b, (24 + nivel) * 4) & 0xFFFFFF;
    const uint32_t ciclos = m68kp_ciclos_excecao(24 + nivel);
    c.ciclos += ciclos;
    return ciclos;
}

}  // namespace rhemu::m68k
