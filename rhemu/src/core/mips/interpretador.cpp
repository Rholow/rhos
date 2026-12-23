#include "interpretador.hpp"

#include <cstdio>

namespace rhemu::mips {
using jit::Contexto;

void Interpretador::passo(Contexto& c, jit::Barramento& bus) {
    uint32_t* r = c.regs;
    const uint32_t pc = c.pc;
    const bool no_slot = r[ATRASO] != 0;
    const uint32_t alvo_slot = r[ATRASO_ALVO];
    r[ATRASO] = r[ATRASO_ALVO] = 0;
    uint32_t pend = r[PEND_REG];
    const uint32_t pend_val = r[PEND_VAL];
    r[PEND_REG] = r[PEND_VAL] = 0;
    c.ciclos += 1;
    if (pc & 3) {  // busca desalinhada
        r[BADV] = pc;
        if (pend) r[pend] = pend_val;
        c.pc = entrar_excecao(c, ExcAdEL, pc, no_slot);
        return;
    }
    const uint8_t* cod = codigo(pc);
    const uint32_t i = cod ? jit::ler_direto(cod, 4, 0) : bus.ler(pc, 32);
    c.ciclos += custo_extra(i, pc);
    uint32_t prox = no_slot ? alvo_slot : pc + 4;
    uint32_t novo_reg = 0, novo_val = 0;  // load desta instrução
    int64_t excecao = -1;                 // vetor
    const uint32_t rs = rs_de(i), rt = rt_de(i), rd = rd_de(i);
    const uint32_t vs = r[rs], vt = r[rt];
    auto w = [&](uint32_t d, uint32_t v) {
        if (!d) return;
        r[d] = v;
        if (d == pend) pend = 0;  // a escrita da instrução vence o load pendente
    };
    auto desvio = [&](bool tomado, uint32_t destino) {
        r[ATRASO] = 1;
        r[ATRASO_ALVO] = tomado ? destino : pc + 8;
    };
    auto excecao_de = [&](uint32_t codigo, uint32_t cop = 0) { excecao = entrar_excecao(c, codigo, pc, no_slot, cop); };
    auto carregar = [&](uint32_t d, uint32_t v) {
        if (d) { novo_reg = d; novo_val = v; }
    };
    auto atual_rt = [&]() { return pend == rt && rt ? pend_val : vt; };  // LWL/LWR enxergam o load pendente
    const uint32_t ea = vs + imm_s(i);
    if (eh_carga(i)) c.ciclos += (uint32_t)(int32_t)c.espera[EspCarga][(ea >> 24) & 15];
    switch (op_de(i)) {
        case 0x00:
            switch (fn_de(i)) {
                case 0x00: w(rd, vt << sa_de(i)); break;
                case 0x02: w(rd, vt >> sa_de(i)); break;
                case 0x03: w(rd, (uint32_t)((int32_t)vt >> sa_de(i))); break;
                case 0x04: w(rd, vt << (vs & 31)); break;
                case 0x06: w(rd, vt >> (vs & 31)); break;
                case 0x07: w(rd, (uint32_t)((int32_t)vt >> (vs & 31))); break;
                case 0x08: desvio(true, vs); break;
                case 0x09: w(rd, pc + 8); desvio(true, vs); break;
                case 0x0C: excecao_de(ExcSyscall); break;
                case 0x0D: excecao_de(ExcBreak); break;
                case 0x10: w(rd, r[HI]); break;
                case 0x11: r[HI] = vs; break;
                case 0x12: w(rd, r[LO]); break;
                case 0x13: r[LO] = vs; break;
                case 0x18: { const int64_t p = (int64_t)(int32_t)vs * (int32_t)vt; r[LO] = (uint32_t)p; r[HI] = (uint32_t)((uint64_t)p >> 32); break; }
                case 0x19: { const uint64_t p = (uint64_t)vs * vt; r[LO] = (uint32_t)p; r[HI] = (uint32_t)(p >> 32); break; }
                case 0x1A: c.ajudas[AjDiv](&c, vs, vt); break;
                case 0x1B: c.ajudas[AjDivu](&c, vs, vt); break;
                case 0x20: {
                    const uint32_t s = vs + vt;
                    if (~(vs ^ vt) & (vs ^ s) & 0x80000000u) excecao_de(ExcOv); else w(rd, s);
                    break;
                }
                case 0x21: w(rd, vs + vt); break;
                case 0x22: {
                    const uint32_t s = vs - vt;
                    if ((vs ^ vt) & (vs ^ s) & 0x80000000u) excecao_de(ExcOv); else w(rd, s);
                    break;
                }
                case 0x23: w(rd, vs - vt); break;
                case 0x24: w(rd, vs & vt); break;
                case 0x25: w(rd, vs | vt); break;
                case 0x26: w(rd, vs ^ vt); break;
                case 0x27: w(rd, ~(vs | vt)); break;
                case 0x2A: w(rd, (int32_t)vs < (int32_t)vt); break;
                case 0x2B: w(rd, vs < vt); break;
                default: excecao_de(ExcRI); break;
            }
            break;
        case 0x01: {  // BLTZ/BGEZ/BLTZAL/BGEZAL (o "AL" vale para rt & 0x1E == 0x10)
            const bool ge = rt & 1;
            const bool tomado = ge ? (int32_t)vs >= 0 : (int32_t)vs < 0;
            if ((rt & 0x1E) == 0x10) w(31, pc + 8);
            desvio(tomado, pc + 4 + (imm_s(i) << 2));
            break;
        }
        case 0x02: desvio(true, ((pc + 4) & 0xF0000000u) | ((i & 0x03FFFFFF) << 2)); break;
        case 0x03: w(31, pc + 8); desvio(true, ((pc + 4) & 0xF0000000u) | ((i & 0x03FFFFFF) << 2)); break;
        case 0x04: desvio(vs == vt, pc + 4 + (imm_s(i) << 2)); break;
        case 0x05: desvio(vs != vt, pc + 4 + (imm_s(i) << 2)); break;
        case 0x06: desvio((int32_t)vs <= 0, pc + 4 + (imm_s(i) << 2)); break;
        case 0x07: desvio((int32_t)vs > 0, pc + 4 + (imm_s(i) << 2)); break;
        case 0x08: {
            const uint32_t s = vs + imm_s(i);
            if (~(vs ^ imm_s(i)) & (vs ^ s) & 0x80000000u) excecao_de(ExcOv); else w(rt, s);
            break;
        }
        case 0x09: w(rt, vs + imm_s(i)); break;
        case 0x0A: w(rt, (int32_t)vs < (int32_t)imm_s(i)); break;
        case 0x0B: w(rt, vs < imm_s(i)); break;
        case 0x0C: w(rt, vs & imm_u(i)); break;
        case 0x0D: w(rt, vs | imm_u(i)); break;
        case 0x0E: w(rt, vs ^ imm_u(i)); break;
        case 0x0F: w(rt, imm_u(i) << 16); break;
        case 0x10:  // COP0
            if (rs == 0x00) carregar(rt, ler_cop0(c, rd));
            else if (rs == 0x04) c.ajudas[AjMtc0](&c, rd, vt);
            else if (rs == 0x10 && fn_de(i) == 0x10) c.ajudas[AjRfe](&c, 0, 0);
            else excecao_de(ExcRI);
            break;
        case 0x12:  // COP2 (GTE)
            if (rs & 0x10) c.ajudas[AjCop2](&c, i & 0x1FFFFFF, 0);
            else if (rs == 0x00) carregar(rt, c.ajudas[AjMfc2](&c, rd, 0));
            else if (rs == 0x02) carregar(rt, c.ajudas[AjCfc2](&c, rd, 0));
            else if (rs == 0x04) c.ajudas[AjMtc2](&c, rd, vt);
            else if (rs == 0x06) c.ajudas[AjCtc2](&c, rd, vt);
            else excecao_de(ExcRI);
            break;
        case 0x11: case 0x13: excecao_de(ExcCpU, op_de(i) & 3); break;
        case 0x20: carregar(rt, (uint32_t)(int32_t)(int8_t)bus.ler(ea, 8)); break;
        case 0x21: carregar(rt, (uint32_t)(int32_t)(int16_t)bus.ler(ea, 16)); break;
        case 0x22: {  // LWL
            const uint32_t sh = (ea & 3) * 8, m = bus.ler(ea & ~3u, 32);
            carregar(rt, (atual_rt() & (0x00FFFFFFu >> sh)) | (m << (24 - sh)));
            break;
        }
        case 0x23: carregar(rt, bus.ler(ea, 32)); break;
        case 0x24: carregar(rt, bus.ler(ea, 8)); break;
        case 0x25: carregar(rt, bus.ler(ea, 16)); break;
        case 0x26: {  // LWR
            const uint32_t sh = (ea & 3) * 8, m = bus.ler(ea & ~3u, 32);
            carregar(rt, (atual_rt() & (0xFFFFFF00u << (24 - sh))) | (m >> sh));
            break;
        }
        case 0x28: bus.esc(ea, vt & 0xFF, 8); break;
        case 0x29: bus.esc(ea, vt & 0xFFFF, 16); break;
        case 0x2A: {  // SWL
            const uint32_t sh = (ea & 3) * 8, m = bus.ler(ea & ~3u, 32);
            bus.esc(ea & ~3u, (m & (0xFFFFFF00u << sh)) | (vt >> (24 - sh)), 32);
            break;
        }
        case 0x2B: bus.esc(ea, vt, 32); break;
        case 0x2E: {  // SWR
            const uint32_t sh = (ea & 3) * 8, m = bus.ler(ea & ~3u, 32);
            bus.esc(ea & ~3u, (m & (0x00FFFFFFu >> (24 - sh))) | (vt << sh), 32);
            break;
        }
        case 0x32: c.ajudas[AjMtc2](&c, rt, bus.ler(ea, 32)); break;  // LWC2
        case 0x3A: bus.esc(ea, c.ajudas[AjMfc2](&c, rt, 0), 32); break;  // SWC2
        default: excecao_de(ExcRI); break;
    }
    if (pend) r[pend] = pend_val;
    if (excecao >= 0) {
        r[ATRASO] = 0;
        c.pc = (uint32_t)excecao;
        return;
    }
    if (novo_reg) {
        if (no_slot) r[novo_reg] = novo_val;  // load no delay slot: entra no fim do slot (D-71)
        else {
            r[PEND_REG] = novo_reg;
            r[PEND_VAL] = novo_val;
        }
    }
    c.pc = prox;
}

bool Interpretador::iguais(const Contexto& a, const Contexto& b) const {
    if (a.pc != b.pc) return false;
    for (int k = 1; k <= ATRASO_ALVO; k++)
        if (a.regs[k] != b.regs[k]) return false;
    return true;
}

std::string Interpretador::registradores(const Contexto& c) const {
    std::string s;
    char t[160];
    std::snprintf(t, sizeof t, "PC=%08X", c.pc);
    s += t;
    for (int k = 1; k < 32; k++) {
        std::snprintf(t, sizeof t, " r%d=%X", k, c.regs[k]);
        s += t;
    }
    std::snprintf(t, sizeof t, " HI=%X LO=%X SR=%X CAUSE=%X EPC=%X", c.regs[HI], c.regs[LO], c.regs[SR], c.regs[CAUSE], c.regs[EPC]);
    s += t;
    if (c.regs[PEND_REG] || c.regs[ATRASO]) {
        std::snprintf(t, sizeof t, " pend=r%u:%X atraso=%u:%X", c.regs[PEND_REG], c.regs[PEND_VAL], c.regs[ATRASO], c.regs[ATRASO_ALVO]);
        s += t;
    }
    return s;
}

std::string desmontar_r3000(uint32_t i, uint32_t pc) {
    static const char* const prim[64] = {
        "special", "regimm", "j", "jal", "beq", "bne", "blez", "bgtz", "addi", "addiu", "slti", "sltiu", "andi", "ori",
        "xori", "lui", "cop0", "cop1", "cop2", "cop3", "?", "?", "?", "?", "?", "?", "?", "?", "?", "?", "?", "?",
        "lb", "lh", "lwl", "lw", "lbu", "lhu", "lwr", "?", "sb", "sh", "swl", "sw", "?", "?", "swr", "?",
        "lwc0", "lwc1", "lwc2", "lwc3", "?", "?", "?", "?", "swc0", "swc1", "swc2", "swc3", "?", "?", "?", "?"};
    static const char* const esp[64] = {
        "sll", "?", "srl", "sra", "sllv", "?", "srlv", "srav", "jr", "jalr", "?", "?", "syscall", "break", "?", "?",
        "mfhi", "mthi", "mflo", "mtlo", "?", "?", "?", "?", "mult", "multu", "div", "divu", "?", "?", "?", "?",
        "add", "addu", "sub", "subu", "and", "or", "xor", "nor", "?", "?", "slt", "sltu", "?", "?", "?", "?",
        "?", "?", "?", "?", "?", "?", "?", "?", "?", "?", "?", "?", "?", "?", "?", "?"};
    char t[96];
    const char* n = op_de(i) == 0 ? esp[fn_de(i)] : prim[op_de(i)];
    std::snprintf(t, sizeof t, "%08X: %08X %-8s rs=%u rt=%u rd=%u imm=%04X", pc, i, n, rs_de(i), rt_de(i), rd_de(i), i & 0xFFFF);
    return t;
}

std::string Interpretador::desmontar(uint32_t pc, jit::Barramento& b) const {
    uint32_t i = 0;
    if (const uint8_t* cod = codigo(pc)) i = jit::ler_direto(cod, 4, 0);
    else for (int k = 0; k < 4; k++) i |= b.espiar(pc + k) << (8 * k);
    return desmontar_r3000(i, pc);
}

}  // namespace rhemu::mips
