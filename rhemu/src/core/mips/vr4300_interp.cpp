#include <cstdio>

#include "../jit/fp_host.hpp"
#include "vr4300_cpu.hpp"

namespace rhemu::vr4300 {
using jit::Contexto;

// Contas feitas em 64 bits de uma vez, como no manual; o tradutor faz as mesmas em pares de 32.
void Interpretador::passo(Contexto& c, jit::Barramento& bus) {
    uint32_t* r = c.regs;
    const uint32_t pc = c.pc & ~3u;
    const bool no_slot = r[ATRASO] != 0;
    const uint32_t destino = r[ATRASO_ALVO];
    uint32_t prox = no_slot ? destino : pc + 4;
    const uint32_t i = bus.ler(pc, 32);   // antes de esquecer o desvio: a falta de página na busca precisa dele
    r[ATRASO] = r[ATRASO_ALVO] = 0;
    c.ciclos += ciclos_de(i);
    const uint32_t rs = rs_de(i), rt = rt_de(i), rd = rd_de(i), sa = sa_de(i), fn = fn_de(i), op = op_de(i);
    const auto G = [&](uint32_t k) { return k ? (uint64_t)r[k + ALTO] << 32 | r[k] : 0ull; };
    const auto w = [&](uint32_t k, uint64_t v) { if (k) r[k] = (uint32_t)v, r[k + ALTO] = (uint32_t)(v >> 32); };
    const auto w32 = [&](uint32_t k, uint32_t v) { w(k, (uint64_t)(int64_t)(int32_t)v); };
    const auto par = [&](uint32_t k) { return (uint64_t)r[k + 1] << 32 | r[k]; };
    const auto por_par = [&](uint32_t k, uint64_t v) { r[k] = (uint32_t)v, r[k + 1] = (uint32_t)(v >> 32); };
    const uint64_t s = G(rs), t = G(rt), imm = (uint64_t)(int64_t)(int16_t)i;
    const uint32_t s32 = (uint32_t)s, t32 = (uint32_t)t, ea = s32 + (uint32_t)imm;
    const auto excecao = [&](uint32_t cod, uint32_t cop = 0) { prox = c.ajudas[AjExcecao](&c, cod | (uint32_t)no_slot << 8 | cop << 9, pc); };
    const auto desvio = [&](bool tomado, uint32_t alvo, bool provavel = false) {
        if (!tomado && provavel) { prox = pc + 8; return; }
        r[ATRASO] = 1, r[ATRASO_ALVO] = tomado ? alvo : pc + 8;
    };
    const uint32_t rel = pc + 4 + ((uint32_t)imm << 2);
    const bool fr = r[C0 + C0Status] & kStFR;
    const auto ler64 = [&](uint32_t e) { const uint64_t a = bus.ler(e, 32); return a << 32 | bus.ler(e + 4, 32); };
    const auto esc64 = [&](uint32_t e, uint64_t v) { bus.esc(e, (uint32_t)(v >> 32), 32), bus.esc(e + 4, (uint32_t)v, 32); };
    const auto estouro = [&](int64_t v, uint32_t d) {
        if (v != (int32_t)v) excecao(ExcOv);
        else w32(d, (uint32_t)v);
    };
    const auto estouro64 = [&](uint64_t a, uint64_t b, bool sub, uint32_t d) {
        const __int128 v = sub ? (__int128)(int64_t)a - (int64_t)b : (__int128)(int64_t)a + (int64_t)b;
        if (v != (int64_t)v) excecao(ExcOv);
        else w(d, (uint64_t)v);
    };
    const auto trap = [&](bool v) { if (v) excecao(ExcTr); };

    const Ganchos* h = static_cast<const Ganchos*>(c.usuario);
    if (usa_cop1(i) && !(r[C0 + C0Status] & kStCU1)) excecao(ExcCpU, 1);
    else if (eh_memoria(i) && (ea & alinhamento(i))) prox = endereco_errado(c, ea, pc, escreve_memoria(i), no_slot);
    else if (h && h->falta && eh_memoria(i) && ea >> 30 != 2 && h->falta(h->dono, c, ea, pc, escreve_memoria(i), no_slot, prox)) {}
    else switch (op) {
        case 0x00:
            switch (fn) {
                case 0x00: w32(rd, t32 << sa); break;
                case 0x02: w32(rd, t32 >> sa); break;
                case 0x03: w32(rd, (uint32_t)((int64_t)t >> sa)); break;  // o VR4300 desloca os 64 bits
                case 0x04: w32(rd, t32 << (s32 & 31)); break;
                case 0x06: w32(rd, t32 >> (s32 & 31)); break;
                case 0x07: w32(rd, (uint32_t)((int64_t)t >> (s32 & 31))); break;
                case 0x08: desvio(true, s32); break;
                case 0x09: w32(rd, pc + 8), desvio(true, s32); break;
                case 0x0C: excecao(ExcSys); break;
                case 0x0D: excecao(ExcBp); break;
                case 0x0F: break;
                case 0x10: w(rd, par(HI)); break;
                case 0x11: por_par(HI, s); break;
                case 0x12: w(rd, par(LO)); break;
                case 0x13: por_par(LO, s); break;
                case 0x14: case 0x16: case 0x17: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F: c.ajudas[AjLongo](&c, i, 0); break;
                case 0x18: { const int64_t p = (int64_t)(int32_t)s32 * (int32_t)t32; por_par(LO, (uint64_t)(int64_t)(int32_t)p), por_par(HI, (uint64_t)(p >> 32)); break; }
                case 0x19: { const uint64_t p = (uint64_t)s32 * t32; por_par(LO, (uint64_t)(int64_t)(int32_t)p), por_par(HI, (uint64_t)((int64_t)p >> 32)); break; }
                case 0x20: estouro((int64_t)(int32_t)s32 + (int32_t)t32, rd); break;
                case 0x21: w32(rd, s32 + t32); break;
                case 0x22: estouro((int64_t)(int32_t)s32 - (int32_t)t32, rd); break;
                case 0x23: w32(rd, s32 - t32); break;
                case 0x24: w(rd, s & t); break;
                case 0x25: w(rd, s | t); break;
                case 0x26: w(rd, s ^ t); break;
                case 0x27: w(rd, ~(s | t)); break;
                case 0x2A: w(rd, (int64_t)s < (int64_t)t); break;
                case 0x2B: w(rd, s < t); break;
                case 0x2C: estouro64(s, t, false, rd); break;
                case 0x2D: w(rd, s + t); break;
                case 0x2E: estouro64(s, t, true, rd); break;
                case 0x2F: w(rd, s - t); break;
                case 0x30: trap((int64_t)s >= (int64_t)t); break;
                case 0x31: trap(s >= t); break;
                case 0x32: trap((int64_t)s < (int64_t)t); break;
                case 0x33: trap(s < t); break;
                case 0x34: trap(s == t); break;
                case 0x36: trap(s != t); break;
                case 0x38: w(rd, t << sa); break;
                case 0x3A: w(rd, t >> sa); break;
                case 0x3B: w(rd, (uint64_t)((int64_t)t >> sa)); break;
                case 0x3C: w(rd, t << (sa + 32)); break;
                case 0x3E: w(rd, t >> (sa + 32)); break;
                case 0x3F: w(rd, (uint64_t)((int64_t)t >> (sa + 32))); break;
                default: excecao(ExcRI);
            }
            break;
        case 0x01:
            if (rt < 4 || (rt >= 16 && rt < 20)) {
                const bool neg = (int64_t)s < 0;
                if (rt & 16) w32(31, pc + 8);
                desvio(rt & 1 ? !neg : neg, rel, rt & 2);
            } else switch (rt) {
                case 8: trap((int64_t)s >= (int64_t)imm); break;
                case 9: trap(s >= imm); break;
                case 10: trap((int64_t)s < (int64_t)imm); break;
                case 11: trap(s < imm); break;
                case 12: trap(s == imm); break;
                case 14: trap(s != imm); break;
                default: excecao(ExcRI);
            }
            break;
        case 0x02: desvio(true, ((pc + 4) & 0xF0000000u) | (i & 0x3FFFFFF) << 2); break;
        case 0x03: w32(31, pc + 8), desvio(true, ((pc + 4) & 0xF0000000u) | (i & 0x3FFFFFF) << 2); break;
        case 0x04: case 0x14: desvio(s == t, rel, op & 16); break;
        case 0x05: case 0x15: desvio(s != t, rel, op & 16); break;
        case 0x06: case 0x16: desvio((int64_t)s <= 0, rel, op & 16); break;
        case 0x07: case 0x17: desvio((int64_t)s > 0, rel, op & 16); break;
        case 0x08: estouro((int64_t)(int32_t)s32 + (int64_t)imm, rt); break;
        case 0x09: w32(rt, s32 + (uint32_t)imm); break;
        case 0x0A: w(rt, (int64_t)s < (int64_t)imm); break;
        case 0x0B: w(rt, s < imm); break;
        case 0x0C: w(rt, s & (i & 0xFFFF)); break;
        case 0x0D: w(rt, s | (i & 0xFFFF)); break;
        case 0x0E: w(rt, s ^ (i & 0xFFFF)); break;
        case 0x0F: w32(rt, i << 16); break;
        case 0x10:
            if (rs == 0 || rs == 1) w32(rt, c.ajudas[AjMfc0](&c, rd, 0));
            else if (rs == 4 || rs == 5) c.ajudas[AjMtc0](&c, rd, t32);
            else if (rs == 16 && fn == 24) prox = c.ajudas[AjEret](&c, 0, 0);
            else if (rs == 16) c.ajudas[AjTlb](&c, fn, 0);
            else excecao(ExcRI);
            break;
        case 0x11: {
            switch (rs) {
                case 0: w32(rt, r[f32(rd, fr)]); break;
                case 1: w(rt, par(f64(rd, fr))); break;
                case 2: w32(rt, rd == 31 ? r[FCR31] : rd == 0 ? 0xA00 : 0); break;
                case 4: r[f32(rd, fr)] = t32; break;
                case 5: por_par(f64(rd, fr), t); break;
                case 6: if (rd == 31) c.ajudas[AjCtc1](&c, t32, 0), jit::fp_aplicar(c.fp_modo); break;
                case 8: desvio((r[FCR31] >> 23 & 1) == (rt & 1), rel, rt & 2); break;
                case 16: case 17: case 20: case 21: conta_fp(c, i); break;
                default: excecao(ExcRI);
            }
            break;
        }
        case 0x18: estouro64(s, imm, false, rt); break;
        case 0x19: w(rt, s + imm); break;
        case 0x1A: {  // LDL: os bytes de ea até o fim da palavra de 8 vão para a parte alta
            const uint32_t n = 8 * (ea & 7);
            const uint64_t v = ler64(ea & ~7u);
            w(rt, v << n | (n ? t & ((1ull << n) - 1) : 0));
            break;
        }
        case 0x1B: {
            const uint32_t n = 56 - 8 * (ea & 7);
            const uint64_t v = ler64(ea & ~7u);
            w(rt, n ? v >> n | (t & ~(~0ull >> n)) : v);
            break;
        }
        case 0x20: w(rt, (uint64_t)(int64_t)(int8_t)bus.ler(ea, 8)); break;
        case 0x21: w(rt, (uint64_t)(int64_t)(int16_t)bus.ler(ea, 16)); break;
        case 0x22: { const uint32_t n = 8 * (ea & 3), v = bus.ler(ea & ~3u, 32); w32(rt, v << n | (t32 & ((1u << n) - 1))); break; }
        case 0x23: w32(rt, bus.ler(ea, 32)); break;
        case 0x24: w(rt, bus.ler(ea, 8) & 255); break;
        case 0x25: w(rt, bus.ler(ea, 16) & 0xFFFF); break;
        case 0x26: { const uint32_t n = 24 - 8 * (ea & 3), v = bus.ler(ea & ~3u, 32); w32(rt, v >> n | (t32 & ~(~0u >> n))); break; }
        case 0x27: w(rt, bus.ler(ea, 32)); break;
        case 0x28: bus.esc(ea, t32 & 255, 8); break;
        case 0x29: bus.esc(ea, t32 & 0xFFFF, 16); break;
        case 0x2A: { const uint32_t n = 8 * (ea & 3), v = bus.ler(ea & ~3u, 32); bus.esc(ea & ~3u, t32 >> n | (v & ~(~0u >> n)), 32); break; }
        case 0x2B: bus.esc(ea, t32, 32); break;
        case 0x2C: { const uint32_t n = 8 * (ea & 7); const uint64_t v = ler64(ea & ~7u); esc64(ea & ~7u, t >> n | (n ? v & ~(~0ull >> n) : 0)); break; }
        case 0x2D: { const uint32_t n = 56 - 8 * (ea & 7); const uint64_t v = ler64(ea & ~7u); esc64(ea & ~7u, t << n | (v & ((1ull << n) - 1))); break; }
        case 0x2E: { const uint32_t n = 24 - 8 * (ea & 3), v = bus.ler(ea & ~3u, 32); bus.esc(ea & ~3u, t32 << n | (v & ((1u << n) - 1)), 32); break; }
        case 0x2F: break;  // CACHE
        case 0x30: w32(rt, bus.ler(ea, 32)), r[LL] = 1; break;
        case 0x31: r[f32(rt, fr)] = bus.ler(ea, 32); break;
        case 0x34: w(rt, ler64(ea)), r[LL] = 1; break;
        case 0x35: por_par(f64(rt, fr), ler64(ea)); break;
        case 0x37: w(rt, ler64(ea)); break;
        case 0x38: if (r[LL]) bus.esc(ea, t32, 32); w(rt, r[LL]); break;
        case 0x39: bus.esc(ea, r[f32(rt, fr)], 32); break;
        case 0x3C: if (r[LL]) esc64(ea, t); w(rt, r[LL]); break;
        case 0x3D: esc64(ea, par(f64(rt, fr))); break;
        case 0x3F: esc64(ea, t); break;
        default: excecao(ExcRI);
    }
    if (no_slot && prox == destino && (prox & 3)) {   // JR e JALR para um endereço desalinhado: a exceção é da busca, no destino
        const bool dentro = r[C0 + C0Status] & kStEXL;
        const uint32_t alvo = prox;
        prox = endereco_errado(c, alvo, alvo, false, false);
        if (!dentro) r[C0 + C0EPC] = alvo;
    }
    c.pc = (prox & ~3u) | modo_pc(r[C0 + C0Status]);
}

bool Interpretador::iguais(const Contexto& a, const Contexto& b) const {
    for (int k = 0; k < kRegsUsados; k++)
        if (a.regs[k] != b.regs[k]) return false;
    return a.fp_modo == b.fp_modo;
}
std::string Interpretador::registradores(const Contexto& c) const {
    char t[64];
    std::snprintf(t, sizeof t, "PC=%08X", (unsigned)c.pc);
    std::string s = t;
    const auto par = [&](const char* n, int k, uint32_t alto, uint32_t baixo) {
        if (!alto && !baixo) return;
        std::snprintf(t, sizeof t, " %s%d=%08X_%08X", n, k, (unsigned)alto, (unsigned)baixo);
        s += t;
    };
    for (int k = 1; k < 32; k++) par("r", k, c.regs[k + ALTO], c.regs[k]);
    par("hi", 0, c.regs[HI + 1], c.regs[HI]), par("lo", 0, c.regs[LO + 1], c.regs[LO]);
    for (int k = 0; k < 32; k++) par("f", k, c.regs[FPR + 2 * k + 1], c.regs[FPR + 2 * k]);
    for (int k = 0; k < 32; k++) par("c0_", k, 0, c.regs[C0 + k]);
    std::snprintf(t, sizeof t, " fcr31=%X ll=%u atraso=%u", (unsigned)c.regs[FCR31], (unsigned)c.regs[LL], (unsigned)c.regs[ATRASO]);
    return s + t;
}
std::string Interpretador::desmontar(uint32_t pc, jit::Barramento& b) const {
    char t[32];
    pc &= ~3u;
    std::snprintf(t, sizeof t, ".word %02X%02X%02X%02X", (unsigned)b.espiar(pc) & 255, (unsigned)b.espiar(pc + 1) & 255, (unsigned)b.espiar(pc + 2) & 255, (unsigned)b.espiar(pc + 3) & 255);
    return t;
}

}  // namespace rhemu::vr4300
