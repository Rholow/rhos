// RH-Emu — SA-1 do SNES: Super Mario RPG, Kirby Super Star, Kirby's Dream Land 3 e outros. Um segundo 65C816 a 10,74 MHz
// com RAM própria, DMA, contas e temporizador. Reescrito a partir do ares (ares/sfc/coprocessor/sa1, ISC,
// third_party/ares/ORIGEM.md); a CPU é a do LakeSnes (cpu.c, MIT), a mesma que serve de referência do 65C816.
//
// A diferença do ares: a espera do SA-1 quando a CPU usa a mesma memória no mesmo ciclo não é contada (a CPU do RH-Emu é
// traduzida em blocos e o endereço do ciclo não existe). O SA-1 fica um pouco mais rápido que o do console.
#include <algorithm>
#include <cstring>

#include "chips.hpp"

extern "C" {
#include "cpu.h"
}

namespace rhemu::snes_chips {
namespace {

inline void byte16(uint16_t& r, int i, uint8_t v) { r = (uint16_t)(i ? (r & 0xFF) | v << 8 : (r & 0xFF00) | v); }
inline void byte24(uint32_t& r, int i, uint8_t v) { r = (r & ~(0xFFu << (8 * i))) | (uint32_t)v << (8 * i); }

class Sa1 final : public Chip {
public:
    explicit Sa1(Snes* s) : Chip(s) {
        cpu_ = cpu_init(
            this, [](void* m, uint32_t e) { return static_cast<Sa1*>(m)->cpu_ler(e); },
            [](void* m, uint32_t e, uint8_t v) { static_cast<Sa1*>(m)->cpu_esc(e, v); },
            [](void* m, bool) { static_cast<Sa1*>(m)->passo(1); });
        cpu_reset(cpu_, true);
    }
    ~Sa1() override { cpu_free(cpu_); }
    const char* nome() const override { return "SA-1"; }

    void ligar() override {
        cpu_reset(cpu_, true);
        cpu_->resetWanted = false;
        std::memset(static_cast<void*>(&e_), 0, sizeof e_);
        e_.resb = true;
        for (unsigned i = 0; i < 4; i++) e_.banco[i] = (uint8_t)i;
        e_.bwp = 0x0F;
        e_.vb = 16;
        e_.linhas = snes_->palTiming ? 312 : 262;
        mapa_mudou = true;
        vetores();
    }
    bool irq() const override { return e_.linha; }

    bool pagina(uint32_t e, const uint8_t*& p) const override {
        const uint32_t b = e >> 16, a = e & 0xFFFF;
        p = nullptr;
        if (e == 0x00F000) p = pag_f_;
        else if ((!(b & 0x40) && a >= 0x8000) || b >= 0xC0) p = rom() + endereco_rom(e);
        return true;
    }

    int ler(uint32_t e) override {
        const uint32_t b = e >> 16, a = e & 0xFFFF;
        if (!(b & 0x40)) {
            if ((a & 0xFE00) == 0x2200) return andar(snes_->cycles), ler_console(a);
            if (a >= 0x3000 && a < 0x3800) return andar(snes_->cycles), e_.iram[a & 0x7FF];
            if (a >= 0x6000 && a < 0x8000) return andar(snes_->cycles), bw_console(e_.sbm * 0x2000 + (a & 0x1FFF));
            if (a < 0x8000) return aberto();
        } else if ((b & 0xF0) == 0x40) {
            return andar(snes_->cycles), bw_console(e & 0xFFFFF);
        } else if (b < 0xC0) {
            return aberto();
        }
        return (e & ~0xFFFu) == 0x00F000 ? pag_f_[a & 0xFFF] : rom()[endereco_rom(e)];
    }
    bool esc(uint32_t e, uint8_t v) override {
        const uint32_t b = e >> 16, a = e & 0xFFFF;
        uint32_t bw;
        if (!(b & 0x40)) {
            if ((a & 0xFE00) == 0x2200) return andar(snes_->cycles), esc_console(a, v), true;
            if (a >= 0x3000 && a < 0x3800) {
                andar(snes_->cycles);
                if (e_.siwp >> (a >> 8 & 7) & 1) e_.iram[a & 0x7FF] = v;
                return true;
            }
            if (a < 0x6000 || a >= 0x8000) return true;
            andar(snes_->cycles);
            bw = e_.sbm * 0x2000 + (a & 0x1FFF);
        } else if ((b & 0xF0) == 0x40) {
            andar(snes_->cycles);
            bw = e & 0xFFFFF;
        } else {
            return true;
        }
        if (!protegido(bw)) bw_esc(bw, v);
        return true;
    }

