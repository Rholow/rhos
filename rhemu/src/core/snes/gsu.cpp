#include "gsu.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace rhemu::snes_chips::gsu {
using namespace rhemu::jit;

namespace {

enum Ajudas : uint16_t { AjPlot, AjRpix };

const Memoria& mem_de(const Contexto& c) { return *static_cast<const Memoria*>(c.usuario); }

struct Direto {   // fora do executor
    Contexto& c;
    uint8_t ler(uint32_t e) { return mem_de(c).ler(e); }
    uint8_t ram(uint32_t a) { return mem_de(c).ram[a & mem_de(c).mascara_ram]; }
    void por(uint32_t a, uint32_t v) { mem_de(c).ram[a & mem_de(c).mascara_ram] = (uint8_t)v; }
};
struct PeloBarramento {
    Contexto& c;
    Barramento& b;
    uint8_t ler(uint32_t e) { return (uint8_t)b.ler(kGsu | e, 8); }
    uint8_t ram(uint32_t a) { return (uint8_t)b.ler(a & mem_de(c).mascara_ram, 8); }
    void por(uint32_t a, uint32_t v) { b.esc(a & mem_de(c).mascara_ram, v & 0xFF, 8); }
};
struct DoCodigo {   // as ajudas do código traduzido: no modo de comparação a escrita é anotada
    Contexto& c;
    uint8_t ler(uint32_t) { return 0; }
    uint8_t ram(uint32_t a) { return c.ram[a & c.local_masc]; }
    void por(uint32_t a, uint32_t v) {
        if (c.local_livre) c.ram[a & c.local_masc] = (uint8_t)v;
        else c.esc_lento(&c, a & c.local_masc, v & 0xFF, 8 | kLargLocal);
    }
};

template <class M>
struct Cpu {
    Contexto& c;
    M m;
    uint32_t* const r = c.regs;
    Extra& x = *reinterpret_cast<Extra*>(c.extra);
    bool m15 = false, seq = true;

    // ---- tempo
    uint32_t acesso() const { return r[CLSR] ? 5 : 6; }
    void esperar(uint32_t t) {
        if ((int32_t)(r[t] - c.ciclos) > 0) c.ciclos = r[t];
    }
    void rom_pedir() { r[ROMT] = c.ciclos + acesso(), r[ROMDR] = m.ler(r[ROMBR] << 16 | r[14]); }
    uint32_t rom_ler() { return esperar(ROMT), r[ROMDR]; }
    uint32_t ram_ler(uint32_t a) { return esperar(RAMT), m.ram(r[RAMBR] << 16 | (a & 0xFFFF)); }
    void ram_esc(uint32_t a, uint32_t v) {
        esperar(RAMT);
        r[RAMT] = c.ciclos + acesso();
        m.por(r[RAMBR] << 16 | (a & 0xFFFF), v);
    }
    uint8_t buscar(uint32_t a) {
        const uint32_t o = (a - r[CBR]) & 0xFFFF;
        if (o < 512) {
            const uint32_t l = o >> 4;
            if (r[VAL] >> l & 1) {
                c.ciclos += r[CLSR] ? 1 : 2;
            } else {
                const uint32_t dp = l << 4, sp = r[PBR] << 16 | ((r[CBR] + dp) & 0xFFF0);
                c.ciclos += 16 * acesso();
                for (uint32_t n = 0; n < 16; n++) x.cache[dp + n] = m.ler(sp + n);
                r[VAL] |= 1u << l, r[VALT] |= 1u << l;
            }
            return x.cache[o];
        }
        esperar(r[PBR] <= 0x5F ? ROMT : RAMT);
        c.ciclos += acesso();
        return m.ler(r[PBR] << 16 | (a & 0xFFFF));
    }
    uint32_t pipe() {
        const uint32_t v = r[PIPE];
        r[15] = (r[15] + 1) & 0xFFFF;
        r[PIPE] = buscar(r[15]);
        return v;
    }
    void limpar_cache() { r[VAL] = r[VALT] = 0; }

