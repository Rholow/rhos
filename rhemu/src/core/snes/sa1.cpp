// RH-Emu — SA-1 do SNES: Super Mario RPG, Kirby Super Star, Kirby's Dream Land 3 e outros. Um segundo 65C816 a 10,74 MHz
// com RAM própria, DMA, contas e temporizador. Reescrito a partir do ares (ares/sfc/coprocessor/sa1, ISC,
// third_party/ares/ORIGEM.md).
//
// A CPU (D-419) é a do tradutor universal, com o mapa e os ciclos do SA-1: ROM, I-RAM e BW-RAM vão direto; os registradores, a
// BW-RAM por pontos (bitmap) e o que está protegido passam pelo chip. A do LakeSnes (cpu.c, MIT) é a referência do modo de
// comparação e o cpu=interpretador. As interrupções entram entre blocos, como na CPU do console.
//
// A diferença do ares: a espera do SA-1 quando a CPU usa a mesma memória no mesmo ciclo não é contada (as duas CPUs são
// traduzidas em blocos e o endereço do ciclo não existe). O SA-1 fica um pouco mais rápido que o do console.
#include <algorithm>
#include <cstring>

#include "../cpu_traduzida.hpp"
#include "../w65816/interpretador.hpp"
#include "../w65816/tradutor.hpp"
#include "chips.hpp"

extern "C" {
#include "cpu.h"
}

namespace rhemu::snes_chips {
namespace {

namespace w = rhemu::w65816;

inline void byte16(uint16_t& r, int i, uint8_t v) { r = (uint16_t)(i ? (r & 0xFF) | v << 8 : (r & 0xFF00) | v); }
inline void byte24(uint32_t& r, int i, uint8_t v) { r = (r & ~(0xFFu << (8 * i))) | (uint32_t)v << (8 * i); }

class Sa1 final : public Chip {
public:
    explicit Sa1(Snes* s) : Chip(s) {
        cpu_ = cpu_init(nullptr, nullptr, nullptr, nullptr);
        cpu_reset(cpu_, true);
        trad_.sa1 = true;
        jit::Mapa& m = c_.mapa;
        m.preparar(24, kBitsPagina);
        m.bits_pc = 27;
        m.chip = this;
        m.chip_ler = [](void* p, uint32_t e) -> uint32_t { return static_cast<Sa1*>(p)->cpu_ler(e); };
        m.chip_esc = [](void* p, uint32_t e, uint32_t v) { static_cast<Sa1*>(p)->cpu_esc(e, (uint8_t)v); };
        // Esperar o recado do console: na RAM, ou em $2301, que só muda entre fatias.
        m.espera = true;
        m.fixas = {{0x2301, 0x2302, 0x40FFFF}};
        c_.ctx.usuario = this;
        c_.ctx.regs[w::VEL_RAPIDA] = w::kRapidaSa1;
    }
    ~Sa1() override { c_.fechar(), cpu_free(cpu_); }
    const char* nome() const override { return "SA-1"; }

    void ligar() override {
        zerar_cpu(0);
        std::memset(static_cast<void*>(&e_), 0, sizeof e_);
        std::memset(janela_, 0, sizeof janela_);
        e_.resb = true;
        for (unsigned i = 0; i < 4; i++) e_.banco[i] = (uint8_t)i;
        e_.bwp = 0x0F;
        e_.vb = 16;
        e_.linhas = snes_->palTiming ? 312 : 262;
        mapa_mudou = true;
        vetores();
        remapear();
        if (c_.exec) c_.exec->esquecer_tudo();
    }
    void configurar(const OpcoesCpu& o, const std::string& pasta) override {
        c_.abrir_cache(o, pasta, trad_);
        c_.criar(o, trad_, ref_, 8u << 20);
        c_.exec->precarregar();
    }
    std::string status() const override { return "CPU do SA-1:\n" + c_.status(); }
    std::string parada() const override { return c_.exec && c_.exec->diferenca() ? "SA-1\n" + c_.exec->relatorio() : std::string(); }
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
                if (e_.siwp >> (a >> 8 & 7) & 1) iram_esc(a, v);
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
        if (e_.relogio >= ate) return;
        if (!c_.exec) configurar({}, {});
        uint32_t* const r = c_.ctx.regs;
        while (e_.relogio < ate) {
            if (e_.rdyb || e_.resb || r[w::PARADO] || c_.exec->diferenca()) return tempo((ate - e_.relogio + 1) / 2);
            if (e_.nmi && !e_.nmicl) nmi_ = true, e_.nmifl = e_.nmicl = true;
            const bool pedido = (e_.timer_en && !e_.timer_cl) || (e_.dma_en && !e_.dma_cl) || (e_.irq && !e_.irqcl);
            uint64_t n = (ate - e_.relogio + 1) / 2;   // até o fim ou até o temporizador
            if (e_.hen || e_.ven) n = std::min(n, passos_timer());
            if (r[w::ESPERA]) {
                if (!pedido && !nmi_) {
                    tempo(n);
                    continue;
                }
                r[w::ESPERA] = 0;
                c_.ctx.ciclos += 4;
            }
            if (nmi_) nmi_ = false, w::entrar_interrupcao(c_.ctx, c_.exec->barramento(), true);
            else if (pedido && !(r[w::FI] & 1)) w::entrar_interrupcao(c_.ctx, c_.exec->barramento(), false);
            c_.exec->rodar(visto_ + (uint32_t)n * 2);
            acertar();
        }
    }