    void andar(uint64_t ate) override {
        while (e_.relogio < ate) {
            if (e_.rdyb || e_.resb || cpu_->stopped) return dormir(ate);
            if (e_.nmi && !e_.nmicl) cpu_->nmiWanted = true, e_.nmifl = e_.nmicl = true;
            cpu_->irqWanted = (e_.timer_en && !e_.timer_cl) || (e_.dma_en && !e_.dma_cl) || (e_.irq && !e_.irqcl);
            if (cpu_->waiting && !cpu_->irqWanted && !cpu_->nmiWanted) {
                if (!(e_.hen || e_.ven)) return dormir(ate);
                passo(1);
                continue;
            }
            cpu_runOpcode(cpu_);
        }
    }

    void estado(StateHandler* sh) override {
        sh_handleByteArray(sh, reinterpret_cast<uint8_t*>(&e_), sizeof e_);
        cpu_handleState(cpu_, sh);
        if (!sh->saving) vetores(), mapa_mudou = true;
    }

private:
    struct Estado {
        uint64_t relogio;
        uint64_t mr;                       // resultado das contas (40 bits)
        uint32_t dsa, dda, va;             // DMA e leitura de bits
        uint16_t crv, cnv, civ, snv, siv;  // vetores
        uint16_t hcnt, vcnt, hcr, vcr, dtc, ma, mb;
        uint32_t h, v, linhas;             // temporizador
        uint8_t banco[4];
        bool modo[4];
        uint8_t smeg, cmeg, sbm, cbm, bwp, siwp, ciwp, sd, tam, cb, vb, vbit, linha_cc2, mdr;
        uint8_t brf[16];
        bool irq, rdyb, resb, nmi;                      // $2200
        bool cpu_en, ch_en;                             // $2201
        bool cpu_irq, ivsw, nvsw;                       // $2209
        bool irq_en, timer_en, dma_en, nmi_en;          // $220A
        bool irqcl, timer_cl, dma_cl, nmicl;            // $220B
        bool linear, hen, ven;                          // $2210
        bool sw46, swen, cwen, bbf;
        bool dmaen, cden, cdsel, dd;                    // $2230
        bool acm, md, hl, estouro;
        bool cpu_fl, ch_fl, irqfl, timer_fl, dma_fl, nmifl;
        bool cc1;                                       // conversão tipo 1 em curso
        bool linha;                                     // IRQ para a CPU do console
        uint8_t iram[0x800];
    } e_{};
    ::Cpu* cpu_ = nullptr;
    uint8_t pag_f_[4096] = {};  // $00:F000 com os vetores que o SA-1 troca

    void vetores() {
        std::memcpy(pag_f_, rom() + endereco_rom(0x00F000), sizeof pag_f_);
        if (e_.nvsw) pag_f_[0xFEA] = (uint8_t)e_.snv, pag_f_[0xFEB] = (uint8_t)(e_.snv >> 8);
        if (e_.ivsw) pag_f_[0xFEE] = (uint8_t)e_.siv, pag_f_[0xFEF] = (uint8_t)(e_.siv >> 8);
    }