    // ---- desenho
    uint32_t endereco_linha(uint32_t px, uint32_t y, uint32_t& bpp) const {
        uint32_t n = 0;
        switch (r[POR] & 16 ? 3 : r[HT]) {
            case 0: n = ((px & 0xF8) << 1) + ((y & 0xF8) >> 3); break;
            case 1: n = ((px & 0xF8) << 1) + ((px & 0xF8) >> 1) + ((y & 0xF8) >> 3); break;
            case 2: n = ((px & 0xF8) << 1) + (px & 0xF8) + ((y & 0xF8) >> 3); break;
            default: n = ((y & 0x80) << 2) + ((px & 0x80) << 1) + ((y & 0x78) << 1) + ((px & 0x78) >> 3); break;
        }
        bpp = 2u << (r[MD] - (r[MD] >> 1));
        return n * (bpp << 3) + (r[SCBR] << 10) + (y & 7) * 2;
    }
    void despejar(Pixels& p) {
        if (!p.pend) return;
        uint32_t bpp;
        const uint32_t base = endereco_linha((uint8_t)(p.offset << 3), (uint8_t)(p.offset >> 5), bpp);
        const bool cheio = p.pend == 0xFF;
        c.ciclos += bpp * acesso() * (cheio ? 1 : 2);
        for (uint32_t n = 0; n < bpp; n++) {
            uint32_t v = (uint32_t)((p.cor >> n & 0x0101010101010101ull) * 0x0102040810204080ull >> 56);  // o bit n dos 8 pontos
            const uint32_t a = (base + ((n >> 1) << 4) + (n & 1)) & 0x1FFFF;
            if (!cheio) v = (v & p.pend) | (m.ram(a) & ~(uint32_t)p.pend);
            m.por(a, v);
        }
        p.pend = 0;
    }
    void plotar(uint32_t px, uint32_t y) {
        const uint32_t por = r[POR];
        uint32_t cor = r[COLR];
        if (!(por & 1) && !(r[MD] == 3 && !(por & 8) ? cor : cor & 15)) return;
        if ((por & 2) && r[MD] != 3) cor = ((px ^ y) & 1 ? cor >> 4 : cor) & 15;
        const uint16_t o = (uint16_t)((y << 5) + (px >> 3));
        if (o != x.px[0].offset) {
            despejar(x.px[1]);
            x.px[1] = x.px[0];
            x.px[0].pend = 0, x.px[0].offset = o;
        }
        px = (px & 7) ^ 7;
        x.px[0].cor = (x.px[0].cor & ~(0xFFull << (px * 8))) | (uint64_t)cor << (px * 8);
        x.px[0].pend |= (uint8_t)(1 << px);
        if (x.px[0].pend == 0xFF) {
            despejar(x.px[1]);
            x.px[1] = x.px[0];
            x.px[0].pend = 0;
        }
    }
    uint32_t ler_pixel(uint32_t px, uint32_t y) {
        despejar(x.px[1]);
        despejar(x.px[0]);
        uint32_t bpp, v = 0;
        const uint32_t base = endereco_linha(px, y, bpp);
        px = (px & 7) ^ 7;
        c.ciclos += bpp * acesso();
        for (uint32_t n = 0; n < bpp; n++) v |= (m.ram((base + ((n >> 1) << 4) + (n & 1)) & 0x1FFFF) >> px & 1u) << n;
        return v;
    }
    uint32_t cor(uint32_t v) const {
        if (r[POR] & 4) return (r[COLR] & 0xF0) | (v & 0xFF) >> 4;
        if (r[POR] & 8) return (r[COLR] & 0xF0) | (v & 15);
        return v & 0xFF;
    }

    // ---- instruções
    void set(uint32_t n, uint32_t v) {
        r[n] = v & 0xFFFF;
        if (n == 14) r[M14] = 1;
        else if (n == 15) m15 = true;
    }
    uint32_t sr() const { return r[r[FONTE]]; }
    void fim() { r[B] = r[ALT1] = r[ALT2] = 0, r[FONTE] = r[DESTINO] = 0; }
    void sz(uint32_t v) { r[FS] = v >> 15 & 1, r[FZ] = !(v & 0xFFFF); }
    void dar(uint32_t v) { set(r[DESTINO], v), sz(v), fim(); }
    void saltar(bool q) {
        const int8_t d = (int8_t)pipe();
        if (q) set(15, r[15] + (uint32_t)d);
    }

    void instrucao() {
        const uint8_t op = (uint8_t)r[PIPE];
        r[PIPE] = buscar(r[15]);
        executar(op);
        if (r[M14]) r[M14] = 0, rom_pedir();
        if (!m15) r[15] = (r[15] + 1) & 0xFFFF;
        else seq = false;   // o byte já buscado não é o do endereço anterior a R15
    }

