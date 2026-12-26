// RH-Emu — SuperFX (GSU) do SNES: Star Fox, Yoshi's Island, Doom, Stunt Race FX. Reescrito a partir do ares
// (ares/component/processor/gsu e ares/sfc/coprocessor/superfx, ISC, third_party/ares/ORIGEM.md), com registradores comuns
// no lugar dos tipos do projeto e sem thread própria: o chip anda até o relógio do console (chips.hpp).
//
// A diferença do ares: quando a CPU tira a RAM do jogo do chip (SCMR.RAN = 0), ele para antes da instrução que precisa
// dela, em vez de parar no meio. A ROM não muda, então a leitura dela não espera (SCMR.RON só vale para os vetores).
#include <algorithm>
#include <cstring>

#include "chips.hpp"

namespace rhemu::snes_chips {
namespace {

class SuperFx final : public Chip {
public:
    explicit SuperFx(Snes* s) : Chip(s) {}
    const char* nome() const override { return "SuperFX"; }

    void ligar() override {
        std::memset(static_cast<void*>(&e_), 0, sizeof e_);
        e_.vcr = 4;
        e_.pipeline = 0x01;  // nop
        e_.px[0].offset = e_.px[1].offset = 0xFFFF;
        e_.ron = false;
        vetores();
    }
    bool irq() const override { return e_.linha; }

    bool pagina(uint32_t e, const uint8_t*& p) const override {
        const uint32_t b = e >> 16, a = e & 0xFFFF;
        p = nullptr;
        if (!(b & 0x40)) {
            if (e == 0x00F000) p = pag_f_;
            else if (a >= 0x8000) p = rom() + (((b & 0x3F) << 15 | (a & 0x7FFF)) & mascara_rom());
        } else if ((b & 0x7F) < 0x60) {
            p = rom() + (((b & 0x1F) << 16 | a) & mascara_rom());
        }
        return true;
    }

    int ler(uint32_t e) override {
        const uint32_t b = e >> 16, a = e & 0xFFFF;
        if (!(b & 0x40)) {
            if (a >= 0x3000 && a < 0x3500) return andar(snes_->cycles), ler_reg(a);
            if (a >= 0x6000 && a < 0x8000) return ler_ram(a & 0x1FFF);
            if (a < 0x8000) return aberto();
        } else if ((b & 0x7E) == 0x70) {
            return ler_ram(e & 0x1FFFF);
        }
        const uint8_t* p;
        pagina(e & ~0xFFFu, p);
        return p ? p[e & 0xFFF] : aberto();
    }
    bool esc(uint32_t e, uint8_t v) override {
        const uint32_t b = e >> 16, a = e & 0xFFFF;
        if (!(b & 0x40)) {
            if (a >= 0x3000 && a < 0x3500) andar(snes_->cycles), esc_reg(a, v);
            else if (a >= 0x6000 && a < 0x8000) esc_ram(a & 0x1FFF, v);
        } else if ((b & 0x7E) == 0x70) {
            esc_ram(e & 0x1FFFF, v);
        }
        return true;
    }

    void andar(uint64_t ate) override {
        while (e_.g && e_.relogio < ate) {
            if (!e_.ran && precisa_ram()) break;
            instrucao();
        }
        if (e_.relogio < ate) {
            if (!e_.g && (e_.romcl || e_.ramcl)) passo((uint32_t)std::min<uint64_t>(ate - e_.relogio, 64));
            e_.relogio = std::max(e_.relogio, ate);
        }
    }