    // ---- memória
    uint32_t endereco_rom(uint32_t e) const {
        bool baixo = false;
        if (!(e & 0x400000)) e = (e & 0x800000) >> 2 | (e & 0x3F0000) >> 1 | (e & 0x7FFF), baixo = true;
        e &= 0x3FFFFF;
        const unsigned i = e >> 20;
        if (!baixo || e_.modo[i]) e = (uint32_t)e_.banco[i] << 20 | (e & 0xFFFFF);
        return e & mascara_rom();
    }
    uint32_t tam_bw() const { return snes_->cart->ramSize; }
    uint8_t bw_ler(uint32_t a) const { return tam_bw() ? snes_->cart->ram[a & (tam_bw() - 1)] : e_.mdr; }
    void bw_esc(uint32_t a, uint8_t v) {
        if (tam_bw()) snes_->cart->ram[a & (tam_bw() - 1)] = v;
    }
    // A proteção só vale com SWEN e CWEN desligados (Kirby's Dream Land 3 depende disso; ares).
    bool protegido(uint32_t a) const { return !e_.swen && !e_.cwen && (a & 0x3FFFF) < 0x100u << e_.bwp; }
    uint8_t bw_console(uint32_t a) { return e_.cc1 ? cc1_ler(a) : bw_ler(a); }
    uint8_t bits_ler(uint32_t a) const {
        a &= 0xFFFFF;
        return e_.bbf ? bw_ler(a >> 2) >> ((a & 3) * 2) & 3 : bw_ler(a >> 1) >> ((a & 1) * 4) & 15;
    }
    void bits_esc(uint32_t a, uint8_t v) {
        a &= 0xFFFFF;
        const unsigned d = e_.bbf ? (a & 3) * 2 : (a & 1) * 4, m = e_.bbf ? 3 : 15;
        a >>= e_.bbf ? 2 : 1;
        bw_esc(a, (uint8_t)((bw_ler(a) & ~(m << d)) | (v & m) << d));
    }

    // Um ciclo do SA-1 são dois do relógio mestre.
    void passo(uint32_t n) {
        for (; n; n--) {
            e_.relogio += 2;
            e_.h += 2;
            if (!e_.linear) {
                if (e_.h >= 1364) {
                    e_.h = 0;
                    if (++e_.v >= e_.linhas) e_.v = 0;
                }
            } else {
                e_.v = (e_.v + (e_.h >> 11)) & 0x1FF;
                e_.h &= 0x7FF;
            }
            if (!e_.hen && !e_.ven) continue;
            if (e_.ven && e_.v != e_.vcnt) continue;
            if (e_.h != (e_.hen ? (uint32_t)e_.hcnt << 2 : 0)) continue;
            e_.timer_fl = true;
            if (e_.timer_en) e_.timer_cl = false;
        }
    }
    void dormir(uint64_t ate) {
        const uint64_t n = (ate - e_.relogio + 1) / 2;
        if (e_.hen || e_.ven) return passo((uint32_t)n);
        e_.relogio += n * 2;
        if (!e_.linear) {
            const uint64_t t = ((uint64_t)e_.v * 1364 + e_.h + n * 2) % ((uint64_t)e_.linhas * 1364);
            e_.v = (uint32_t)(t / 1364), e_.h = (uint32_t)(t % 1364);
        } else {
            const uint64_t t = ((uint64_t)e_.v << 11) + e_.h + n * 2;
            e_.v = (uint32_t)(t >> 11) & 0x1FF, e_.h = (uint32_t)t & 0x7FF;
        }
    }