    void executar(uint8_t op) {
        const uint32_t n = op & 15;
        const bool alt1 = r[ALT1], alt2 = r[ALT2];
        switch (op >> 4) {
            case 0x0:
                switch (n) {
                    case 0x0:  // stop
                        if (!r[IRQ_MASK]) r[IRQ] = r[LINHA] = 1;
                        r[G] = 0, r[PIPE] = 1, seq = false;
                        if (c.executor) static_cast<Executor*>(c.executor)->sair();
                        return fim();
                    case 0x1: return fim();
                    case 0x2:  // cache
                        if (r[VAL] != r[VALT]) seq = false;
                        if (r[CBR] != (r[15] & 0xFFF0)) r[CBR] = r[15] & 0xFFF0, limpar_cache();
                        return fim();
                    case 0x3: {  // lsr
                        const uint32_t v = sr();
                        r[FC] = v & 1;
                        return dar(v >> 1);
                    }
                    case 0x4: {  // rol
                        const uint32_t v = sr(), q = r[FC];
                        r[FC] = v >> 15;
                        return dar((v << 1 | q) & 0xFFFF);
                    }
                    case 0x5: return saltar(true);
                    case 0x6: return saltar(r[FS] == r[FV]);
                    case 0x7: return saltar(r[FS] != r[FV]);
                    case 0x8: return saltar(!r[FZ]);
                    case 0x9: return saltar(r[FZ]);
                    case 0xA: return saltar(!r[FS]);
                    case 0xB: return saltar(r[FS]);
                    case 0xC: return saltar(!r[FC]);
                    case 0xD: return saltar(r[FC]);
                    case 0xE: return saltar(!r[FV]);
                    default: return saltar(r[FV]);
                }
            case 0x1:  // to / move
                if (!r[B]) r[DESTINO] = n;
                else set(n, sr()), fim();
                return;
            case 0x2: r[FONTE] = r[DESTINO] = n, r[B] = 1; return;  // with
            case 0x3:
                if (n < 12) {  // stw / stb
                    r[RAMADDR] = r[n];
                    const uint32_t v = sr();
                    ram_esc(r[RAMADDR], v);
                    if (!alt1) ram_esc(r[RAMADDR] ^ 1, v >> 8);
                    return fim();
                }
                if (n == 12) {  // loop
                    set(12, r[12] - 1);
                    sz(r[12]);
                    if (!r[FZ]) set(15, r[13]);
                    return fim();
                }
                r[B] = 0;  // alt1, alt2, alt3
                if (n != 14) r[ALT1] = 1;
                if (n != 13) r[ALT2] = 1;
                return;
            case 0x4:
                if (n < 12) {  // ldw / ldb
                    r[RAMADDR] = r[n];
                    uint32_t v = ram_ler(r[RAMADDR]);
                    if (!alt1) v |= ram_ler(r[RAMADDR] ^ 1) << 8;
                    set(r[DESTINO], v);
                    return fim();
                }
                if (n == 12) {  // plot / rpix
                    if (alt1) return dar(ler_pixel(r[1] & 0xFF, r[2] & 0xFF));
                    plotar(r[1] & 0xFF, r[2] & 0xFF);
                    set(1, r[1] + 1);
                    return fim();
                }
                if (n == 13) return dar((sr() >> 8 | sr() << 8) & 0xFFFF);  // swap
                if (n == 14) {  // color / cmode
                    if (!alt1) r[COLR] = cor(sr());
                    else r[POR] = sr() & 31;
                    return fim();
                }
                return dar(~sr() & 0xFFFF);  // not
            case 0x5: {  // add, adc
                const uint32_t a = sr(), b = alt2 ? n : r[n], v = a + b + (alt1 && r[FC]);
                r[FV] = (~(a ^ b) & (b ^ v)) >> 15 & 1;
                r[FC] = v > 0xFFFF;
                return dar(v & 0xFFFF);
            }
            case 0x6: {  // sub, sbc, cmp
                const uint32_t a = sr(), b = alt2 && !alt1 ? n : r[n], v = a - b - (!alt2 && alt1 && !r[FC]);
                r[FV] = ((a ^ b) & (a ^ v)) >> 15 & 1;
                r[FC] = (int32_t)v >= 0;
                sz(v & 0xFFFF);
                if (!alt2 || !alt1) set(r[DESTINO], v);
                return fim();
            }
            case 0x7: {
                if (n == 0) {  // merge
                    const uint32_t v = (r[7] & 0xFF00) | r[8] >> 8;
                    set(r[DESTINO], v);
                    r[FV] = (v & 0xC0C0) != 0, r[FS] = (v & 0x8080) != 0, r[FC] = (v & 0xE0E0) != 0, r[FZ] = (v & 0xF0F0) != 0;
                    return fim();
                }
                const uint32_t b = alt2 ? n : r[n];  // and, bic
                return dar(sr() & (alt1 ? ~b : b));
            }
            case 0x8: {  // mult, umult
                const uint32_t b = alt2 ? n : r[n];
                dar((alt1 ? (uint32_t)(uint8_t)sr() * (uint8_t)b : (uint32_t)((int8_t)sr() * (int8_t)b)) & 0xFFFF);
                c.ciclos += r[CUSTO_M];
                return;
            }
            case 0x9:
                switch (n) {
                    case 0x0: {  // sbk
                        const uint32_t v = sr();
                        ram_esc(r[RAMADDR], v);
                        ram_esc(r[RAMADDR] ^ 1, v >> 8);
                        return fim();
                    }
                    case 0x1: case 0x2: case 0x3: case 0x4: set(11, r[15] + n); return fim();  // link
                    case 0x5: return dar((uint32_t)(int8_t)sr() & 0xFFFF);                     // sex
                    case 0x6: {  // asr, div2
                        const uint32_t v = sr();
                        r[FC] = v & 1;
                        return dar((uint32_t)(((int16_t)v >> 1) + (alt1 ? (int)((v + 1) >> 16) : 0)) & 0xFFFF);
                    }
                    case 0x7: {  // ror
                        const uint32_t v = sr(), q = r[FC];
                        r[FC] = v & 1;
                        return dar(q << 15 | v >> 1);
                    }
                    case 0xE: {  // lob
                        const uint32_t v = sr() & 0xFF;
                        set(r[DESTINO], v);
                        r[FS] = v >> 7, r[FZ] = !v;
                        return fim();
                    }
                    case 0xF: {  // fmult, lmult
                        const uint32_t v = (uint32_t)((int16_t)sr() * (int16_t)r[6]);
                        if (alt1) set(4, v);
                        r[FC] = v >> 15 & 1;
                        dar(v >> 16);
                        c.ciclos += r[CUSTO_F];
                        return;
                    }
                    default:  // jmp, ljmp
                        if (!alt1) {
                            set(15, r[n]);
                        } else {
                            r[PBR] = r[n] & 0x7F;
                            set(15, sr());
                            r[CBR] = r[15] & 0xFFF0;
                            limpar_cache();
                        }
                        return fim();
                }
            case 0xA:  // ibt, lms, sms
            case 0xF:  // iwt, lm, sm
                if (!alt1 && !alt2) {
                    if (op < 0xB0) {
                        set(n, (uint32_t)(int8_t)pipe());
                    } else {
                        const uint32_t lo = pipe();
                        const uint32_t hi = pipe();
                        set(n, hi << 8 | lo);
                    }
                    return fim();
                }
                if (op < 0xB0) {
                    r[RAMADDR] = pipe() << 1;
                } else {
                    const uint32_t lo = pipe();
                    r[RAMADDR] = pipe() << 8 | lo;
                }
                if (alt1) {
                    const uint32_t lo = ram_ler(r[RAMADDR]);
                    set(n, ram_ler(r[RAMADDR] ^ 1) << 8 | lo);
                } else {
                    ram_esc(r[RAMADDR], r[n]);
                    ram_esc(r[RAMADDR] ^ 1, r[n] >> 8);
                }
                return fim();
            case 0xB:  // from, moves
                if (!r[B]) {
                    r[FONTE] = n;
                } else {
                    const uint32_t v = r[n];
                    r[FV] = v >> 7 & 1;
                    dar(v);
                }
                return;
            case 0xC: {
                if (n == 0) {  // hib
                    const uint32_t v = sr() >> 8;
                    set(r[DESTINO], v);
                    r[FS] = v >> 7, r[FZ] = !v;
                    return fim();
                }
                const uint32_t b = alt2 ? n : r[n];  // or, xor
                return dar(alt1 ? sr() ^ b : sr() | b);
            }
            case 0xD:
                if (n < 15) {  // inc
                    set(n, r[n] + 1);
                    sz(r[n]);
                } else if (!alt2) {  // getc
                    r[COLR] = cor(rom_ler());
                } else if (!alt1) {  // ramb
                    esperar(RAMT);
                    r[RAMBR] = sr() & 1;
                } else {  // romb
                    esperar(ROMT);
                    r[ROMBR] = sr() & 0x7F;
                }
                return fim();
            default:  // 0xE
                if (n < 15) {  // dec
                    set(n, r[n] - 1);
                    sz(r[n]);
                    return fim();
                }
                {  // getb, getbh, getbl, getbs
                    const uint32_t v = rom_ler();
                    uint32_t t = v;
                    if (alt1 && alt2) t = (uint32_t)(int8_t)v;
                    else if (alt1) t = v << 8 | (sr() & 0xFF);
                    else if (alt2) t = (sr() & 0xFF00) | v;
                    set(r[DESTINO], t);
                }
                return fim();
        }
    }

