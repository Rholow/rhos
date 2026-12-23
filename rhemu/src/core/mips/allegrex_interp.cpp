#include "allegrex_interp.hpp"

#include <cstdio>

#include "../jit/fp_host.hpp"

namespace rhemu::allegrex {
using jit::Contexto;
using jit::fp_conta;
using jit::Op;

void Interpretador::passo(Contexto& c, jit::Barramento& bus) {
    uint32_t* r = c.regs;
    const uint32_t pc = c.pc;
    const bool no_slot = r[ATRASO] != 0;
    uint32_t prox = no_slot ? r[ATRASO_ALVO] : pc + 4;
    r[ATRASO] = r[ATRASO_ALVO] = 0;
    const uint32_t i = bus.ler(pc, 32);
    c.ciclos += ciclos_de(i);
    const uint32_t rs = rs_de(i), rt = rt_de(i), rd = rd_de(i), sa = sa_de(i), fn = fn_de(i);
    const uint32_t s = r[rs], t = r[rt], ea = s + imm_s(i);
    auto w = [&](uint32_t d, uint32_t v) { if (d) r[d] = v; };
    auto desvio = [&](bool tomado, uint32_t alvo, bool provavel = false) {
        if (!tomado && provavel) { prox = pc + 8; return; }
        r[ATRASO] = 1;
        r[ATRASO_ALVO] = tomado ? alvo : pc + 8;
    };
    const uint32_t rel = pc + 4 + (imm_s(i) << 2);
    auto hilo = [&]() { return (uint64_t)r[HI] << 32 | r[LO]; };
    auto por_hilo = [&](uint64_t v) { r[HI] = (uint32_t)(v >> 32), r[LO] = (uint32_t)v; };
    const uint64_t ps = (uint64_t)((int64_t)(int32_t)s * (int32_t)t), pu = (uint64_t)s * t;
    switch (op_de(i)) {
        case 0x00:
            switch (fn) {
                case 0: w(rd, t << sa); break;
                case 2: w(rd, rs & 1 ? (sa ? t >> sa | t << (32 - sa) : t) : t >> sa); break;
                case 3: w(rd, (uint32_t)((int32_t)t >> sa)); break;
                case 4: w(rd, t << (s & 31)); break;
                case 6: w(rd, sa & 1 ? ((s & 31) ? t >> (s & 31) | t << (32 - (s & 31)) : t) : t >> (s & 31)); break;
                case 7: w(rd, (uint32_t)((int32_t)t >> (s & 31))); break;
                case 8: desvio(true, s); break;
                case 9: w(rd, pc + 8); desvio(true, s); break;
                case 10: if (!t) w(rd, s); break;
                case 11: if (t) w(rd, s); break;
                case 12: c.ajudas[AjSyscall](&c, i >> 6 & 0xFFFFF, pc); break;
                case 13: c.ajudas[AjBreak](&c, i >> 6 & 0xFFFFF, pc); break;
                case 15: break;
                case 16: w(rd, r[HI]); break;
                case 17: r[HI] = s; break;
                case 18: w(rd, r[LO]); break;
                case 19: r[LO] = s; break;
                case 22: w(rd, c.ajudas[AjClz](&c, s, 0)); break;
                case 23: w(rd, c.ajudas[AjClz](&c, ~s, 0)); break;
                case 24: por_hilo(ps); break;
                case 25: por_hilo(pu); break;
                case 26: c.ajudas[AjDiv](&c, s, t); break;
                case 27: c.ajudas[AjDivu](&c, s, t); break;
                case 28: por_hilo(hilo() + ps); break;
                case 29: por_hilo(hilo() + pu); break;
                case 32: case 33: w(rd, s + t); break;
                case 34: case 35: w(rd, s - t); break;
                case 36: w(rd, s & t); break;
                case 37: w(rd, s | t); break;
                case 38: w(rd, s ^ t); break;
                case 39: w(rd, ~(s | t)); break;
                case 42: w(rd, (int32_t)s < (int32_t)t); break;
                case 43: w(rd, s < t); break;
                case 44: w(rd, (int32_t)s > (int32_t)t ? s : t); break;
                case 45: w(rd, (int32_t)s < (int32_t)t ? s : t); break;
                case 46: por_hilo(hilo() - ps); break;
                case 47: por_hilo(hilo() - pu); break;
                default: break;
            }
            break;
        case 0x01: {
            const bool ge = rt & 1, tomado = ge ? (int32_t)s >= 0 : (int32_t)s < 0;
            if (rt & 0x10) w(31, pc + 8);
            desvio(tomado, rel, rt & 2);
            break;
        }
        case 0x02: desvio(true, ((pc + 4) & 0xF0000000u) | (i & 0x03FFFFFF) << 2); break;
        case 0x03: w(31, pc + 8); desvio(true, ((pc + 4) & 0xF0000000u) | (i & 0x03FFFFFF) << 2); break;
        case 0x04: case 0x14: desvio(s == t, rel, op_de(i) & 0x10); break;
        case 0x05: case 0x15: desvio(s != t, rel, op_de(i) & 0x10); break;
        case 0x06: case 0x16: desvio((int32_t)s <= 0, rel, op_de(i) & 0x10); break;
        case 0x07: case 0x17: desvio((int32_t)s > 0, rel, op_de(i) & 0x10); break;
        case 0x08: case 0x09: w(rt, s + imm_s(i)); break;
        case 0x0A: w(rt, (int32_t)s < (int32_t)imm_s(i)); break;
        case 0x0B: w(rt, s < imm_s(i)); break;
        case 0x0C: w(rt, s & imm_u(i)); break;
        case 0x0D: w(rt, s | imm_u(i)); break;
        case 0x0E: w(rt, s ^ imm_u(i)); break;
        case 0x0F: w(rt, imm_u(i) << 16); break;
        case 0x10: if (rs == 0) w(rt, c.ajudas[AjCop0](&c, i, 0)); else c.ajudas[AjCop0](&c, i, t); break;
        case 0x11: {
            const uint32_t fs = r[F0 + rd], ft = r[F0 + rt];
            uint32_t& fd = r[F0 + sa];
            if (rs == 0) w(rt, fs);
            else if (rs == 2) w(rt, rd == 31 ? (r[FCR31] & ~(1u << 23)) | r[FCOND] << 23 : rd == 0 ? 0x3351 : 0);
            else if (rs == 4) r[F0 + rd] = t;
            else if (rs == 6) {
                if (rd == 31) {
                    r[FCR31] = t & 0x0103FFFF, r[FCOND] = t >> 23 & 1;
                    c.fp_modo = modo_fp(t);
                    jit::fp_aplicar(c.fp_modo);
                }
            } else if (rs == 8) desvio(r[FCOND] == (rt & 1), rel, rt & 2);
            else if (rs == 16) {
                if (fn >= 48) {
                    const uint32_t un = !fp_conta(Op::FIgual, fs, fs) || !fp_conta(Op::FIgual, ft, ft);
                    r[FCOND] = ((fn & 1) && un) || ((fn & 2) && fp_conta(Op::FIgual, fs, ft)) || ((fn & 4) && fp_conta(Op::FMenor, fs, ft));
                } else switch (fn) {
                    case 0: fd = fp_conta(Op::FSoma, fs, ft); break;
                    case 1: fd = fp_conta(Op::FSub, fs, ft); break;
                    case 2: fd = fp_conta(Op::FMul, fs, ft); break;
                    case 3: fd = fp_conta(Op::FDiv, fs, ft); break;
                    case 4: fd = fp_conta(Op::FRaiz, fs); break;
                    case 5: fd = fs & 0x7FFFFFFF; break;
                    case 6: fd = fs; break;
                    case 7: fd = fs ^ 0x80000000u; break;
                    case 12: case 13: case 14: case 15: case 36: {
                        const uint16_t modo = fn == 36 ? 4 : (uint16_t)(fn - 12);
                        fd = fp_conta(Op::FIgual, fs, fs) ? fp_conta(Op::FParaInt, fs, 0, 0, modo) : 0x7FFFFFFFu;
                        break;
                    }
                    default: break;
                }
            } else if (rs == 20 && fn == 32) fd = fp_conta(Op::FDeInt, fs);
            break;
        }
        case 0x12: {
            const uint32_t im = i & 0xFF;
            if (rs == 3) w(rt, im < 128 ? r[V0 + im] : im < 144 ? r[VCTRL + im - 128] : 0);
            else if (rs == 7) {
                if (im < 128) r[V0 + im] = t;
                else if (im < 144) {
                    r[VCTRL + im - 128] = im == 128 || im == 129 || im == 130 ? t & 0xFFFFF : t;
                    r[PFX_SUJO] = r[PFXS] != kPfxPadrao || r[PFXT] != kPfxPadrao || r[PFXD] != 0;
                }
            } else if (rs == 8) desvio((r[VCC] >> (i >> 18 & 7) & 1) == (rt & 1), rel, rt & 2);
            break;
        }
        case 0x1F:
            switch (fn) {
                case 0: { const uint32_t n = rd + 1; w(rt, s >> sa & (n >= 32 ? 0xFFFFFFFFu : (1u << n) - 1)); break; }
                case 4: {
                    const int32_t n = (int32_t)rd - (int32_t)sa + 1;
                    if (n > 0) {
                        const uint32_t m = (n >= 32 ? 0xFFFFFFFFu : (1u << n) - 1);
                        w(rt, (t & ~(m << sa)) | (s & m) << sa);
                    }
                    break;
                }
                case 0x20:
                    switch (sa) {
                        case 2: w(rd, (t & 0x00FF00FF) << 8 | (t >> 8 & 0x00FF00FF)); break;
                        case 3: w(rd, t >> 24 | (t >> 8 & 0xFF00) | (t & 0xFF00) << 8 | t << 24); break;
                        case 16: w(rd, (uint32_t)(int32_t)(int8_t)t); break;
                        case 20: w(rd, c.ajudas[AjBitrev](&c, t, 0)); break;
                        case 24: w(rd, (uint32_t)(int32_t)(int16_t)t); break;
                        default: break;
                    }
                    break;
                default: break;
            }
            break;
        case 0x20: w(rt, (uint32_t)(int32_t)(int8_t)bus.ler(ea, 8)); break;
        case 0x21: w(rt, (uint32_t)(int32_t)(int16_t)bus.ler(ea, 16)); break;
        case 0x22: { const uint32_t sh = (ea & 3) * 8, m = bus.ler(ea & ~3u, 32); w(rt, (t & (0x00FFFFFFu >> sh)) | m << (24 - sh)); break; }
        case 0x23: w(rt, bus.ler(ea, 32)); break;
        case 0x24: w(rt, bus.ler(ea, 8)); break;
        case 0x25: w(rt, bus.ler(ea, 16)); break;
        case 0x26: { const uint32_t sh = (ea & 3) * 8, m = bus.ler(ea & ~3u, 32); w(rt, (t & (0xFFFFFF00u << (24 - sh))) | m >> sh); break; }
        case 0x28: bus.esc(ea, t & 0xFF, 8); break;
        case 0x29: bus.esc(ea, t & 0xFFFF, 16); break;
        case 0x2A: { const uint32_t sh = (ea & 3) * 8, m = bus.ler(ea & ~3u, 32); bus.esc(ea & ~3u, (m & (0xFFFFFF00u << sh)) | t >> (24 - sh), 32); break; }
        case 0x2B: bus.esc(ea, t, 32); break;
        case 0x2E: { const uint32_t sh = (ea & 3) * 8, m = bus.ler(ea & ~3u, 32); bus.esc(ea & ~3u, (m & (0x00FFFFFFu >> (24 - sh))) | t << sh, 32); break; }
        case 0x2F: break;  // cache
        case 0x30: w(rt, bus.ler(ea, 32)); r[LLBIT] = 1; break;
        case 0x31: r[F0 + rt] = bus.ler(ea, 32); break;
        case 0x38: if (r[LLBIT]) bus.esc(ea, t, 32); w(rt, r[LLBIT]); break;
        case 0x39: bus.esc(ea, r[F0 + rt], 32); break;
        case 0x32: r[V0 + (rt | (i & 3) << 5)] = bus.ler(s + (imm_s(i) & ~3u), 32); break;
        case 0x3A: bus.esc(s + (imm_s(i) & ~3u), r[V0 + (rt | (i & 3) << 5)], 32); break;
        case 0x35: case 0x36: case 0x3D: case 0x3E: {
            uint8_t v[4];
            regs_vetor(v, 4, rt | (i & 1) << 5);
            const uint32_t e = s + (imm_s(i) & ~3u), o = e >> 2 & 3;
            const bool grava = op_de(i) >= 0x3D, meio = op_de(i) & 1;
            auto um = [&](uint32_t k, uint32_t end) { if (grava) bus.esc(end, r[V0 + v[k]], 32); else r[V0 + v[k]] = bus.ler(end, 32); };
            if (!meio) for (uint32_t k = 0; k < 4; k++) um(k, e + 4 * k);
            else if (!(i & 2)) for (uint32_t k = 0; k <= o; k++) um(3 - k, e - 4 * k);
            else for (uint32_t k = 0; k <= 3 - o; k++) um(k, e + 4 * k);
            break;
        }
        case 0x18: case 0x19: case 0x1B: case 0x34: case 0x37: case 0x3C: c.ajudas[AjVfpu](&c, i, 0); break;
        default: break;
    }
    c.pc = prox;
}

bool Interpretador::iguais(const Contexto& a, const Contexto& b) const {
    if (a.pc != b.pc) return false;
    for (int k = 1; k < kRegsUsados; k++)
        if (a.regs[k] != b.regs[k]) return false;
    return true;
}

std::string Interpretador::registradores(const Contexto& c) const {
    char t[64];
    std::snprintf(t, sizeof t, "PC=%08X", c.pc);
    std::string s = t;
    auto lista = [&](const char* n, int ini, int q) {
        for (int k = 0; k < q; k++)
            if (c.regs[ini + k]) {
                std::snprintf(t, sizeof t, " %s%d=%X", n, k, c.regs[ini + k]);
                s += t;
            }
    };
    lista("r", 0, 32);
    std::snprintf(t, sizeof t, " HI=%X LO=%X cond=%X", c.regs[HI], c.regs[LO], c.regs[FCOND]);
    s += t;
    lista("f", F0, 32);
    lista("vc", VCTRL, 16);
    for (int k = 0; k < 128; k++)
        if (c.regs[V0 + k] != 0x7F800001u && c.regs[V0 + k]) {
            std::snprintf(t, sizeof t, " v%d=%X", k, c.regs[V0 + k]);
            s += t;
        }
    return s;
}

std::string Interpretador::desmontar(uint32_t pc, jit::Barramento& b) const {
    uint32_t i = 0;
    for (int k = 0; k < 4; k++) i |= b.espiar(pc + k) << (8 * k);
    char t[96];
    std::snprintf(t, sizeof t, "%08X: %08X op=%02X rs=%u rt=%u rd=%u sa=%u fn=%02X", pc, i, op_de(i), rs_de(i), rt_de(i), rd_de(i), sa_de(i), fn_de(i));
    return t;
}

}  // namespace rhemu::allegrex