    uint8_t cpu_ler(uint32_t e) { return e_.mdr = cpu_ler_(e); }
    uint8_t cpu_ler_(uint32_t e) {
        const uint32_t a = e & 0xFFFF;
        if (!(e & 0x400000)) {
            if (a >= 0x8000) {
                passo(1);
                if (e >= 0xFFE0 && e < 0x10000) {  // os vetores do SA-1 vêm dos registradores
                    const uint32_t i = e & 0xF;
                    if (i == 0xA || i == 0xB) return (uint8_t)(e_.cnv >> ((e & 1) * 8));
                    if (i == 0xE || i == 0xF) return (uint8_t)(e_.civ >> ((e & 1) * 8));
                    if (i == 0xC || i == 0xD) return (uint8_t)(e_.crv >> ((e & 1) * 8));
                }
                return rom()[endereco_rom(e)];
            }
            if (a < 0x800 || (a >= 0x3000 && a < 0x3800)) return passo(1), e_.iram[a & 0x7FF];
            if (a >= 0x6000) {
                passo(2);
                return e_.sw46 ? bits_ler(e_.cbm * 0x2000 + (a & 0x1FFF)) : bw_ler((e_.cbm & 0x1F) * 0x2000 + (a & 0x1FFF));
            }
            passo(1);
            return (a & 0xFE00) == 0x2200 ? ler_sa1(a) : e_.mdr;
        }
        if (e >= 0xC00000) return passo(1), rom()[endereco_rom(e)];
        if ((e & 0xE00000) == 0x400000) return passo(2), bw_ler(e & 0xFFFFF);
        if ((e & 0xF00000) == 0x600000) return passo(2), bits_ler(e);
        return passo(1), e_.mdr;
    }
    void cpu_esc(uint32_t e, uint8_t v) {
        const uint32_t a = e & 0xFFFF;
        e_.mdr = v;
        if (!(e & 0x400000)) {
            if (a < 0x800 || (a >= 0x3000 && a < 0x3800)) {
                passo(1);
                if (e_.ciwp >> (a >> 8 & 7) & 1) e_.iram[a & 0x7FF] = v;
            } else if (a >= 0x6000 && a < 0x8000) {
                passo(2);
                if (e_.sw46) return bits_esc(e_.cbm * 0x2000 + (a & 0x1FFF), v);
                const uint32_t bw = (e_.cbm & 0x1F) * 0x2000 + (a & 0x1FFF);
                if (!protegido(bw)) bw_esc(bw, v);
            } else {
                passo(1);
                if ((a & 0xFE00) == 0x2200) esc_sa1(a, v);
            }
            return;
        }
        if ((e & 0xE00000) == 0x400000) {
            passo(2);
            if (!protegido(e & 0xFFFFF)) bw_esc(e & 0xFFFFF, v);
        } else if ((e & 0xF00000) == 0x600000) {
            passo(2), bits_esc(e, v);
        } else {
            passo(1);
        }
    }
    uint8_t bits_rom(uint32_t e) const {  // $230C/$230D: leitura de bits, sem passar pelos registradores
        e &= 0xFFFFFF;
        const uint32_t a = e & 0xFFFF;
        if ((!(e & 0x400000) && a >= 0x8000) || e >= 0xC00000) return rom()[endereco_rom(e)];
        if (!(e & 0x400000) && a >= 0x6000) return bw_ler(a);
        if ((e & 0xF00000) == 0x400000) return bw_ler(e & 0xFFFFF);
        if (!(e & 0x400000) && (a < 0x800 || (a >= 0x3000 && a < 0x3800))) return e_.iram[a & 0x7FF];
        return 0xFF;
    }

    // ---- registradores
    uint8_t ler_console(uint32_t a) {
        if ((a & 0x1FF) != 0x100) return aberto();
        return (uint8_t)(e_.cmeg | e_.nvsw << 4 | e_.ch_fl << 5 | e_.ivsw << 6 | e_.cpu_fl << 7);
    }
    uint8_t ler_sa1(uint32_t a) {
        switch (a & 0x1FF) {
            case 0x101: return (uint8_t)(e_.smeg | e_.nmifl << 4 | e_.dma_fl << 5 | e_.timer_fl << 6 | e_.irqfl << 7);
            case 0x102: e_.hcr = (uint16_t)(e_.h >> 2), e_.vcr = (uint16_t)e_.v; return (uint8_t)e_.hcr;
            case 0x103: return (uint8_t)(e_.hcr >> 8);
            case 0x104: return (uint8_t)e_.vcr;
            case 0x105: return (uint8_t)(e_.vcr >> 8);
            case 0x106: case 0x107: case 0x108: case 0x109: case 0x10A: return (uint8_t)(e_.mr >> (((a & 15) - 6) * 8));
            case 0x10B: return e_.estouro << 7;
            case 0x10C: case 0x10D: {
                const uint32_t d = (bits_rom(e_.va) | bits_rom(e_.va + 1) << 8 | bits_rom(e_.va + 2) << 16) >> e_.vbit;
                if (!(a & 1)) return (uint8_t)d;
                if (e_.hl) avancar_bits();
                return (uint8_t)(d >> 8);
            }
        }
        return 0xFF;
    }
    void avancar_bits() {
        const unsigned n = e_.vbit + e_.vb;
        e_.va = (e_.va + (n >> 3)) & 0xFFFFFF;
        e_.vbit = n & 7;
    }