    void estado(StateHandler* sh) override {
        sh_handleByteArray(sh, reinterpret_cast<uint8_t*>(&e_), sizeof e_);
        if (!sh->saving) vetores();
    }

private:
    struct Pixels {
        uint16_t offset;
        uint8_t pend;
        uint8_t cor[8];
    };
    struct Estado {
        uint64_t relogio;
        uint32_t romcl, ramcl;
        uint16_t r[16];
        uint16_t ramaddr, cbr, ramar;
        uint8_t pipeline, pbr, rombr, scbr, colr, vcr, romdr, ramdr;
        uint8_t fonte, destino;                 // FROM / TO
        bool m14, m15;                          // R14 e R15 escritos nesta instrução
        bool z, cy, s, ov, g, lendo, alt1, alt2, il, ih, b, irq;
        bool rambr, bramr, clsr, irq_mask, ms0, ron, ran, linha;
        uint8_t ht, md;                         // SCMR
        bool obj, metade_alta, nibble_alto, dither, transparente;  // POR
        bool valida[32];
        uint8_t cache[512];
        Pixels px[2];
    } e_{};
    uint8_t pag_f_[4096] = {};  // $00:F000 com os vetores que a CPU vê enquanto o chip está com a ROM

    void vetores() {
        std::memcpy(pag_f_, rom() + (0x7000 & mascara_rom()), sizeof pag_f_);
        if (!e_.g || !e_.ron) return;
        static constexpr uint8_t v[16] = {0, 1, 0, 1, 4, 1, 0, 1, 0, 1, 8, 1, 0, 1, 12, 1};
        std::memcpy(pag_f_ + 0xFE0, v, 16);
        std::memcpy(pag_f_ + 0xFF0, v, 16);
    }

    uint8_t* ram() const { return snes_->cart->ram; }
    uint32_t mascara_ram() const { return snes_->cart->ramSize - 1; }

    int ler_ram(uint32_t a) {
        andar(snes_->cycles);
        if (e_.g && e_.ran) return aberto();
        return ram()[a & mascara_ram()];
    }
    void esc_ram(uint32_t a, uint8_t v) {
        andar(snes_->cycles);
        ram()[a & mascara_ram()] = v;
    }

    // ---- registradores vistos pela CPU
    uint8_t ler_reg(uint32_t a) {
        a &= 0x3FF;
        if (a >= 0x100 && a < 0x300) return e_.cache[(a - 0x100 + e_.cbr) & 511];
        if (a < 0x20) return (uint8_t)(e_.r[a >> 1] >> ((a & 1) << 3));
        switch (a) {
            case 0x30: return (uint8_t)(e_.z << 1 | e_.cy << 2 | e_.s << 3 | e_.ov << 4 | e_.g << 5 | e_.lendo << 6);
            case 0x31: {
                const uint8_t v = (uint8_t)(e_.alt1 | e_.alt2 << 1 | e_.il << 2 | e_.ih << 3 | e_.b << 4 | e_.irq << 7);
                e_.irq = e_.linha = false;
                return v;
            }
            case 0x34: return e_.pbr;
            case 0x36: return e_.rombr;
            case 0x3B: return e_.vcr;
            case 0x3C: return e_.rambr;
            case 0x3E: return (uint8_t)e_.cbr;
            case 0x3F: return (uint8_t)(e_.cbr >> 8);
        }
        return 0;
    }
    void esc_reg(uint32_t a, uint8_t v) {
        a &= 0x3FF;
        if (a >= 0x100 && a < 0x300) {
            const uint32_t i = (a - 0x100 + e_.cbr) & 511;
            e_.cache[i] = v;
            if ((i & 15) == 15) e_.valida[i >> 4] = true;
            return;
        }
        if (a < 0x20) {
            const unsigned n = a >> 1;
            set(n, a & 1 ? v << 8 | (e_.r[n] & 0xFF) : (e_.r[n] & 0xFF00) | v);
            if (n == 14) rom_pedir();
            if (a == 0x1F) e_.g = true, vetores();
            return;
        }
        switch (a) {
            case 0x30: {
                const bool antes = e_.g;
                e_.z = v & 2, e_.cy = v & 4, e_.s = v & 8, e_.ov = v & 16, e_.g = v & 32, e_.lendo = v & 64;
                if (antes && !e_.g) e_.cbr = 0, limpar_cache();
                vetores();
                break;
            }
            case 0x31:
                e_.alt1 = v & 1, e_.alt2 = v & 2, e_.il = v & 4, e_.ih = v & 8, e_.b = v & 16, e_.irq = v & 128;
                break;
            case 0x33: e_.bramr = v & 1; break;
            case 0x34: e_.pbr = v & 0x7F, limpar_cache(); break;
            case 0x37: e_.irq_mask = v & 0x80, e_.ms0 = v & 0x20; break;
            case 0x38: e_.scbr = v; break;
            case 0x39: e_.clsr = v & 1; break;
            case 0x3A:
                e_.ht = (uint8_t)((v & 0x20 ? 2 : 0) | (v & 4 ? 1 : 0)), e_.md = v & 3;
                e_.ron = v & 0x10, e_.ran = v & 8;
                vetores();
                break;
        }
    }

