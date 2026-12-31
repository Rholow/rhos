// RH-Emu — SuperFX (GSU) do SNES: Star Fox, Yoshi's Island, Doom, Stunt Race FX. Reescrito a partir do ares
// (ares/component/processor/gsu e ares/sfc/coprocessor/superfx, ISC, third_party/ares/ORIGEM.md), com registradores comuns
// no lugar dos tipos do projeto e sem thread própria: o chip anda até o relógio do console (chips.hpp). Aqui fica o que o
// console vê; a CPU do chip, traduzida (D-421) ou interpretada, está em gsu.cpp.
//
// A diferença do ares: quando a CPU tira a RAM do jogo do chip (SCMR.RAN = 0), ele para antes da instrução que precisa
// dela, em vez de parar no meio. A ROM não muda, então a leitura dela não espera (SCMR.RON só vale para os vetores).
#include <algorithm>
#include <cstring>

#include "../cpu_traduzida.hpp"
#include "chips.hpp"
#include "gsu.hpp"

namespace rhemu::snes_chips {
namespace {

class SuperFx final : public Chip {
public:
    explicit SuperFx(Snes* s) : Chip(s) {
        mem_ = {s->cart->ram, s->cart->ramSize - 1, rom(), mascara_rom()};
        jit::Mapa& m = c_.mapa;
        m.preparar(24, 12);
        m.bits_pc = 27;
        for (uint32_t e = 0; e < 0x600000; e += 0x1000)
            m.ler[(gsu::kGsu | e) >> 12] = const_cast<uint8_t*>(rom()) + (e < 0x400000 ? ((e & 0x3F0000) >> 1 | (e & 0x7FFF)) & mascara_rom() : e & 0x1FFFFF & mascara_rom());
        if (mem_.mascara_ram >= 0xFFF)
            for (uint32_t a = 0; a < 0x20000; a += 0x1000) m.ler[a >> 12] = m.esc[a >> 12] = mem_.ram + (a & mem_.mascara_ram);
        m.ram = mem_.ram, m.mascara_ram = mem_.mascara_ram, m.local = true;
        m.chip = this;
        m.chip_ler = [](void* p, uint32_t e) -> uint32_t {
            const gsu::Memoria& q = static_cast<SuperFx*>(p)->mem_;
            return e & gsu::kGsu ? q.ler(e & 0x7FFFFF) : q.ram[e & q.mascara_ram];
        };
        m.chip_esc = [](void* p, uint32_t e, uint32_t v) {
            const gsu::Memoria& q = static_cast<SuperFx*>(p)->mem_;
            q.ram[e & q.mascara_ram] = (uint8_t)v;
        };
        c_.ctx.usuario = &mem_;
        c_.ctx.extra = reinterpret_cast<uint8_t*>(&x_), c_.ctx.extra_bytes = sizeof x_;
    }
    ~SuperFx() override { c_.fechar(); }
    const char* nome() const override { return "SuperFX"; }

    void ligar() override {
        std::memset(r_, 0, sizeof(uint32_t) * (gsu::PIPE + 1));
        std::memset(static_cast<void*>(&x_), 0, sizeof x_);
        vcr_ = 4, bramr_ = false, ron_ = ran_ = false;
        relogio_ = 0;
        r_[gsu::PIPE] = 0x01;  // nop
        x_.px[0].offset = x_.px[1].offset = 0xFFFF;
        r_[gsu::ROMT] = r_[gsu::RAMT] = c_.ctx.ciclos;
        custos();
        gsu::fechar(c_.ctx);
        vetores();
    }
    void configurar(const OpcoesCpu& o, const std::string& pasta) override {
        c_.abrir_cache(o, pasta, trad_);
        c_.criar(o, trad_, ref_, 8u << 20);
        c_.exec->precarregar();
    }
    std::string status() const override { return "CPU do SuperFX:\n" + c_.status(); }
    std::string parada() const override { return c_.exec && c_.exec->diferenca() ? "SuperFX\n" + c_.exec->relatorio() : std::string(); }
    bool irq() const override { return r_[gsu::LINHA]; }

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
        if (relogio_ >= ate) return;
        jit::Contexto& c = c_.ctx;
        if (r_[gsu::G]) {
            // Horas que já passaram há muito tempo não podem virar futuro quando o contador der a volta.
            for (const uint32_t t : {gsu::ROMT, gsu::RAMT})
                if (jit::passou(c.ciclos, r_[t])) r_[t] = c.ciclos;
            while (r_[gsu::G] && relogio_ < ate) {
                const uint32_t antes = c.ciclos;
                if (ran_ && c_.exec) {
                    if (c_.exec->diferenca()) break;
                    c_.exec->rodar(antes + (uint32_t)(ate - relogio_));
                } else {
                    gsu::abrir(c);
                    if (!ran_ && gsu::precisa_ram(c)) break;
                    gsu::passo(c, nullptr);
                }
                relogio_ += c.ciclos - antes;
            }
            gsu::abrir(c);   // o console lê R15
            if (!r_[gsu::G]) vetores();
        }
        if (relogio_ < ate) c.ciclos += (uint32_t)(ate - relogio_), relogio_ = ate;
    }