    // O formato é o de quando a CPU era a do LakeSnes.
    void estado(StateHandler* sh) override {
        sh_handleByteArray(sh, reinterpret_cast<uint8_t*>(&e_), sizeof e_);
        uint32_t* const r = c_.ctx.regs;
        if (sh->saving) {
            w::para_cpu(c_.ctx, cpu_);
            cpu_->waiting = r[w::ESPERA], cpu_->stopped = r[w::PARADO], cpu_->nmiWanted = nmi_;
            cpu_->irqWanted = cpu_->intWanted = cpu_->intDelay = cpu_->resetWanted = false;
        }
        cpu_handleState(cpu_, sh);
        if (sh->saving) return;
        w::do_cpu(cpu_, c_.ctx);
        r[w::ESPERA] = cpu_->waiting, r[w::PARADO] = cpu_->stopped, nmi_ = cpu_->nmiWanted;
        vetores(), mapa_mudou = true;
        remapear();
        if (c_.exec) c_.exec->esquecer_tudo();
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
    static constexpr uint32_t kBitsPagina = 11, kPagina = 1u << kBitsPagina;   // a I-RAM tem 2 KB
    ::Cpu* cpu_ = nullptr;      // só para o estado salvo
    CpuTraduzida c_;
    w::Tradutor trad_;
    w::Interpretador ref_;
    bool nmi_ = false;
    uint32_t visto_ = 0;        // Contexto::ciclos já passados para o relógio
    uint8_t pag_f_[4096] = {};  // $00:F000 com os vetores que o SA-1 troca
    uint8_t pag_v_[kPagina] = {};   // $00:F800 do SA-1, com os vetores dos registradores
    bool janela_[256] = {};     // bancos em que o SA-1 já usou $6000-$7FFF: só eles vão direto ao mapa

    void zerar_cpu(uint32_t pc) {
        uint32_t* const r = c_.ctx.regs;
        for (int k = 0; k < w::kRegsVisiveis; k++) r[k] = 0;
        r[w::FE] = r[w::FM] = r[w::FX] = r[w::FI] = 1;
        r[w::S] = 0x1FF;
        c_.ctx.pc = w::montar_pc(0, pc, 1, 1, 1);
        nmi_ = false;
    }

    // ---- mapa da CPU do SA-1
    void pagina_sa1(uint32_t e, uint8_t*& l, uint8_t*& g) {
        const uint32_t b = e >> 16, a = e & 0xFFFF;
        l = g = nullptr;
        if (b >= 0xC0 || (!(b & 0x40) && a >= 0x8000)) {
            l = e == 0x00F800 ? pag_v_ : const_cast<uint8_t*>(rom()) + endereco_rom(e);
        } else if (!(b & 0x40)) {
            if (a == 0 || a == 0x3000) {
                l = e_.iram;
                if (e_.ciwp == 0xFF) g = l;
            } else if (a >= 0x6000 && janela_[b] && !e_.sw46) {
                pagina_bw((e_.cbm & 0x1F) * 0x2000 + (a & 0x1FFF), l, g);
            }
        } else if (b < 0x60) {
            pagina_bw(e & 0xFFFFF, l, g);
        }
    }
    void pagina_bw(uint32_t bw, uint8_t*& l, uint8_t*& g) {
        if (tam_bw() < kPagina) return;
        l = snes_->cart->ram + (bw & (tam_bw() - 1));
        if (!protegido(bw)) g = l;
    }
    void remapear_faixa(uint32_t ini, uint32_t fim) {
        jit::Mapa& m = c_.mapa;
        for (uint32_t p = ini >> kBitsPagina; p < fim >> kBitsPagina; p++) {
            uint8_t *l, *g;
            pagina_sa1(p << kBitsPagina, l, g);
            if (m.ler[p] == l && m.esc[p] == g) continue;
            m.ler[p] = l, m.esc[p] = g;
            if (c_.exec) c_.exec->mapa_mudou(p, 1);
        }
    }
    void remapear() { remapear_faixa(0, 0x1000000); }
    void remapear_janelas() {
        for (uint32_t b = 0; b < 256; b++)
            if (janela_[b]) remapear_faixa(b << 16 | 0x6000, b << 16 | 0x8000);
    }

    // Escritas do chip e do console: o código do SA-1 que estiver ali é traduzido de novo, e o modo de comparação refaz junto.
    void gravar(uint8_t* base, uint32_t o, uint8_t v) {
        if (c_.exec) c_.exec->escrever_fora(base, o, &v, 1);
        else base[o] = v;
    }
    void iram_esc(uint32_t a, uint8_t v) { gravar(e_.iram, a & 0x7FF, v); }

    void vetores() {
        std::memcpy(pag_f_, rom() + endereco_rom(0x00F000), sizeof pag_f_);
        if (e_.nvsw) pag_f_[0xFEA] = (uint8_t)e_.snv, pag_f_[0xFEB] = (uint8_t)(e_.snv >> 8);
        if (e_.ivsw) pag_f_[0xFEE] = (uint8_t)e_.siv, pag_f_[0xFEF] = (uint8_t)(e_.siv >> 8);
        std::memcpy(pag_v_, rom() + endereco_rom(0x00F800), sizeof pag_v_);
        pag_v_[0x7EA] = (uint8_t)e_.cnv, pag_v_[0x7EB] = (uint8_t)(e_.cnv >> 8);
        pag_v_[0x7EC] = pag_v_[0x7FC] = (uint8_t)e_.crv, pag_v_[0x7ED] = pag_v_[0x7FD] = (uint8_t)(e_.crv >> 8);
        pag_v_[0x7EE] = pag_v_[0x7FE] = (uint8_t)e_.civ, pag_v_[0x7EF] = pag_v_[0x7FF] = (uint8_t)(e_.civ >> 8);
        pag_v_[0x7FA] = (uint8_t)e_.cnv, pag_v_[0x7FB] = (uint8_t)(e_.cnv >> 8);
        if (c_.exec) c_.exec->escrita_externa(pag_v_, 0);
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
        if (tam_bw()) gravar(snes_->cart->ram, a & (tam_bw() - 1), v);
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

    // ---- tempo: um ciclo do SA-1 são dois do relógio mestre
    void acertar() {   // o relógio e o temporizador alcançam a CPU
        const uint32_t n = (c_.ctx.ciclos - visto_) / 2;
        visto_ = c_.ctx.ciclos;
        if (n) tempo(n);
    }
    uint32_t pontos() const { return e_.linear ? 2048 : 1364; }
    uint32_t voltas() const { return e_.linear ? 512 : e_.linhas; }
    // Quantos ciclos até o temporizador bater (com HEN ou VEN ligados).
    uint64_t passos_timer() const {
        const uint32_t l = pontos(), n = voltas(), hq = e_.hen ? (uint32_t)e_.hcnt << 2 : 0;
        if (hq >= l || (e_.ven && e_.vcnt >= n)) return ~0ull >> 1;
        const uint64_t volta = e_.ven ? (uint64_t)l * n : l;
        const uint64_t agora = (e_.ven ? (uint64_t)e_.v * l : 0) + e_.h, alvo = (e_.ven ? (uint64_t)e_.vcnt * l : 0) + hq;
        return (alvo + volta - agora % volta - 1) % volta / 2 + 1;
    }
    void tempo(uint64_t n) {
        const bool bate = (e_.hen || e_.ven) && passos_timer() <= n;
        const uint64_t l = pontos(), t = ((uint64_t)e_.v * l + e_.h + n * 2) % (l * voltas());
        e_.relogio += n * 2;
        e_.v = (uint32_t)(t / l), e_.h = (uint32_t)(t % l);
        if (!bate) return;
        e_.timer_fl = true;
        if (e_.timer_en) e_.timer_cl = false;
    }

    // ---- o que não vai direto pelo mapa (os ciclos do acesso já foram contados)
    uint8_t cpu_ler(uint32_t e) { return e_.mdr = cpu_ler_(e); }
    void usar_janela(uint32_t e) {
        if (janela_[e >> 16] || e_.sw46) return;
        janela_[e >> 16] = true;
        remapear_faixa((e & 0xFF0000) | 0x6000, (e & 0xFF0000) | 0x8000);
    }
    uint8_t cpu_ler_(uint32_t e) {
        const uint32_t a = e & 0xFFFF;
        if (!(e & 0x400000)) {
            if (a >= 0x6000 && a < 0x8000) {
                usar_janela(e);
                return e_.sw46 ? bits_ler(e_.cbm * 0x2000 + (a & 0x1FFF)) : bw_ler((e_.cbm & 0x1F) * 0x2000 + (a & 0x1FFF));
            }
            if ((a & 0xFE00) != 0x2200) return e_.mdr;
            acertar();
            return ler_sa1(a);
        }
        if ((e & 0xE00000) == 0x400000) return bw_ler(e & 0xFFFFF);
        if ((e & 0xF00000) == 0x600000) return bits_ler(e);
        return e_.mdr;
    }
    void cpu_esc(uint32_t e, uint8_t v) {
        const uint32_t a = e & 0xFFFF;
        e_.mdr = v;
        if (!(e & 0x400000)) {
            if (a < 0x800 || (a >= 0x3000 && a < 0x3800)) {
                if (e_.ciwp >> (a >> 8 & 7) & 1) iram_esc(a, v);
            } else if (a >= 0x6000 && a < 0x8000) {
                usar_janela(e);
                if (e_.sw46) return bits_esc(e_.cbm * 0x2000 + (a & 0x1FFF), v);
                const uint32_t bw = (e_.cbm & 0x1F) * 0x2000 + (a & 0x1FFF);
                if (!protegido(bw)) bw_esc(bw, v);
            } else if ((a & 0xFE00) == 0x2200) {
                acertar();
                esc_sa1(a, v);
                c_.exec->sair();   // pode ter pedido uma interrupção ou mudado o temporizador
            }
        } else if ((e & 0xE00000) == 0x400000) {
            if (!protegido(e & 0xFFFFF)) bw_esc(e & 0xFFFFF, v);
        } else if ((e & 0xF00000) == 0x600000) {
            bits_esc(e, v);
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
                    zerar_cpu(e_.crv);
                    e_.ciwp = 0;
                    remapear();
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
            case 0x03: case 0x04: byte16(e_.crv, r - 0x03, v), vetores(); break;
            case 0x05: case 0x06: byte16(e_.cnv, r - 0x05, v), vetores(); break;
            case 0x07: case 0x08: byte16(e_.civ, r - 0x07, v), vetores(); break;
            case 0x20: case 0x21: case 0x22: case 0x23:
                e_.banco[r & 3] = v & 7, e_.modo[r & 3] = v & 0x80;
                mapa_mudou = true;
                vetores();
                remapear();
                break;
            case 0x24: e_.sbm = v & 0x1F; break;
            case 0x26: mudar(e_.swen, (v & 0x80) != 0); break;
            case 0x28: mudar(e_.bwp, (uint8_t)(v & 15)); break;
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
            case 0x25:
                if ((e_.cbm | e_.sw46 << 7) == v) break;
                e_.cbm = v & 0x7F, e_.sw46 = v & 0x80;
                remapear_janelas();
                break;
            case 0x27: mudar(e_.cwen, (v & 0x80) != 0); break;
            case 0x2A: mudar(e_.ciwp, v); break;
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
    template <class T>
    void mudar(T& r, T v) {   // proteção de escrita: o mapa segue
        if (r == v) return;
        r = v;
        remapear();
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
        uint32_t passos = 0;
        for (; n; n--) {
            const uint32_t o = e_.dsa, d = e_.dda;
            e_.dsa = (o + 1) & 0xFFFFFF, e_.dda = (d + 1) & 0xFFFFFF;
            if ((da_rom && e_.dd) || (da_iram && e_.dd) || (da_bw && !e_.dd)) passos += 2;
            else if (da_rom) passos++;
            else continue;
            const uint8_t v = da_rom ? rom()[endereco_rom(o)] : da_bw ? bw_ler(o) : e_.iram[o & 0x7FF];
            if (e_.dd) bw_esc(d, v);
            else iram_esc(d, v);
        }
        tempo(passos);   // quem pediu espera (o SA-1; o console alcança depois)
        visto_ += passos * 2, c_.ctx.ciclos += passos * 2;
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
                for (uint32_t b = 0; b < bpp; b++) iram_esc(e_.dda + (y << 1) + ((b & 6) << 3) + (b & 1), s[b]);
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
            iram_esc(a + ((b & 6) << 3) + (b & 1), s);
        }
        e_.linha_cc2 = (e_.linha_cc2 + 1) & 15;
    }
};

}  // namespace

std::unique_ptr<Chip> criar_sa1(Snes* s) { return std::make_unique<Sa1>(s); }

}  // namespace rhemu::snes_chips
