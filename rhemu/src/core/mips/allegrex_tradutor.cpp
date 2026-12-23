#include "allegrex_tradutor.hpp"

namespace rhemu::allegrex {
using namespace rhemu::jit;

namespace {

class Montagem {
public:
    explicit Montagem(Bloco& b) : m(b) {}
    Montador m;
    // Prefixos da VFPU conhecidos na tradução (o bloco sempre começa com os padrões).
    uint32_t ps = kPfxPadrao, pt = kPfxPadrao, pd = 0;
    bool sujo() const { return ps != kPfxPadrao || pt != kPfxPadrao || pd != 0; }

    uint32_t R(uint32_t x) { return x ? m.ler((uint16_t)x) : m.k(0); }
    void W(uint32_t d, uint32_t v) { if (d) m.esc((uint16_t)d, v); }
    uint32_t V(uint32_t r) { return m.ler((uint16_t)(V0 + r)); }
    void WV(uint32_t r, uint32_t v) { m.esc((uint16_t)(V0 + r), v); }
    uint32_t mais_hilo(uint32_t lo, uint32_t hi, bool soma) {
        const uint32_t l0 = m.ler(LO), h0 = m.ler(HI), z = m.k(0);
        if (soma) {
            const uint32_t l = m.somaf(32, l0, lo, z);
            m.esc(LO, l), m.esc(HI, m.soma(m.soma(h0, hi), m.carry(l)));
        } else {
            const uint32_t l = m.subf(32, l0, lo, z);
            m.esc(LO, l), m.esc(HI, m.sub(m.sub(h0, hi), m.xouk(m.carry(l), 1)));
        }
        return 0;
    }