    // ---- tempo e memória do chip
    void passo(uint32_t n) {
        if (e_.romcl) {
            e_.romcl -= std::min(n, e_.romcl);
            if (!e_.romcl) e_.lendo = false, e_.romdr = mem((uint32_t)e_.rombr << 16 | e_.r[14]);
        }
        if (e_.ramcl) {
            e_.ramcl -= std::min(n, e_.ramcl);
            if (!e_.ramcl) ram()[((uint32_t)e_.rambr << 16 | e_.ramar) & mascara_ram()] = e_.ramdr;
        }
        e_.relogio += n;
    }
    uint32_t acesso() const { return e_.clsr ? 5 : 6; }

    uint8_t mem(uint32_t e) const {
        if (e < 0x400000) return rom()[((e & 0x3F0000) >> 1 | (e & 0x7FFF)) & mascara_rom()];
        if (e < 0x600000) return rom()[e & 0x1FFFFF & mascara_rom()];
        if ((e & 0xFE0000) == 0x700000) return ram()[e & 0x1FFFF & mascara_ram()];
        return 0;
    }
    uint8_t buscar(uint16_t a) {
        const uint16_t o = (uint16_t)(a - e_.cbr);
        if (o < 512) {
            if (e_.valida[o >> 4]) {
                passo(e_.clsr ? 1 : 2);
            } else {
                const uint32_t dp = o & 0x1F0, sp = (uint32_t)e_.pbr << 16 | ((e_.cbr + dp) & 0xFFF0);
                for (uint32_t n = 0; n < 16; n++) passo(acesso()), e_.cache[dp + n] = mem(sp + n);
                e_.valida[o >> 4] = true;
            }
            return e_.cache[o];
        }
        if (e_.pbr <= 0x5F) rom_esperar();
        else ram_esperar();
        passo(acesso());
        return mem((uint32_t)e_.pbr << 16 | a);
    }
    void limpar_cache() { std::memset(e_.valida, 0, sizeof e_.valida); }
    void rom_pedir() { e_.lendo = true, e_.romcl = acesso(); }
    void rom_esperar() { if (e_.romcl) passo(e_.romcl); }
    void ram_esperar() { if (e_.ramcl) passo(e_.ramcl); }
    uint8_t rom_ler() { return rom_esperar(), e_.romdr; }
    uint8_t ram_ler(uint32_t a) { return ram_esperar(), mem(0x700000 | (uint32_t)e_.rambr << 16 | (a & 0xFFFF)); }
    void ram_esc(uint32_t a, uint32_t v) {
        ram_esperar();
        e_.ramcl = acesso(), e_.ramar = (uint16_t)a, e_.ramdr = (uint8_t)v;
    }
    uint8_t pipe() {
        const uint8_t v = e_.pipeline;
        e_.pipeline = buscar(++e_.r[15]);
        e_.m15 = false;
        return v;
    }
    // A próxima instrução pode mexer na RAM do jogo (ou ser lida dela)?
    bool precisa_ram() const {
        if (e_.ramcl || e_.pbr >= 0x60) return true;
        const uint8_t op = e_.pipeline;
        if (op >= 0x30 && op < 0x3C) return true;
        if (op >= 0x40 && op < 0x4D) return true;
        if (op == 0x90) return true;
        return (e_.alt1 || e_.alt2) && ((op & 0xF0) == 0xA0 || (op & 0xF0) == 0xF0);
    }