    void esc_console(uint32_t a, uint8_t v) {
        const uint32_t r = a & 0x1FF;
        switch (r) {
            case 0x00:
                if (e_.resb && !(v & 0x20)) {  // sai do reset
                    cpu_reset(cpu_, true);
                    cpu_->resetWanted = false;
                    cpu_->e = cpu_->i = cpu_->mf = cpu_->xf = true;
                    cpu_->sp = 0x1FF;
                    cpu_->pc = e_.crv;
                    e_.ciwp = 0;
                }
                e_.smeg = v & 15, e_.nmi = v & 16, e_.resb = v & 32, e_.rdyb = v & 64, e_.irq = v & 128;
                if (e_.irq) {
                    e_.irqfl = true;
                    if (e_.irq_en) e_.irqcl = false;
                }
                if (e_.nmi) {
                    e_.nmifl = true;
                    if (e_.nmi_en) e_.nmicl = false;
                }
                break;
            case 0x01:
                if ((!e_.ch_en && (v & 0x20) && e_.ch_fl) || (!e_.cpu_en && (v & 0x80) && e_.cpu_fl)) e_.linha = true;
                e_.ch_en = v & 0x20, e_.cpu_en = v & 0x80;
                break;
            case 0x02:
                if (v & 0x20) e_.ch_fl = false;
                if (v & 0x80) e_.cpu_fl = false;
                if (!e_.ch_fl && !e_.cpu_fl) e_.linha = false;
                break;
            case 0x03: case 0x04: byte16(e_.crv, r - 0x03, v); break;
            case 0x05: case 0x06: byte16(e_.cnv, r - 0x05, v); break;
            case 0x07: case 0x08: byte16(e_.civ, r - 0x07, v); break;
            case 0x20: case 0x21: case 0x22: case 0x23:
                e_.banco[r & 3] = v & 7, e_.modo[r & 3] = v & 0x80;
                mapa_mudou = true;
                vetores();
                break;
            case 0x24: e_.sbm = v & 0x1F; break;
            case 0x26: e_.swen = v & 0x80; break;
            case 0x28: e_.bwp = v & 15; break;
            case 0x29: e_.siwp = v; break;
            case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: esc_comum(r, v); break;
        }
    }
    void esc_sa1(uint32_t a, uint8_t v) {
        const uint32_t r = a & 0x1FF;
        switch (r) {
            case 0x09:
                e_.cmeg = v & 15, e_.nvsw = v & 16, e_.ivsw = v & 64, e_.cpu_irq = v & 128;
                if (e_.cpu_irq) {
                    e_.cpu_fl = true;
                    if (e_.cpu_en) e_.linha = true;
                }
                vetores();
                break;
            case 0x0A:
                if (!e_.nmi_en && (v & 16) && e_.nmifl) e_.nmicl = false;
                if (!e_.dma_en && (v & 32) && e_.dma_fl) e_.dma_cl = false;
                if (!e_.timer_en && (v & 64) && e_.timer_fl) e_.timer_cl = false;
                if (!e_.irq_en && (v & 128) && e_.irqfl) e_.irqcl = false;
                e_.nmi_en = v & 16, e_.dma_en = v & 32, e_.timer_en = v & 64, e_.irq_en = v & 128;
                break;
            case 0x0B:
                e_.nmicl = v & 16, e_.dma_cl = v & 32, e_.timer_cl = v & 64, e_.irqcl = v & 128;
                if (e_.nmicl) e_.nmifl = false;
                if (e_.dma_cl) e_.dma_fl = false;
                if (e_.timer_cl) e_.timer_fl = false;
                if (e_.irqcl) e_.irqfl = false;
                break;
            case 0x0C: case 0x0D: byte16(e_.snv, r - 0x0C, v), vetores(); break;
            case 0x0E: case 0x0F: byte16(e_.siv, r - 0x0E, v), vetores(); break;
            case 0x10: e_.hen = v & 1, e_.ven = v & 2, e_.linear = v & 128; break;
            case 0x11: e_.h = e_.v = 0; break;
            case 0x12: case 0x13: byte16(e_.hcnt, r - 0x12, v); break;
            case 0x14: case 0x15: byte16(e_.vcnt, r - 0x14, v); break;
            case 0x25: e_.cbm = v & 0x7F, e_.sw46 = v & 0x80; break;
            case 0x27: e_.cwen = v & 0x80; break;
            case 0x2A: e_.ciwp = v; break;
            case 0x30:
                e_.sd = v & 3, e_.dd = v & 4, e_.cdsel = v & 16, e_.cden = v & 32, e_.dmaen = v & 128;
                if (!e_.dmaen) e_.linha_cc2 = 0;
                break;
            case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: esc_comum(r, v); break;
            case 0x38: case 0x39: byte16(e_.dtc, r & 1, v); break;
            case 0x3F: e_.bbf = v & 0x80; break;
            case 0x50:
                e_.md = v & 1, e_.acm = v & 2;
                if (e_.acm) e_.mr = 0;
                break;
            case 0x51: case 0x52: byte16(e_.ma, r - 0x51, v); break;
            case 0x53: byte16(e_.mb, 0, v); break;
            case 0x54: byte16(e_.mb, 1, v), conta(); break;
            case 0x58:
                e_.vb = v & 15 ? v & 15 : 16, e_.hl = v & 128;
                if (!e_.hl) avancar_bits();
                break;
            case 0x59: case 0x5A: byte24(e_.va, r - 0x59, v); break;
            case 0x5B: byte24(e_.va, 2, v), e_.vbit = 0; break;
            default:
                if (r >= 0x40 && r < 0x50) {
                    e_.brf[r & 15] = v;
                    if ((r & 7) == 7 && e_.dmaen && e_.cden && !e_.cdsel) cc2();
                }
        }
    }
    void conta() {
        if (e_.acm) {  // soma de produtos
            e_.mr += (uint64_t)((int64_t)(int16_t)e_.ma * (int16_t)e_.mb);
            e_.estouro = e_.mr >> 40 & 1;
            e_.mr &= 0xFFFFFFFFFFull;
        } else if (!e_.md) {
            e_.mr = (uint32_t)((int16_t)e_.ma * (int16_t)e_.mb);
        } else {
            if (!e_.mb) {
                e_.mr = 0;
            } else {
                const int32_t a = (int16_t)e_.ma, d = e_.mb;
                const int32_t resto = a >= 0 ? a % d : (a % d + d) % d;
                e_.mr = (uint32_t)resto << 16 | (uint16_t)((a - resto) / d);
            }
            e_.ma = 0;
        }
        e_.mb = 0;
    }