    // O formato é o de antes do tradutor.
    void estado(StateHandler* sh) override {
        Estado e;
        std::memset(static_cast<void*>(&e), 0, sizeof e);
        const uint32_t agora = c_.ctx.ciclos;
        const auto falta = [&](uint32_t t) { return jit::passou(agora, r_[t]) ? 0u : r_[t] - agora; };
        if (sh->saving) {
            using namespace gsu;
            e.relogio = relogio_, e.romcl = falta(ROMT);   // a escrita na RAM já foi feita
            for (int k = 0; k < 16; k++) e.r[k] = (uint16_t)r_[k];
            e.ramaddr = (uint16_t)r_[RAMADDR], e.cbr = (uint16_t)r_[CBR];
            e.pipeline = (uint8_t)r_[PIPE], e.pbr = (uint8_t)r_[PBR], e.rombr = (uint8_t)r_[ROMBR], e.scbr = (uint8_t)r_[SCBR];
            e.colr = (uint8_t)r_[COLR], e.vcr = vcr_, e.romdr = (uint8_t)r_[ROMDR];
            e.fonte = (uint8_t)r_[FONTE], e.destino = (uint8_t)r_[DESTINO];
            e.m14 = r_[M14], e.z = r_[FZ], e.cy = r_[FC], e.s = r_[FS], e.ov = r_[FV], e.g = r_[G], e.lendo = falta(ROMT);
            e.alt1 = r_[ALT1], e.alt2 = r_[ALT2], e.b = r_[B], e.irq = r_[IRQ], e.il = il_, e.ih = ih_;
            e.rambr = r_[RAMBR], e.bramr = bramr_, e.clsr = r_[CLSR], e.irq_mask = r_[IRQ_MASK], e.ms0 = r_[MS0];
            e.ron = ron_, e.ran = ran_, e.linha = r_[LINHA], e.ht = (uint8_t)r_[HT], e.md = (uint8_t)r_[MD];
            const uint32_t p = r_[POR];
            e.obj = p & 16, e.metade_alta = p & 8, e.nibble_alto = p & 4, e.dither = p & 2, e.transparente = p & 1;
            for (int k = 0; k < 32; k++) e.valida[k] = r_[VAL] >> k & 1;
            std::memcpy(e.cache, x_.cache, sizeof e.cache);
            for (int k = 0; k < 2; k++) {
                e.px[k].offset = x_.px[k].offset, e.px[k].pend = x_.px[k].pend;
                std::memcpy(e.px[k].cor, &x_.px[k].cor, 8);
            }
        }
        sh_handleByteArray(sh, reinterpret_cast<uint8_t*>(&e), sizeof e);
        if (sh->saving) return;
        {
            using namespace gsu;
            std::memset(r_, 0, sizeof(uint32_t) * (PIPE + 1));
            relogio_ = e.relogio, r_[ROMT] = agora + e.romcl, r_[RAMT] = agora + e.ramcl;
            for (int k = 0; k < 16; k++) r_[k] = e.r[k];
            r_[RAMADDR] = e.ramaddr, r_[CBR] = e.cbr, r_[PIPE] = e.pipeline, r_[PBR] = e.pbr, r_[ROMBR] = e.rombr, r_[SCBR] = e.scbr;
            r_[COLR] = e.colr, vcr_ = e.vcr, r_[FONTE] = e.fonte, r_[DESTINO] = e.destino;
            r_[RAMBR] = e.rambr, bramr_ = e.bramr, r_[CLSR] = e.clsr, r_[IRQ_MASK] = e.irq_mask, r_[MS0] = e.ms0;
            if (e.ramcl) mem_.ram[((uint32_t)e.rambr << 16 | e.ramar) & mem_.mascara_ram] = e.ramdr;
            r_[ROMDR] = e.romcl ? mem_.ler((uint32_t)e.rombr << 16 | e.r[14]) : e.romdr;
            r_[M14] = e.m14, r_[FZ] = e.z, r_[FC] = e.cy, r_[FS] = e.s, r_[FV] = e.ov, r_[G] = e.g;
            r_[ALT1] = e.alt1, r_[ALT2] = e.alt2, r_[B] = e.b, r_[IRQ] = e.irq, il_ = e.il, ih_ = e.ih;
            ron_ = e.ron, ran_ = e.ran, r_[LINHA] = e.linha, r_[HT] = e.ht, r_[MD] = e.md;
            r_[POR] = (uint32_t)(e.obj << 4 | e.metade_alta << 3 | e.nibble_alto << 2 | e.dither << 1 | e.transparente);
            std::memcpy(x_.cache, e.cache, sizeof e.cache);
            for (uint32_t k = 0; k < 32; k++) {   // a linha igual à da ROM pode ser traduzida
                if (!e.valida[k]) continue;
                r_[VAL] |= 1u << k;
                bool igual = e.pbr < 0x60;
                for (uint32_t n = 0; n < 16 && igual; n++) igual = mem_.ler((uint32_t)e.pbr << 16 | ((e.cbr + k * 16 + n) & 0xFFFF)) == e.cache[k * 16 + n];
                if (igual) r_[VALT] |= 1u << k;
            }
            for (int k = 0; k < 2; k++) {
                x_.px[k].offset = e.px[k].offset, x_.px[k].pend = e.px[k].pend;
                std::memcpy(&x_.px[k].cor, e.px[k].cor, 8);
            }
        }
        custos();
        gsu::fechar(c_.ctx);
        vetores();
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
    };   // só o formato do estado salvo
    CpuTraduzida c_;
    gsu::Tradutor trad_;
    gsu::Interpretador ref_;
    gsu::Extra x_{};
    gsu::Memoria mem_{};
    uint32_t* const r_ = c_.ctx.regs;
    uint64_t relogio_ = 0;
    uint8_t vcr_ = 4;
    bool bramr_ = false, ron_ = false, ran_ = false, il_ = false, ih_ = false;
    uint8_t pag_f_[4096] = {};  // $00:F000 com os vetores que a CPU vê enquanto o chip está com a ROM