    void abrir() {
        if (r[NC]) return;
        r[15] = (c.pc + 1) & 0xFFFF;
        r[PIPE] = m.ler(r[PBR] << 16 | (c.pc & 0xFFFF));
    }
    bool linha(uint32_t a, uint32_t validas) const { return validas >> (((a - r[CBR]) & 0xFFFF) >> 4 & 31) & 1; }
    bool janela(uint32_t a) const { return ((a - r[CBR]) & 0xFFFF) < 512; }
    void fechar() {   // `seq`: o byte buscado é o de R15 - 1, na ROM
        const uint32_t pc = (r[15] - 1) & 0xFFFF;
        const bool manual = janela(pc) && linha(pc, r[VAL]) && !linha(pc, r[VALT]);
        r[NC] = !seq || r[FONTE] || r[DESTINO] || r[ALT1] || r[ALT2] || r[B] || r[M14] || r[PBR] >= 0x60 || manual;
        c.pc = kGsu | r[PBR] << 16 | pc | (r[CLSR] ? kRapido : 0);
        if (janela(r[15]) && linha(r[15], r[VALT]) && janela(pc) && linha(pc, r[VALT])) c.pc |= kNaCache;
    }
    void andar() { abrir(), instrucao(), fechar(); }
};

uint32_t aj_plot(Contexto* c, uint32_t, uint32_t) {
    Cpu<DoCodigo> u{*c, {*c}};
    u.plotar(c->regs[1] & 0xFF, c->regs[2] & 0xFF);
    return 0;
}
uint32_t aj_rpix(Contexto* c, uint32_t, uint32_t) {
    Cpu<DoCodigo> u{*c, {*c}};
    return u.ler_pixel(c->regs[1] & 0xFF, c->regs[2] & 0xFF);
}

// ======================================================================= tradutor
struct Gerar {
    Montador m;
    const Mapa& mapa;
    Bloco& b;
    const uint32_t banco, modo;    // banco do código; bits de modo do PC
    const bool rapido, na_cache;
    uint32_t a = 0;                // endereço da instrução
    uint32_t r15 = 0;              // o que ela vê em R15
    uint32_t ultimo;               // último endereço buscado em sequência
    uint32_t fonte = 0, destino = 0;
    bool alt1 = false, alt2 = false, bb = false, m14 = false;
    bool ok = true;
    bool atraso = false;           // a instrução depois de um desvio: R15 só se sabe rodando

    Gerar(Bloco& bl, const Mapa& mp, uint32_t pc)
        : m(bl), mapa(mp), b(bl), banco(pc & 0xFF0000), modo(pc & (kRapido | kNaCache)), rapido(pc & kRapido), na_cache(pc & kNaCache), ultimo(pc & 0xFFFF) {}

    uint32_t R(uint32_t n) {
        if (n != 15) return m.ler((uint16_t)n);
        if (atraso) ok = false;
        return m.k(r15 & 0xFFFF);
    }
    void W(uint32_t n, uint32_t v) { m.esc((uint16_t)n, v); }
    uint32_t e16(uint32_t v) { return m.ek(v, 0xFFFF); }

