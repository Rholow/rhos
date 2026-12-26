// RH-Emu — interpretador de referência das VUs (S6), par a par, e as instruções COP2 do EE.
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "../jit/fp_host.hpp"
#include "../jit/vetor.hpp"
#include "../mips/ee.hpp"
#include "vu.hpp"

namespace rhemu::vu {
using jit::Contexto;
using jit::Op;

namespace {
uint32_t conta(Op o, uint32_t a, uint32_t b) { return jit::fp_conta(o, jit::prender(a), jit::prender(b)); }
void cortar(uint32_t& a, uint32_t& b) {   // soma_curta: tira do menor o que o somador não vê
    a = jit::prender(a), b = jit::prender(b);
    const int d = (int)(a >> 23 & 255) - (int)(b >> 23 & 255);
    uint32_t& m = d > 0 ? b : a;
    const int n = std::abs(d);
    if (n) m &= n >= 25 ? 0x80000000u : ~0u << (n - 1);
}
bool zero(uint32_t v) { return !(v & 0x7F800000u); }
bool tem(uint32_t dest, int k) { return dest >> (3 - k) & 1; }

// Resultado da conta de cima: valores, e as marcas MAC se for uma FMAC.
struct Res { uint32_t v[4]; uint32_t mac; };
Res calcular(const uint32_t* r, const Sup& s, uint32_t q) {
    const uint32_t *fs = r + VF + 4 * s.fs, *ft = r + VF + 4 * s.ft, *ac = r + ACC;
    Res x{};
    static const int y1[3] = {1, 2, 0}, z1[3] = {2, 0, 1};
    for (int k = 0; k < 4; k++) {
        if (!tem(s.dest, k)) continue;
        uint32_t a = fs[k], b = s.origem == 0 ? ft[k] : s.origem == 1 ? ft[s.k] : s.origem == 2 ? q : r[I];
        uint32_t v = 0;
        if (soma_curta(s)) cortar(a, b);
        switch (s.op) {
            case S::Soma: v = conta(Op::FSoma, a, b); break;
            case S::Sub: v = conta(Op::FSub, a, b); break;
            case S::Mul: v = conta(Op::FMul, a, b); break;
            case S::Madd: v = jit::fp_conta(Op::FSoma, ac[k], conta(Op::FMul, a, b)); break;
            case S::Msub: v = jit::fp_conta(Op::FSub, ac[k], conta(Op::FMul, a, b)); break;
            case S::OpMula: v = conta(Op::FMul, fs[y1[k]], ft[z1[k]]); break;
            case S::OpMsub: v = jit::fp_conta(Op::FSub, ac[k], conta(Op::FMul, fs[y1[k]], ft[z1[k]])); break;
            case S::Max: v = jit::maior_ps2(a, b); break;
            case S::Mini: v = jit::menor_ps2(a, b); break;
            case S::Abs: v = a & 0x7FFFFFFF; break;
            case S::Itof: { const float e = 1.0f / (float)(1 << s.k); uint32_t w; std::memcpy(&w, &e, 4); v = jit::fp_conta(Op::FMul, jit::fp_conta(Op::FDeInt, a), w); break; }
            case S::Ftoi: { const float e = (float)(1 << s.k); uint32_t w; std::memcpy(&w, &e, 4); v = jit::fp_conta(Op::FParaInt, conta(Op::FMul, a, w), 0, 0, 1); break; }
            default: break;
        }
        x.v[k] = v;
        if (eh_fmac(s.op)) x.mac |= (v >> 31) << (7 - k) | (uint32_t)!(v & 0x7FFFFFFF) << (3 - k);
    }
    return x;
}
uint32_t status_de(uint32_t mac) { return ((mac & 0xF) ? 1 : 0) | ((mac & 0xF0) ? 2 : 0); }
uint32_t novo_status(uint32_t antes, uint32_t mac) { const uint32_t s = status_de(mac); return (antes & 0xFC0) | s | s << 6; }
uint32_t novo_clip(const uint32_t* r, const Sup& s, uint32_t antes) {
    const uint32_t *fs = r + VF + 4 * s.fs, w = r[VF + 4 * s.ft + 3] & 0x7FFFFFFF;
    uint32_t m = 0;
    for (int k = 0; k < 3; k++) {
        if ((int32_t)fs[k] > (int32_t)w) m |= 1u << (2 * k);
        if ((int32_t)(fs[k] ^ 0x80000000u) > (int32_t)w) m |= 2u << (2 * k);
    }
    return (antes << 6 | m) & 0xFFFFFF;
}
void por_vf(uint32_t* r, uint32_t fd, uint32_t dest, const uint32_t* v) {
    if (fd) for (int k = 0; k < 4; k++) if (tem(dest, k)) r[VF + 4 * fd + (uint32_t)k] = v[k];
}
// DIV, SQRT e RSQRT: resultado em Q e as marcas I (0x10) e D (0x20).
void divisao(const uint32_t* r, const Inf& f, uint32_t modo, uint32_t& q, uint32_t& di) {
    const uint32_t a = r[VF + 4 * f.is + f.fsf], b = r[VF + 4 * f.it + f.ftf];
    const auto fim = [&](uint32_t v) { jit::fp_aplicar(modo); return jit::prender(v); };
    di = 0;
    if (f.op == L::Sqrt) {
        if ((b >> 31) && !zero(b)) di = 0x10;
        jit::fp_aplicar(ee::kModoFpPerto);
        q = fim(jit::fp_conta(Op::FRaiz, jit::prender(b & 0x7FFFFFFF)));
        return;
    }
    if (f.op == L::Rsqrt && (b >> 31) && !zero(b)) di = 0x10;
    if (zero(b)) { di = zero(a) ? 0x10 : 0x20, q = ((a ^ b) & 0x80000000u) | ee::kFMax; return; }
    jit::fp_aplicar(ee::kModoFpPerto);
    const uint32_t d = f.op == L::Div ? jit::prender(b) : jit::prender(jit::fp_conta(Op::FRaiz, jit::prender(b & 0x7FFFFFFF)));
    q = fim(jit::fp_conta(Op::FDiv, jit::prender(a), d));
}
uint32_t aleatorio(uint32_t r) {
    const uint32_t x = (r >> 4 ^ r >> 22) & 1;
    return ((r << 1 | x) & 0x7FFFFF) | kUm;
}
// Instruções de baixo que só mexem em registradores (comuns ao microcódigo e ao COP2). false = não é uma delas.
bool simples(uint32_t* r, const Inf& f) {
    const auto vi = [&](uint32_t k) { return r[VI + (k & 15)]; };
    const auto wi = [&](uint32_t k, uint32_t v) { if (k & 15) r[VI + (k & 15)] = v & 0xFFFF; };
    const uint32_t* fs = r + VF + 4 * f.is;
    switch (f.op) {
        case L::Nop: case L::Waitq: case L::Waitp: case L::Ruim: return true;
        case L::Iaddiu: wi(f.it, vi(f.is) + (uint32_t)f.imm); return true;
        case L::Iadd: wi(f.id, vi(f.is) + vi(f.it)); return true;
        case L::Isub: wi(f.id, vi(f.is) - vi(f.it)); return true;
        case L::Iand: wi(f.id, vi(f.is) & vi(f.it)); return true;
        case L::Ior: wi(f.id, vi(f.is) | vi(f.it)); return true;
        case L::Move: por_vf(r, f.it, f.dest, fs); return true;
        case L::Mr32: { const uint32_t v[4] = {fs[1], fs[2], fs[3], fs[0]}; por_vf(r, f.it, f.dest, v); return true; }
        case L::Mtir: wi(f.it, fs[f.fsf]); return true;
        case L::Mfir: { const uint32_t x = (uint32_t)(int32_t)(int16_t)vi(f.is), v[4] = {x, x, x, x}; por_vf(r, f.it, f.dest, v); return true; }
        case L::Rnext: r[R] = aleatorio(r[R]); [[fallthrough]];
        case L::Rget: { const uint32_t v[4] = {r[R], r[R], r[R], r[R]}; por_vf(r, f.it, f.dest, v); return true; }
        case L::Rinit: r[R] = (fs[f.fsf] & 0x7FFFFF) | kUm; return true;
        case L::Rxor: r[R] = ((r[R] ^ fs[f.fsf]) & 0x7FFFFF) | kUm; return true;
        case L::Xtop: wi(f.it, r[TOP]); return true;
        case L::Xitop: wi(f.it, r[ITOP]); return true;
        default: return false;
    }
}
}  // namespace

void Interpretador::passo(Contexto& c, jit::Barramento& bus) {
    uint32_t* r = c.regs;
    const uint32_t bits = c.pc & 7, pc = c.pc & mp_;
    if (!no_meio_) {
        no_meio_ = true;
        t_ = {};
        const auto fila = [&](Tempo<uint32_t>::Fila& f, uint32_t base) {
            f.f = {{0, r[base]}, {1, r[base + 1]}, {2, r[base + 2]}, {3, r[base + 3]}};
        };
        fila(t_.mac, MAC), fila(t_.status, STATUS), fila(t_.clip, CLIP);
        t_.q = r[Q], t_.q_novo = r[Q_NOVO], t_.di = r[DI], t_.di_novo = r[DI_NOVO], t_.p = r[P], t_.p_novo = r[P_NOVO];
        t_.q_quando = (int)(c.pc >> kPcQ & 15), t_.p_quando = (int)(c.pc >> kPcP & 63);
        t_.ler_espera(c.pc);
        calculado_ = false;
        desvio_ = fim_ = -1;
        vi_reg_ = r[VI_REG], vi_antes_ = r[VI_ANTES];
    }
    const uint32_t baixo = bus.ler(pc, 32), cima = bus.ler(pc + 4, 32);
    const Sup s = decod_sup(cima);
    const Inf f = cima >> 31 ? Inf{} : decod_inf(baixo);
    const Uso u = uso_do_par(s, f);
    c.ciclos += (uint32_t)t_.sair(u, f);
    const int t = t_.t;
    const auto vi = [&](uint32_t k) { return r[VI + (k & 15)]; };
    const auto wi = [&](uint32_t k, uint32_t v) { if (k & 15) r[VI + (k & 15)] = v & 0xFFFF; };
    uint32_t vi_reg = 0, vi_antes = 0;
    if (u.esc_vi && f.op != L::Ilw && f.op != L::Ilwr) {
        vi_reg = 31 - (uint32_t)__builtin_clz(u.esc_vi), vi_antes = r[VI + vi_reg];
    }
    // De cima: calcula agora, guarda depois da de baixo.
    const Res x = calcular(r, s, t_.q);
    const uint32_t clip = s.op == S::Clip ? novo_clip(r, s, t_.clip.ultimo()) : 0;

    // De baixo.
    const uint32_t fd_cima = s.acc || s.op == S::Nop || s.op == S::Clip || s.op == S::Ruim ? 0 : s.fd;
    const auto wv = [&](uint32_t k, const uint32_t* v) { if (k != fd_cima) por_vf(r, k, f.dest, v); t_.escreveu_vf(k, f.dest); };
    const auto ler4 = [&](uint32_t qw, uint32_t* v) { for (uint32_t k = 0; k < 4; k++) v[k] = bus.ler(kDados + ((qw * 16) & md_) + 4 * k, 32); };
    const auto esc4 = [&](uint32_t qw, const uint32_t* v) {
        uint32_t w[4];
        if (f.dest != 15) ler4(qw, w);
        for (int k = 0; k < 4; k++) if (tem(f.dest, k)) w[k] = v[k];
        for (uint32_t k = 0; k < 4; k++) bus.esc(kDados + ((qw * 16) & md_) + 4 * k, w[k], 32);
    };
    const auto saltar = [&](uint32_t alvo) { if (desvio_ < 0) desvio_ = 1, alvo_ = alvo & mp_; };
    const auto rel = [&] { return pc + 8 + 8 * (uint32_t)f.imm; };
    const auto vb = [&](uint32_t k) { return (k & 15) && (k & 15) == vi_reg_ ? vi_antes_ : vi(k); };  // VI visto por um desvio
    const auto sb = [&](uint32_t k) { return (int32_t)(int16_t)vb(k); };
    uint32_t v[4];
    switch (f.op) {
        case L::Lq: ler4(vi(f.is) + (uint32_t)f.imm, v), wv(f.it, v); break;
        case L::Lqi: ler4(vi(f.is), v), wv(f.it, v), wi(f.is, vi(f.is) + 1); break;
        case L::Lqd: wi(f.is, vi(f.is) - 1), ler4(vi(f.is), v), wv(f.it, v); break;
        case L::Sq: esc4(vi(f.it) + (uint32_t)f.imm, r + VF + 4 * f.is); break;
        case L::Sqi: esc4(vi(f.it), r + VF + 4 * f.is), wi(f.it, vi(f.it) + 1); break;
        case L::Sqd: wi(f.it, vi(f.it) - 1), esc4(vi(f.it), r + VF + 4 * f.is); break;
        case L::Ilw: case L::Ilwr: {
            const uint32_t e = kDados + (((vi(f.is) + (uint32_t)f.imm) * 16) & md_);
            for (int k = 3; k >= 0; k--) if (tem(f.dest, k)) { wi(f.it, bus.ler(e + 4 * (uint32_t)k, 32)); break; }
            t_.vi[f.it & 15] = t + 4;
            break;
        }
        case L::Isw: case L::Iswr: {
            const uint32_t e = kDados + (((vi(f.is) + (uint32_t)f.imm) * 16) & md_);
            for (uint32_t k = 0; k < 4; k++) if (tem(f.dest, (int)k)) bus.esc(e + 4 * k, vi(f.it), 32);
            break;
        }
        case L::Fceq: wi(1, t_.clip.visto(t) == (uint32_t)f.imm); break;
        case L::Fcand: wi(1, (t_.clip.visto(t) & (uint32_t)f.imm) != 0); break;
        case L::Fcor: wi(1, (t_.clip.visto(t) | (uint32_t)f.imm) == 0xFFFFFF); break;
        case L::Fcset: break;
        case L::Fcget: wi(f.it, t_.clip.visto(t) & 0xFFF); break;
        case L::Fseq: wi(f.it, (t_.status.visto(t) | t_.di | t_.di << 6) == (uint32_t)f.imm); break;
        case L::Fsand: wi(f.it, (t_.status.visto(t) | t_.di | t_.di << 6) & (uint32_t)f.imm); break;
        case L::Fsor: wi(f.it, t_.status.visto(t) | t_.di | t_.di << 6 | (uint32_t)f.imm); break;
        case L::Fsset: break;
        case L::Fmeq: wi(f.it, t_.mac.visto(t) == vi(f.is)); break;
        case L::Fmand: wi(f.it, t_.mac.visto(t) & vi(f.is)); break;
        case L::Fmor: wi(f.it, t_.mac.visto(t) | vi(f.is)); break;
        case L::B: saltar(rel()); break;
        case L::Bal: wi(f.it, (pc + 16) >> 3), saltar(rel()); break;
        case L::Jr: calculado_ |= desvio_ < 0, saltar(vi(f.is) << 3); break;   // sem o atraso dos desvios condicionais
        case L::Jalr: { const uint32_t a = vi(f.is) << 3; wi(f.it, (pc + 16) >> 3), calculado_ |= desvio_ < 0, saltar(a); break; }
        case L::Ibeq: saltar(vb(f.is) == vb(f.it) ? rel() : pc + 16); break;
        case L::Ibne: saltar(vb(f.is) != vb(f.it) ? rel() : pc + 16); break;
        case L::Ibltz: saltar(sb(f.is) < 0 ? rel() : pc + 16); break;
        case L::Ibgtz: saltar(sb(f.is) > 0 ? rel() : pc + 16); break;
        case L::Iblez: saltar(sb(f.is) <= 0 ? rel() : pc + 16); break;
        case L::Ibgez: saltar(sb(f.is) >= 0 ? rel() : pc + 16); break;
        case L::Div: case L::Sqrt: case L::Rsqrt:
            divisao(r, f, c.fp_modo, t_.q_novo, t_.di_novo);
            t_.q_quando = t + (f.op == L::Rsqrt ? 13 : 7);
            break;
        case L::Mfp: { const uint32_t p[4] = {t_.p, t_.p, t_.p, t_.p}; wv(f.it, p); break; }
        case L::Move: case L::Mr32: case L::Mfir: case L::Rget: case L::Rnext:
            if (f.it == fd_cima) { Inf g = f; g.it = 0; simples(r, g); } else simples(r, f);
            t_.escreveu_vf(f.it, f.dest);
            break;
        case L::Xgkick: break;  // depois da de cima
        default:
            if (const int lat = latencia_efu(f.op)) t_.p_novo = efu(f.op, r + VF + 4 * f.is, f.fsf), t_.p_quando = t + lat;
            else simples(r, f);
    }

    // De cima: guarda.
    if (s.acc) por_vf(r, (ACC - VF) / 4, s.dest, x.v);
    else if (fd_cima) por_vf(r, fd_cima, s.dest, x.v), t_.escreveu_vf(fd_cima, s.dest);
    if (eh_fmac(s.op)) {
        t_.mac.por(t + 4, x.mac);
        t_.status.por(t + 4, novo_status(t_.status.ultimo(), x.mac));
    }
    if (s.op == S::Clip) t_.clip.por(t + 4, clip);
    if (f.op == L::Fcset) t_.clip.por(t + 4, (uint32_t)f.imm);
    if (f.op == L::Fsset) t_.status.por(t + 4, (t_.status.ultimo() & 0x3F) | ((uint32_t)f.imm & 0xFC0));
    if (cima >> 31) r[I] = baixo;
    if (f.op == L::Xgkick) bus.esc(kChip, vi(f.is) & 0x3FF, 32);
    vi_reg_ = vi_reg, vi_antes_ = vi_antes;

    // Para onde vai.
    uint32_t prox = (pc + 8) & mp_;
    const bool e_bit = cima >> 30 & 1;
    const bool desviou = desvio_ == 0, acabou = fim_ == 0 || (desviou && e_bit);
    if (desviou) prox = alvo_;
    fim_ = e_bit && fim_ < 0 ? 0 : -1;
    desvio_ = desvio_ == 1 ? 0 : -1;
    if (acabou || desviou || (desvio_ < 0 && fim_ < 0 && t_.pares >= kMaxPares)) {
        const auto guardar = [&](const Tempo<uint32_t>::Fila& q, uint32_t base) { for (int k = 0; k < 4; k++) r[base + (uint32_t)k] = acabou ? q.ultimo() : q.visto(t + 1 + k); };
        guardar(t_.mac, MAC), guardar(t_.status, STATUS), guardar(t_.clip, CLIP);
        int fq = t_.falta(t_.q_quando), fp = t_.falta(t_.p_quando);
        if (!fq && t_.q_quando) t_.q = t_.q_novo, t_.di = t_.di_novo;
        if (!fp && t_.p_quando) t_.p = t_.p_novo;
        if (acabou) {
            if (fq) t_.q = t_.q_novo, t_.di = t_.di_novo;
            if (fp) t_.p = t_.p_novo;
            fq = fp = 0;
        }
        r[Q] = t_.q, r[Q_NOVO] = t_.q_novo, r[DI] = t_.di, r[DI_NOVO] = t_.di_novo, r[P] = t_.p, r[P_NOVO] = t_.p_novo;
        r[VI_REG] = acabou ? 0 : vi_reg_, r[VI_ANTES] = acabou ? 0 : vi_antes_;
        no_meio_ = false;
        uint32_t espera = 0;
        if ((fq || fp) && !(desviou && calculado_)) espera = t_.espera_vf([&](int i) {
            uint32_t w[2] = {};
            for (uint32_t k = 0; k < 8; k++) w[k / 4] |= (bus.espiar(((prox + 8 * (uint32_t)i) & mp_) + k) & 255) << (8 * (k & 3));
            return uso_do_par(decod_sup(w[1]), w[1] >> 31 ? Inf{} : decod_inf(w[0]));
        });
        c.pc = prox | bits | espera | (uint32_t)fq << kPcQ | (uint32_t)fp << kPcP;
        if (acabou) c.ajudas[AjFim](&c, 0, 0);
        return;
    }
    c.pc = prox | bits;
}

bool Interpretador::iguais(const Contexto& a, const Contexto& b) const {
    for (int k = VF; k < kFim; k++) {
        if (a.regs[k] == b.regs[k]) continue;
        if (k >= MAC && k < STATUS && !(a.pc & kPcMac)) continue;       // ninguém lê: o tradutor não calcula
        if (k >= STATUS && k < CLIP && !(a.pc & kPcStatus)) continue;
        if (k >= CLIP && k < CLIP + 4 && !(a.pc & kPcClip)) continue;
        return false;
    }
    return a.pc == b.pc;
}
std::string Interpretador::registradores(const Contexto& c) const {
    char t[96];
    std::snprintf(t, sizeof t, "PC=%06X", (unsigned)c.pc);
    std::string s = t;
    for (int k = 0; k < (kFim - VF) / 4; k++) {
        const uint32_t* v = c.regs + VF + 4 * k;
        if (!(v[0] | v[1] | v[2] | v[3])) continue;
        std::snprintf(t, sizeof t, " %s%d=%08X_%08X_%08X_%08X", k < 32 ? "vf" : "r", k < 32 ? k : VF + 4 * k, (unsigned)v[0], (unsigned)v[1], (unsigned)v[2], (unsigned)v[3]);
        s += t;
    }
    return s;
}
std::string Interpretador::desmontar(uint32_t pc, jit::Barramento& b) const {
    uint32_t w[2] = {};
    for (uint32_t k = 0; k < 8; k++) w[k / 4] |= (b.espiar((pc & mp_) + k) & 255) << (8 * (k & 3));
    char t[64];
    std::snprintf(t, sizeof t, "%04X: %08X %08X", (unsigned)(pc & mp_), (unsigned)w[1], (unsigned)w[0]);
    return t;
}

// ---------------------------------------------------------------- COP2 do EE
void macro_interpretar(Contexto& c, uint32_t i, jit::Barramento& bus) {
    uint32_t* r = c.regs;
    const uint32_t rs = i >> 21 & 31, rt = i >> 16 & 31, rd = i >> 11 & 31;
    switch (rs) {
        case 1: if (rt) std::memcpy(r + 4 * rt, r + VF + 4 * rd, 16); return;               // QMFC2
        case 5: if (rd) std::memcpy(r + VF + 4 * rd, r + 4 * rt, 16); return;               // QMTC2
        case 2: {                                                                          // CFC2
            if (!rt) return;
            uint32_t v = 0;
            if (rd < 16) v = r[VI + rd];
            else switch (rd) {
                case 16: v = r[STATUS + 3] | r[DI] | r[DI] << 6; break;
                case 17: v = r[MAC + 3]; break;
                case 18: v = r[CLIP + 3]; break;
                case 20: v = r[R] & 0x7FFFFF; break;
                case 21: v = r[I]; break;
                case 22: v = r[Q]; break;
                case 26: v = r[TPC]; break;
                case 27: v = r[CMSAR0]; break;
                case 28: v = r[FBRST]; break;
                case 29: v = r[VPU_STAT]; break;
                default: v = reservado(rd);
            }
            r[4 * rt] = v, r[4 * rt + 1] = (uint32_t)((int32_t)v >> 31);
            return;
        }
        case 6: {                                                                          // CTC2
            const uint32_t v = r[4 * rt];
            if (rd == 0) return;
            if (rd < 16) { r[VI + rd] = v & 0xFFFF; return; }
            switch (rd) {
                case 16: r[STATUS + 3] = (r[STATUS + 3] & 0x3F) | (v & 0xFC0); return;
                case 18: r[CLIP + 3] = v & 0xFFFFFF; return;
                case 20: r[R] = (v & 0x7FFFFF) | kUm; return;
                case 21: r[I] = v; return;
                case 22: r[Q] = v; return;
                case 27: r[CMSAR0] = v & 0xFFFF; return;
                case 28: r[FBRST] = v & 0x0C0C; c.ajudas[kGanchoEe](&c, i, v); return;
                case 31: c.ajudas[kGanchoEe](&c, i, v); return;
                default: return;
            }
        }
        default: break;
    }
    if (rs < 16) return;
    if ((i & 63) == 0x38 || (i & 63) == 0x39) { c.ajudas[kGanchoEe](&c, i, 0); return; }
    const Inf f = decod_macro_inf(i);
    if (f.op != L::Ruim) {
        switch (f.op) {
            case L::Div: case L::Sqrt: case L::Rsqrt: divisao(r, f, c.fp_modo, r[Q], r[DI]); return;
            case L::Lqi: case L::Lqd: case L::Sqi: case L::Sqd: case L::Ilwr: case L::Iswr: {
                const bool sq = f.op == L::Sqi || f.op == L::Sqd, iw = f.op == L::Ilwr || f.op == L::Iswr;
                const uint32_t k = (sq ? f.it : f.is) & 15;
                uint32_t a = r[VI + k];
                if (f.op == L::Lqd || f.op == L::Sqd) a = k ? (a - 1) & 0xFFFF : 0;
                const uint32_t e = kVu0NoEe | (a << 4 & 0xFF0);
                if (f.op == L::Ilwr) { for (int j = 3; j >= 0; j--) if (tem(f.dest, j)) { const uint32_t v = bus.ler(e + 4 * (uint32_t)j, 32); if (f.it & 15) r[VI + (f.it & 15)] = v & 0xFFFF; break; } }
                else if (f.op == L::Iswr) { for (int j = 0; j < 4; j++) if (tem(f.dest, j)) bus.esc(e + 4 * (uint32_t)j, r[VI + (f.it & 15)], 32); }
                else {
                    uint32_t v[4];
                    if (!sq || f.dest != 15) for (uint32_t j = 0; j < 4; j++) v[j] = bus.ler(e + 4 * j, 32);
                    if (!sq) por_vf(r, f.it, f.dest, v);
                    else {
                        for (int j = 0; j < 4; j++) if (tem(f.dest, j)) v[j] = r[VF + 4 * f.is + j];
                        for (uint32_t j = 0; j < 4; j++) bus.esc(e + 4 * j, v[j], 32);
                    }
                }
                if (!iw && k) r[VI + k] = f.op == L::Lqi || f.op == L::Sqi ? (a + 1) & 0xFFFF : a;
                return;
            }
            default: simples(r, f); return;
        }
    }
    const Sup s = decod_sup(i);
    const Res x = calcular(r, s, r[Q]);
    if (s.op == S::Clip) r[CLIP + 3] = novo_clip(r, s, r[CLIP + 3]);
    else if (s.acc) por_vf(r, (ACC - VF) / 4, s.dest, x.v);
    else if (s.op != S::Nop && s.op != S::Ruim) por_vf(r, s.fd, s.dest, x.v);
    if (eh_fmac(s.op)) r[MAC + 3] = x.mac, r[STATUS + 3] = novo_status(r[STATUS + 3], x.mac);
}
}  // namespace rhemu::vu
