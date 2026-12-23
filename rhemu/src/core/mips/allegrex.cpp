#include "allegrex.hpp"

namespace rhemu::allegrex {
using jit::Contexto;

namespace {
Ganchos* ganchos(Contexto* c) { return static_cast<Ganchos*>(c->usuario); }
uint32_t aj_parar(Contexto* c, uint32_t, uint32_t) {
    c->limite = c->ciclos;  // a ligação entre blocos não pula mais; o executor decide
    return 0;
}
uint32_t aj_syscall(Contexto* c, uint32_t codigo, uint32_t) {
    Ganchos* g = ganchos(c);
    if (g && g->syscall) g->syscall(g->dono, codigo);
    return aj_parar(c, 0, 0);
}
uint32_t aj_break(Contexto* c, uint32_t codigo, uint32_t pc) {
    Ganchos* g = ganchos(c);
    if (g && g->parada) g->parada(g->dono, codigo, pc);
    return aj_parar(c, 0, 0);
}
uint32_t aj_div(Contexto* c, uint32_t a, uint32_t b) {
    const int32_t n = (int32_t)a, d = (int32_t)b;
    if (d == 0) c->regs[LO] = n < 0 ? 1u : 0xFFFFFFFFu, c->regs[HI] = a;
    else if (a == 0x80000000u && d == -1) c->regs[LO] = 0x80000000u, c->regs[HI] = 0xFFFFFFFFu;
    else c->regs[LO] = (uint32_t)(n / d), c->regs[HI] = (uint32_t)(n % d);
    return 0;
}
uint32_t aj_divu(Contexto* c, uint32_t a, uint32_t b) {
    if (b == 0) c->regs[LO] = a <= 0xFFFF ? 0xFFFFu : 0xFFFFFFFFu, c->regs[HI] = a;
    else c->regs[LO] = a / b, c->regs[HI] = a % b;
    return 0;
}
uint32_t aj_bitrev(Contexto*, uint32_t v, uint32_t) {
    v = (v >> 1 & 0x55555555u) | (v & 0x55555555u) << 1;
    v = (v >> 2 & 0x33333333u) | (v & 0x33333333u) << 2;
    v = (v >> 4 & 0x0F0F0F0Fu) | (v & 0x0F0F0F0Fu) << 4;
    v = (v >> 8 & 0x00FF00FFu) | (v & 0x00FF00FFu) << 8;
    return v >> 16 | v << 16;
}
uint32_t aj_clz(Contexto*, uint32_t v, uint32_t) {
    uint32_t n = 0;
    while (n < 32 && !(v & 0x80000000u)) v <<= 1, n++;
    return n;
}
uint32_t aj_vfpu(Contexto* c, uint32_t i, uint32_t) { vfpu(*c, i); return 0; }
uint32_t aj_cop0(Contexto*, uint32_t, uint32_t) { return 0; }  // modo usuário: os jogos não usam
}  // namespace

void instalar_ajudas(Contexto& ctx) {
    ctx.ajudas[AjSyscall] = aj_syscall;
    ctx.ajudas[AjBreak] = aj_break;
    ctx.ajudas[AjDiv] = aj_div;
    ctx.ajudas[AjDivu] = aj_divu;
    ctx.ajudas[AjBitrev] = aj_bitrev;
    ctx.ajudas[AjClz] = aj_clz;
    ctx.ajudas[AjVfpu] = aj_vfpu;
    ctx.ajudas[AjParar] = aj_parar;
    ctx.ajudas[AjCop0] = aj_cop0;
}

void reiniciar(Contexto& c, uint32_t pc) {
    for (uint32_t& r : c.regs) r = 0;
    c.regs[PFXS] = c.regs[PFXT] = kPfxPadrao;
    c.regs[VCC] = 0x3F;
    c.regs[VCTRL + 7] = 0x7772CEAB;
    for (int k = 0; k < 8; k++) c.regs[VCTRL + 8 + k] = 0x3F800001u;
    c.regs[FCR31] = 0x00000E00;
    c.fp_modo = modo_fp(c.regs[FCR31]);
    for (int k = 0; k < 128; k++) c.regs[V0 + k] = 0x7F800001u;
    c.pc = pc;
}

}  // namespace rhemu::allegrex