    uint8_t byte(uint32_t end) {
        const uint32_t e = banco | (end & 0xFFFF), pg = e >> mapa.bits_pagina, off = e & (mapa.tamanho_pagina() - 1);
        const uint8_t* p = mapa.ler[pg];
        if (!p || end > 0xFFFF) return ok = false, (uint8_t)0;
        bool achou = false;
        for (auto& t : b.trechos)
            if (t.pagina == pg) t.ini = std::min(t.ini, off), t.fim = std::max(t.fim, off + 1), achou = true;
        if (!achou) b.trechos.push_back(Trecho{pg, p, off, off + 1});
        return p[off];
    }

    // ---- tempo
    uint32_t acesso() const { return rapido ? 5 : 6; }
    void esperar(Reg t) {
        const uint32_t d = m.sub(R(t), m.agora());
        m.ciclos_v(m.sel(m.menor_s(m.k(0), d), d, m.k(0)));
    }
    void cobrar() {
        if (na_cache) return m.ciclos(rapido ? 1 : 2);
        esperar(ROMT);
        m.ciclos(acesso());
    }
    void buscar(uint32_t end) {
        ultimo = std::max(ultimo, end);
        if (end > 0xFFFF) ok = false;
        cobrar();
    }
    uint32_t pipe() {   // o byte de agora; busca o seguinte
        if (atraso) return ok = false, 0u;
        const uint32_t v = byte(r15);
        buscar(++r15);
        return v;
    }
    uint32_t janela(uint32_t end) { return e16(m.sub(end, R(CBR))); }
    // 1 se a busca em `end` (valor da IR) não é do mesmo tipo das do bloco.
    uint32_t fora(uint32_t end) {
        const uint32_t o = janela(end);
        if (!na_cache) return m.menor_u(o, m.k(512));
        const uint32_t s = m.shrk(o, 4);
        return m.igualk(m.e(m.menor_u(s, m.k(32)), m.shr(R(VALT), s)), 0);
    }

    // ---- memória
    uint32_t ram_end(uint32_t end) { return m.ou(m.shlk(R(RAMBR), 16), end); }
    uint32_t ram_ler16(uint32_t end) {
        esperar(RAMT);
        return m.ou(m.ler_local(ram_end(end), 8), m.shlk(m.ler_local(ram_end(m.xouk(end, 1)), 8), 8));
    }
    void ram_esc16(uint32_t end, uint32_t v) {
        esperar(RAMT);
        m.esc_local(ram_end(end), m.ek(v, 0xFF), 8);
        m.ciclos(acesso());   // o segundo byte espera o primeiro
        m.esc_local(ram_end(m.xouk(end, 1)), m.shrk(v, 8), 8);
        W(RAMT, m.somak(m.agora(), acesso()));
    }

    // ---- operações
    void set(uint32_t n, uint32_t v) {
        if (n == 15) { ok = false; return; }
        W(n, v);
        if (n == 14) m14 = true;
    }
    uint32_t sr() { return R(fonte); }
    void fim() { bb = alt1 = alt2 = false, fonte = destino = 0; }
    bool limpo() const { return !bb && !alt1 && !alt2 && !fonte && !destino; }
    void sz(uint32_t v) { W(FS, m.shrk(v, 15)), W(FZ, m.igualk(v, 0)); }   // v já com 16 bits
    void dar(uint32_t v) { set(destino, v), sz(v), fim(); }
    void byte_sz(uint32_t v) { set(destino, v), W(FS, m.shrk(v, 7)), W(FZ, m.igualk(v, 0)), fim(); }
    uint32_t cor(uint32_t v) {
        const uint32_t por = R(POR), alto = m.ek(R(COLR), 0xF0);
        return m.sel(m.ek(por, 4), m.ou(alto, m.shrk(v, 4)), m.sel(m.ek(por, 8), m.ou(alto, m.ek(v, 15)), v));
    }
    void depois() {   // o fim da instrução
        if (!m14) return;
        m14 = false;
        W(ROMDR, m.ler8(m.ouk(m.ou(m.shlk(R(ROMBR), 16), R(14)), kGsu)));
        W(ROMT, m.somak(m.agora(), acesso()));
    }