    // ---- DMA
    void esc_comum(uint32_t r, uint8_t v) {
        switch (r) {
            case 0x31:
                e_.cb = std::min(v & 3, 2), e_.tam = std::min(v >> 2 & 7, 5);
                if (v & 0x80) e_.cc1 = false;
                break;
            case 0x32: case 0x33: case 0x34: byte24(e_.dsa, r - 0x32, v); break;
            case 0x35: byte24(e_.dda, 0, v); break;
            case 0x36:
                byte24(e_.dda, 1, v);
                if (!e_.dmaen) break;
                if (!e_.cden && !e_.dd) {
                    copiar();
                } else if (e_.cden && e_.cdsel) {
                    e_.cc1 = e_.ch_fl = true;
                    if (e_.ch_en) e_.linha = true;
                }
                break;
            case 0x37:
                byte24(e_.dda, 2, v);
                if (e_.dmaen && !e_.cden && e_.dd) copiar();
                break;
        }
    }
    void copiar() {
        uint32_t n = e_.dtc;
        e_.dtc = 0xFFFF;  // o contador passa de zero, como no ares
        const bool da_rom = e_.sd == 0, da_bw = e_.sd == 1, da_iram = e_.sd == 2;
        for (; n; n--) {
            const uint32_t o = e_.dsa, d = e_.dda;
            e_.dsa = (o + 1) & 0xFFFFFF, e_.dda = (d + 1) & 0xFFFFFF;
            if ((da_rom && e_.dd) || (da_iram && e_.dd) || (da_bw && !e_.dd)) passo(2);
            else if (da_rom) passo(1);
            else continue;
            const uint8_t v = da_rom ? rom()[endereco_rom(o)] : da_bw ? bw_ler(o) : e_.iram[o & 0x7FF];
            if (e_.dd) bw_esc(d, v);
            else e_.iram[d & 0x7FF] = v;
        }
        e_.dma_fl = true;
        if (e_.dma_en) e_.dma_cl = false;
    }
    // Conversão tipo 1: a DMA do console lê a BW-RAM e recebe o bitmap já em blocos de 8x8.
    uint8_t cc1_ler(uint32_t a) {
        const uint32_t m = (1u << (6 - e_.cb)) - 1;
        if (!(a & m) && tam_bw()) {
            const uint32_t bpp = 2u << (2 - e_.cb), bpl = (8u << e_.tam) >> e_.cb, bm = tam_bw() - 1;
            const uint32_t bloco = ((a - e_.dsa) & bm) >> (6 - e_.cb);
            const uint32_t ty = bloco >> e_.tam, tx = bloco & ((1u << e_.tam) - 1);
            uint32_t o = e_.dsa + ty * 8 * bpl + tx * bpp;
            for (uint32_t y = 0; y < 8; y++, o += bpl) {
                uint64_t d = 0;
                for (uint32_t b = 0; b < bpp; b++) d |= (uint64_t)bw_ler((o + b) & bm) << (b * 8);
                uint8_t s[8] = {};
                for (uint32_t x = 0; x < 8; x++)
                    for (uint32_t b = 0; b < bpp; b++, d >>= 1) s[b] |= (uint8_t)((d & 1) << (7 - x));
                for (uint32_t b = 0; b < bpp; b++) e_.iram[(e_.dda + (y << 1) + ((b & 6) << 3) + (b & 1)) & 0x7FF] = s[b];
            }
        }
        return e_.iram[(e_.dda + (a & m)) & 0x7FF];
    }
    // Tipo 2: o SA-1 escreve 8 pontos nos registradores e eles viram uma linha de um bloco na I-RAM.
    void cc2() {
        const uint8_t* f = &e_.brf[(e_.linha_cc2 & 1) << 3];
        const uint32_t bpp = 2u << (2 - e_.cb);
        uint32_t a = e_.dda & 0x7FF;
        a &= ~((1u << (7 - e_.cb)) - 1);
        a += (e_.linha_cc2 & 8) * bpp + (e_.linha_cc2 & 7) * 2;
        for (uint32_t b = 0; b < bpp; b++) {
            uint8_t s = 0;
            for (uint32_t i = 0; i < 8; i++) s |= (uint8_t)((f[i] >> b & 1) << (7 - i));
            e_.iram[(a + ((b & 6) << 3) + (b & 1)) & 0x7FF] = s;
        }
        e_.linha_cc2 = (e_.linha_cc2 + 1) & 15;
    }
};

}  // namespace

std::unique_ptr<Chip> criar_sa1(Snes* s) { return std::make_unique<Sa1>(s); }

}  // namespace rhemu::snes_chips