    void vetores() {
        std::memcpy(pag_f_, rom() + (0x7000 & mascara_rom()), sizeof pag_f_);
        if (!r_[gsu::G] || !ron_) return;
        static constexpr uint8_t v[16] = {0, 1, 0, 1, 4, 1, 0, 1, 0, 1, 8, 1, 0, 1, 12, 1};
        std::memcpy(pag_f_ + 0xFE0, v, 16);
        std::memcpy(pag_f_ + 0xFF0, v, 16);
    }

    uint8_t* ram() const { return snes_->cart->ram; }
    uint32_t mascara_ram() const { return snes_->cart->ramSize - 1; }

    int ler_ram(uint32_t a) {
        andar(snes_->cycles);
        if (r_[gsu::G] && ran_) return aberto();
        return ram()[a & mascara_ram()];
    }
    void esc_ram(uint32_t a, uint8_t v) {
        andar(snes_->cycles);
        ram()[a & mascara_ram()] = v;
    }

    void custos() {   // ciclos a mais das multiplicações
        const uint32_t um = r_[gsu::CLSR] ? 1 : 2;
        r_[gsu::CUSTO_M] = r_[gsu::MS0] ? 0 : um;
        r_[gsu::CUSTO_F] = (r_[gsu::MS0] ? 3 : 7) * um;
    }