    // ---- desenho
    uint8_t cor(uint8_t v) const {
        if (e_.nibble_alto) return (uint8_t)((e_.colr & 0xF0) | v >> 4);
        if (e_.metade_alta) return (uint8_t)((e_.colr & 0xF0) | (v & 15));
        return v;
    }
    uint32_t endereco_linha(uint32_t x, uint32_t y, uint32_t& bpp) const {
        uint32_t c = 0;
        switch (e_.obj ? 3 : e_.ht) {
            case 0: c = ((x & 0xF8) << 1) + ((y & 0xF8) >> 3); break;
            case 1: c = ((x & 0xF8) << 1) + ((x & 0xF8) >> 1) + ((y & 0xF8) >> 3); break;
            case 2: c = ((x & 0xF8) << 1) + (x & 0xF8) + ((y & 0xF8) >> 3); break;
            case 3: c = ((y & 0x80) << 2) + ((x & 0x80) << 1) + ((y & 0x78) << 1) + ((x & 0x78) >> 3); break;
        }
        bpp = 2u << (e_.md - (e_.md >> 1));
        return c * (bpp << 3) + ((uint32_t)e_.scbr << 10) + (y & 7) * 2;
    }
    void despejar(Pixels& p) {
        if (!p.pend) return;
        uint32_t bpp;
        const uint32_t base = endereco_linha((uint8_t)(p.offset << 3), (uint8_t)(p.offset >> 5), bpp);
        for (uint32_t n = 0; n < bpp; n++) {
            uint8_t v = 0;
            for (uint32_t x = 0; x < 8; x++) v |= (uint8_t)((p.cor[x] >> n & 1) << x);
            const uint32_t a = (base + ((n >> 1) << 4) + (n & 1)) & 0x1FFFF;
            if (p.pend != 0xFF) {
                passo(acesso());
                v = (uint8_t)((v & p.pend) | (ram()[a & mascara_ram()] & ~p.pend));
            }
            passo(acesso());
            ram()[a & mascara_ram()] = v;
        }
        p.pend = 0;
    }
    void plotar(uint8_t x, uint8_t y) {
        if (!e_.transparente) {
            if (e_.md == 3 && !e_.metade_alta) {
                if (!e_.colr) return;
            } else if (!(e_.colr & 15)) {
                return;
            }
        }
        uint8_t c = e_.colr;
        if (e_.dither && e_.md != 3) c = ((x ^ y) & 1 ? c >> 4 : c) & 15;
        const uint16_t o = (uint16_t)((y << 5) + (x >> 3));
        if (o != e_.px[0].offset) {
            despejar(e_.px[1]);
            e_.px[1] = e_.px[0];
            e_.px[0].pend = 0, e_.px[0].offset = o;
        }
        x = (x & 7) ^ 7;
        e_.px[0].cor[x] = c;
        e_.px[0].pend |= (uint8_t)(1 << x);
        if (e_.px[0].pend == 0xFF) {
            despejar(e_.px[1]);
            e_.px[1] = e_.px[0];
            e_.px[0].pend = 0;
        }
    }
    uint8_t ler_pixel(uint8_t x, uint8_t y) {
        despejar(e_.px[1]);
        despejar(e_.px[0]);
        uint32_t bpp;
        const uint32_t base = endereco_linha(x, y, bpp);
        x = (x & 7) ^ 7;
        uint8_t v = 0;
        for (uint32_t n = 0; n < bpp; n++) {
            passo(acesso());
            v |= (uint8_t)((ram()[(base + ((n >> 1) << 4) + (n & 1)) & 0x1FFFF & mascara_ram()] >> x & 1) << n);
        }
        return v;
    }

