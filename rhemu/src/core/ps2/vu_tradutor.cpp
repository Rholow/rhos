// RH-Emu — microcódigo das VUs e COP2 do EE para a IR (S6).
#include <algorithm>

#include "../mips/ee.hpp"
#include "vu.hpp"

namespace rhemu::vu {
using namespace rhemu::jit;

namespace {
uint16_t lanes(uint32_t dest) { return (uint16_t)((dest >> 3 & 1) | (dest >> 1 & 2) | (dest << 1 & 4) | (dest << 3 & 8)); }

// As contas, comuns ao microcódigo e ao COP2.
struct Contas {
    Montador& m;
    bool prender = true;
    uint32_t vf(uint32_t k) { return m.vler((uint16_t)(VF + 4 * k)); }
    uint32_t pf(uint32_t v) { return prender ? m.v1(Op::VFPrende, 32, v) : v; }
    uint32_t vf_p(uint32_t k) { return k && prender ? pf(vf(k)) : vf(k); }
    uint32_t vi(uint32_t k) { return k & 15 ? m.ler((uint16_t)(VI + (k & 15))) : m.k(0); }
    void wi(uint32_t k, uint32_t v) { if (k & 15) m.esc((uint16_t)(VI + (k & 15)), v); }
    void wi16(uint32_t k, uint32_t v) { if (k & 15) wi(k, m.ek(v, 0xFFFF)); }
    uint32_t esc1(uint32_t reg, uint32_t c) { return m.ler((uint16_t)(VF + 4 * reg + c)); }
    // Guarda v em r (número do registrador; 36 = ACC) nos componentes de dest.
    void guardar(uint32_t r, uint32_t dest, uint32_t v) {
        if (!r || !dest) return;
        const uint16_t reg = (uint16_t)(VF + 4 * r);
        m.vesc(reg, dest == 15 ? v : m.mescla(m.vler(reg), v, lanes(dest)));
    }
    // Valor da conta de cima; `q` = valor de Q agora (escalar). `mac` recebe as marcas, se pedidas.
    uint32_t cima(const Sup& s, uint32_t q) {
        const auto perm = [&](uint32_t v, uint16_t p) { return m.v1(Op::VPerm, 32, v, p); };
        const bool inteiro = s.op == S::Itof || s.op == S::Abs;
        const bool cru = inteiro || s.op == S::Max || s.op == S::Mini;
        const uint32_t a = cru ? vf(s.fs) : vf_p(s.fs);
        uint32_t b = 0;
        if (s.op == S::OpMula || s.op == S::OpMsub) {
            const uint32_t t = vf_p(s.ft), p = m.v2(Op::VFMul, 32, perm(a, 0xC9), perm(t, 0xD2));
            return s.op == S::OpMula ? p : m.v2(Op::VFSub, 32, m.vler(ACC), p);
        }
        switch (s.op) {
            case S::Abs: return m.v2(Op::VE, 32, a, m.splat(m.k(0x7FFFFFFF)));
            case S::Itof: { const uint32_t v = m.v1(Op::VFDeInt, 32, a); return s.k ? m.v2(Op::VFMul, 32, v, m.splat(m.k((127u - s.k) << 23))) : v; }
            case S::Ftoi: return m.v1(Op::VFParaInt, 32, s.k ? m.v2(Op::VFMul, 32, a, m.splat(m.k((127u + s.k) << 23))) : a);
            default: break;
        }
        if (s.origem == 0) b = cru ? vf(s.ft) : vf_p(s.ft);
        else if (s.origem == 1) b = perm(cru ? vf(s.ft) : vf_p(s.ft), (uint16_t)(s.k * 0x55));
        else { const uint32_t x = s.origem == 2 ? q : m.ler(I); b = m.splat(cru || !prender ? x : m.fprende(x)); }
        switch (s.op) {
            case S::Soma: case S::Sub: {
                uint32_t v = m.v2(s.op == S::Soma ? Op::VFSoma : Op::VFSub, 32, a, b);
                if (soma_curta(s)) for (uint32_t k = 0; k < 4; k++) if (s.dest >> (3 - k) & 1) v = m.mescla(v, m.splat(curta(s, k)), (uint16_t)(1u << k));
                return v;
            }
            case S::Mul: return m.v2(Op::VFMul, 32, a, b);
            case S::Madd: return m.v2(Op::VFSoma, 32, m.vler(ACC), m.v2(Op::VFMul, 32, a, b));
            case S::Msub: return m.v2(Op::VFSub, 32, m.vler(ACC), m.v2(Op::VFMul, 32, a, b));
            case S::Max: return m.v2(Op::VFMax, 32, a, b);
            default: return m.v2(Op::VFMin, 32, a, b);
        }
    }
    // Um componente do ADDi ou do SUBi, com os bits que o somador joga fora (soma_curta).
    uint32_t curta(const Sup& s, uint32_t k) {
        const auto pr = [&](uint32_t v) { return prender ? m.fprende(v) : v; };
        const uint32_t a = pr(esc1(s.fs, k)), b = pr(m.ler(I));
        const uint32_t d = m.sub(m.ek(m.shrk(a, 23), 255), m.ek(m.shrk(b, 23), 255)), neg = m.menor_s(d, m.k(0));
        const uint32_t n = m.sel(neg, m.sub(m.k(0), d), d);          // quanto o menor fica abaixo
        const uint32_t masc = m.sel(m.menor_u(n, m.k(25)), m.shl(m.k(~0u), m.ek(m.somak(n, ~0u), 31)), m.k(0x80000000u));
        const uint32_t todos = m.sel(m.igualk(n, 0), m.k(~0u), masc);
        const uint32_t x = m.e(a, m.sel(neg, todos, m.k(~0u))), y = m.e(b, m.sel(neg, m.k(~0u), todos));
        return s.op == S::Soma ? m.fsoma(x, y) : m.fsub(x, y);
    }
    uint32_t marcas(uint32_t v, uint32_t dest) {
        const uint32_t x = m.ou(m.shlk(m.emitir(Op::VMascS, v), 4), m.emitir(Op::VMascZ, v));
        return dest == 15 ? x : m.ek(x, dest * 0x11);
    }
    uint32_t status(uint32_t antes, uint32_t mac) {
        const uint32_t s = m.ou(m.dif(m.ek(mac, 0xF), m.k(0)), m.shlk(m.dif(m.ek(mac, 0xF0), m.k(0)), 1));
        return m.ou(m.ek(antes, 0xFC0), m.ou(s, m.shlk(s, 6)));
    }
    uint32_t clip(const Sup& s, uint32_t antes) {
        const uint32_t a = vf(s.fs), w = m.splat(m.ek(esc1(s.ft, 3), 0x7FFFFFFF));
        const uint32_t p = m.emitir(Op::VMascS, m.v2(Op::VMaiorS, 32, a, w));
        const uint32_t n = m.emitir(Op::VMascS, m.v2(Op::VMaiorS, 32, m.v2(Op::VXou, 32, a, m.splat(m.k(0x80000000u))), w));
        // x, y, z estão nos bits 3, 2, 1: vão para 0, 2, 4 (e 1, 3, 5 os negativos).
        const auto abrir = [&](uint32_t v) { return m.ou(m.ou(m.shrk(v, 3), m.ek(v, 4)), m.shlk(m.ek(v, 2), 3)); };
        return m.ek(m.ou(m.shlk(antes, 6), m.ou(abrir(p), m.shlk(abrir(n), 1))), 0xFFFFFF);
    }
    void divisao(const Inf& f, uint32_t& q, uint32_t& di) {
        const auto zero = [&](uint32_t v) { return m.igualk(m.ek(v, 0x7F800000u), 0); };
        const auto perto = [&](auto g) { m.fmodo(m.k(ee::kModoFpPerto)); const uint32_t v = m.fprende(g()); m.fmodo(m.k(ee::kModoFp)); return v; };
        const uint32_t b = esc1(f.it, f.ftf), zb = zero(b), neg = m.sel(zb, m.k(0), m.shlk(m.shrk(b, 31), 4));
        if (f.op == L::Sqrt) {
            const uint32_t x = m.fprende(m.fabs(b));
            q = perto([&] { return m.fraiz(x); }), di = neg;
            return;
        }
        const uint32_t a = esc1(f.is, f.fsf), pa = m.fprende(a);
        const bool raiz = f.op == L::Rsqrt;
        const uint32_t pb = m.fprende(raiz ? m.fabs(b) : b);
        const uint32_t v = perto([&] { return m.fdiv(pa, raiz ? m.fprende(m.fraiz(pb)) : pb); });
        q = m.sel(zb, m.ouk(m.ek(m.xou(a, b), 0x80000000u), ee::kFMax), v);
        di = m.sel(zb, m.sel(zero(a), m.k(0x10), m.k(0x20)), raiz ? neg : m.k(0));
    }
    // De baixo, só registradores. `fd` = registrador que a de cima escreve no mesmo par (ela ganha).
    bool simples(const Inf& f, uint32_t fd) {
        const auto wv = [&](uint32_t v) { if (f.it != fd) guardar(f.it, f.dest, v); };
        switch (f.op) {
            case L::Nop: case L::Waitq: case L::Waitp: case L::Ruim: return true;
            case L::Iaddiu: wi16(f.it, f.is & 15 ? m.somak(vi(f.is), (uint32_t)f.imm) : m.k((uint32_t)f.imm)); return true;
            case L::Iadd: wi16(f.id, m.soma(vi(f.is), vi(f.it))); return true;
            case L::Isub: wi16(f.id, m.sub(vi(f.is), vi(f.it))); return true;
            case L::Iand: wi(f.id, m.e(vi(f.is), vi(f.it))); return true;
            case L::Ior: wi(f.id, m.ou(vi(f.is), vi(f.it))); return true;
            case L::Move: if (f.it) wv(vf(f.is)); return true;
            case L::Mr32: if (f.it) wv(m.v1(Op::VPerm, 32, vf(f.is), 0x39)); return true;
            case L::Mtir: wi16(f.it, esc1(f.is, f.fsf)); return true;
            case L::Mfir: if (f.it) wv(m.splat(m.ext16(vi(f.is)))); return true;
            case L::Rnext: {
                const uint32_t r = m.ler(R), x = m.ek(m.xou(m.shrk(r, 4), m.shrk(r, 22)), 1);
                m.esc(R, m.ouk(m.ek(m.ou(m.shlk(r, 1), x), 0x7FFFFF), kUm));
                [[fallthrough]];
            }
            case L::Rget: if (f.it) wv(m.splat(m.ler(R))); return true;
            case L::Rinit: m.esc(R, m.ouk(m.ek(esc1(f.is, f.fsf), 0x7FFFFF), kUm)); return true;
            case L::Rxor: m.esc(R, m.ouk(m.ek(m.xou(m.ler(R), esc1(f.is, f.fsf)), 0x7FFFFF), kUm)); return true;
            case L::Xtop: wi16(f.it, m.ler(TOP)); return true;
            case L::Xitop: wi16(f.it, m.ler(ITOP)); return true;
            default: return false;
        }
    }
};
}  // namespace

bool Tradutor::traduzir(uint32_t pc0, const Mapa& mapa, Bloco& bl) {
    bl = Bloco{};
    bl.pc = pc0;
    Montador m(bl);
    Contas g{m, prender};
    const uint32_t bits = pc0 & 7, bp = mapa.bits_pagina, mask_pag = (1u << bp) - 1;
    const auto buscar = [&](uint32_t pc, uint32_t& baixo, uint32_t& cima) {
        const uint32_t pg = pc >> bp, off = pc & mask_pag;
        const uint8_t* p = mapa.de_codigo()[pg];
        baixo = ler_direto(p + off, 4, false), cima = ler_direto(p + off + 4, 4, false);
        for (auto& t : bl.trechos)
            if (t.pagina == pg) { t.ini = std::min(t.ini, off), t.fim = std::max(t.fim, off + 8); return; }
        bl.trechos.push_back(Trecho{pg, p, off, off + 8});
    };
    Tempo<uint32_t> t;
    const bool usa[3] = {(bits & kPcMac) != 0, (bits & kPcStatus) != 0, (bits & kPcClip) != 0};
    Tempo<uint32_t>::Fila* const filas[3] = {&t.mac, &t.status, &t.clip};
    static const uint16_t base[3] = {MAC, STATUS, CLIP};
    for (int k = 0; k < 3; k++)
        for (int j = 0; j < 4; j++) filas[k]->f.push_back({j, usa[k] ? m.ler((uint16_t)(base[k] + j)) : 0});
    t.q_quando = (int)(pc0 >> kPcQ & 15), t.p_quando = (int)(pc0 >> kPcP & 63);
    t.ler_espera(pc0);
    t.q = m.ler(Q), t.di = m.ler(DI), t.p = m.ler(P);
    if (t.q_quando) t.q_novo = m.ler(Q_NOVO), t.di_novo = m.ler(DI_NOVO);
    if (t.p_quando) t.p_novo = m.ler(P_NOVO);
    uint32_t q0 = t.q, di0 = t.di, p0 = t.p;

    // VI escrito pelo par anterior: o número (-1 = o do bloco anterior, só se sabe rodando) e o valor de antes.
    int vi_reg = -1;
    uint32_t vi_antes = 0;
    enum { Sem, Fixo, Cond, Calc } desvio = Sem;
    uint32_t alvo_k = 0, seguinte = 0, cond = 0, alvo_v = 0;
    int desvio_em = -1, fim_em = -1;
    uint32_t pc = pc0 & mp_;
    while (true) {
        uint32_t baixo, cima;
        buscar(pc, baixo, cima);
        bl.instrucoes++, bl.bytes += 8;
        const Sup s = decod_sup(cima);
        const Inf f = cima >> 31 ? Inf{} : decod_inf(baixo);
        const Uso u = uso_do_par(s, f);
        m.ciclos((uint32_t)t.sair(u, f));
        const int agora = t.t;
        int novo_vi = 0;
        uint32_t novo_antes = 0;
        if (u.esc_vi && f.op != L::Ilw && f.op != L::Ilwr) novo_vi = 31 - __builtin_clz(u.esc_vi), novo_antes = g.vi((uint32_t)novo_vi);

        const bool conta = s.op != S::Nop && s.op != S::Ruim && s.op != S::Clip;
        const uint32_t destino = s.acc ? (uint32_t)(ACC - VF) / 4 : s.fd;
        uint32_t x = 0, marca = 0, cl = 0;
        if (conta && (destino || eh_fmac(s.op))) {
            x = g.cima(s, t.q);
            if (eh_fmac(s.op) && (usa[0] || usa[1])) marca = g.marcas(x, s.dest);
        }
        if (s.op == S::Clip && usa[2]) cl = g.clip(s, t.clip.ultimo());

        const uint32_t fd_cima = conta && !s.acc ? s.fd : 0;
        const auto wv = [&](uint32_t k, uint32_t v) { if (k != fd_cima) g.guardar(k, f.dest, v); t.escreveu_vf(k, f.dest); };
        const auto end = [&](uint32_t qw) { return m.ouk(m.ek(m.shlk(qw, 4), md_), kDados); };
        const auto end_imm = [&](uint32_t k) { return end(k & 15 ? (f.imm ? m.somak(g.vi(k), (uint32_t)f.imm) : g.vi(k)) : m.k((uint32_t)f.imm)); };
        const auto esc4 = [&](uint32_t e) {
            const uint32_t v = g.vf(f.is);
            m.vmem_esc(e, f.dest == 15 ? v : m.mescla(m.vmem(e), v, lanes(f.dest)));
        };
        const auto vb = [&](uint32_t k) {  // VI visto por um desvio
            k &= 15;
            if (!k) return m.k(0);
            if (vi_reg == (int)k) return vi_antes;
            if (vi_reg >= 0) return g.vi(k);
            return m.sel(m.igualk(m.ler(VI_REG), k), m.ler(VI_ANTES), g.vi(k));
        };
        const auto ir = [&](auto tipo) { if (desvio == Sem) desvio = tipo, desvio_em = 1, alvo_k = (pc + 8 + 8 * (uint32_t)f.imm) & mp_, seguinte = (pc + 16) & mp_; };
        const auto condicional = [&](uint32_t c) { if (desvio == Sem) cond = c, ir(Cond); };
        const auto sb = [&](uint32_t k) { return m.ext16(vb(k)); };
        const auto clip_v = [&] { return t.clip.visto(agora); };
        const auto mac_v = [&] { return t.mac.visto(agora); };
        const auto st_v = [&] { return m.ou(t.status.visto(agora), m.ou(t.di, m.shlk(t.di, 6))); };
        const uint32_t im = (uint32_t)f.imm;
        switch (f.op) {
            case L::Lq: { const uint32_t v = m.vmem(end_imm(f.is)); wv(f.it, v); break; }
            case L::Lqi: { const uint32_t a = g.vi(f.is), v = m.vmem(end(a)); wv(f.it, v), g.wi16(f.is, m.somak(a, 1)); break; }
            case L::Lqd: { const uint32_t a = m.somak(g.vi(f.is), ~0u); g.wi16(f.is, a); const uint32_t v = m.vmem(end(f.is & 15 ? a : m.k(0))); wv(f.it, v); break; }
            case L::Sq: esc4(end_imm(f.it)); break;
            case L::Sqi: { const uint32_t a = g.vi(f.it); esc4(end(a)), g.wi16(f.it, m.somak(a, 1)); break; }
            case L::Sqd: { const uint32_t a = m.somak(g.vi(f.it), ~0u); g.wi16(f.it, a), esc4(end(f.it & 15 ? a : m.k(0))); break; }
            case L::Ilw: case L::Ilwr: {
                const uint32_t e = f.op == L::Ilw ? end_imm(f.is) : end(g.vi(f.is));
                for (int k = 3; k >= 0; k--) if (f.dest >> (3 - k) & 1) { g.wi16(f.it, m.ler32(m.somak(e, 4 * (uint32_t)k))); break; }
                t.vi[f.it & 15] = agora + 4;
                break;
            }
            case L::Isw: case L::Iswr: {
                const uint32_t e = f.op == L::Isw ? end_imm(f.is) : end(g.vi(f.is));
                for (uint32_t k = 0; k < 4; k++) if (f.dest >> (3 - k) & 1) m.esc32(m.somak(e, 4 * k), g.vi(f.it));
                break;
            }
            case L::Fceq: g.wi(1, m.igualk(clip_v(), im)); break;
            case L::Fcand: g.wi(1, m.dif(m.ek(clip_v(), im), m.k(0))); break;
            case L::Fcor: g.wi(1, m.igualk(m.ouk(clip_v(), im), 0xFFFFFF)); break;
            case L::Fcget: g.wi(f.it, m.ek(clip_v(), 0xFFF)); break;
            case L::Fseq: g.wi(f.it, m.igualk(st_v(), im)); break;
            case L::Fsand: g.wi(f.it, m.ek(st_v(), im)); break;
            case L::Fsor: g.wi(f.it, m.ouk(st_v(), im)); break;
            case L::Fcset: case L::Fsset: break;
            case L::Fmeq: g.wi(f.it, m.igual(mac_v(), g.vi(f.is))); break;
            case L::Fmand: g.wi(f.it, m.e(mac_v(), g.vi(f.is))); break;
            case L::Fmor: g.wi(f.it, m.ou(mac_v(), g.vi(f.is))); break;
            case L::Bal: g.wi(f.it, m.k((pc + 16) >> 3)); [[fallthrough]];
            case L::B: ir(Fixo); break;
            case L::Jr: case L::Jalr: {
                const uint32_t a = m.shlk(g.vi(f.is), 3);
                if (f.op == L::Jalr) g.wi(f.it, m.k((pc + 16) >> 3));
                if (desvio == Sem) alvo_v = a, ir(Calc);
                break;
            }
            case L::Ibeq: condicional(m.igual(vb(f.is), vb(f.it))); break;
            case L::Ibne: condicional(m.dif(vb(f.is), vb(f.it))); break;
            case L::Ibltz: condicional(m.menor_s(sb(f.is), m.k(0))); break;
            case L::Ibgtz: condicional(m.menor_s(m.k(0), sb(f.is))); break;
            case L::Iblez: condicional(m.xouk(m.menor_s(m.k(0), sb(f.is)), 1)); break;
            case L::Ibgez: condicional(m.xouk(m.menor_s(sb(f.is), m.k(0)), 1)); break;
            case L::Div: case L::Sqrt: case L::Rsqrt:
                g.divisao(f, t.q_novo, t.di_novo);
                t.q_quando = agora + (f.op == L::Rsqrt ? 13 : 7);
                break;
            case L::Mfp: if (f.it) wv(f.it, m.splat(t.p)); break;
            case L::Move: case L::Mr32: case L::Mfir: case L::Rget: case L::Rnext:
                g.simples(f, fd_cima ? fd_cima : 32);
                t.escreveu_vf(f.it, f.dest);
                break;
            case L::Xgkick: break;
            default:
                if (const int lat = latencia_efu(f.op)) t.p_novo = m.ajuda(AjEfu, m.k((uint32_t)f.op | (uint32_t)f.is << 8 | (uint32_t)f.fsf << 16), m.k(0)), t.p_quando = agora + lat;
                else g.simples(f, 32);
        }

        if (conta && destino) {
            g.guardar(destino, s.dest, x);
            if (!s.acc) t.escreveu_vf(destino, s.dest);
        }
        if (eh_fmac(s.op)) {
            if (usa[0]) t.mac.por(agora + 4, marca);
            if (usa[1]) t.status.por(agora + 4, g.status(t.status.ultimo(), marca));
        }
        if (s.op == S::Clip && usa[2]) t.clip.por(agora + 4, cl);
        if (f.op == L::Fcset && usa[2]) t.clip.por(agora + 4, m.k(im));
        if (f.op == L::Fsset && usa[1]) t.status.por(agora + 4, m.ou(m.ek(t.status.ultimo(), 0x3F), m.k(im & 0xFC0)));
        if (cima >> 31) m.esc(I, m.k(baixo));
        if (f.op == L::Xgkick) m.esc32(m.k(kChip), m.ek(g.vi(f.is), 0x3FF));
        vi_reg = novo_vi, vi_antes = novo_antes;

        // Fim do bloco?
        const bool desviou = desvio_em == 0, acabou = fim_em == 0 || (desviou && (cima >> 30 & 1));
        fim_em = (cima >> 30 & 1) && fim_em < 0 ? 0 : -1;
        desvio_em = desvio_em == 1 ? 0 : -1;
        pc = (pc + 8) & mp_;
        if (acabou || desviou || (desvio_em < 0 && fim_em < 0 && t.pares >= kMaxPares)) {
            for (int k = 0; k < 3; k++)
                for (int j = 0; j < 4 && usa[k]; j++) m.esc((uint16_t)(base[k] + j), acabou ? filas[k]->ultimo() : filas[k]->visto(agora + 1 + j));
            int fq = t.falta(t.q_quando), fp = t.falta(t.p_quando);
            if (t.q_quando && (!fq || acabou)) t.q = t.q_novo, t.di = t.di_novo, fq = 0;
            if (t.p_quando && (!fp || acabou)) t.p = t.p_novo, fp = 0;
            if (t.q != q0) m.esc(Q, t.q);
            if (t.di != di0) m.esc(DI, t.di);
            if (t.p != p0) m.esc(P, t.p);
            if (t.q_novo) m.esc(Q_NOVO, t.q_novo), m.esc(DI_NOVO, t.di_novo);
            if (t.p_novo) m.esc(P_NOVO, t.p_novo);
            m.esc(VI_REG, m.k(acabou ? 0 : (uint32_t)vi_reg));
            m.esc(VI_ANTES, acabou || !vi_reg ? m.k(0) : vi_antes);
            if (acabou) m.ajuda(AjFim, m.k(0), m.k(0));
            const uint32_t resto = bits | (uint32_t)fq << kPcQ | (uint32_t)fp << kPcP;
            const auto la = [&](uint32_t x) {     // o destino, com a espera pelos VF deste bloco
                return x | resto | (!fq && !fp ? 0 : t.espera_vf([&](int i) {
                    uint32_t b0, c0;
                    buscar((x + 8 * (uint32_t)i) & mp_, b0, c0);
                    return uso_do_par(decod_sup(c0), c0 >> 31 ? Inf{} : decod_inf(b0));
                }));
            };
            if (!desviou) m.sai_k(la(pc));
            else if (desvio == Fixo) m.sai_k(la(alvo_k));
            else if (desvio == Cond) { const uint32_t sim = la(alvo_k), nao = la(seguinte); m.sai_se(cond, sim), m.sai_k(nao); }
            else m.sai(m.ouk(m.ek(alvo_v, mp_), resto));
            return true;
        }
    }
}

// ---------------------------------------------------------------- COP2 do EE
bool macro_fecha(uint32_t i) {
    const uint32_t rs = i >> 21 & 31, rd = i >> 11 & 31;
    if (rs == 6) return rd == 28 || rd == 31;
    return rs >= 16 && ((i & 63) == 0x38 || (i & 63) == 0x39);
}
void macro_traduzir(Montador& m, uint32_t i) {
    Contas g{m, true};
    const uint32_t rs = i >> 21 & 31, rt = i >> 16 & 31, rd = i >> 11 & 31;
    const auto gancho = [&](uint32_t v) { m.ajuda(kGanchoEe, m.k(i), v); };
    switch (rs) {
        case 1: if (rt) m.vesc((uint16_t)(4 * rt), g.vf(rd)); return;
        case 5: if (rd) m.vesc((uint16_t)(VF + 4 * rd), rt ? m.vler((uint16_t)(4 * rt)) : m.splat(m.k(0))); return;
        case 2: {
            if (!rt) return;
            uint32_t v = 0;
            if (rd < 16) v = g.vi(rd);
            else switch (rd) {
                case 16: { const uint32_t d = m.ler(DI); v = m.ou(m.ler(STATUS + 3), m.ou(d, m.shlk(d, 6))); break; }
                case 17: v = m.ler(MAC + 3); break;
                case 18: v = m.ler(CLIP + 3); break;
                case 20: v = m.ek(m.ler(R), 0x7FFFFF); break;
                case 21: v = m.ler(I); break;
                case 22: v = m.ler(Q); break;
                case 26: v = m.ler(TPC); break;
                case 27: v = m.ler(CMSAR0); break;
                case 28: v = m.ler(FBRST); break;
                case 29: v = m.ler(VPU_STAT); break;
                default: v = m.k(reservado(rd));
            }
            m.esc((uint16_t)(4 * rt), v), m.esc((uint16_t)(4 * rt + 1), m.sark(v, 31));
            return;
        }
        case 6: {
            const uint32_t v = rt ? m.ler((uint16_t)(4 * rt)) : m.k(0);
            if (!rd) return;
            if (rd < 16) { g.wi16(rd, v); return; }
            switch (rd) {
                case 16: m.esc(STATUS + 3, m.ou(m.ek(m.ler(STATUS + 3), 0x3F), m.ek(v, 0xFC0))); return;
                case 18: m.esc(CLIP + 3, m.ek(v, 0xFFFFFF)); return;
                case 20: m.esc(R, m.ouk(m.ek(v, 0x7FFFFF), kUm)); return;
                case 21: m.esc(I, v); return;
                case 22: m.esc(Q, v); return;
                case 27: m.esc(CMSAR0, m.ek(v, 0xFFFF)); return;
                case 28: m.esc(FBRST, m.ek(v, 0x0C0C)), gancho(v); return;
                case 31: gancho(v); return;
                default: return;
            }
        }
        default: break;
    }
    if (rs < 16) return;
    if ((i & 63) == 0x38 || (i & 63) == 0x39) { gancho(m.k(0)); return; }
    const Inf f = decod_macro_inf(i);
    if (f.op != L::Ruim) {
        if (f.op == L::Div || f.op == L::Sqrt || f.op == L::Rsqrt) {
            uint32_t q, di;
            g.divisao(f, q, di);
            m.esc(Q, q), m.esc(DI, di);
        } else if (f.op == L::Lqi || f.op == L::Lqd || f.op == L::Sqi || f.op == L::Sqd || f.op == L::Ilwr || f.op == L::Iswr) {
            const bool sq = f.op == L::Sqi || f.op == L::Sqd, antes = f.op == L::Lqd || f.op == L::Sqd;
            const uint32_t k = (sq ? f.it : f.is) & 15;
            uint32_t a = g.vi(k);
            if (antes && k) g.wi(k, a = m.ek(m.somak(a, ~0u), 0xFFFF));
            const uint32_t e = m.ouk(m.ek(m.shlk(a, 4), 0xFF0), kVu0NoEe);
            if (f.op == L::Ilwr) { for (int j = 3; j >= 0; j--) if (f.dest >> (3 - j) & 1) { g.wi16(f.it, m.ler32(m.somak(e, 4 * (uint32_t)j))); break; } }
            else if (f.op == L::Iswr) { for (uint32_t j = 0; j < 4; j++) if (f.dest >> (3 - j) & 1) m.esc32(m.somak(e, 4 * j), g.vi(f.it)); }
            else if (sq) { const uint32_t v = g.vf(f.is); m.vmem_esc(e, f.dest == 15 ? v : m.mescla(m.vmem(e), v, lanes(f.dest))); }
            else g.guardar(f.it, f.dest, m.vmem(e));
            if (f.op == L::Lqi || f.op == L::Sqi) g.wi16(k, m.somak(a, 1));
        } else g.simples(f, 32);
        return;
    }
    const Sup s = decod_sup(i);
    if (s.op == S::Nop || s.op == S::Ruim) return;
    if (s.op == S::Clip) { m.esc(CLIP + 3, g.clip(s, m.ler(CLIP + 3))); return; }
    const uint32_t x = g.cima(s, m.ler(Q));
    g.guardar(s.acc ? (uint32_t)(ACC - VF) / 4 : s.fd, s.dest, x);
    if (eh_fmac(s.op)) {
        const uint32_t k = g.marcas(x, s.dest);
        m.esc(MAC + 3, k), m.esc(STATUS + 3, g.status(m.ler(STATUS + 3), k));
    }
}
}  // namespace rhemu::vu