    // Tudo menos desvios, STOP, CACHE e LJMP.
    void executar(uint8_t op) {
        const uint32_t n = op & 15;
        switch (op >> 4) {
            case 0x0:
                if (n == 1) return fim();
                if (n == 3) { const uint32_t v = sr(); W(FC, m.ek(v, 1)); return dar(m.shrk(v, 1)); }
                if (n == 4) {
                    const uint32_t v = sr(), q = R(FC);
                    W(FC, m.shrk(v, 15));
                    return dar(m.ou(e16(m.shlk(v, 1)), q));
                }
                ok = false;
                return;
            case 0x1:
                if (!bb) destino = n;
                else set(n, sr()), fim();
                return;
            case 0x2: fonte = destino = n, bb = true; return;
            case 0x3:
                if (n < 12) {
                    const uint32_t end = R(n), v = sr();
                    W(RAMADDR, end);
                    if (alt1) {
                        esperar(RAMT);
                        W(RAMT, m.somak(m.agora(), acesso()));
                        m.esc_local(ram_end(end), m.ek(v, 0xFF), 8);
                    } else {
                        ram_esc16(end, v);
                    }
                    return fim();
                }
                if (n == 12) { ok = false; return; }
                bb = false;
                if (n != 14) alt1 = true;
                if (n != 13) alt2 = true;
                return;
            case 0x4:
                if (n < 12) {
                    const uint32_t end = R(n);
                    W(RAMADDR, end);
                    if (alt1) esperar(RAMT), set(destino, m.ler_local(ram_end(end), 8));
                    else set(destino, ram_ler16(end));
                    return fim();
                }
                if (n == 12) {
                    if (alt1) return dar(m.ajuda(AjRpix, m.k(0), m.k(0)));
                    m.ajuda(AjPlot, m.k(0), m.k(0));
                    set(1, e16(m.somak(R(1), 1)));
                    return fim();
                }
                if (n == 13) { const uint32_t v = sr(); return dar(m.ou(m.shrk(v, 8), m.shlk(m.ek(v, 0xFF), 8))); }
                if (n == 14) {
                    if (!alt1) W(COLR, cor(m.ek(sr(), 0xFF)));
                    else W(POR, m.ek(sr(), 31));
                    return fim();
                }
                return dar(m.xouk(sr(), 0xFFFF));
            case 0x5: {
                const uint32_t x = sr(), y = alt2 ? m.k(n) : R(n);
                uint32_t v = m.soma(x, y);
                if (alt1) v = m.soma(v, R(FC));
                W(FV, m.ek(m.shrk(m.e(m.nao(m.xou(x, y)), m.xou(y, v)), 15), 1));
                W(FC, m.shrk(v, 16));
                return dar(e16(v));
            }
            case 0x6: {
                const uint32_t x = sr(), y = alt2 && !alt1 ? m.k(n) : R(n);
                uint32_t v = m.sub(x, y);
                if (alt1 && !alt2) v = m.sub(v, m.xouk(R(FC), 1));
                W(FV, m.ek(m.shrk(m.e(m.xou(x, y), m.xou(x, v)), 15), 1));
                W(FC, m.xouk(m.shrk(v, 31), 1));
                v = e16(v);
                if (!alt1 || !alt2) set(destino, v);
                sz(v);
                return fim();
            }
            case 0x7: {
                if (n == 0) {
                    const uint32_t v = m.ou(m.ek(R(7), 0xFF00), m.shrk(R(8), 8));
                    set(destino, v);
                    W(FV, m.difk(m.ek(v, 0xC0C0), 0)), W(FS, m.difk(m.ek(v, 0x8080), 0));
                    W(FC, m.difk(m.ek(v, 0xE0E0), 0)), W(FZ, m.difk(m.ek(v, 0xF0F0), 0));
                    return fim();
                }
                const uint32_t y = alt2 ? m.k(n) : R(n);
                return dar(m.e(sr(), alt1 ? m.nao(y) : y));
            }
            case 0x8: {
                const uint32_t x = sr(), y = alt2 ? m.k(n) : R(n);
                dar(alt1 ? m.mul(m.ek(x, 0xFF), m.ek(y, 0xFF)) : e16(m.mul(m.ext8(x), m.ext8(y))));
                m.ciclos_v(R(CUSTO_M));
                return;
            }
            case 0x9:
                switch (n) {
                    case 0x0: ram_esc16(R(RAMADDR), sr()); return fim();
                    case 0x1: case 0x2: case 0x3: case 0x4: set(11, e16(m.somak(R(15), n))); return fim();
                    case 0x5: return dar(e16(m.ext8(sr())));
                    case 0x6: {
                        const uint32_t v = sr();
                        W(FC, m.ek(v, 1));
                        uint32_t t = m.sark(m.ext16(v), 1);
                        if (alt1) t = m.soma(t, m.shrk(m.somak(v, 1), 16));
                        return dar(e16(t));
                    }
                    case 0x7: {
                        const uint32_t v = sr(), q = R(FC);
                        W(FC, m.ek(v, 1));
                        return dar(m.ou(m.shlk(q, 15), m.shrk(v, 1)));
                    }
                    case 0xE: return byte_sz(m.ek(sr(), 0xFF));
                    case 0xF: {
                        const uint32_t v = m.mul(m.ext16(sr()), m.ext16(R(6)));
                        if (alt1) set(4, e16(v));
                        W(FC, m.ek(m.shrk(v, 15), 1));
                        dar(m.shrk(v, 16));
                        m.ciclos_v(R(CUSTO_F));
                        return;
                    }
                    default: ok = false; return;
                }
            case 0xA: case 0xF: {
                uint32_t v = pipe();
                if (op >= 0xF0) v |= pipe() << 8;
                if (!alt1 && !alt2) {
                    set(n, m.k(op >= 0xF0 ? v : (uint32_t)(int8_t)v & 0xFFFF));
                    return fim();
                }
                if (op < 0xB0) v <<= 1;
                const uint32_t end = m.k(v);
                W(RAMADDR, end);
                if (alt1) set(n, ram_ler16(end));
                else ram_esc16(end, R(n));
                return fim();
            }
            case 0xB:
                if (!bb) {
                    fonte = n;
                } else {
                    const uint32_t v = R(n);
                    W(FV, m.ek(m.shrk(v, 7), 1));
                    dar(v);
                }
                return;
            case 0xC: {
                if (n == 0) return byte_sz(m.shrk(sr(), 8));
                const uint32_t x = sr(), y = alt2 ? m.k(n) : R(n);
                return dar(alt1 ? m.xou(x, y) : m.ou(x, y));
            }
            case 0xD:
                if (n < 15) { const uint32_t v = e16(m.somak(R(n), 1)); set(n, v), sz(v); return fim(); }
                if (!alt2) esperar(ROMT), W(COLR, cor(R(ROMDR)));
                else if (!alt1) esperar(RAMT), W(RAMBR, m.ek(sr(), 1));
                else esperar(ROMT), W(ROMBR, m.ek(sr(), 0x7F));
                return fim();
            default: {
                if (n < 15) { const uint32_t v = e16(m.subk(R(n), 1)); set(n, v), sz(v); return fim(); }
                esperar(ROMT);
                const uint32_t v = R(ROMDR);
                set(destino, alt1 && alt2 ? e16(m.ext8(v)) : alt1 ? m.ou(m.shlk(v, 8), m.ek(sr(), 0xFF)) : alt2 ? m.ou(m.ek(sr(), 0xFF00), v) : v);
                return fim();
            }
        }
    }
};

bool termina(uint8_t op) { return (op >= 0x05 && op <= 0x0F) || op == 0x3C || (op >= 0x98 && op <= 0x9D) || op == 0xFF; }

}  // namespace

