#include "interpretador.hpp"

#include <cstdio>
#include <cstring>

#include "../jit/fp_host.hpp"

namespace rhemu::sh {
namespace {
// Depois de uma falta de página, a instrução não toca em mais nada: o tradutor sai ali.
struct Acesso {
    jit::Barramento& b;
    const uint32_t& marca;
    const bool mmu;
    bool faltou() const { return mmu && (marca & kFaltou); }
    uint32_t ler(uint32_t e, uint32_t l) { return faltou() ? 0 : b.ler(e, l); }
    void esc(uint32_t e, uint32_t v, uint32_t l) { if (!faltou()) b.esc(e, v, l); }
};
}  // namespace
using jit::Contexto;
using jit::fp_conta;
using jit::Op;

template <Modelo K>
void InterpretadorSh<K>::passo(Contexto& c, jit::Barramento& real) {
    constexpr bool S4 = K == Modelo::Sh4;
    uint32_t* r = c.regs;
    const bool virt = S4 && mmu;
    Acesso bus{real, r[jit::kRegCodigoEscrito], virt};
    const uint32_t pc = virt ? pc_real(c) : S4 ? c.pc & ~kPcModo : c.pc;
    uint32_t antes[kRegsUsados];
    if (virt) std::memcpy(antes, r, sizeof antes), r[jit::kRegCodigoEscrito] = 0;
    // Faltou uma página: a instrução é desfeita. No delay slot, a volta é o desvio.
    const auto desfeita = [&] {
        if (!bus.faltou()) return false;
        std::memcpy(r, antes, sizeof antes);
        if (c.fp_modo != modo_fp(r[FPSCR])) c.fp_modo = modo_fp(r[FPSCR]), jit::fp_aplicar(c.fp_modo);
        const uint32_t volta = r[ATRASO] ? pc - 2 : pc;
        r[ATRASO] = r[ATRASO_ALVO] = 0;
        return por_pc(c, volta), true;
    };
    const bool no_slot = r[ATRASO] != 0;
    uint32_t prox = no_slot ? r[ATRASO_ALVO] : pc + 2;
    r[ATRASO] = r[ATRASO_ALVO] = 0;
    if (virt && ((pc & 1) || pc >= 0xE0000000u || (pc >> 31 && !no_slot && !(r[SR] & kSrMD)))) c.ajudas[AjPcErrado](&c, pc, 0);
    const uint32_t i = bus.ler(pc, 16);
    if (virt && desfeita()) return void(c.ciclos++);
    const uint32_t n = i >> 8 & 15, m = i >> 4 & 15, d = i & 15, im = i & 255;
    const uint32_t ims = (uint32_t)(int32_t)(int8_t)im;
    c.ciclos += ciclos_de(i, K);
    const uint32_t rn = r[n], rm = r[m];
    const auto ler = [&](uint32_t e, uint32_t larg) { if (!S4) c.ciclos += (uint32_t)(int32_t)c.espera[larg == 32 ? EspLe32 : EspLe16][onde_espera(e)]; return bus.ler(e, larg); };
    const auto esc = [&](uint32_t e, uint32_t v, uint32_t larg) { if (!S4) c.ciclos += (uint32_t)(int32_t)c.espera[larg == 32 ? EspEsc32 : EspEsc16][onde_espera(e)]; bus.esc(e, v, larg); };
    const auto desviar = [&](uint32_t alvo) { r[ATRASO] = 1, r[ATRASO_ALVO] = alvo; };
    const auto sx8 = [](uint32_t v) { return (uint32_t)(int32_t)(int8_t)v; };
    const auto sx16 = [](uint32_t v) { return (uint32_t)(int32_t)(int16_t)v; };
    const auto ilegal = [&] { c.ajudas[AjIlegal](&c, i, pc); };
    // Registradores de controle e de sistema por número (os campos de STC/LDC e STS/LDS).
    const auto ctl = [&](uint32_t k) -> uint32_t {
        switch (k) {
            case 0: return sr_de(r);
            case 1: return r[GBR];
            case 2: return r[VBR];
            case 3: return r[SSR];
            case 4: return r[SPC];
            default: return r[RB + (k & 7)];
        }
    };
    const auto por_ctl = [&](uint32_t k, uint32_t v) {
        switch (k) {
            case 0: c.ajudas[AjSr](&c, v, 0); break;
            case 1: r[GBR] = v; break;
            case 2: r[VBR] = v; break;
            case 3: r[SSR] = v; break;
            case 4: r[SPC] = v; break;
            default: r[RB + (k & 7)] = v;
        }
    };
    const auto tem_ctl = [&](uint32_t k) { return k < 3 || (S4 && (k < 5 || k >= 8)); };
    static const uint8_t sis[4] = {MACH, MACL, PR, 0};
    const auto fechar = [&] {
        if (!virt) c.pc = S4 ? (prox & ~kPcModo) | modo_pc(r[FPSCR]) : prox;
        else if (!desfeita()) por_pc(c, prox);
    };
    const auto por_fp = [&](uint32_t v) { por_fpscr(c, v), jit::fp_aplicar(c.fp_modo); };

    switch (i >> 12) {
        case 0x0:
            switch (d) {
                case 2: if (tem_ctl(m)) r[n] = ctl(m); else ilegal(); break;
                case 3:
                    if (m == 0) desviar(pc + 4 + rn), r[PR] = pc + 4;
                    else if (m == 2) desviar(pc + 4 + rn);
                    else if (S4 && m == 8) esc((rn >> 26) == 0x38 ? rn | kPrefFila : kPrefNada, 0, 32);
                    else if (S4 && m >= 9 && m <= 11) {}
                    else if (S4 && m == 12) esc(rn, r[0], 32);
                    else ilegal();
                    break;
                case 4: esc(r[0] + rn, rm & 255, 8); break;
                case 5: esc(r[0] + rn, rm & 0xFFFF, 16); break;
                case 6: esc(r[0] + rn, rm, 32); break;
                case 7: r[MACL] = rn * rm; break;
                case 8:
                    if (m == 0) r[T] = 0;
                    else if (m == 1) r[T] = 1;
                    else if (m == 2) r[MACH] = r[MACL] = 0;
                    else if (S4 && m == 3) esc(kLdtlb, 0, 32);
                    else if (S4 && m == 4) r[SR] &= ~kSrS;
                    else if (S4 && m == 5) r[SR] |= kSrS;
                    else ilegal();
                    break;
                case 9:
                    if (m == 0) {}
                    else if (m == 1) r[T] = r[M] = r[Q] = 0;
                    else if (m == 2) r[n] = r[T];
                    else ilegal();
                    break;
                case 10:
                    if (m < 3) r[n] = r[sis[m]];
                    else if (S4 && m == 3) r[n] = r[SGR];
                    else if (S4 && m == 5) r[n] = r[FPUL];
                    else if (S4 && m == 6) r[n] = r[FPSCR];
                    else if (S4 && m == 15) r[n] = r[DBR];
                    else ilegal();
                    break;
                case 11:
                    if (m == 0) desviar(r[PR]);
                    else if (m == 1) c.ajudas[AjDormir](&c, 0, 0);
                    else if (m == 2 && S4) desviar(r[SPC]), c.ajudas[AjSr](&c, r[SSR], 0);
                    else if (m == 2) {
                        const uint32_t a = ler(r[15], 32), s = ler(r[15] + 4, 32);
                        r[15] += 8, desviar(a), c.ajudas[AjSr](&c, s, 0);
                    } else ilegal();
                    break;
                case 12: r[n] = sx8(ler(r[0] + rm, 8)); break;
                case 13: r[n] = sx16(ler(r[0] + rm, 16)); break;
                case 14: r[n] = ler(r[0] + rm, 32); break;
                case 15: {
                    const uint32_t a = ler(rn, 32);
                    r[n] += 4;
                    const uint32_t b = ler(r[m], 32);
                    r[m] += 4;
                    c.ajudas[AjMacL](&c, a, b);
                    break;
                }
                default: ilegal();
            }
            break;
        case 0x1: esc(rn + 4 * d, rm, 32); break;
        case 0x2:
            switch (d) {
                case 0: esc(rn, rm & 255, 8); break;
                case 1: esc(rn, rm & 0xFFFF, 16); break;
                case 2: esc(rn, rm, 32); break;
                case 4: esc(rn - 1, rm & 255, 8), r[n] = rn - 1; break;
                case 5: esc(rn - 2, rm & 0xFFFF, 16), r[n] = rn - 2; break;
                case 6: esc(rn - 4, rm, 32), r[n] = rn - 4; break;
                case 7: r[Q] = rn >> 31, r[M] = rm >> 31, r[T] = r[Q] != r[M]; break;
                case 8: r[T] = (rn & rm) == 0; break;
                case 9: r[n] &= rm; break;
                case 10: r[n] ^= rm; break;
                case 11: r[n] |= rm; break;
                case 12: { const uint32_t x = rn ^ rm; r[T] = !(x & 0xFF) || !(x & 0xFF00) || !(x & 0xFF0000) || !(x & 0xFF000000); break; }
                case 13: r[n] = rm << 16 | rn >> 16; break;
                case 14: r[MACL] = (rn & 0xFFFF) * (rm & 0xFFFF); break;
                case 15: r[MACL] = (uint32_t)((int32_t)(int16_t)rn * (int16_t)rm); break;
                default: ilegal();
            }
            break;
        case 0x3:
            switch (d) {
                case 0: r[T] = rn == rm; break;
                case 2: r[T] = rn >= rm; break;
                case 3: r[T] = (int32_t)rn >= (int32_t)rm; break;
                case 4: {
                    const uint32_t q0 = r[Q], x = rn << 1 | r[T];
                    uint32_t q = rn >> 31, v;
                    if (q0 == r[M]) v = x - rm, q ^= v > x;
                    else v = x + rm, q ^= v < x;
                    q ^= r[M];
                    r[n] = v, r[Q] = q, r[T] = q == r[M];
                    break;
                }
                case 5: { const uint64_t p = (uint64_t)rn * rm; r[MACH] = (uint32_t)(p >> 32), r[MACL] = (uint32_t)p; break; }
                case 6: r[T] = rn > rm; break;
                case 7: r[T] = (int32_t)rn > (int32_t)rm; break;
                case 8: r[n] = rn - rm; break;
                case 10: { const uint64_t v = (uint64_t)rn - rm - r[T]; r[n] = (uint32_t)v, r[T] = v >> 63; break; }
                case 11: { const int64_t v = (int64_t)(int32_t)rn - (int32_t)rm; r[n] = (uint32_t)v, r[T] = v != (int32_t)v; break; }
                case 12: r[n] = rn + rm; break;
                case 13: { const int64_t p = (int64_t)(int32_t)rn * (int32_t)rm; r[MACH] = (uint32_t)((uint64_t)p >> 32), r[MACL] = (uint32_t)p; break; }
                case 14: { const uint64_t v = (uint64_t)rn + rm + r[T]; r[n] = (uint32_t)v, r[T] = v >> 32 & 1; break; }
                case 15: { const int64_t v = (int64_t)(int32_t)rn + (int32_t)rm; r[n] = (uint32_t)v, r[T] = v != (int32_t)v; break; }
                default: ilegal();
            }
            break;
        case 0x4:
            if (d == 15) {
                const uint32_t a = ler(rn, 16);
                r[n] += 2;
                const uint32_t b = ler(r[m], 16);
                r[m] += 2;
                c.ajudas[AjMacW](&c, a, b);
                break;
            }
            if (S4 && d == 12) { r[n] = (int32_t)rm >= 0 ? rn << (rm & 31) : (rm & 31) ? (uint32_t)((int32_t)rn >> (32 - (rm & 31))) : (uint32_t)((int32_t)rn >> 31); break; }
            if (S4 && d == 13) { r[n] = (int32_t)rm >= 0 ? rn << (rm & 31) : (rm & 31) ? rn >> (32 - (rm & 31)) : 0; break; }
            if (d == 3 && tem_ctl(m)) { const uint32_t v = ctl(m); esc(rn - 4, v, 32), r[n] = rn - 4; break; }
            if (d == 7 && tem_ctl(m)) { const uint32_t v = ler(rn, 32); r[n] = rn + 4, por_ctl(m, v); break; }
            if (d == 14 && tem_ctl(m)) { por_ctl(m, rn); break; }
            switch (im) {
                case 0x00: case 0x20: r[T] = rn >> 31, r[n] = rn << 1; break;
                case 0x01: r[T] = rn & 1, r[n] = rn >> 1; break;
                case 0x21: r[T] = rn & 1, r[n] = (uint32_t)((int32_t)rn >> 1); break;
                case 0x04: r[T] = rn >> 31, r[n] = rn << 1 | rn >> 31; break;
                case 0x05: r[T] = rn & 1, r[n] = rn >> 1 | rn << 31; break;
                case 0x24: r[n] = rn << 1 | r[T], r[T] = rn >> 31; break;
                case 0x25: r[n] = rn >> 1 | r[T] << 31, r[T] = rn & 1; break;
                case 0x10: r[n] = rn - 1, r[T] = rn == 1; break;
                case 0x11: r[T] = (int32_t)rn >= 0; break;
                case 0x15: r[T] = (int32_t)rn > 0; break;
                case 0x08: r[n] = rn << 2; break;
                case 0x18: r[n] = rn << 8; break;
                case 0x28: r[n] = rn << 16; break;
                case 0x09: r[n] = rn >> 2; break;
                case 0x19: r[n] = rn >> 8; break;
                case 0x29: r[n] = rn >> 16; break;
                case 0x02: case 0x12: case 0x22: esc(rn - 4, r[sis[m]], 32), r[n] = rn - 4; break;
                case 0x06: case 0x16: case 0x26: { const uint32_t v = ler(rn, 32); r[n] = rn + 4, r[sis[m]] = v; break; }
                case 0x0A: case 0x1A: case 0x2A: r[sis[m]] = rn; break;
                case 0x0B: desviar(rn), r[PR] = pc + 4; break;
                case 0x2B: desviar(rn); break;
                case 0x1B: { const uint32_t v = ler(rn, 8); r[T] = v == 0; esc(rn, v | 0x80, 8); break; }
                default:
                    if constexpr (S4) {
                        switch (im) {
                            case 0x32: esc(rn - 4, r[SGR], 32), r[n] = rn - 4; return fechar();
                            case 0xF2: esc(rn - 4, r[DBR], 32), r[n] = rn - 4; return fechar();
                            case 0x52: esc(rn - 4, r[FPUL], 32), r[n] = rn - 4; return fechar();
                            case 0x62: esc(rn - 4, r[FPSCR], 32), r[n] = rn - 4; return fechar();
                            case 0x56: { const uint32_t v = ler(rn, 32); r[n] = rn + 4, r[FPUL] = v; return fechar(); }
                            case 0x66: { const uint32_t v = ler(rn, 32); r[n] = rn + 4, por_fp(v); return fechar(); }
                            case 0xF6: { const uint32_t v = ler(rn, 32); r[n] = rn + 4, r[DBR] = v; return fechar(); }
                            case 0x5A: r[FPUL] = rn; return fechar();
                            case 0x6A: por_fp(rn); return fechar();
                            case 0xFA: r[DBR] = rn; return fechar();
                            default: break;
                        }
                    }
                    ilegal();
            }
            break;
        case 0x5: r[n] = ler(rm + 4 * d, 32); break;
        case 0x6:
            switch (d) {
                case 0: r[n] = sx8(ler(rm, 8)); break;
                case 1: r[n] = sx16(ler(rm, 16)); break;
                case 2: r[n] = ler(rm, 32); break;
                case 3: r[n] = rm; break;
                case 4: { const uint32_t v = sx8(ler(rm, 8)); r[m] = rm + 1, r[n] = v; break; }
                case 5: { const uint32_t v = sx16(ler(rm, 16)); r[m] = rm + 2, r[n] = v; break; }
                case 6: { const uint32_t v = ler(rm, 32); r[m] = rm + 4, r[n] = v; break; }
                case 7: r[n] = ~rm; break;
                case 8: r[n] = (rm & 0xFFFF0000u) | (rm & 255) << 8 | (rm >> 8 & 255); break;
                case 9: r[n] = rm << 16 | rm >> 16; break;
                case 10: { const uint64_t v = (uint64_t)0 - rm - r[T]; r[n] = (uint32_t)v, r[T] = v >> 63; break; }
                case 11: r[n] = 0 - rm; break;
                case 12: r[n] = rm & 255; break;
                case 13: r[n] = rm & 0xFFFF; break;
                case 14: r[n] = sx8(rm); break;
                default: r[n] = sx16(rm);
            }
            break;
        case 0x7: r[n] = rn + ims; break;
        case 0x8:
            switch (n) {
                case 0: esc(rm + d, r[0] & 255, 8); break;
                case 1: esc(rm + 2 * d, r[0] & 0xFFFF, 16); break;
                case 4: r[0] = sx8(ler(rm + d, 8)); break;
                case 5: r[0] = sx16(ler(rm + 2 * d, 16)); break;
                case 8: r[T] = r[0] == ims; break;
                case 9: case 11: if (r[T] == (n == 9)) prox = pc + 4 + 2 * ims; break;
                case 13: case 15: desviar(r[T] == (n == 13) ? pc + 4 + 2 * ims : pc + 4); break;
                default: ilegal();
            }
            break;
        case 0x9: r[n] = sx16(ler(pc + 4 + 2 * im, 16)); break;
        case 0xA: desviar(pc + 4 + 2 * (uint32_t)((int32_t)(i << 20) >> 20)); break;
        case 0xB: desviar(pc + 4 + 2 * (uint32_t)((int32_t)(i << 20) >> 20)), r[PR] = pc + 4; break;
        case 0xC: {
            const uint32_t g = r[GBR], x = r[0] + g;
            switch (n) {
                case 0: esc(g + im, r[0] & 255, 8); break;
                case 1: esc(g + 2 * im, r[0] & 0xFFFF, 16); break;
                case 2: esc(g + 4 * im, r[0], 32); break;
                case 3:
                    if (S4) { prox = c.ajudas[AjTrapa](&c, im << 2, pc); break; }
                    esc(r[15] - 4, sr_de(r), 32), esc(r[15] - 8, pc + 2, 32), r[15] -= 8;
                    prox = ler(r[VBR] + 4 * im, 32);
                    break;
                case 4: r[0] = sx8(ler(g + im, 8)); break;
                case 5: r[0] = sx16(ler(g + 2 * im, 16)); break;
                case 6: r[0] = ler(g + 4 * im, 32); break;
                case 7: r[0] = ((pc + 4) & ~3u) + 4 * im; break;
                case 8: r[T] = (r[0] & im) == 0; break;
                case 9: r[0] &= im; break;
                case 10: r[0] ^= im; break;
                case 11: r[0] |= im; break;
                case 12: r[T] = (ler(x, 8) & im) == 0; break;
                case 13: esc(x, ler(x, 8) & im, 8); break;
                case 14: esc(x, ler(x, 8) ^ im, 8); break;
                default: esc(x, ler(x, 8) | im, 8);
            }
            break;
        }
        case 0xD: r[n] = ler(((pc + 4) & ~3u) + 4 * im, 32); break;
        case 0xE: r[n] = ims; break;
        default: {
            if (!S4) { ilegal(); break; }
            const bool pr = r[FPSCR] & kFpPR, sz = r[FPSCR] & kFpSZ;
            uint32_t &fn = r[FR + n], &fm = r[FR + m];
            // Um par vai para FR (número par) ou XF (número ímpar).
            const auto p = [&](uint32_t k) { return r + (k & 1 ? XF : FR) + (k & 14); };
            const auto le = [&](uint32_t e) {
                if (!sz) fn = ler(e, 32);
                else { const uint32_t a = ler(e, 32), b = ler(e + 4, 32); p(n)[0] = a, p(n)[1] = b; }
            };
            const auto escreve = [&](uint32_t e) {
                if (!sz) esc(e, fm, 32);
                else esc(e, p(m)[0], 32), esc(e + 4, p(m)[1], 32);
            };
            const uint32_t tam = sz ? 8 : 4;
            if (pr && (d < 6 || (d == 13 && (m == 2 || m == 3 || m == 6 || m == 10 || m == 11)))) { c.ajudas[AjDobro](&c, i, 0); break; }
            switch (d) {
                case 0: fn = fp_conta(Op::FSoma, fn, fm); break;
                case 1: fn = fp_conta(Op::FSub, fn, fm); break;
                case 2: fn = fp_conta(Op::FMul, fn, fm); break;
                case 3: fn = fp_conta(Op::FDiv, fn, fm); break;
                case 4: r[T] = fp_conta(Op::FIgual, fn, fm); break;
                case 5: r[T] = fp_conta(Op::FMenor, fm, fn); break;
                case 6: le(r[0] + rm); break;
                case 7: escreve(r[0] + rn); break;
                case 8: le(rm); break;
                case 9: le(rm), r[m] = rm + tam; break;
                case 10: escreve(rn); break;
                case 11: escreve(rn - tam), r[n] = rn - tam; break;
                case 12:
                    if (!sz) fn = fm;
                    else { const uint32_t a = p(m)[0], b = p(m)[1]; p(n)[0] = a, p(n)[1] = b; }
                    break;
                case 14: fn = fp_conta(Op::FMulSoma, r[FR], fm, fn); break;
                case 13:
                    switch (m) {
                        case 0: fn = r[FPUL]; break;
                        case 1: r[FPUL] = fn; break;
                        case 2: fn = fp_conta(Op::FDeInt, r[FPUL]); break;
                        case 3: r[FPUL] = fp_conta(Op::FIgual, fn, fn) ? fp_conta(Op::FParaInt, fn, 0, 0, 1) : 0x80000000u; break;
                        case 4:
                            if (pr) r[FR + (n & 14)] ^= 0x80000000u;
                            else fn ^= 0x80000000u;
                            break;
                        case 5:
                            if (pr) r[FR + (n & 14)] &= 0x7FFFFFFFu;
                            else fn &= 0x7FFFFFFFu;
                            break;
                        case 6: fn = fp_conta(Op::FRaiz, fn); break;
                        case 7: fn = fp_conta(Op::FDiv, 0x3F800000u, fp_conta(Op::FRaiz, fn)); break;
                        case 8: fn = 0; break;
                        case 9: fn = 0x3F800000u; break;
                        case 14: {
                            const uint32_t *a = r + FR + (n & 12), *b = r + FR + 4 * (n & 3);
                            uint32_t s = fp_conta(Op::FMul, a[0], b[0]);
                            for (int k = 1; k < 4; k++) s = fp_conta(Op::FSoma, s, fp_conta(Op::FMul, a[k], b[k]));
                            r[FR + (n & 12) + 3] = s;
                            break;
                        }
                        case 15:
                            if (!(n & 1)) c.ajudas[AjFsca](&c, n, 0);
                            else if ((n & 3) == 1) {
                                uint32_t* v = r + FR + (n & 12);
                                uint32_t s[4];
                                for (int l = 0; l < 4; l++) {
                                    s[l] = fp_conta(Op::FMul, r[XF + l], v[0]);
                                    for (int k = 1; k < 4; k++) s[l] = fp_conta(Op::FSoma, s[l], fp_conta(Op::FMul, r[XF + 4 * k + l], v[k]));
                                }
                                for (int l = 0; l < 4; l++) v[l] = s[l];
                            } else if (n == 3) r[FPSCR] ^= kFpSZ;
                            else if (n == 11) c.ajudas[AjFrchg](&c, 0, 0);
                            else ilegal();
                            break;
                        default: ilegal();
                    }
                    break;
                default: ilegal();
            }
        }
    }
    fechar();
}

template <Modelo K>
bool InterpretadorSh<K>::iguais(const Contexto& a, const Contexto& b) const {
    for (int k = 0; k < kRegsUsados; k++)
        if (a.regs[k] != b.regs[k]) return false;
    return a.fp_modo == b.fp_modo;
}
template <Modelo K>
std::string InterpretadorSh<K>::registradores(const Contexto& c) const {
    char t[64];
    std::snprintf(t, sizeof t, "PC=%08X SR=%08X", (unsigned)c.pc, (unsigned)sr_de(c.regs));
    std::string s = t;
    static const char* const nomes[kRegsUsados] = {
        "r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15", "b0", "b1", "b2", "b3",
        "b4", "b5", "b6", "b7", "T", nullptr, "M", "Q", "gbr", "vbr", "ssr", "spc", "sgr", "dbr", "pr", "mach", "macl", "fpul", "fpscr",
        "atraso", "alvo", "dorme"};
    for (int k = 0; k < kRegsUsados; k++) {
        if (!c.regs[k] || (k < FR && !nomes[k])) continue;
        if (k < FR) std::snprintf(t, sizeof t, " %s=%X", nomes[k], (unsigned)c.regs[k]);
        else std::snprintf(t, sizeof t, " %s%d=%X", k < XF ? "fr" : "xf", (k - FR) & 15, (unsigned)c.regs[k]);
        s += t;
    }
    return s;
}
template <Modelo K>
std::string InterpretadorSh<K>::desmontar(uint32_t pc, jit::Barramento& b) const {
    if (K == Modelo::Sh4) pc &= ~kPcModo;
    const uint32_t x = b.espiar(pc) & 255, y = b.espiar(pc + 1) & 255;
    char t[32];
    std::snprintf(t, sizeof t, ".word %02X %02X (bytes)", (unsigned)x, (unsigned)y);
    return t;
}
template class InterpretadorSh<Modelo::Sh2>;
template class InterpretadorSh<Modelo::Sh4>;

}  // namespace rhemu::sh