    // ---- VFPU
    void vetor(uint32_t* d, uint32_t reg, uint32_t n) {
        uint8_t r[4];
        regs_vetor(r, n, reg);
        for (uint32_t k = 0; k < n; k++) d[k] = V(r[k]);
    }
    void prefixo(uint32_t* v, uint32_t p, uint32_t n) {
        if (p == kPfxPadrao) return;
        uint32_t o[4];
        for (uint32_t k = 0; k < 4; k++) o[k] = k < n ? v[k] : m.k(0);
        for (uint32_t k = 0; k < n; k++) {
            const uint32_t s = p >> (2 * k) & 3, ab = p >> (8 + k) & 1, cte = p >> (12 + k) & 1, neg = p >> (16 + k) & 1;
            uint32_t x = cte ? m.k(kConstPrefixo[s + 4 * ab]) : ab ? m.fabs(o[s]) : o[s];
            v[k] = neg ? m.fneg(x) : x;
        }
    }
    uint32_t satura(uint32_t v, uint32_t modo) {
        if (modo != 1 && modo != 3) return v;
        const uint32_t mi = m.k(modo == 1 ? 0u : 0xBF800000u), um = m.k(0x3F800000u);
        return m.sel(m.fmenorig(v, mi), mi, m.sel(m.fmenor(um, v), um, v));
    }
    void destino(uint32_t reg, const uint32_t* v, uint32_t n, bool com_prefixo = true, bool sat = true) {
        uint8_t r[4];
        regs_vetor(r, n, reg);
        for (uint32_t k = 0; k < n; k++)
            if (!com_prefixo || !(pd >> (8 + k) & 1)) WV(r[k], com_prefixo && sat ? satura(v[k], pd >> (2 * k) & 3) : v[k]);
    }
    void limpar_prefixos() {
        if (sujo()) m.esc(PFXS, m.k(kPfxPadrao)), m.esc(PFXT, m.k(kPfxPadrao)), m.esc(PFXD, m.k(0)), m.esc(PFX_SUJO, m.k(0));
        ps = pt = kPfxPadrao, pd = 0;
    }
    bool vfpu_direta(uint32_t i);  // conta emitida na IR; false = usa a ajuda
};

// As contas comuns da VFPU, elemento por elemento, na mesma ordem da ajuda (allegrex_vfpu.cpp).
bool Montagem::vfpu_direta(uint32_t i) {
    const uint32_t op = op_de(i), n = tam_vetor(i), vd = i & 127, vs = i >> 8 & 127, vt = i >> 16 & 127;
    uint32_t s[4], t[4], d[4];
    auto S = [&](uint32_t nn) { vetor(s, vs, nn), prefixo(s, ps, nn); };
    auto T = [&](uint32_t nn) { vetor(t, vt, nn), prefixo(t, pt, nn); };
    const uint32_t um = 0x3F800000u;
    if (op == 0x37) {  // viim/vfim
        const uint32_t v = m.k(i >> 23 & 1 ? meio_para_float(i & 0xFFFF) : 0);
        const uint32_t x = i >> 23 & 1 ? v : m.fdeint(m.k(imm_s(i)));
        if (!(pd >> 8 & 1)) WV(vt, satura(x, pd & 3));
        return true;
    }
    if (op == 0x18) {
        const uint32_t fn = i >> 23 & 7;
        if (fn != 0 && fn != 1 && fn != 7) return false;
        S(n), T(n);
        for (uint32_t k = 0; k < n; k++) d[k] = fn == 0 ? m.fsoma(s[k], t[k]) : fn == 1 ? m.fsub(s[k], t[k]) : m.fdiv(s[k], t[k]);
        destino(vd, d, n);
        return true;
    }
    if (op == 0x19) {
        const uint32_t fn = i >> 23 & 7;
        switch (fn) {
            case 0:
                S(n), T(n);
                for (uint32_t k = 0; k < n; k++) d[k] = m.fmul(s[k], t[k]);
                destino(vd, d, n);
                return true;
            case 1: case 4:
                S(n), T(n);
                if (fn == 4 && n == 1) d[0] = t[0];
                else d[0] = m.fmul(s[0], t[0]);
                for (uint32_t k = 1; k < n; k++) d[0] = m.fsoma(d[0], fn == 4 && k == n - 1 ? t[k] : m.fmul(s[k], t[k]));
                destino(vd, d, 1);
                return true;
            case 2: {
                if ((pt & 3) && !(pt >> 12 & 1)) return false;
                S(n);
                uint32_t z = V(vt);
                if (pt >> 12 & 1) z = m.k(kConstPrefixo[(pt & 3) + 4 * (pt >> 8 & 1)]);
                else if (pt >> 8 & 1) z = m.fabs(z);
                if (pt >> 16 & 1) z = m.fneg(z);
                for (uint32_t k = 0; k < n; k++) d[k] = m.fmul(s[k], z);
                destino(vd, d, n);
                return true;
            }
            case 5:
                if (n != 3) return false;
                S(n), T(n);
                d[0] = m.fmul(s[1], t[2]), d[1] = m.fmul(s[2], t[0]), d[2] = m.fmul(s[0], t[1]);
                destino(vd, d, n);
                return true;
            default: return false;
        }
    }
    if (op == 0x34) {
        const uint32_t g = i >> 21 & 31, fn = i >> 16 & 31;
        if (g == 0) {
            switch (fn) {
                case 0: case 1: case 2: case 4: case 5: case 16: case 17: case 22: case 24: S(n); break;
                case 3: case 6: case 7: break;
                default: return false;
            }
            for (uint32_t k = 0; k < n; k++) switch (fn) {
                case 0: d[k] = s[k]; break;
                case 1: d[k] = m.fabs(s[k]); break;
                case 2: d[k] = m.fneg(s[k]); break;
                case 3: d[k] = m.k((vd & 3) == k ? um : 0); break;
                case 4: d[k] = satura(s[k], 1); break;
                case 5: d[k] = satura(s[k], 3); break;
                case 6: d[k] = m.k(0); break;
                case 7: d[k] = m.k(um); break;
                case 16: d[k] = m.fdiv(m.k(um), s[k]); break;
                case 17: d[k] = m.fdiv(m.k(um), m.fraiz(s[k])); break;
                case 22: d[k] = m.fraiz(m.fabs(s[k])); break;
                default: d[k] = m.fneg(m.fdiv(m.k(um), s[k])); break;
            }
            destino(vd, d, n);
            return true;
        }
        if (g == 2) {
            if (fn == 6 || fn == 7) {
                S(n);
                d[0] = s[0];
                for (uint32_t k = 1; k < n; k++) d[0] = m.fsoma(d[0], s[k]);
                if (fn == 7) d[0] = m.fdiv(d[0], m.fdeint(m.k(n)));
                destino(vd, d, 1);
                return true;
            }
            if (fn == 4) {
                S(n);
                for (uint32_t k = 0; k < n; k++) d[k] = m.fsub(m.k(um), s[k]);
                destino(vd, d, n);
                return true;
            }
            return false;
        }
        if (g == 3) {
            for (uint32_t k = 0; k < n; k++) d[k] = m.k(kConstVcst[fn]);
            destino(vd, d, n);
            return true;
        }
        if (g == 20) {
            S(n);
            for (uint32_t k = 0; k < n; k++) d[k] = m.fmul(m.fdeint(s[k]), m.k((127 - fn) << 23));
            destino(vd, d, n);
            return true;
        }
        return false;
    }
    if (op == 0x3C) {
        const uint32_t g = i >> 21 & 31;
        uint8_t rs[16], rt[16], rd[16];
        if (g < 4 && n > 1) {
            regs_matriz(rs, n, vs), regs_matriz(rt, n, vt), regs_matriz(rd, n, vd);
            uint32_t r[16];
            for (uint32_t a = 0; a < n; a++)
                for (uint32_t b = 0; b < n; b++) {
                    uint32_t z = m.fmul(V(rs[b * 4]), V(rt[a * 4]));
                    for (uint32_t k = 1; k < n; k++) z = m.fsoma(z, m.fmul(V(rs[b * 4 + k]), V(rt[a * 4 + k])));
                    r[a * 4 + b] = z;
                }
            for (uint32_t a = 0; a < n; a++)
                for (uint32_t b = 0; b < n; b++) WV(rd[a * 4 + b], r[a * 4 + b]);
            return true;
        }
        if (g >= 4 && g < 16) {
            const uint32_t lado = g / 4 + 1;
            const bool hom = n < lado;
            uint32_t w[4];
            regs_matriz(rs, lado, vs);
            vetor(w, vt, hom ? n : lado);
            for (uint32_t k = n; k < lado; k++) w[k] = m.k(um);
            for (uint32_t a = 0; a < lado; a++) {
                uint32_t z = m.fmul(V(rs[a * 4]), w[0]);
                for (uint32_t k = 1; k < lado; k++)
                    z = m.fsoma(z, hom && k == lado - 1 ? V(rs[a * 4 + k]) : m.fmul(V(rs[a * 4 + k]), w[k]));
                d[a] = z;
            }
            destino(vd, d, lado, false);
            return true;
        }
        if (g >= 16 && g < 20 && n > 1) {
            regs_matriz(rs, n, vs), regs_matriz(rd, n, vd);
            const uint32_t e = V(vt);
            uint32_t r[16];
            for (uint32_t a = 0; a < n; a++)
                for (uint32_t b = 0; b < n; b++) r[a * 4 + b] = m.fmul(V(rs[a * 4 + b]), e);
            for (uint32_t a = 0; a < n; a++)
                for (uint32_t b = 0; b < n; b++) WV(rd[a * 4 + b], r[a * 4 + b]);
            return true;
        }
        if (g >= 20 && g < 24 && n == 3) {
            vetor(s, vs, 3), vetor(t, vt, 3);
            d[0] = m.fsub(m.fmul(s[1], t[2]), m.fmul(s[2], t[1]));
            d[1] = m.fsub(m.fmul(s[2], t[0]), m.fmul(s[0], t[2]));
            d[2] = m.fsub(m.fmul(s[0], t[1]), m.fmul(s[1], t[0]));
            destino(vd, d, 3, false);
            return true;
        }
        if (g == 28 && n > 1) {
            if (fn_de(i) == 64) return false;
            const uint32_t fn = i >> 16 & 31;
            if (fn != 0 && fn != 3 && fn != 6 && fn != 7) return false;
            regs_matriz(rd, n, vd);
            if (fn == 0) regs_matriz(rs, n, vs);
            uint32_t r[16];
            for (uint32_t a = 0; a < n; a++)
                for (uint32_t b = 0; b < n; b++)
                    r[a * 4 + b] = fn == 0 ? V(rs[a * 4 + b]) : m.k(fn == 3 ? (a == b ? um : 0) : fn == 6 ? 0 : um);
            for (uint32_t a = 0; a < n; a++)
                for (uint32_t b = 0; b < n; b++) WV(rd[a * 4 + b], r[a * 4 + b]);
            return true;
        }
    }
    return false;
}

}  // namespace

bool Tradutor::traduzir(uint32_t pc0, const Mapa& mapa, Bloco& b) {
    b = Bloco{};
    b.pc = pc0;
    const uint32_t bits = mapa.bits_pagina, mask_pag = (1u << bits) - 1, mask_end = mapa.mascara_end();
    Montagem g(b);
    Montador& m = g.m;
    auto buscar = [&](uint32_t pc, uint32_t& inst, bool anotar) -> bool {
        const uint32_t fis = pc & mask_end, pg = fis >> bits, off = fis & mask_pag;
        const uint8_t* p = mapa.de_codigo()[pg];
        if (!p) return false;
        inst = ler_direto(p + off, 4, 0);
        if (!anotar) return true;
        for (auto& t : b.trechos)
            if (t.pagina == pg) {
                if (off < t.ini) t.ini = off;
                if (off + 4 > t.fim) t.fim = off + 4;
                return true;
            }
        b.trechos.push_back(Trecho{pg, p, off, off + 4});
        return true;
    };

    enum { SemDesvio, Fixo, Cond, Calc } desvio = SemDesvio;
    uint32_t alvo_k = 0, cond_v = 0, alvo_v = 0, pc_desvio = 0;
    bool parar = false;
    uint32_t pc = pc0;
    while (true) {
        uint32_t i = 0;
        const bool no_slot = desvio != SemDesvio;
        if (!buscar(pc, i, false)) break;
        if (!no_slot) {
            // Com prefixo pendente o bloco continua até ele ser usado.
            if (b.instrucoes >= max_instrucoes && (!g.sujo() || b.instrucoes >= max_instrucoes + 8)) break;
            if (b.insts.size() > 2500) break;
            if (eh_desvio(i)) {
                uint32_t prox = 0;
                if (!buscar(pc + 4, prox, false) || eh_desvio(prox) || op_de(prox) == 0x35 || op_de(prox) == 0x3D) {
                    if (b.instrucoes == 0) return false;  // o interpretador faz
                    break;
                }
            }
            if (op_de(i) == 0x35 || op_de(i) == 0x3D) {  // lvl/lvr/svl/svr: nº de acessos depende do endereço
                if (b.instrucoes == 0) return false;
                break;
            }
        }
        buscar(pc, i, true);
        b.instrucoes++;
        b.bytes += 4;
        m.ciclos(ciclos_de(i));
        const uint32_t op = op_de(i), rs = rs_de(i), rt = rt_de(i), rd = rd_de(i), sa = sa_de(i), fn = fn_de(i);
        auto s = [&]() { return g.R(rs); };
        auto t = [&]() { return g.R(rt); };
        auto ea = [&]() { return m.somak(g.R(rs), imm_s(i)); };
        const uint32_t rel = pc + 4 + (imm_s(i) << 2);
        auto desviar = [&](uint32_t cond, uint32_t alvo, bool provavel) {
            pc_desvio = pc, alvo_k = alvo, cond_v = cond, desvio = Cond;
            if (provavel) {  // não tomado: pula o delay slot
                m.sai_se(m.xouk(cond, 1), pc + 8);
                desvio = Fixo;
            }
        };
        auto saltar = [&](uint32_t alvo) { pc_desvio = pc, alvo_k = alvo, desvio = Fixo; };
        bool terminar = false;
        switch (op) {
            case 0x00:
                switch (fn) {
                    case 0: g.W(rd, m.shlk(t(), sa)); break;
                    case 2: g.W(rd, rs & 1 ? m.ror(t(), m.k(sa)) : m.shrk(t(), sa)); break;
                    case 3: g.W(rd, m.sark(t(), sa)); break;
                    case 4: g.W(rd, m.shl(t(), s())); break;
                    case 6: g.W(rd, sa & 1 ? m.ror(t(), s()) : m.shr(t(), s())); break;
                    case 7: g.W(rd, m.sar(t(), s())); break;
                    case 8: case 9:
                        alvo_v = s();
                        if (fn == 9) g.W(rd, m.k(pc + 8));
                        pc_desvio = pc, desvio = Calc;
                        break;
                    case 10: if (rd) g.W(rd, m.sel(t(), g.R(rd), s())); break;
                    case 11: if (rd) g.W(rd, m.sel(t(), s(), g.R(rd))); break;
                    case 12: m.ajuda(AjSyscall, m.k(i >> 6 & 0xFFFFF), m.k(pc)); terminar = true; break;
                    case 13: m.ajuda(AjBreak, m.k(i >> 6 & 0xFFFFF), m.k(pc)); terminar = true; break;
                    case 16: g.W(rd, m.ler(HI)); break;
                    case 17: m.esc(HI, s()); break;
                    case 18: g.W(rd, m.ler(LO)); break;
                    case 19: m.esc(LO, s()); break;
                    case 22: g.W(rd, m.ajuda(AjClz, s(), m.k(0))); break;
                    case 23: g.W(rd, m.ajuda(AjClz, m.nao(s()), m.k(0))); break;
                    case 24: case 25: case 28: case 29: case 46: case 47: {
                        const uint32_t x = s(), y = t();
                        const bool sinal = fn == 24 || fn == 28 || fn == 46;
                        const uint32_t lo = m.mul(x, y), hi = m.emitir(sinal ? Op::MulAltoS : Op::MulAltoU, x, y);
                        if (fn < 26) m.esc(LO, lo), m.esc(HI, hi);
                        else g.mais_hilo(lo, hi, fn < 30);
                        break;
                    }
                    case 26: m.ajuda(AjDiv, s(), t()); break;
                    case 27: m.ajuda(AjDivu, s(), t()); break;
                    case 32: case 33: g.W(rd, m.soma(s(), t())); break;
                    case 34: case 35: g.W(rd, m.sub(s(), t())); break;
                    case 36: g.W(rd, m.e(s(), t())); break;
                    case 37: g.W(rd, m.ou(s(), t())); break;
                    case 38: g.W(rd, m.xou(s(), t())); break;
                    case 39: g.W(rd, m.nao(m.ou(s(), t()))); break;
                    case 42: g.W(rd, m.menor_s(s(), t())); break;
                    case 43: g.W(rd, m.menor_u(s(), t())); break;
                    case 44: { const uint32_t x = s(), y = t(); g.W(rd, m.sel(m.menor_s(y, x), x, y)); break; }
                    case 45: { const uint32_t x = s(), y = t(); g.W(rd, m.sel(m.menor_s(x, y), x, y)); break; }
                    default: break;
                }
                break;
            case 0x01: {
                const uint32_t neg = m.shrk(s(), 31), c = rt & 1 ? m.xouk(neg, 1) : neg;
                if (rt & 0x10) g.W(31, m.k(pc + 8)), b.retorno = pc + 8;
                desviar(c, rel, rt & 2);
                break;
            }
            case 0x02: saltar(((pc + 4) & 0xF0000000u) | (i & 0x03FFFFFF) << 2); break;
            case 0x03:
                g.W(31, m.k(pc + 8));
                b.retorno = pc + 8;
                saltar(((pc + 4) & 0xF0000000u) | (i & 0x03FFFFFF) << 2);
                break;
            case 0x04: case 0x14: if (rs == rt) saltar(rel); else desviar(m.igual(s(), t()), rel, op & 0x10); break;
            case 0x05: case 0x15: desviar(m.dif(s(), t()), rel, op & 0x10); break;
            case 0x06: case 0x16: desviar(m.menor_s(s(), m.k(1)), rel, op & 0x10); break;
            case 0x07: case 0x17: desviar(m.menor_s(m.k(0), s()), rel, op & 0x10); break;
            case 0x08: case 0x09: g.W(rt, ea()); break;
            case 0x0A: g.W(rt, m.menor_s(s(), m.k(imm_s(i)))); break;
            case 0x0B: g.W(rt, m.menor_u(s(), m.k(imm_s(i)))); break;
            case 0x0C: g.W(rt, m.ek(s(), imm_u(i))); break;
            case 0x0D: g.W(rt, m.ouk(s(), imm_u(i))); break;
            case 0x0E: g.W(rt, m.xouk(s(), imm_u(i))); break;
            case 0x0F: g.W(rt, m.k(imm_u(i) << 16)); break;
            case 0x10: { const uint32_t v = m.ajuda(AjCop0, m.k(i), rs == 0 ? m.k(0) : t()); if (rs == 0) g.W(rt, v); break; }
            case 0x11: {
                auto fs = [&]() { return m.ler((uint16_t)(F0 + rd)); };
                auto ft = [&]() { return m.ler((uint16_t)(F0 + rt)); };
                auto fd = [&](uint32_t v) { m.esc((uint16_t)(F0 + sa), v); };
                if (rs == 0) g.W(rt, fs());
                else if (rs == 2) g.W(rt, rd == 31 ? m.ou(m.ler(FCR31), m.shlk(m.ler(FCOND), 23)) : m.k(rd == 0 ? 0x3351 : 0));
                else if (rs == 4) m.esc((uint16_t)(F0 + rd), t());
                else if (rs == 6) {
                    if (rd == 31) {
                        const uint32_t v = t();
                        m.esc(FCR31, m.ek(v, 0x0103FFFF));
                        m.esc(FCOND, m.ek(m.shrk(v, 23), 1));
                        m.fmodo(m.ou(m.ek(v, 3), m.ek(m.shrk(v, 22), 4)));
                    }
                } else if (rs == 8) desviar(rt & 1 ? m.ler(FCOND) : m.xouk(m.ler(FCOND), 1), rel, rt & 2);
                else if (rs == 16) {
                    if (fn >= 48) {
                        const uint32_t x = fs(), y = ft();
                        uint32_t r = m.k(0);
                        if (fn & 1) r = m.xouk(m.e(m.figual(x, x), m.figual(y, y)), 1);
                        if ((fn & 6) == 6) r = m.ou(r, m.fmenorig(x, y));
                        else if (fn & 2) r = m.ou(r, m.figual(x, y));
                        else if (fn & 4) r = m.ou(r, m.fmenor(x, y));
                        m.esc(FCOND, r);
                    } else switch (fn) {
                        case 0: fd(m.fsoma(fs(), ft())); break;
                        case 1: fd(m.fsub(fs(), ft())); break;
                        case 2: fd(m.fmul(fs(), ft())); break;
                        case 3: fd(m.fdiv(fs(), ft())); break;
                        case 4: fd(m.fraiz(fs())); break;
                        case 5: fd(m.fabs(fs())); break;
                        case 6: fd(fs()); break;
                        case 7: fd(m.fneg(fs())); break;
                        case 12: case 13: case 14: case 15: case 36: {
                            const uint32_t x = fs();
                            fd(m.sel(m.figual(x, x), m.fparaint(x, fn == 36 ? 4 : (uint16_t)(fn - 12)), m.k(0x7FFFFFFF)));
                            break;
                        }
                        default: break;
                    }
                } else if (rs == 20 && fn == 32) fd(m.fdeint(fs()));
                break;
            }
            case 0x12: {
                const uint32_t im = i & 0xFF;
                if (rs == 3) g.W(rt, im < 128 ? g.V(im) : im < 144 ? m.ler((uint16_t)(VCTRL + im - 128)) : m.k(0));
                else if (rs == 7) {
                    if (im < 128) g.WV(im, t());
                    else if (im >= 131 && im < 144) m.esc((uint16_t)(VCTRL + im - 128), t());
                    else if (im < 131) {  // prefixo por mtvc: só se sabe rodando; o interpretador segue depois do bloco
                        m.esc((uint16_t)(VCTRL + im - 128), m.ek(t(), 0xFFFFF));
                        const uint32_t suj = m.ou(m.dif(m.ler(PFXS), m.k(kPfxPadrao)), m.ou(m.dif(m.ler(PFXT), m.k(kPfxPadrao)), m.dif(m.ler(PFXD), m.k(0))));
                        m.esc(PFX_SUJO, suj);
                        parar = terminar = true;
                    }
                } else if (rs == 8) {
                    const uint32_t v = m.ek(m.shrk(m.ler(VCC), i >> 18 & 7), 1);
                    desviar(rt & 1 ? v : m.xouk(v, 1), rel, rt & 2);
                }
                break;
            }
            case 0x1F:
                if (fn == 0) {
                    const uint32_t n = rd + 1;
                    g.W(rt, m.ek(m.shrk(s(), sa), n >= 32 ? 0xFFFFFFFFu : (1u << n) - 1));
                } else if (fn == 4) {
                    const int32_t n = (int32_t)rd - (int32_t)sa + 1;
                    if (n > 0) {
                        const uint32_t k = n >= 32 ? 0xFFFFFFFFu : (1u << n) - 1;
                        g.W(rt, m.ou(m.ek(t(), ~(k << sa)), m.shlk(m.ek(s(), k), sa)));
                    }
                } else if (fn == 0x20) {
                    const uint32_t v = t();
                    auto wsbh = [&](uint32_t x) { return m.ou(m.shlk(m.ek(x, 0x00FF00FF), 8), m.ek(m.shrk(x, 8), 0x00FF00FF)); };
                    if (sa == 2) g.W(rd, wsbh(v));
                    else if (sa == 3) g.W(rd, m.ror(wsbh(v), m.k(16)));
                    else if (sa == 16) g.W(rd, m.ext8(v));
                    else if (sa == 20) g.W(rd, m.ajuda(AjBitrev, v, m.k(0)));
                    else if (sa == 24) g.W(rd, m.ext16(v));
                }
                break;
            case 0x20: g.W(rt, m.ext8(m.ler8(ea()))); break;
            case 0x21: g.W(rt, m.ext16(m.ler16(ea()))); break;
            case 0x23: g.W(rt, m.ler32(ea())); break;
            case 0x24: g.W(rt, m.ler8(ea())); break;
            case 0x25: g.W(rt, m.ler16(ea())); break;
            case 0x22: case 0x26: {
                const uint32_t e = ea(), sh = m.shlk(m.ek(e, 3), 3), w = m.ler32(m.ek(e, ~3u)), v = t();
                if (op == 0x22) g.W(rt, m.ou(m.e(v, m.shr(m.k(0x00FFFFFF), sh)), m.shl(w, m.sub(m.k(24), sh))));
                else g.W(rt, m.ou(m.e(v, m.shl(m.k(0xFFFFFF00), m.sub(m.k(24), sh))), m.shr(w, sh)));
                break;
            }
            case 0x28: m.esc8(ea(), t()); break;
            case 0x29: m.esc16(ea(), t()); break;
            case 0x2B: m.esc32(ea(), t()); break;
            case 0x2A: case 0x2E: {
                const uint32_t e = ea(), sh = m.shlk(m.ek(e, 3), 3), al = m.ek(e, ~3u), w = m.ler32(al), v = t();
                if (op == 0x2A) m.esc32(al, m.ou(m.e(w, m.shl(m.k(0xFFFFFF00), sh)), m.shr(v, m.sub(m.k(24), sh))));
                else m.esc32(al, m.ou(m.e(w, m.shr(m.k(0x00FFFFFF), m.sub(m.k(24), sh))), m.shl(v, sh)));
                break;
            }
            case 0x30: g.W(rt, m.ler32(ea())); m.esc(LLBIT, m.k(1)); break;
            case 0x38: {  // sc: só grava com a reserva; o caso raro (sem reserva) fica com o interpretador
                if (no_slot) { m.esc32(ea(), t()); g.W(rt, m.k(1)); break; }
                b.instrucoes--, b.bytes -= 4;
                b.insts.pop_back();
                if (b.instrucoes == 0) return false;
                m.sai_k(pc);
                return true;
            }
            case 0x31: m.esc((uint16_t)(F0 + rt), m.ler32(ea())); break;
            case 0x39: m.esc32(ea(), m.ler((uint16_t)(F0 + rt))); break;
            case 0x32: g.WV(rt | (i & 3) << 5, m.ler32(m.somak(s(), imm_s(i) & ~3u))); break;
            case 0x3A: m.esc32(m.somak(s(), imm_s(i) & ~3u), g.V(rt | (i & 3) << 5)); break;
            case 0x36: case 0x3E: {
                uint8_t v[4];
                regs_vetor(v, 4, rt | (i & 1) << 5);
                const uint32_t e = m.somak(s(), imm_s(i) & ~3u);
                for (uint32_t k = 0; k < 4; k++) {
                    const uint32_t end = k ? m.somak(e, 4 * k) : e;
                    if (op == 0x36) g.WV(v[k], m.ler32(end));
                    else m.esc32(end, g.V(v[k]));
                }
                break;
            }
            case 0x37:
                if ((i >> 24 & 3) < 3) {
                    const uint32_t q = i >> 24 & 3, v = i & 0xFFFFF;
                    (q == 0 ? g.ps : q == 1 ? g.pt : g.pd) = v;
                    m.esc((uint16_t)(PFXS + q), m.k(v));
                    m.esc(PFX_SUJO, m.k(g.sujo()));
                    break;
                }
                [[fallthrough]];
            case 0x18: case 0x19: case 0x1B: case 0x34: case 0x3C:
                if (!g.vfpu_direta(i)) {
                    m.ajuda(AjVfpu, m.k(i), m.k(0));  // a ajuda lê e limpa os prefixos do contexto
                    g.ps = g.pt = kPfxPadrao, g.pd = 0;
                } else {
                    g.limpar_prefixos();
                }
                break;
            default: break;
        }
        pc += 4;
        if (!no_slot && !terminar && desvio == SemDesvio) m.fim_instrucao(pc);
        if (no_slot || terminar) {
            if (g.sujo() || parar) m.ajuda(AjParar, m.k(0), m.k(0));
            if (!no_slot) { m.sai_k(pc); return true; }
            if (desvio == Calc) m.sai(alvo_v);
            else if (desvio == Fixo) m.sai_k(alvo_k);
            else m.sai_se(cond_v, alvo_k), m.sai_k(pc_desvio + 8);
            return true;
        }
    }
    if (b.instrucoes == 0) return false;
    if (g.sujo()) m.ajuda(AjParar, m.k(0), m.k(0));
    m.sai_k(pc);
    return true;
}

}  // namespace rhemu::allegrex