void passo(Contexto& c, Barramento* b) {
    if (b) Cpu<PeloBarramento>{c, {c, *b}}.andar();
    else Cpu<Direto>{c, {c}}.andar();
}
void abrir(Contexto& c) { Cpu<Direto>{c, {c}}.abrir(); }
void rom_pedir(Contexto& c) { Cpu<Direto>{c, {c}}.rom_pedir(); }
void fechar(Contexto& c) {
    Cpu<Direto> u{c, {c}};
    u.seq = c.regs[PBR] < 0x60 && c.regs[PIPE] == mem_de(c).ler(c.regs[PBR] << 16 | ((c.regs[15] - 1) & 0xFFFF));
    u.fechar();
}

bool precisa_ram(const Contexto& c) {
    const uint32_t* r = c.regs;
    if ((int32_t)(r[RAMT] - c.ciclos) > 0 || r[PBR] >= 0x60) return true;
    const uint32_t op = r[PIPE];
    if ((op >= 0x30 && op < 0x3C) || (op >= 0x40 && op < 0x4D) || op == 0x90) return true;
    return (r[ALT1] || r[ALT2]) && ((op & 0xF0) == 0xA0 || (op & 0xF0) == 0xF0);
}

void Tradutor::instalar_ajudas(Contexto& c) {
    c.ajudas[AjPlot] = aj_plot;
    c.ajudas[AjRpix] = aj_rpix;
}