    // ---- instruções
    void set(unsigned n, uint32_t v) {
        e_.r[n] = (uint16_t)v;
        if (n == 14) e_.m14 = true;
        else if (n == 15) e_.m15 = true;
    }
    uint16_t sr() const { return e_.r[e_.fonte]; }
    void fim() { e_.b = e_.alt1 = e_.alt2 = false, e_.fonte = e_.destino = 0; }
    void sz(uint32_t v) { e_.s = v & 0x8000, e_.z = !(v & 0xFFFF); }
    void dar(uint32_t v) { set(e_.destino, v), sz(v), fim(); }

    void instrucao() {
        const uint8_t op = e_.pipeline;
        e_.pipeline = buscar(e_.r[15]);
        e_.m15 = false;
        executar(op);
        if (e_.m14) e_.m14 = false, rom_pedir();
        if (e_.m15) e_.m15 = false;
        else e_.r[15]++;
    }
    void saltar(bool c) {
        const int8_t d = (int8_t)pipe();
        if (c) set(15, e_.r[15] + d);
    }

    void executar(uint8_t op) {
        const unsigned n = op & 15;
        switch (op >> 4) {
            case 0x0:
                switch (n) {
                    case 0x0:  // stop
                        if (!e_.irq_mask) e_.irq = e_.linha = true;
                        e_.g = false, e_.pipeline = 1;
                        fim();
                        vetores();
                        return;
                    case 0x1: return fim();
                    case 0x2:  // cache
                        if (e_.cbr != (e_.r[15] & 0xFFF0)) e_.cbr = e_.r[15] & 0xFFF0, limpar_cache();
                        return fim();
                    case 0x3: {  // lsr
                        const uint16_t v = sr();
                        e_.cy = v & 1;
                        return dar(v >> 1);
                    }
                    case 0x4: {  // rol
                        const uint16_t v = sr();
                        const bool c = e_.cy;
                        e_.cy = v >> 15;
                        return dar((v << 1 | c) & 0xFFFF);
                    }
                    case 0x5: return saltar(true);
                    case 0x6: return saltar(e_.s == e_.ov);
                    case 0x7: return saltar(e_.s != e_.ov);
                    case 0x8: return saltar(!e_.z);
                    case 0x9: return saltar(e_.z);
                    case 0xA: return saltar(!e_.s);
                    case 0xB: return saltar(e_.s);
                    case 0xC: return saltar(!e_.cy);
                    case 0xD: return saltar(e_.cy);
                    case 0xE: return saltar(!e_.ov);
                    default: return saltar(e_.ov);
                }
            case 0x1:  // to / move
                if (!e_.b) e_.destino = (uint8_t)n;
                else set(n, sr()), fim();
                return;
            case 0x2: e_.fonte = e_.destino = (uint8_t)n, e_.b = true; return;  // with
            case 0x3:
                if (n < 12) {  // stw / stb
                    e_.ramaddr = e_.r[n];
                    const uint16_t v = sr();
                    ram_esc(e_.ramaddr, v);
                    if (!e_.alt1) ram_esc(e_.ramaddr ^ 1, v >> 8);
                    return fim();
                }
                if (n == 12) {  // loop
                    set(12, e_.r[12] - 1);
                    sz(e_.r[12]);
                    if (!e_.z) set(15, e_.r[13]);
                    return fim();
                }
                e_.b = false;  // alt1, alt2, alt3
                if (n != 14) e_.alt1 = true;
                if (n != 13) e_.alt2 = true;
                return;
            case 0x4:
                if (n < 12) {  // ldw / ldb
                    e_.ramaddr = e_.r[n];
                    uint32_t v = ram_ler(e_.ramaddr);
                    if (!e_.alt1) v |= (uint32_t)ram_ler(e_.ramaddr ^ 1) << 8;
                    set(e_.destino, v);
                    return fim();
                }
                if (n == 12) {  // plot / rpix
                    if (e_.alt1) return dar(ler_pixel((uint8_t)e_.r[1], (uint8_t)e_.r[2]));
                    plotar((uint8_t)e_.r[1], (uint8_t)e_.r[2]);
                    set(1, e_.r[1] + 1);
                    return fim();
                }
                if (n == 13) return dar((sr() >> 8 | sr() << 8) & 0xFFFF);  // swap
                if (n == 14) {  // color / cmode
                    const uint8_t v = (uint8_t)sr();
                    if (!e_.alt1) e_.colr = cor(v);
                    else e_.obj = v & 16, e_.metade_alta = v & 8, e_.nibble_alto = v & 4, e_.dither = v & 2, e_.transparente = v & 1;
                    return fim();
                }
                return dar(~sr() & 0xFFFF);  // not
            case 0x5: {  // add, adc
                const uint32_t a = sr(), b = e_.alt2 ? n : e_.r[n], r = a + b + (e_.alt1 && e_.cy);
                e_.ov = ~(a ^ b) & (b ^ r) & 0x8000;
                e_.cy = r > 0xFFFF;
                return dar(r & 0xFFFF);
            }
            case 0x6: {  // sub, sbc, cmp
                const int32_t a = sr(), b = e_.alt2 && !e_.alt1 ? (int32_t)n : e_.r[n];
                const int32_t r = a - b - (!e_.alt2 && e_.alt1 && !e_.cy);
                e_.ov = (a ^ b) & (a ^ r) & 0x8000;
                e_.cy = r >= 0;
                sz((uint32_t)r & 0xFFFF);
                if (!e_.alt2 || !e_.alt1) set(e_.destino, (uint32_t)r);
                return fim();
            }
            case 0x7: {
                if (n == 0) {  // merge
                    const uint32_t v = (e_.r[7] & 0xFF00) | e_.r[8] >> 8;
                    set(e_.destino, v);
                    e_.ov = v & 0xC0C0, e_.s = v & 0x8080, e_.cy = v & 0xE0E0, e_.z = v & 0xF0F0;
                    return fim();
                }
                const uint32_t b = e_.alt2 ? n : e_.r[n];  // and, bic
                return dar(sr() & (e_.alt1 ? ~b : b));
            }
            case 0x8: {  // mult, umult
                const uint32_t b = e_.alt2 ? n : e_.r[n];
                const uint32_t v = e_.alt1 ? (uint32_t)(uint8_t)sr() * (uint8_t)b : (uint32_t)((int8_t)sr() * (int8_t)b);
                dar(v & 0xFFFF);
                if (!e_.ms0) passo(e_.clsr ? 1 : 2);
                return;
            }
            case 0x9:
                switch (n) {
                    case 0x0: {  // sbk
                        const uint16_t v = sr();
                        ram_esc(e_.ramaddr, v);
                        ram_esc(e_.ramaddr ^ 1, v >> 8);
                        return fim();
                    }
                    case 0x1: case 0x2: case 0x3: case 0x4: set(11, e_.r[15] + n); return fim();  // link
                    case 0x5: return dar((uint32_t)(int8_t)sr() & 0xFFFF);                        // sex
                    case 0x6: {  // asr, div2
                        const uint16_t v = sr();
                        e_.cy = v & 1;
                        return dar((uint32_t)(((int16_t)v >> 1) + (e_.alt1 ? (v + 1) >> 16 : 0)) & 0xFFFF);
                    }
                    case 0x7: {  // ror
                        const uint16_t v = sr();
                        const uint32_t r = (uint32_t)e_.cy << 15 | v >> 1;
                        e_.cy = v & 1;
                        return dar(r);
                    }
                    case 0xE: {  // lob
                        const uint8_t v = (uint8_t)sr();
                        set(e_.destino, v);
                        e_.s = v & 0x80, e_.z = !v;
                        return fim();
                    }
                    case 0xF: {  // fmult, lmult
                        const uint32_t r = (uint32_t)((int16_t)sr() * (int16_t)e_.r[6]);
                        if (e_.alt1) set(4, r);
                        const uint32_t v = r >> 16;
                        e_.cy = r & 0x8000;
                        dar(v);
                        passo((e_.ms0 ? 3 : 7) * (e_.clsr ? 1 : 2));
                        return;
                    }
                    default:  // jmp, ljmp
                        if (!e_.alt1) {
                            set(15, e_.r[n]);
                        } else {
                            e_.pbr = e_.r[n] & 0x7F;
                            set(15, sr());
                            e_.cbr = e_.r[15] & 0xFFF0;
                            limpar_cache();
                        }
                        return fim();
                }
            case 0xA:  // ibt, lms, sms
            case 0xF:  // iwt, lm, sm
                if (!e_.alt1 && !e_.alt2) {
                    if (op < 0xB0) {
                        set(n, (uint32_t)(int8_t)pipe());
                    } else {
                        const uint8_t lo = pipe();
                        const uint8_t hi = pipe();
                        set(n, hi << 8 | lo);
                    }
                    return fim();
                }
                if (op < 0xB0) {
                    e_.ramaddr = (uint16_t)(pipe() << 1);
                } else {
                    const uint8_t lo = pipe();
                    e_.ramaddr = (uint16_t)(pipe() << 8 | lo);
                }
                if (e_.alt1) {
                    const uint8_t lo = ram_ler(e_.ramaddr);
                    set(n, ram_ler(e_.ramaddr ^ 1) << 8 | lo);
                } else {
                    ram_esc(e_.ramaddr, e_.r[n]);
                    ram_esc(e_.ramaddr ^ 1, e_.r[n] >> 8);
                }
                return fim();
            case 0xB:  // from, moves
                if (!e_.b) {
                    e_.fonte = (uint8_t)n;
                } else {
                    const uint16_t v = e_.r[n];
                    e_.ov = v & 0x80;
                    dar(v);
                }
                return;
            case 0xC: {
                if (n == 0) {  // hib
                    const uint8_t v = (uint8_t)(sr() >> 8);
                    set(e_.destino, v);
                    e_.s = v & 0x80, e_.z = !v;
                    return fim();
                }
                const uint32_t b = e_.alt2 ? n : e_.r[n];  // or, xor
                return dar(e_.alt1 ? sr() ^ b : sr() | b);
            }
            case 0xD:
                if (n < 15) {  // inc
                    set(n, e_.r[n] + 1);
                    sz(e_.r[n]);
                } else if (!e_.alt2) {  // getc
                    e_.colr = cor(rom_ler());
                } else if (!e_.alt1) {  // ramb
                    ram_esperar();
                    e_.rambr = sr() & 1;
                } else {  // romb
                    rom_esperar();
                    e_.rombr = sr() & 0x7F;
                }
                return fim();
            default:  // 0xE
                if (n < 15) {  // dec
                    set(n, e_.r[n] - 1);
                    sz(e_.r[n]);
                    return fim();
                }
                {  // getb, getbh, getbl, getbs
                    const uint8_t v = rom_ler();
                    uint32_t r = v;
                    if (e_.alt1 && e_.alt2) r = (uint32_t)(int8_t)v;
                    else if (e_.alt1) r = v << 8 | (sr() & 0xFF);
                    else if (e_.alt2) r = (sr() & 0xFF00) | v;
                    set(e_.destino, r);
                }
                return fim();
        }
    }
};

}  // namespace

std::unique_ptr<Chip> criar_superfx(Snes* s) { return std::make_unique<SuperFx>(s); }

}  // namespace rhemu::snes_chips
