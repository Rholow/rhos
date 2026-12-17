#include "interpretador.hpp"

#include <cstdio>
#include <initializer_list>

namespace rhemu::cpu6502 {
using jit::Barramento;
using jit::Contexto;

uint8_t Interpretador::montar_p(const Contexto& c, bool b) {
    const uint32_t* r = c.regs;
    uint8_t p = 0x20 | (b ? 0x10 : 0);
    p |= ((r[RN] >> 7) & 1) << 7;
    p |= (r[V] & 1) << 6;
    p |= (r[D] & 1) << 3;
    p |= (r[I] & 1) << 2;
    p |= ((r[RZ] & 0xFF) == 0) << 1;
    p |= r[C] & 1;
    return p;
}

void Interpretador::aplicar_p(Contexto& c, uint8_t p) {
    c.regs[RN] = p & 0x80;
    c.regs[V] = (p >> 6) & 1;
    c.regs[D] = (p >> 3) & 1;
    c.regs[I] = (p >> 2) & 1;
    c.regs[RZ] = (p & 2) ? 0 : 1;
    c.regs[C] = p & 1;
}

namespace {
inline uint8_t rd(Barramento& b, uint32_t a) { return (uint8_t)b.ler(a & 0xFFFF, 8); }
inline void wr(Barramento& b, uint32_t a, uint32_t v) { b.esc(a & 0xFFFF, v & 0xFF, 8); }
inline void empilhar(Contexto& c, Barramento& b, uint32_t v) {
    wr(b, 0x100 | c.regs[S], v);
    c.regs[S] = (c.regs[S] - 1) & 0xFF;
}
inline uint8_t desempilhar(Contexto& c, Barramento& b) {
    c.regs[S] = (c.regs[S] + 1) & 0xFF;
    return rd(b, 0x100 | c.regs[S]);
}
}  // namespace

void Interpretador::interromper(Contexto& c, Barramento& b, bool nmi) {
    c.ciclos += 7;
    empilhar(c, b, (c.pc >> 8) & 0xFF);
    empilhar(c, b, c.pc & 0xFF);
    empilhar(c, b, montar_p(c, false));
    c.regs[I] = 1;
    const uint32_t vet = nmi ? 0xFFFA : 0xFFFE;
    c.pc = rd(b, vet) | (rd(b, vet + 1) << 8);
}

void Interpretador::reset(Contexto& c, Barramento& b) {
    c.ciclos += 7;
    c.regs[S] = (c.regs[S] - 3) & 0xFF;
    c.regs[I] = 1;
    c.pc = rd(b, 0xFFFC) | (rd(b, 0xFFFD) << 8);
}

void Interpretador::passo(Contexto& c, Barramento& b) {
    uint32_t* r = c.regs;
    const uint32_t pc = c.pc & 0xFFFF;
    const uint8_t op = rd(b, pc);
    const InfoOpcode& in = kTabela.op[op];
    c.ciclos += in.ciclos;
    uint32_t prox = (pc + tamanho(in.modo)) & 0xFFFF;

    // Endereço efetivo.
    uint32_t ea = 0, base = 0;
    bool cruzou = false;
    switch (in.modo) {
        case Modo::Imp: case Modo::Acc: break;
        case Modo::Imm: ea = (pc + 1) & 0xFFFF; break;
        case Modo::Zp: ea = rd(b, pc + 1); break;
        case Modo::Zpx: ea = (rd(b, pc + 1) + r[X]) & 0xFF; break;
        case Modo::Zpy: ea = (rd(b, pc + 1) + r[Y]) & 0xFF; break;
        case Modo::Abs: ea = rd(b, pc + 1) | (rd(b, pc + 2) << 8); break;
        case Modo::Absx: case Modo::Absy:
            base = rd(b, pc + 1) | (rd(b, pc + 2) << 8);
            ea = (base + (in.modo == Modo::Absx ? r[X] : r[Y])) & 0xFFFF;
            cruzou = ((base ^ ea) & 0xFF00) != 0;
            break;
        case Modo::Indx: {
            const uint32_t z = (rd(b, pc + 1) + r[X]) & 0xFF;
            ea = rd(b, z) | (rd(b, (z + 1) & 0xFF) << 8);
            break;
        }
        case Modo::Indy: {
            const uint32_t z = rd(b, pc + 1);
            base = rd(b, z) | (rd(b, (z + 1) & 0xFF) << 8);
            ea = (base + r[Y]) & 0xFFFF;
            cruzou = ((base ^ ea) & 0xFF00) != 0;
            break;
        }
        case Modo::Ind: {
            const uint32_t p = rd(b, pc + 1) | (rd(b, pc + 2) << 8);
            ea = rd(b, p) | (rd(b, (p & 0xFF00) | ((p + 1) & 0xFF)) << 8);
            break;
        }
        case Modo::Rel: ea = (prox + (int8_t)rd(b, pc + 1)) & 0xFFFF; break;
    }
    if (in.pagina && cruzou) c.ciclos += 1;

    auto nz = [&](uint32_t v) { r[RN] = r[RZ] = v & 0xFF; };
    auto ler_m = [&]() -> uint32_t { return rd(b, ea); };
    auto desvio = [&](bool cond) {
        if (!cond) return;
        c.ciclos += 1 + (((prox ^ ea) & 0xFF00) != 0);
        prox = ea;
    };
    auto adc = [&](uint32_t m) {
        const uint32_t a = r[A], ci = r[C] & 1;
        const uint32_t bin = a + m + ci;
        if (bcd_ && (r[D] & 1)) {
            uint32_t lo = (a & 0x0F) + (m & 0x0F) + ci;
            uint32_t hi = (a & 0xF0) + (m & 0xF0);
            if (lo > 9) { lo += 6; hi += 0x10; }
            // N e V saem do resultado antes do ajuste da casa alta (NMOS); Z do binário.
            const uint32_t meio = (hi & 0xF0) | (lo & 0x0F);
            r[V] = ((~(a ^ m) & (a ^ meio)) >> 7) & 1;
            r[RN] = meio;
            if (hi > 0x90) hi += 0x60;
            r[C] = hi > 0xFF;
            r[RZ] = bin & 0xFF;
            r[A] = ((hi & 0xF0) | (lo & 0x0F)) & 0xFF;
            return;
        }
        r[C] = bin >> 8;
        r[V] = ((~(a ^ m) & (a ^ bin)) >> 7) & 1;
        r[A] = bin & 0xFF;
        nz(r[A]);
    };
    auto sbc = [&](uint32_t m) {
        const uint32_t a = r[A], ci = r[C] & 1;
        const uint32_t bin = a - m - (1 - ci);
        r[C] = (bin & 0x100) == 0;
        r[V] = (((a ^ m) & (a ^ bin)) >> 7) & 1;
        nz(bin);
        if (bcd_ && (r[D] & 1)) {
            int lo = (int)(a & 0x0F) - (int)(m & 0x0F) - (int)(1 - ci);
            int hi = (int)(a & 0xF0) - (int)(m & 0xF0);
            if (lo < 0) { lo -= 6; hi -= 0x10; }
            if (hi < 0) hi -= 0x60;
            r[A] = ((hi & 0xF0) | (lo & 0x0F)) & 0xFF;
            return;
        }
        r[A] = bin & 0xFF;
    };
    auto cmp = [&](uint32_t reg, uint32_t m) {
        r[C] = reg >= m;
        nz(reg - m);
    };

    switch (in.mn) {
        case Mn::Trava: prox = pc; break;  // KIL e instáveis: fica no lugar
        case Mn::Lda: r[A] = ler_m(); nz(r[A]); break;
        case Mn::Ldx: r[X] = ler_m(); nz(r[X]); break;
        case Mn::Ldy: r[Y] = ler_m(); nz(r[Y]); break;
        case Mn::Lax: r[A] = r[X] = ler_m(); nz(r[A]); break;
        case Mn::Sta: wr(b, ea, r[A]); break;
        case Mn::Stx: wr(b, ea, r[X]); break;
        case Mn::Sty: wr(b, ea, r[Y]); break;
        case Mn::Sax: wr(b, ea, r[A] & r[X]); break;
        case Mn::Ora: r[A] |= ler_m(); nz(r[A]); break;
        case Mn::And: r[A] &= ler_m(); nz(r[A]); break;
        case Mn::Eor: r[A] ^= ler_m(); nz(r[A]); break;
        case Mn::Adc: adc(ler_m()); break;
        case Mn::Sbc: sbc(ler_m()); break;
        case Mn::Cmp: cmp(r[A], ler_m()); break;
        case Mn::Cpx: cmp(r[X], ler_m()); break;
        case Mn::Cpy: cmp(r[Y], ler_m()); break;
        case Mn::Bit: {
            const uint32_t m = ler_m();
            r[RN] = m;
            r[V] = (m >> 6) & 1;
            r[RZ] = r[A] & m;
            break;
        }
        case Mn::Nop: if (in.modo != Modo::Imp) (void)ler_m(); break;
        case Mn::Asl: case Mn::Lsr: case Mn::Rol: case Mn::Ror: case Mn::Inc: case Mn::Dec:
        case Mn::Slo: case Mn::Rla: case Mn::Sre: case Mn::Rra: case Mn::Dcp: case Mn::Isc: {
            const bool acc = in.modo == Modo::Acc;
            const uint32_t m = acc ? r[A] : ler_m();
            uint32_t v = 0;
            switch (in.mn) {
                case Mn::Asl: case Mn::Slo: r[C] = m >> 7; v = (m << 1) & 0xFF; break;
                case Mn::Lsr: case Mn::Sre: r[C] = m & 1; v = m >> 1; break;
                case Mn::Rol: case Mn::Rla: v = ((m << 1) | (r[C] & 1)) & 0xFF; r[C] = m >> 7; break;
                case Mn::Ror: case Mn::Rra: v = (m >> 1) | ((r[C] & 1) << 7); r[C] = m & 1; break;
                case Mn::Inc: case Mn::Isc: v = (m + 1) & 0xFF; break;
                default: v = (m - 1) & 0xFF; break;  // Dec, Dcp
            }
            if (acc) r[A] = v; else wr(b, ea, v);
            switch (in.mn) {
                case Mn::Slo: r[A] |= v; nz(r[A]); break;
                case Mn::Rla: r[A] &= v; nz(r[A]); break;
                case Mn::Sre: r[A] ^= v; nz(r[A]); break;
                case Mn::Rra: adc(v); break;
                case Mn::Dcp: cmp(r[A], v); break;
                case Mn::Isc: sbc(v); break;
                default: nz(v); break;
            }
            break;
        }
        case Mn::Anc: r[A] &= ler_m(); nz(r[A]); r[C] = r[A] >> 7; break;
        case Mn::Alr: r[A] &= ler_m(); r[C] = r[A] & 1; r[A] >>= 1; nz(r[A]); break;
        case Mn::Arr: {
            r[A] &= ler_m();
            r[A] = (r[A] >> 1) | ((r[C] & 1) << 7);
            nz(r[A]);
            r[C] = (r[A] >> 6) & 1;
            r[V] = ((r[A] >> 6) ^ (r[A] >> 5)) & 1;
            break;
        }
        case Mn::Axs: {
            const uint32_t m = ler_m(), ax = r[A] & r[X];
            r[C] = ax >= m;
            r[X] = (ax - m) & 0xFF;
            nz(r[X]);
            break;
        }
        case Mn::Atx: r[A] = r[X] = ler_m(); nz(r[A]); break;
        case Mn::Sya: case Mn::Sxa: {
            const uint32_t reg = in.mn == Mn::Sya ? r[Y] : r[X];
            const uint32_t v = reg & (((base >> 8) + 1) & 0xFF);
            if (cruzou) ea = (ea & 0xFF) | (v << 8);
            wr(b, ea, v);
            break;
        }
        case Mn::Inx: r[X] = (r[X] + 1) & 0xFF; nz(r[X]); break;
        case Mn::Iny: r[Y] = (r[Y] + 1) & 0xFF; nz(r[Y]); break;
        case Mn::Dex: r[X] = (r[X] - 1) & 0xFF; nz(r[X]); break;
        case Mn::Dey: r[Y] = (r[Y] - 1) & 0xFF; nz(r[Y]); break;
        case Mn::Tax: r[X] = r[A]; nz(r[X]); break;
        case Mn::Tay: r[Y] = r[A]; nz(r[Y]); break;
        case Mn::Txa: r[A] = r[X]; nz(r[A]); break;
        case Mn::Tya: r[A] = r[Y]; nz(r[A]); break;
        case Mn::Tsx: r[X] = r[S]; nz(r[X]); break;
        case Mn::Txs: r[S] = r[X]; break;
        case Mn::Clc: r[C] = 0; break;
        case Mn::Sec: r[C] = 1; break;
        case Mn::Cli: r[I] = 0; break;
        case Mn::Sei: r[I] = 1; break;
        case Mn::Cld: r[D] = 0; break;
        case Mn::Sed: r[D] = 1; break;
        case Mn::Clv: r[V] = 0; break;
        case Mn::Bcc: desvio(!(r[C] & 1)); break;
        case Mn::Bcs: desvio(r[C] & 1); break;
        case Mn::Bne: desvio((r[RZ] & 0xFF) != 0); break;
        case Mn::Beq: desvio((r[RZ] & 0xFF) == 0); break;
        case Mn::Bpl: desvio(!(r[RN] & 0x80)); break;
        case Mn::Bmi: desvio(r[RN] & 0x80); break;
        case Mn::Bvc: desvio(!(r[V] & 1)); break;
        case Mn::Bvs: desvio(r[V] & 1); break;
        case Mn::Jmp: prox = ea; break;
        case Mn::Jsr: {
            const uint32_t ret = (pc + 2) & 0xFFFF;
            empilhar(c, b, ret >> 8);
            empilhar(c, b, ret & 0xFF);
            prox = ea;
            break;
        }
        case Mn::Rts: {
            const uint32_t lo = desempilhar(c, b);
            const uint32_t hi = desempilhar(c, b);
            prox = ((lo | (hi << 8)) + 1) & 0xFFFF;
            break;
        }
        case Mn::Rti: {
            aplicar_p(c, desempilhar(c, b));
            const uint32_t lo = desempilhar(c, b);
            const uint32_t hi = desempilhar(c, b);
            prox = lo | (hi << 8);
            break;
        }
        case Mn::Brk: {
            const uint32_t ret = (pc + 2) & 0xFFFF;
            empilhar(c, b, ret >> 8);
            empilhar(c, b, ret & 0xFF);
            empilhar(c, b, montar_p(c, true));
            r[I] = 1;
            prox = rd(b, 0xFFFE) | (rd(b, 0xFFFF) << 8);
            break;
        }
        case Mn::Pha: empilhar(c, b, r[A]); break;
        case Mn::Php: empilhar(c, b, montar_p(c, true)); break;
        case Mn::Pla: r[A] = desempilhar(c, b); nz(r[A]); break;
        case Mn::Plp: aplicar_p(c, desempilhar(c, b)); break;
    }
    c.pc = prox;
}

bool Interpretador::iguais(const Contexto& a, const Contexto& b) const {
    for (int k : {A, X, Y, S}) if ((a.regs[k] & 0xFF) != (b.regs[k] & 0xFF)) return false;
    return montar_p(a, false) == montar_p(b, false) && (a.pc & 0xFFFF) == (b.pc & 0xFFFF);
}

std::string Interpretador::registradores(const Contexto& c) const {
    char t[96];
    std::snprintf(t, sizeof t, "PC:%04X A:%02X X:%02X Y:%02X P:%02X SP:%02X CYC:%u", c.pc & 0xFFFF,
                  c.regs[A] & 0xFF, c.regs[X] & 0xFF, c.regs[Y] & 0xFF, montar_p(c, false), c.regs[S] & 0xFF,
                  c.ciclos);
    return t;
}

std::string Interpretador::desmontar(uint32_t pc, Barramento& b) const {
    const uint8_t op = (uint8_t)b.espiar(pc & 0xFFFF);
    const InfoOpcode& in = kTabela.op[op];
    const int n = tamanho(in.modo);
    const uint32_t o1 = b.espiar((pc + 1) & 0xFFFF), o2 = b.espiar((pc + 2) & 0xFFFF);
    const uint32_t w = o1 | (o2 << 8);
    char bytes[16], arg[32] = "";
    if (n == 1) std::snprintf(bytes, sizeof bytes, "%02X      ", op);
    else if (n == 2) std::snprintf(bytes, sizeof bytes, "%02X %02X   ", op, o1);
    else std::snprintf(bytes, sizeof bytes, "%02X %02X %02X", op, o1, o2);
    switch (in.modo) {
        case Modo::Imp: break;
        case Modo::Acc: std::snprintf(arg, sizeof arg, "A"); break;
        case Modo::Imm: std::snprintf(arg, sizeof arg, "#$%02X", o1); break;
        case Modo::Zp: std::snprintf(arg, sizeof arg, "$%02X", o1); break;
        case Modo::Zpx: std::snprintf(arg, sizeof arg, "$%02X,X", o1); break;
        case Modo::Zpy: std::snprintf(arg, sizeof arg, "$%02X,Y", o1); break;
        case Modo::Abs: std::snprintf(arg, sizeof arg, "$%04X", w); break;
        case Modo::Absx: std::snprintf(arg, sizeof arg, "$%04X,X", w); break;
        case Modo::Absy: std::snprintf(arg, sizeof arg, "$%04X,Y", w); break;
        case Modo::Indx: std::snprintf(arg, sizeof arg, "($%02X,X)", o1); break;
        case Modo::Indy: std::snprintf(arg, sizeof arg, "($%02X),Y", o1); break;
        case Modo::Ind: std::snprintf(arg, sizeof arg, "($%04X)", w); break;
        case Modo::Rel: std::snprintf(arg, sizeof arg, "$%04X", (pc + 2 + (int8_t)o1) & 0xFFFF); break;
    }
    char t[64];
    std::snprintf(t, sizeof t, "%04X  %s  %s %s", pc & 0xFFFF, bytes, nome(in.mn), arg);
    return t;
}

}  // namespace rhemu::cpu6502