bool Tradutor::traduzir(uint32_t pc0, const Mapa& mapa, Bloco& b) {
    b = Bloco{};
    b.pc = pc0;
    if ((pc0 & kFalhou) || (pc0 >> 16 & 0x7F) >= 0x60) return false;
    Gerar g(b, mapa, pc0);
    Montador& m = g.m;
    const uint32_t ini = pc0 & 0xFFFF;
    const auto pc_de = [&](uint32_t a) { return g.banco | (a & 0xFFFF) | g.modo; };

    // A conferência da entrada; os números dependem do último byte e são postos no fim.
    uint32_t k_tam, k_masc = 0;
    if (g.na_cache) {
        const uint32_t s = m.shrk(g.janela(m.k(ini)), 4), limite = k_tam = m.k(0);
        k_masc = m.k(0);
        const uint32_t cabe = m.menor_u(s, limite), tem = m.igual(m.e(m.shr(g.R(VALT), s), k_masc), k_masc);
        m.sai_se(m.igualk(m.e(cabe, tem), 0), pc0 | kFalhou);
    } else {
        const uint32_t o = m.subk(g.janela(m.k(ini + 1)), 512);
        k_tam = m.k(0);
        m.sai_se(m.menor_u(k_tam, o), pc0 | kFalhou);
    }

    uint32_t a = ini;
    bool acabou = false;
    while (b.instrucoes < 48 && !acabou) {
        // Um grupo: prefixos e a operação, ou um desvio com a instrução depois dele.
        const size_t ninsts = b.insts.size();
        const auto trechos = b.trechos;
        const uint32_t ultimo = g.ultimo;
        uint32_t p = a, n = 0;
        do {
            const uint8_t op = g.byte(p);
            n++;
            if (!g.ok) break;
            if (!termina(op)) {
                g.r15 = p + 1;
                g.buscar(p + 1);
                g.executar(op);
                g.depois();
                p = g.r15;
                continue;
            }
            // ---- desvio. A linha do destino é conferida antes, com o estado ainda no começo do desvio.
            if (n != 1) { g.ok = false; break; }
            const uint32_t R12 = 12;
            uint32_t cond = 0, segue = 0, alvo = 0;   // valores da IR
            uint32_t k_segue = 0, k_alvo = ~0u;       // endereços conhecidos
            uint32_t novo12 = 0, bytes = 1;
            bool sempre = false;
            if (op < 0x10) {
                k_segue = p + 3, k_alvo = (p + 2 + (uint32_t)(int32_t)(int8_t)g.byte(p + 1)) & 0xFFFF, bytes = 2;
                const auto nao = [&](uint32_t v) { return m.xouk(v, 1); };
                switch (op) {
                    case 0x5: sempre = true; break;
                    case 0x6: cond = m.igual(g.R(FS), g.R(FV)); break;
                    case 0x7: cond = m.dif(g.R(FS), g.R(FV)); break;
                    case 0x8: cond = nao(g.R(FZ)); break;
                    case 0x9: cond = g.R(FZ); break;
                    case 0xA: cond = nao(g.R(FS)); break;
                    case 0xB: cond = g.R(FS); break;
                    case 0xC: cond = nao(g.R(FC)); break;
                    case 0xD: cond = g.R(FC); break;
                    case 0xE: cond = nao(g.R(FV)); break;
                    default: cond = g.R(FV); break;
                }
                alvo = m.k(k_alvo);
            } else if (op == 0x3C) {
                k_segue = p + 2;
                novo12 = g.e16(m.subk(g.R(R12), 1));
                cond = m.difk(novo12, 0);
                alvo = g.R(13);
            } else if (op == 0xFF) {
                sempre = true, bytes = 3;
                k_alvo = g.byte(p + 1) | g.byte(p + 2) << 8;
                alvo = m.k(k_alvo);
            } else {
                sempre = true;
                alvo = g.R(op & 15);
            }
            if (k_segue > 0xFFFF) g.ok = false;
            const uint8_t seguinte = g.byte(p + bytes);
            if (!g.ok || termina(seguinte) || seguinte == 0 || seguinte == 2) { g.ok = false; break; }
            segue = m.k(k_segue);
            const uint32_t prox = sempre ? alvo : m.sel(cond, alvo, segue);
            // Destinos dentro do que a entrada já conferiu não precisam de mais nada.
            const uint32_t fim_linha = g.na_cache ? std::max(g.ultimo, p + bytes) | 15 : std::max(g.ultimo, p + bytes);
            const uint32_t ini_linha = g.na_cache ? ini & ~15u : ini + 1;
            const auto visto = [&](uint32_t e) { return e >= ini_linha && e <= fim_linha; };
            if (!((sempre || visto(k_segue)) && k_alvo != ~0u && visto(k_alvo))) m.sai_se(g.fora(prox), pc_de(p) | kFalhou);
            for (uint32_t q = 1; q <= bytes; q++) g.buscar(p + q);
            if (op == 0x3C) g.W(R12, novo12), g.sz(novo12);
            g.cobrar();   // a busca no destino, antes da instrução seguinte
            n++;
            g.atraso = true;
            g.executar(seguinte);
            g.depois();
            if (!g.ok || !g.limpo()) { g.ok = false; break; }
            if (sempre) {
                if (k_alvo != ~0u) m.sai_k(pc_de(k_alvo));
                else m.sai(m.ouk(alvo, pc_de(0)));
            } else if (k_alvo != ~0u) {
                m.sai_se(cond, pc_de(k_alvo));
                m.sai_k(pc_de(k_segue));
            } else {   // LOOP: quase sempre para o começo do próprio bloco
                m.sai_se(m.e(cond, m.igualk(alvo, ini)), pc0);
                m.sai_se(m.xouk(cond, 1), pc_de(k_segue));
                m.sai(m.ouk(alvo, pc_de(0)));
            }
            acabou = true;
        } while (g.ok && !acabou && !g.limpo() && n < 8);
        if (!g.ok || (!acabou && !g.limpo())) {   // desfaz o grupo: fica para o interpretador
            b.insts.resize(ninsts);
            b.trechos = trechos;
            g.ultimo = ultimo;
            break;
        }
        a = p;
        b.instrucoes += n;
    }
    if (!b.instrucoes) return false;
    if (!acabou) m.sai_k(pc_de(a));
    b.bytes = g.ultimo - ini + 1;
    if (g.na_cache) {
        const uint32_t linhas = (g.ultimo >> 4) - (ini >> 4) + 1;
        b.insts[k_tam].a = linhas > 32 ? 0 : 33 - linhas;
        b.insts[k_masc].a = linhas >= 32 ? ~0u : (1u << linhas) - 1;
    } else {
        b.insts[k_tam].a = 0x10000 - (g.ultimo - ini) - 512;
    }
    return true;
}

bool Interpretador::ocupado(const Contexto& c) const {
    const uint32_t* r = c.regs;
    if (r[NC] || (c.pc & kFalhou)) return true;
    const uint32_t o = (c.pc + 1 - r[CBR]) & 0xFFFF;
    return o < 512 && !(r[VALT] >> (o >> 4) & 1);
}

bool Interpretador::iguais(const Contexto& a, const Contexto& b) const {
    constexpr uint32_t masc = ~(kNaCache | kFalhou);
    if ((a.pc & masc) != (b.pc & masc)) return false;
    for (int k = 0; k < kComparados; k++)
        if (k != 15 && a.regs[k] != b.regs[k]) return false;
    return !a.regs[NC] || (a.regs[15] == b.regs[15] && a.regs[PIPE] == b.regs[PIPE]);
}

std::string Interpretador::registradores(const Contexto& c) const {
    std::string s;
    char t[96];
    for (int k = 0; k < 15; k++) std::snprintf(t, sizeof t, "R%d=%04X ", k, c.regs[k]), s += t;
    std::snprintf(t, sizeof t, "PC=%07X NC=%u z%u c%u s%u v%u ciclos=%u", c.pc, c.regs[NC], c.regs[FZ], c.regs[FC], c.regs[FS], c.regs[FV], c.ciclos);
    s += t;
    std::snprintf(t, sizeof t, " ROMT=%d RAMT=%d", (int)(c.regs[ROMT] - c.ciclos), (int)(c.regs[RAMT] - c.ciclos));
    return s + t;
}

std::string Interpretador::desmontar(uint32_t pc, Barramento& b) const {
    char t[64];
    const uint32_t e = pc & 0xFFFFFF;
    std::snprintf(t, sizeof t, "%02X:%04X  %02X %02X %02X", pc >> 16 & 0x7F, pc & 0xFFFF, b.espiar(e), b.espiar(e + 1), b.espiar(e + 2));
    return t;
}

}  // namespace rhemu::snes_chips::gsu
