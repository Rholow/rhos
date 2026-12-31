#include "interpretador.hpp"

#include <cstdio>

#include "../jit/executor.hpp"

extern "C" {
#include "cpu.h"
}

namespace rhemu::w65816 {
using jit::Barramento;
using jit::Contexto;

namespace {

uint8_t ler_cb(void* mem, uint32_t adr) {
    auto* i = static_cast<Interpretador*>(mem);
    i->ctx_->ciclos += velocidade(adr, i->ctx_->regs[VEL_RAPIDA]);
    return (uint8_t)i->bus_->ler(adr & 0xFFFFFF, 8);
}
void esc_cb(void* mem, uint32_t adr, uint8_t v) {
    auto* i = static_cast<Interpretador*>(mem);
    i->ctx_->ciclos += velocidade(adr, i->ctx_->regs[VEL_RAPIDA]);
    i->bus_->esc(adr & 0xFFFFFF, v, 8);
}
void ocioso_cb(void* mem, bool) {
    auto* c = static_cast<Interpretador*>(mem)->ctx_;
    c->ciclos += interno(c->regs[VEL_RAPIDA]);
}

}  // namespace

void para_cpu(const Contexto& c, ::Cpu* p) {
    p->a = (uint16_t)c.regs[A];
    p->x = (uint16_t)c.regs[X];
    p->y = (uint16_t)c.regs[Y];
    p->sp = (uint16_t)c.regs[S];
    p->dp = (uint16_t)c.regs[D];
    p->db = (uint8_t)c.regs[DB];
    p->k = (uint8_t)(c.pc >> 16);
    p->pc = (uint16_t)c.pc;
    p->n = c.regs[FN] & 1;
    p->v = c.regs[FV] & 1;
    p->z = c.regs[FZ] & 1;
    p->c = c.regs[FC] & 1;
    p->i = c.regs[FI] & 1;
    p->d = c.regs[FD] & 1;
    p->e = (c.pc >> 26) & 1;
    p->mf = (c.pc >> 25) & 1;
    p->xf = (c.pc >> 24) & 1;
}

void do_cpu(const ::Cpu* p, Contexto& c) {
    c.regs[A] = p->a;
    c.regs[X] = p->x;
    c.regs[Y] = p->y;
    c.regs[S] = p->sp;
    c.regs[D] = p->dp;
    c.regs[DB] = p->db;
    c.regs[FN] = p->n;
    c.regs[FV] = p->v;
    c.regs[FZ] = p->z;
    c.regs[FC] = p->c;
    c.regs[FI] = p->i;
    c.regs[FD] = p->d;
    c.regs[FE] = p->e;
    c.regs[FM] = p->mf;
    c.regs[FX] = p->xf;
    c.pc = montar_pc(p->k, p->pc, p->e, p->mf, p->xf);
}

Interpretador::Interpretador() : cpu_(cpu_init(this, ler_cb, esc_cb, ocioso_cb)) {}
Interpretador::~Interpretador() { cpu_free(cpu_); }

void Interpretador::passo(Contexto& c, Barramento& b) {
    ctx_ = &c;
    bus_ = &b;
    Cpu* p = cpu_;
    para_cpu(c, p);
    p->waiting = p->stopped = false;
    p->irqWanted = p->nmiWanted = p->intWanted = p->intDelay = p->resetWanted = false;
    cpu_runOpcode(p);
    do_cpu(p, c);
    if (p->waiting || p->stopped) {
        c.regs[p->waiting ? ESPERA : PARADO] = 1;
        if (c.executor) static_cast<jit::Executor*>(c.executor)->sair();
    }
}

bool Interpretador::iguais(const Contexto& a, const Contexto& b) const {
    if (a.pc != b.pc) return false;
    for (int r = 0; r < kRegsVisiveis; r++)
        if (a.regs[r] != b.regs[r]) return false;
    return true;
}

std::string Interpretador::registradores(const Contexto& c) const {
    char t[160];
    std::snprintf(t, sizeof t, "A=%04X X=%04X Y=%04X S=%04X D=%04X DB=%02X P=%02X E=%u%s%s", c.regs[A], c.regs[X],
                  c.regs[Y], c.regs[S], c.regs[D], c.regs[DB], ler_p(c), c.regs[FE], c.regs[ESPERA] ? " WAI" : "",
                  c.regs[PARADO] ? " STP" : "");
    return t;
}

std::string Interpretador::desmontar(uint32_t pc, Barramento& b) const {
    const uint32_t k = (pc >> 16) & 0xFF, p = pc & 0xFFFF;
    char t[64];
    std::snprintf(t, sizeof t, "%02X:%04X  %02X %02X %02X %02X  (m%u x%u e%u)", k, p, b.espiar(k << 16 | p),
                  b.espiar(k << 16 | ((p + 1) & 0xFFFF)), b.espiar(k << 16 | ((p + 2) & 0xFFFF)),
                  b.espiar(k << 16 | ((p + 3) & 0xFFFF)), (pc >> 25) & 1, (pc >> 24) & 1, (pc >> 26) & 1);
    return t;
}

}  // namespace rhemu::w65816
