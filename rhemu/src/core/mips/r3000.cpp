#include "r3000.hpp"

#include "gte.hpp"

namespace rhemu::mips {
using jit::Contexto;

namespace {
Gte* gte(Contexto* c) { return c->extra && c->extra_bytes >= sizeof(Gte) ? reinterpret_cast<Gte*>(c->extra) : nullptr; }

uint32_t aj_excecao(Contexto* c, uint32_t info, uint32_t pc) {
    return entrar_excecao(*c, info & 0xFF, pc, (info >> 8) & 1, (info >> 9) & 3);
}
uint32_t aj_overflow(Contexto* c, uint32_t ov, uint32_t pc_bd) {
    return ov ? entrar_excecao(*c, ExcOv, pc_bd & ~3u, pc_bd & 1) : 0;
}
uint32_t aj_mfc0(Contexto* c, uint32_t r, uint32_t) { return ler_cop0(*c, r); }
// A interrupção que estava mascarada passou a valer: o console precisa parar a fatia.
void ver_interrupcao(Contexto& c) {
    if (!(c.regs[SR] & 1) || !(c.regs[SR] & c.regs[CAUSE] & 0xFF00) || !c.usuario) return;
    auto* g = static_cast<Ganchos*>(c.usuario);
    if (g->interrupcao) g->interrupcao(g->dono);
}
uint32_t aj_mtc0(Contexto* c, uint32_t r, uint32_t v) {
    esc_cop0(*c, r, v);
    ver_interrupcao(*c);
    return 0;
}
uint32_t aj_rfe(Contexto* c, uint32_t, uint32_t) {
    c->regs[SR] = (c->regs[SR] & ~0x0Fu) | ((c->regs[SR] >> 2) & 0x0F);
    ver_interrupcao(*c);
    return 0;
}
uint32_t aj_div(Contexto* c, uint32_t a, uint32_t b) {
    const int32_t n = (int32_t)a, d = (int32_t)b;
    if (d == 0) {
        c->regs[HI] = a;
        c->regs[LO] = n >= 0 ? 0xFFFFFFFFu : 1u;
    } else if (a == 0x80000000u && d == -1) {
        c->regs[HI] = 0;
        c->regs[LO] = 0x80000000u;
    } else {
        c->regs[HI] = (uint32_t)(n % d);
        c->regs[LO] = (uint32_t)(n / d);
    }
    return 0;
}
uint32_t aj_divu(Contexto* c, uint32_t a, uint32_t b) {
    if (b == 0) {
        c->regs[HI] = a;
        c->regs[LO] = 0xFFFFFFFFu;
    } else {
        c->regs[HI] = a % b;
        c->regs[LO] = a / b;
    }
    return 0;
}
uint32_t aj_cop2(Contexto* c, uint32_t cmd, uint32_t) {
    if (Gte* g = gte(c)) gte_comando(*g, cmd);
    return 0;
}
uint32_t aj_mfc2(Contexto* c, uint32_t r, uint32_t) { Gte* g = gte(c); return g ? gte_ler(*g, r & 31) : 0; }
uint32_t aj_cfc2(Contexto* c, uint32_t r, uint32_t) { Gte* g = gte(c); return g ? gte_ler(*g, 32 + (r & 31)) : 0; }
uint32_t aj_mtc2(Contexto* c, uint32_t r, uint32_t v) {
    if (Gte* g = gte(c)) gte_esc(*g, r & 31, v);
    return 0;
}
uint32_t aj_ctc2(Contexto* c, uint32_t r, uint32_t v) {
    if (Gte* g = gte(c)) gte_esc(*g, 32 + (r & 31), v);
    return 0;
}
}  // namespace

void instalar_ajudas(Contexto& ctx) {
    ctx.ajudas[AjExcecao] = aj_excecao;
    ctx.ajudas[AjOverflow] = aj_overflow;
    ctx.ajudas[AjMfc0] = aj_mfc0;
    ctx.ajudas[AjMtc0] = aj_mtc0;
    ctx.ajudas[AjRfe] = aj_rfe;
    ctx.ajudas[AjDiv] = aj_div;
    ctx.ajudas[AjDivu] = aj_divu;
    ctx.ajudas[AjCop2] = aj_cop2;
    ctx.ajudas[AjMfc2] = aj_mfc2;
    ctx.ajudas[AjCfc2] = aj_cfc2;
    ctx.ajudas[AjMtc2] = aj_mtc2;
    ctx.ajudas[AjCtc2] = aj_ctc2;
}

uint32_t entrar_excecao(Contexto& c, uint32_t codigo, uint32_t pc, bool bd, uint32_t cop) {
    // O interpretador pode estar no meio de um delay slot ou com um load pendente.
    if (c.regs[ATRASO]) {
        bd = true;
        c.regs[ATRASO] = c.regs[ATRASO_ALVO] = 0;
    }
    if (c.regs[PEND_REG]) {
        c.regs[c.regs[PEND_REG]] = c.regs[PEND_VAL];
        c.regs[PEND_REG] = c.regs[PEND_VAL] = 0;
    }
    if (codigo == ExcSyscall && c.usuario)
        if (const auto* g = static_cast<const Ganchos*>(c.usuario); g->chamada && g->chamada(g->dono, pc)) return pc;
    c.regs[EPC] = bd ? pc - 4 : pc;
    c.regs[CAUSE] = (c.regs[CAUSE] & ~0xB000007Cu) | (codigo << 2) | (bd ? 0x80000000u : 0) | (cop << 28);
    const uint32_t sr = c.regs[SR];
    c.regs[SR] = (sr & ~0x3Fu) | ((sr << 2) & 0x3F);
    return (sr & (1u << 22)) ? 0xBFC00180u : 0x80000080u;
}

bool interromper_se_preciso(Contexto& c) {
    const uint32_t sr = c.regs[SR];
    if (!(sr & 1) || !(sr & c.regs[CAUSE] & 0xFF00)) return false;
    c.pc = entrar_excecao(c, ExcInt, c.pc, false);
    return true;
}

uint32_t ler_cop0(const Contexto& c, uint32_t r) {
    switch (r & 31) {
        case 8: return c.regs[BADV];
        case 12: return c.regs[SR];
        case 13: return c.regs[CAUSE];
        case 14: return c.regs[EPC];
        case 15: return 2;  // PRId do R3000A
        default: return 0;
    }
}

void esc_cop0(Contexto& c, uint32_t r, uint32_t v) {
    switch (r & 31) {
        case 12: {
            const uint32_t antes = c.regs[SR];
            c.regs[SR] = v;
            if (((antes ^ v) & (1u << 16)) && c.usuario) {
                auto* g = static_cast<Ganchos*>(c.usuario);
                if (g->isolar_cache) g->isolar_cache(g->dono, (v >> 16) & 1);
            }
            break;
        }
        case 13: c.regs[CAUSE] = (c.regs[CAUSE] & ~0x300u) | (v & 0x300u); break;  // só as interrupções de software
        default: break;
    }
}

void reiniciar(Contexto& c, uint32_t pc) {
    for (int i = 0; i < jit::kMaxRegs; i++) c.regs[i] = 0;
    c.regs[SR] = 0x00400000u;  // BEV
    c.pc = pc;
}

}  // namespace rhemu::mips
