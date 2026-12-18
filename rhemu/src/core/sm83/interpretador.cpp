#include "interpretador.hpp"

#include <cstdio>

#include "../jit/executor.hpp"

namespace rhemu::sm83 {
using jit::Barramento;
using jit::Contexto;

namespace {

struct Cpu {
    Contexto& c;
    Barramento& b;
    uint32_t pc;
    uint32_t ciclos = 0;

    uint32_t g(Reg x) const { return c.regs[x]; }
    void w(Reg x, uint32_t v) { c.regs[x] = v & 0xFF; }
    uint32_t rd(uint32_t a) { return b.ler(a & 0xFFFF, 8) & 0xFF; }
    void wr(uint32_t a, uint32_t v) { b.esc(a & 0xFFFF, v & 0xFF, 8); }
    uint32_t imm8() {
        const uint32_t v = rd(pc);
        pc = (pc + 1) & 0xFFFF;
        return v;
    }
    uint32_t imm16() {
        const uint32_t lo = imm8();
        return lo | imm8() << 8;
    }
    uint32_t bc() const { return g(B) << 8 | g(C); }
    uint32_t de() const { return g(D) << 8 | g(E); }
    uint32_t hl() const { return g(H) << 8 | g(L); }
    void set_hl(uint32_t v) { w(H, v >> 8), w(L, v); }
    uint32_t rp(uint32_t p) const { return p == 0 ? bc() : p == 1 ? de() : p == 2 ? hl() : c.regs[SP]; }
    void set_rp(uint32_t p, uint32_t v) {
        v &= 0xFFFF;
        if (p == 0) w(B, v >> 8), w(C, v);
        else if (p == 1) w(D, v >> 8), w(E, v);
        else if (p == 2) set_hl(v);
        else c.regs[SP] = v;
    }
    // r: 0 B 1 C 2 D 3 E 4 H 5 L 6 (HL) 7 A
    uint32_t r8(uint32_t i) {
        static const Reg t[8] = {B, C, D, E, H, L, A, A};
        return i == 6 ? rd(hl()) : g(t[i]);
    }
    void set_r8(uint32_t i, uint32_t v) {
        static const Reg t[8] = {B, C, D, E, H, L, A, A};
        if (i == 6) wr(hl(), v);
        else w(t[i], v);
    }
    void flags(bool z, bool n, bool h, bool cy) {
        c.regs[F] = (z ? ZF : 0) | (n ? NF : 0) | (h ? HF : 0) | (cy ? CF : 0);
    }
    bool fz() const { return c.regs[F] & ZF; }
    bool fc() const { return c.regs[F] & CF; }
    bool cond(uint32_t y) const { return y == 0 ? !fz() : y == 1 ? fz() : y == 2 ? !fc() : fc(); }
    void push(uint32_t v) {
        uint32_t sp = c.regs[SP];
        sp = (sp - 1) & 0xFFFF;
        wr(sp, v >> 8);
        sp = (sp - 1) & 0xFFFF;
        wr(sp, v);
        c.regs[SP] = sp;
    }
    uint32_t pop() {
        uint32_t sp = c.regs[SP];
        const uint32_t lo = rd(sp);
        sp = (sp + 1) & 0xFFFF;
        const uint32_t hi = rd(sp);
        c.regs[SP] = (sp + 1) & 0xFFFF;
        return lo | hi << 8;
    }
    void alu(uint32_t op, uint32_t v) {
        const uint32_t a = g(A), cy = fc() ? 1 : 0;
        switch (op) {
            case 0: case 1: {
                const uint32_t ci = op == 1 ? cy : 0;
                const uint32_t res = a + v + ci;
                flags((res & 0xFF) == 0, false, ((a & 0xF) + (v & 0xF) + ci) > 0xF, res > 0xFF);
                w(A, res);
                break;
            }
            case 2: case 3: case 7: {
                const uint32_t ci = op == 3 ? cy : 0;
                const uint32_t res = a - v - ci;
                flags((res & 0xFF) == 0, true, (a & 0xF) < (v & 0xF) + ci, a < v + ci);
                if (op != 7) w(A, res);
                break;
            }
            case 4: w(A, a & v); flags((a & v) == 0, false, true, false); break;
            case 5: w(A, a ^ v); flags((a ^ v) == 0, false, false, false); break;
            default: w(A, a | v); flags((a | v) == 0, false, false, false); break;
        }
    }
    uint32_t cb_rot(uint32_t y, uint32_t v) {
        uint32_t res, cy;
        switch (y) {
            case 0: res = (v << 1 | v >> 7), cy = v >> 7; break;            // RLC
            case 1: res = (v >> 1 | v << 7), cy = v & 1; break;             // RRC
            case 2: res = (v << 1 | (fc() ? 1 : 0)), cy = v >> 7; break;    // RL
            case 3: res = (v >> 1 | (fc() ? 0x80 : 0)), cy = v & 1; break;  // RR
            case 4: res = v << 1, cy = v >> 7; break;                       // SLA
            case 5: res = (v >> 1) | (v & 0x80), cy = v & 1; break;         // SRA
            case 6: res = (v >> 4 | v << 4), cy = 0; break;                 // SWAP
            default: res = v >> 1, cy = v & 1; break;                       // SRL
        }
        res &= 0xFF;
        flags(res == 0, false, false, cy != 0);
        return res;
    }
    // ADD SP,e / LD HL,SP+e
    uint32_t sp_mais(uint32_t e8) {
        const uint32_t sp = c.regs[SP];
        flags(false, false, ((sp & 0xF) + (e8 & 0xF)) > 0xF, ((sp & 0xFF) + (e8 & 0xFF)) > 0xFF);
        return (sp + (uint32_t)(int32_t)(int8_t)e8) & 0xFFFF;
    }
};

}  // namespace

void Interpretador::passo(Contexto& ctx, Barramento& bus) {
    Cpu u{ctx, bus, ctx.pc & 0xFFFF};
    ctx.regs[IME] |= ctx.regs[EI];
    ctx.regs[EI] = 0;
    const uint32_t pc_inst = u.pc;
    const uint32_t op = u.imm8();
    const uint32_t x = op >> 6, y = (op >> 3) & 7, z = op & 7, p = y >> 1, q = y & 1;
    uint32_t cic = 4;
    bool sair = false;
    switch (x) {
        case 0:
            switch (z) {
                case 0:
                    if (y == 0) {
                    } else if (y == 1) {  // LD (nn),SP
                        const uint32_t nn = u.imm16();
                        u.wr(nn, ctx.regs[SP]);
                        u.wr(nn + 1, ctx.regs[SP] >> 8);
                        cic = 20;
                    } else if (y == 2) {  // STOP
                        ctx.regs[PARADO] = 1;
                        sair = true;
                    } else {  // JR / JR cc
                        const uint32_t d = u.imm8();
                        cic = 8;
                        if (y == 3 || u.cond(y - 4)) {
                            u.pc = (u.pc + (uint32_t)(int32_t)(int8_t)d) & 0xFFFF;
                            cic = 12;
                        }
                    }
                    break;
                case 1:
                    if (q == 0) {
                        u.set_rp(p, u.imm16());
                        cic = 12;
                    } else {
                        const uint32_t hl = u.hl(), v = u.rp(p), res = hl + v;
                        const bool zf = u.fz();
                        u.flags(zf, false, ((hl & 0xFFF) + (v & 0xFFF)) > 0xFFF, res > 0xFFFF);
                        u.set_hl(res);
                        cic = 8;
                    }
                    break;
                case 2: {
                    uint32_t a = p == 0 ? u.bc() : p == 1 ? u.de() : u.hl();
                    if (q == 0) u.wr(a, u.g(A));
                    else u.w(A, u.rd(a));
                    if (p == 2) u.set_hl(a + 1);
                    if (p == 3) u.set_hl(a - 1);
                    cic = 8;
                    break;
                }
                case 3:
                    u.set_rp(p, q == 0 ? u.rp(p) + 1 : u.rp(p) - 1);
                    cic = 8;
                    break;
                case 4: case 5: {
                    const uint32_t v = u.r8(y);
                    const uint32_t res = (z == 4 ? v + 1 : v - 1) & 0xFF;
                    const bool h = z == 4 ? (v & 0xF) == 0xF : (v & 0xF) == 0;
                    u.flags(res == 0, z == 5, h, u.fc());
                    u.set_r8(y, res);
                    cic = y == 6 ? 12 : 4;
                    break;
                }
                case 6:
                    u.set_r8(y, u.imm8());
                    cic = y == 6 ? 12 : 8;
                    break;
                default: {
                    const uint32_t a = u.g(A);
                    switch (y) {
                        case 0: u.w(A, a << 1 | a >> 7); u.flags(false, false, false, a & 0x80); break;
                        case 1: u.w(A, a >> 1 | a << 7); u.flags(false, false, false, a & 1); break;
                        case 2: u.w(A, a << 1 | (u.fc() ? 1 : 0)); u.flags(false, false, false, a & 0x80); break;
                        case 3: u.w(A, a >> 1 | (u.fc() ? 0x80 : 0)); u.flags(false, false, false, a & 1); break;
                        case 4: {  // DAA
                            const bool n = ctx.regs[F] & NF, h = ctx.regs[F] & HF;
                            bool cy = u.fc();
                            uint32_t v = a;
                            if (!n) {
                                if (cy || v > 0x99) v += 0x60, cy = true;
                                if (h || (v & 0xF) > 9) v += 0x06;
                            } else {
                                if (cy) v -= 0x60;
                                if (h) v -= 0x06;
                            }
                            v &= 0xFF;
                            u.w(A, v);
                            u.flags(v == 0, n, false, cy);
                            break;
                        }
                        case 5: u.w(A, ~a); ctx.regs[F] |= NF | HF; break;
                        case 6: u.flags(u.fz(), false, false, true); break;
                        default: u.flags(u.fz(), false, false, !u.fc()); break;
                    }
                    break;
                }
            }
            break;
        case 1:
            if (op == 0x76) {  // HALT
                ctx.regs[HALT] = 1;
                sair = true;
            } else {
                u.set_r8(y, u.r8(z));
                cic = (y == 6 || z == 6) ? 8 : 4;
            }
            break;
        case 2:
            u.alu(y, u.r8(z));
            cic = z == 6 ? 8 : 4;
            break;
        default:
            switch (z) {
                case 0:
                    if (y < 4) {  // RET cc
                        cic = 8;
                        if (u.cond(y)) {
                            u.pc = u.pop();
                            cic = 20;
                        }
                    } else if (y == 4 || y == 6) {  // LDH (n),A / LDH A,(n)
                        const uint32_t a = 0xFF00 | u.imm8();
                        if (y == 4) u.wr(a, u.g(A));
                        else u.w(A, u.rd(a));
                        cic = 12;
                    } else {  // ADD SP,e / LD HL,SP+e
                        const uint32_t v = u.sp_mais(u.imm8());
                        if (y == 5) ctx.regs[SP] = v, cic = 16;
                        else u.set_hl(v), cic = 12;
                    }
                    break;
                case 1:
                    if (q == 0) {  // POP
                        const uint32_t v = u.pop();
                        if (p == 3) u.w(A, v >> 8), ctx.regs[F] = v & 0xF0;
                        else u.set_rp(p, v);
                        cic = 12;
                    } else if (p == 0 || p == 1) {  // RET / RETI
                        u.pc = u.pop();
                        if (p == 1) ctx.regs[IME] = 1;
                        cic = 16;
                    } else if (p == 2) {  // JP HL
                        u.pc = u.hl();
                    } else {  // LD SP,HL
                        ctx.regs[SP] = u.hl();
                        cic = 8;
                    }
                    break;
                case 2:
                    if (y < 4) {  // JP cc,nn
                        const uint32_t nn = u.imm16();
                        cic = 12;
                        if (u.cond(y)) u.pc = nn, cic = 16;
                    } else if (y == 4 || y == 6) {  // LD (C),A / LD A,(C)
                        const uint32_t a = 0xFF00 | u.g(C);
                        if (y == 4) u.wr(a, u.g(A));
                        else u.w(A, u.rd(a));
                        cic = 8;
                    } else {  // LD (nn),A / LD A,(nn)
                        const uint32_t nn = u.imm16();
                        if (y == 5) u.wr(nn, u.g(A));
                        else u.w(A, u.rd(nn));
                        cic = 16;
                    }
                    break;
                case 3:
                    if (y == 0) {  // JP nn
                        u.pc = u.imm16();
                        cic = 16;
                    } else if (y == 1) {  // CB
                        const uint32_t o = u.imm8();
                        const uint32_t ox = o >> 6, oy = (o >> 3) & 7, oz = o & 7;
                        const uint32_t v = u.r8(oz);
                        cic = oz == 6 ? (ox == 1 ? 12 : 16) : 8;
                        if (ox == 0) u.set_r8(oz, u.cb_rot(oy, v));
                        else if (ox == 1) u.flags(!(v >> oy & 1), false, true, u.fc());
                        else if (ox == 2) u.set_r8(oz, v & ~(1u << oy));
                        else u.set_r8(oz, v | 1u << oy);
                    } else if (y == 6) {  // DI
                        ctx.regs[IME] = 0;
                    } else if (y == 7) {  // EI
                        ctx.regs[EI] = 1;
                    } else {
                        goto invalido;
                    }
                    break;
                case 4:
                    if (y < 4) {  // CALL cc,nn
                        const uint32_t nn = u.imm16();
                        cic = 12;
                        if (u.cond(y)) {
                            u.push(u.pc);
                            u.pc = nn;
                            cic = 24;
                        }
                    } else {
                        goto invalido;
                    }
                    break;
                case 5:
                    if (q == 0) {  // PUSH
                        const uint32_t v = p == 3 ? (u.g(A) << 8 | (ctx.regs[F] & 0xF0)) : u.rp(p);
                        u.push(v);
                        cic = 16;
                    } else if (p == 0) {  // CALL nn
                        const uint32_t nn = u.imm16();
                        u.push(u.pc);
                        u.pc = nn;
                        cic = 24;
                    } else {
                        goto invalido;
                    }
                    break;
                case 6:
                    u.alu(y, u.imm8());
                    cic = 8;
                    break;
                default:  // RST
                    u.push(u.pc);
                    u.pc = y * 8;
                    cic = 16;
                    break;
            }
            break;
    }
    if (false) {
    invalido:
        ctx.regs[PARADO] = 2;
        u.pc = pc_inst;
        sair = true;
    }
    ctx.pc = u.pc;
    ctx.ciclos += cic;
    if (sair && ctx.executor) static_cast<jit::Executor*>(ctx.executor)->sair();
}

bool Interpretador::iguais(const Contexto& a, const Contexto& b) const {
    if ((a.pc & 0xFFFF) != (b.pc & 0xFFFF)) return false;
    for (int r = 0; r < kRegsVisiveis; r++)
        if (a.regs[r] != b.regs[r]) return false;
    return true;
}

std::string Interpretador::registradores(const Contexto& c) const {
    char t[160];
    std::snprintf(t, sizeof t, "AF=%02X%02X BC=%02X%02X DE=%02X%02X HL=%02X%02X SP=%04X IME=%u%s%s%s", c.regs[A],
                  c.regs[F], c.regs[B], c.regs[C], c.regs[D], c.regs[E], c.regs[H], c.regs[L], c.regs[SP],
                  c.regs[IME], c.regs[EI] ? " EI" : "", c.regs[HALT] ? " HALT" : "",
                  c.regs[PARADO] == 1 ? " STOP" : c.regs[PARADO] == 2 ? " TRAVADO" : "");
    return t;
}

std::string Interpretador::desmontar(uint32_t pc, Barramento& b) const {
    char t[64];
    std::snprintf(t, sizeof t, "%04X  %02X %02X %02X", pc & 0xFFFF, b.espiar(pc & 0xFFFF), b.espiar((pc + 1) & 0xFFFF),
                  b.espiar((pc + 2) & 0xFFFF));
    return t;
}

}  // namespace rhemu::sm83