    // ---- registradores vistos pela CPU
    uint8_t ler_reg(uint32_t a) {
        using namespace gsu;
        a &= 0x3FF;
        if (a >= 0x100 && a < 0x300) return x_.cache[(a - 0x100 + r_[CBR]) & 511];
        if (a < 0x20) return (uint8_t)(r_[a >> 1] >> ((a & 1) << 3));
        switch (a) {
            case 0x30: {
                const uint32_t lendo = !jit::passou(c_.ctx.ciclos, r_[ROMT]);
                return (uint8_t)(r_[FZ] << 1 | r_[FC] << 2 | r_[FS] << 3 | r_[FV] << 4 | r_[G] << 5 | lendo << 6);
            }
            case 0x31: {
                const uint8_t v = (uint8_t)(r_[ALT1] | r_[ALT2] << 1 | (uint32_t)il_ << 2 | (uint32_t)ih_ << 3 | r_[B] << 4 | r_[IRQ] << 7);
                r_[IRQ] = r_[LINHA] = 0;
                return v;
            }
            case 0x34: return (uint8_t)r_[PBR];
            case 0x36: return (uint8_t)r_[ROMBR];
            case 0x3B: return vcr_;
            case 0x3C: return (uint8_t)r_[RAMBR];
            case 0x3E: return (uint8_t)r_[CBR];
            case 0x3F: return (uint8_t)(r_[CBR] >> 8);
        }
        return 0;
    }
    void esc_reg(uint32_t a, uint8_t v) {
        escrever(a & 0x3FF, v);
        gsu::fechar(c_.ctx);   // R15, o banco, os prefixos e a cache decidem quem faz a próxima instrução
    }
    void escrever(uint32_t a, uint8_t v) {
        using namespace gsu;
        if (a >= 0x100 && a < 0x300) {
            const uint32_t i = (a - 0x100 + r_[CBR]) & 511;
            x_.cache[i] = v;
            r_[VALT] &= ~(1u << (i >> 4));
            if ((i & 15) == 15) r_[VAL] |= 1u << (i >> 4);
            return;
        }
        if (a < 0x20) {
            const unsigned n = a >> 1;
            r_[n] = a & 1 ? (uint32_t)v << 8 | (r_[n] & 0xFF) : (r_[n] & 0xFF00) | v;
            if (n == 14) r_[M14] = 1, rom_pedir(c_.ctx);
            if (a == 0x1F) r_[G] = 1, vetores();
            return;
        }
        switch (a) {
            case 0x30: {
                const bool antes = r_[G];
                r_[FZ] = v >> 1 & 1, r_[FC] = v >> 2 & 1, r_[FS] = v >> 3 & 1, r_[FV] = v >> 4 & 1, r_[G] = v >> 5 & 1;
                if (antes && !r_[G]) r_[CBR] = 0, r_[VAL] = r_[VALT] = 0;
                vetores();
                break;
            }
            case 0x31:
                r_[ALT1] = v & 1, r_[ALT2] = v >> 1 & 1, il_ = v & 4, ih_ = v & 8, r_[B] = v >> 4 & 1, r_[IRQ] = v >> 7;
                break;
            case 0x33: bramr_ = v & 1; break;
            case 0x34: r_[PBR] = v & 0x7F, r_[VAL] = r_[VALT] = 0; break;
            case 0x37: r_[IRQ_MASK] = v >> 7, r_[MS0] = v >> 5 & 1, custos(); break;
            case 0x38: r_[SCBR] = v; break;
            case 0x39: r_[CLSR] = v & 1, custos(); break;
            case 0x3A:
                r_[HT] = (v & 0x20 ? 2 : 0) | (v & 4 ? 1 : 0), r_[MD] = v & 3;
                ron_ = v & 0x10, ran_ = v & 8;
                vetores();
                break;
        }
    }
};

}  // namespace

std::unique_ptr<Chip> criar_superfx(Snes* s) { return std::make_unique<SuperFx>(s); }

}  // namespace rhemu::snes_chips
