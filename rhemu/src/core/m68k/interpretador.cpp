#include "interpretador.hpp"

#include <cstdio>

#include "../jit/executor.hpp"
#include "m68k_ponte.h"

namespace rhemu::m68k {
using jit::Barramento;
using jit::Contexto;

namespace {
uint32_t ler(void* u, uint32_t e, uint32_t larg) { return static_cast<Barramento*>(u)->ler(e, larg); }
void esc(void* u, uint32_t e, uint32_t v, uint32_t larg) { static_cast<Barramento*>(u)->esc(e, v, larg); }
uint32_t espiar(void* u, uint32_t e, uint32_t larg) {
    auto* b = static_cast<Barramento*>(u);
    uint32_t v = 0;
    for (uint32_t k = 0; k < larg / 8; k++) v = v << 8 | (b->espiar((e + k) & 0xFFFFFF) & 0xFF);
    return v;
}
}  // namespace

void Interpretador::passo(Contexto& c, Barramento& b) {
    m68kp_regs r{};
    for (int i = 0; i < 8; i++) r.d[i] = c.regs[D0 + i], r.a[i] = c.regs[A0 + i];
    r.outro_sp = c.regs[OUTRO_SP];
    r.sr = c.regs[SR];
    r.pc = c.pc;
    // Como no tradutor, os ciclos-base da instrução contam antes dos acessos dela (os chips veem a mesma hora).
    const uint32_t op = espiar(&b, c.pc & 0xFFFFFE, 16), base = m68kp_existe(op) ? m68kp_ciclos_op(op) : 0;
    c.ciclos += base;
    c.ciclos += m68kp_passo(&r, ler, esc, &b) - base;
    for (int i = 0; i < 8; i++) c.regs[D0 + i] = r.d[i], c.regs[A0 + i] = r.a[i];
    c.regs[OUTRO_SP] = r.outro_sp;
    c.regs[SR] = r.sr;
    c.pc = r.pc;
    if (r.parado) {
        c.regs[PARADO] = 1;
        if (c.executor) static_cast<jit::Executor*>(c.executor)->sair();
    }
}

bool Interpretador::iguais(const Contexto& a, const Contexto& b) const {
    if ((a.pc & 0xFFFFFF) != (b.pc & 0xFFFFFF)) return false;
    for (int r = 0; r < kRegsVisiveis; r++)
        if (a.regs[r] != b.regs[r]) return false;
    return true;
}

std::string Interpretador::registradores(const Contexto& c) const {
    char t[400];
    std::snprintf(t, sizeof t,
                  "D0=%08X D1=%08X D2=%08X D3=%08X D4=%08X D5=%08X D6=%08X D7=%08X\n"
                  "A0=%08X A1=%08X A2=%08X A3=%08X A4=%08X A5=%08X A6=%08X A7=%08X\n"
                  "outra pilha=%08X SR=%04X%s",
                  c.regs[0], c.regs[1], c.regs[2], c.regs[3], c.regs[4], c.regs[5], c.regs[6], c.regs[7], c.regs[8],
                  c.regs[9], c.regs[10], c.regs[11], c.regs[12], c.regs[13], c.regs[14], c.regs[15],
                  c.regs[OUTRO_SP], c.regs[SR], c.regs[PARADO] ? " STOP" : "");
    return t;
}

std::string Interpretador::desmontar(uint32_t pc, Barramento& b) const {
    char t[300];
    m68kp_desmontar(pc & 0xFFFFFF, t, sizeof t, espiar, &b);
    return t;
}

}  // namespace rhemu::m68k
