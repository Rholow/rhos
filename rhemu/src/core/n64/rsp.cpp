#include "rsp.hpp"

#include <algorithm>
#include <cstring>

#include "../cpu_traduzida.hpp"
#include "rsp_conta.hpp"
#include "rsp_tradutor.hpp"
#include "rhemu/util.hpp"

namespace rhemu::n64 {
using namespace rsp_conta;
struct Rsp::Traduzido {
    CpuTraduzida c;
    rsp_jit::Tradutor t;
    rsp_jit::Interpretador r;
    bool rodando = false;
    uint32_t dma_em = 0;   // ciclo em que o DMA foi acertado pela última vez
    // Microcódigo por conteúdo (D-17): cada página de 256 bytes que já passou pela IMEM fica aqui, sem mudar, e o mapa aponta
    // para ela. Os jogos trocam poucos microcódigos o tempo todo; o limite só existe para o que se perde.
    struct Pagina { alignas(16) uint8_t b[256]; };
    static constexpr size_t kMaxPaginas = 4096;
    std::unordered_multimap<uint64_t, std::unique_ptr<Pagina>> paginas;
};

namespace {
struct Dmem {
    uint8_t* m;
    uint32_t ler(uint32_t a) const { return m[a & 0xFFF]; }
    void esc(uint32_t a, uint32_t v) { m[a & 0xFFF] = (uint8_t)v; }
};
}  // namespace
// v0.4, Prompt 1 (D-235): o b da conta antiga é o maior inteiro com a·b² < 2⁴⁴ (nunca abaixo de 2¹⁷, e com a de 256 a 1023
// ele sempre passa de 2¹⁷). A antiga somava de 1 em 1 desde 2¹⁷: ~195 milhões de instruções em toda abertura do app.
// Agora é uma busca binária de 23 passos; o teste "n64" confere os 512 valores contra a conta antiga.
uint16_t raiz_rsp(uint32_t i) {
    const uint64_t a = (uint64_t)((i + 512) >> (i & 1)), limite = (1ull << 44) - 1;
    uint64_t lo = 1u << 17, hi = 1u << 23;   // a·lo² < 2⁴⁴ e a·hi² ≥ 2⁴⁴
    while (hi - lo > 1) {
        const uint64_t m = (lo + hi) / 2;
        if (a * m * m <= limite) lo = m;
        else hi = m;
    }
    return (uint16_t)(lo >> 1);
}

void Rsp::reiniciar() {
    std::memset(static_cast<void*>(&e), 0, sizeof e);
    e.status = 1;
    e.npc = 4;
    sair_ = false;
    estado_mudou();
}
void Rsp::estado_mudou() {
    sujas_ = 0xFFFF, ops_velhas_ = false;
    if (t_) rsp_jit::de_estado(t_->c.ctx, e), t_->dma_em = t_->c.ctx.ciclos;
    for (uint32_t k = 0; k < 1024; k++) decodificar(k);
}
void Rsp::mudou_imem(uint32_t a, uint32_t n) {
    for (uint32_t k = a >> 8; k <= (a + n - 1) >> 8; k++) sujas_ |= 1u << (k & 15);
    if (t_) ops_velhas_ = true;
    else for (uint32_t k = 0; k < n; k += 4) decodificar((a + k) >> 2 & 1023);
}
void Rsp::escreveu_imem(uint32_t o) { mudou_imem(o & 0xFFC, 4); }
void Rsp::decodificar(uint32_t k) { ops_[k] = decodificar_op(w32(e.imem + 4 * k)); }

// ---- registradores e DMA
uint32_t Rsp::ler_reg(uint32_t k) {
    const Dma& d = e.atual;
    const uint32_t n = d.tam + 8, foi = (d.le || d.escreve) && e.dma_falta * 8 < n ? n - e.dma_falta * 8 : 0;   // há programa que espera os endereços andarem
    switch (k) {
        case 0: return (d.sp & 0x1000) | ((d.sp + foi) & 0xFF8);
        case 1: return (d.ram + foi) & 0xFFFFF8;
        case 2: case 3: return (d.tam & 0xFFF) | d.vezes << 12 | d.pulo << 20;
        case 4: return e.status | (uint32_t)(d.le || d.escreve) << 2 | (uint32_t)(e.espera.le || e.espera.escreve) << 3;
        case 5: return e.espera.le || e.espera.escreve;
        case 6: return d.le || d.escreve;
        default: {
            const uint32_t v = e.semaforo;
            e.semaforo = 1;
            return v;
        }
    }
}
void Rsp::esc_reg(uint32_t k, uint32_t v) {
    switch (k) {
        case 0: e.espera.sp = v & 0x1FF8; break;
        case 1: e.espera.ram = v & 0xFFFFF8; break;
        case 2: case 3:
            e.espera.tam = v & 0xFF8, e.espera.vezes = v >> 12 & 0xFF, e.espera.pulo = v >> 20 & 0xFF8;
            e.espera.le = k == 2, e.espera.escreve = k == 3;
            iniciar_dma();
            break;
        case 4: {
            const auto par = [&](uint32_t bit, uint32_t destino) {
                const uint32_t p = v >> bit & 3;
                if (p == 1) e.status &= ~destino;
                if (p == 2) e.status |= destino;
            };
            par(0, 1);
            if (v & 4) e.status &= ~2u;
            if ((v >> 3 & 3) == 1) lig.irq(lig.dono, false);
            if ((v >> 3 & 3) == 2) lig.irq(lig.dono, true);
            par(5, 1u << 5);
            par(7, 1u << 6);
            for (uint32_t s = 0; s < 8; s++) par(9 + 2 * s, 1u << (7 + s));
            break;
        }
        case 7: e.semaforo = 0; break;
        default: break;
    }
}
void Rsp::iniciar_dma() {
    if (e.atual.le || e.atual.escreve) return;
    if (!e.espera.le && !e.espera.escreve) return;
    e.atual = e.espera;
    e.espera.le = e.espera.escreve = 0;
    copiar_linha();
}
void Rsp::andar_dma(uint32_t c) {
    while (c && (e.atual.le || e.atual.escreve)) {
        const uint32_t n = std::min(c, e.dma_falta);
        c -= n, e.dma_falta -= n;
        if (!e.dma_falta) linha_do_dma();
    }
}
// No modo de comparação, o que muda a memória no meio de uma fatia é desfeito e refeito junto com o acesso que a mudou.
void Rsp::gravar(uint8_t* base, uint32_t o, const void* d, uint32_t n) {
    if (t_ && t_->rodando && t_->c.exec->comparando() && base == e.dmem) t_->c.exec->escrever_fora(base, o, d, n);
    else if (!lig.gravar || !lig.gravar(lig.dono, base, o, d, n)) std::memcpy(base + o, d, n);
}
// Os dados vão na hora em que a linha começa: há programa que usa o começo dela antes de o resto chegar.
void Rsp::copiar_linha() {
    const Dma& d = e.atual;
    const uint32_t n = d.tam + 8;
    e.dma_falta = n / 8 + 6;
    uint8_t* sp = d.sp & 0x1000 ? e.imem : e.dmem;
    if (d.escreve) lig.escreveu(lig.dono, d.ram, n);
    else lig.vai_ler(lig.dono, d.ram, n);
    const uint32_t a0 = d.sp & 0xFF8, r0 = d.ram & 0xFFFFF8;
    if (a0 + n <= 0x1000 && r0 + n <= tam_ram_) {   // sem dar a volta: de uma vez
        if (d.escreve) gravar(ram_, r0, sp + a0, n);
        else {
            gravar(sp, a0, ram_ + r0, n);
            if (d.sp & 0x1000) mudou_imem(a0, n);
        }
        return;
    }
    for (uint32_t i = 0; i < n; i += 8) {
        const uint32_t a = (d.sp + i) & 0xFF8, r = (d.ram + i) & 0xFFFFF8;
        if (d.escreve) {
            if (r < tam_ram_) gravar(ram_, r, sp + a, 8);
        } else {
            static const uint8_t kZeros[8] = {};
            const uint8_t* de = r < tam_ram_ ? ram_ + r : kZeros;
            gravar(sp, a, de, 8);
            if (d.sp & 0x1000) mudou_imem(a, 8);
        }
    }
}
void Rsp::linha_do_dma() {
    Dma& d = e.atual;
    const uint32_t n = d.tam + 8;
    d.sp = (d.sp & 0x1000) | ((d.sp + n) & 0xFFF);
    d.ram = (d.ram + n) & 0xFFFFFF;
    if (d.vezes) {
        d.vezes--;
        d.ram = (d.ram + d.pulo) & 0xFFFFFF;
        copiar_linha();
    } else {
        d.le = d.escreve = 0;
        d.tam = 0xFF8;
        iniciar_dma();
    }
}

// ---- laço
uint32_t Rsp::interpretar(uint32_t ciclos) {
    uint32_t* r = e.r;
    uint8_t* m = e.dmem;
    uint32_t n = 0;
    sair_ = false;
    while (n < ciclos) {
        const uint32_t pc = e.pc;
        const Op& o = ops_[pc >> 2 & 1023];
        uint32_t prox = (e.npc + 4) & 0xFFC;
        e.pc = e.npc;
        n++;
        const auto desviar = [&](bool c) { if (c) prox = (pc + 4 + ((uint32_t)o.imm << 2)) & 0xFFC; };
        const auto end = [&] { return r[o.s] + (uint32_t)o.imm; };
        switch (o.f) {
            case FNada: break;
            case FSll: r[o.d] = r[o.t] << o.imm; break;
            case FSrl: r[o.d] = r[o.t] >> o.imm; break;
            case FSra: r[o.d] = (uint32_t)((int32_t)r[o.t] >> o.imm); break;
            case FSllv: r[o.d] = r[o.t] << (r[o.s] & 31); break;
            case FSrlv: r[o.d] = r[o.t] >> (r[o.s] & 31); break;
            case FSrav: r[o.d] = (uint32_t)((int32_t)r[o.t] >> (r[o.s] & 31)); break;
            case FJr: prox = r[o.s] & 0xFFC; break;
            case FJalr: {
                const uint32_t v = r[o.s] & 0xFFC;
                if (o.d) r[o.d] = (pc + 8) & 0xFFC;
                prox = v;
                break;
            }
            case FBreak:
                e.status |= 3;
                if (e.status & 0x40) lig.irq(lig.dono, true);
                sair_ = true;
                break;
            case FAdd: r[o.d] = r[o.s] + r[o.t]; break;
            case FSub: r[o.d] = r[o.s] - r[o.t]; break;
            case FAnd: r[o.d] = r[o.s] & r[o.t]; break;
            case FOr: r[o.d] = r[o.s] | r[o.t]; break;
            case FXor: r[o.d] = r[o.s] ^ r[o.t]; break;
            case FNor: r[o.d] = ~(r[o.s] | r[o.t]); break;
            case FSlt: r[o.d] = (int32_t)r[o.s] < (int32_t)r[o.t]; break;
            case FSltu: r[o.d] = r[o.s] < r[o.t]; break;
            case FBltz: desviar((int32_t)r[o.s] < 0); break;
            case FBgez: desviar((int32_t)r[o.s] >= 0); break;
            case FBltzal: {
                const bool c = (int32_t)r[o.s] < 0;
                r[31] = (pc + 8) & 0xFFC;
                desviar(c);
                break;
            }
            case FBgezal: {
                const bool c = (int32_t)r[o.s] >= 0;
                r[31] = (pc + 8) & 0xFFC;
                desviar(c);
                break;
            }
            case FJal: r[31] = (pc + 8) & 0xFFC; [[fallthrough]];
            case FJ: prox = (uint32_t)o.imm; break;
            case FBeq: desviar(r[o.s] == r[o.t]); break;
            case FBne: desviar(r[o.s] != r[o.t]); break;
            case FBlez: desviar((int32_t)r[o.s] <= 0); break;
            case FBgtz: desviar((int32_t)r[o.s] > 0); break;
            case FAddi: r[o.t] = r[o.s] + (uint32_t)o.imm; break;
            case FSlti: r[o.t] = (int32_t)r[o.s] < o.imm; break;
            case FSltiu: r[o.t] = r[o.s] < (uint32_t)o.imm; break;
            case FAndi: r[o.t] = r[o.s] & (uint32_t)o.imm; break;
            case FOri: r[o.t] = r[o.s] | (uint32_t)o.imm; break;
            case FXori: r[o.t] = r[o.s] ^ (uint32_t)o.imm; break;
            case FLui: r[o.t] = (uint32_t)o.imm; break;
            case FLb: r[o.t] = (uint32_t)(int32_t)(int8_t)m[end() & 0xFFF]; break;
            case FLbu: r[o.t] = m[end() & 0xFFF]; break;
            case FLh: { const uint32_t a = end(); r[o.t] = (uint32_t)(int32_t)(int16_t)(m[a & 0xFFF] << 8 | m[(a + 1) & 0xFFF]); break; }
            case FLhu: { const uint32_t a = end(); r[o.t] = (uint32_t)(m[a & 0xFFF] << 8 | m[(a + 1) & 0xFFF]); break; }
            case FLw: {
                const uint32_t a = end();
                r[o.t] = (uint32_t)m[a & 0xFFF] << 24 | (uint32_t)m[(a + 1) & 0xFFF] << 16 | (uint32_t)m[(a + 2) & 0xFFF] << 8 | m[(a + 3) & 0xFFF];
                break;
            }
            case FSb: m[end() & 0xFFF] = (uint8_t)r[o.t]; break;
            case FSh: { const uint32_t a = end(), v = r[o.t]; m[a & 0xFFF] = (uint8_t)(v >> 8), m[(a + 1) & 0xFFF] = (uint8_t)v; break; }
            case FSw: {
                const uint32_t a = end(), v = r[o.t];
                m[a & 0xFFF] = (uint8_t)(v >> 24), m[(a + 1) & 0xFFF] = (uint8_t)(v >> 16);
                m[(a + 2) & 0xFFF] = (uint8_t)(v >> 8), m[(a + 3) & 0xFFF] = (uint8_t)v;
                break;
            }
            case FMfc0: {
                const uint32_t v = o.d & 8 ? lig.rdp_ler(lig.dono, o.d & 7) : ler_reg(o.d & 7);
                if (o.t) r[o.t] = v;
                break;
            }
            case FMtc0:
                if (o.d & 8) lig.rdp_esc(lig.dono, o.d & 7, r[o.t]);
                else esc_reg(o.d & 7, r[o.t]);
                if (e.status & 1) sair_ = true;
                break;
            case FMfc2: r[o.t] = (uint32_t)(int32_t)(int16_t)(byte_de(e.v[o.d], (uint32_t)o.imm) << 8 | byte_de(e.v[o.d], (uint32_t)o.imm + 1)); break;
            case FMtc2:
                por_byte(e.v[o.d], (uint32_t)o.imm, (uint8_t)(r[o.t] >> 8));
                if (o.imm != 15) por_byte(e.v[o.d], (uint32_t)o.imm + 1, (uint8_t)r[o.t]);
                break;
            case FCfc2: {
                const uint32_t v = (o.d & 3) == 0 ? e.vcoh << 8 | e.vcol : (o.d & 3) == 1 ? e.vcch << 8 | e.vccl : e.vce;
                r[o.t] = (uint32_t)(int32_t)(int16_t)v;
                break;
            }
            case FCtc2: {
                const uint32_t v = r[o.t];
                if ((o.d & 3) == 0) e.vcol = (uint8_t)v, e.vcoh = (uint8_t)(v >> 8);
                else if ((o.d & 3) == 1) e.vccl = (uint8_t)v, e.vcch = (uint8_t)(v >> 8);
                else e.vce = (uint8_t)v;
                break;
            }
            case FLwc2: { Dmem mem{m}; carregar(e.v, r[o.s], o, mem); break; }
            case FSwc2: { Dmem mem{m}; guardar(e.v, r[o.s], o, mem); break; }
            default: vetorial(e, o); break;
        }
        e.npc = prox;
        if (e.atual.le | e.atual.escreve) {
            if (!--e.dma_falta) linha_do_dma();
        }
        if (sair_) break;
        if (e.status & 0x20) {  // passo a passo
            e.status |= 1;
            break;
        }
    }
    e.instrucoes += n;
    return n;
}

// ======================================================================= tradutor (D-416)
Rsp::Rsp(uint8_t* ram, uint32_t tam_ram) : ram_(ram), tam_ram_(tam_ram) {}
Rsp::~Rsp() = default;

uint32_t Rsp::pc() {
    guardar_estado();
    return e.pc;
}
void Rsp::por_pc(uint32_t v) {
    guardar_estado();
    e.pc = v & 0xFFC, e.npc = (v + 4) & 0xFFC;
    if (t_) rsp_jit::de_estado(t_->c.ctx, e);
}
void Rsp::guardar_estado() { if (t_) rsp_jit::para_estado(t_->c.ctx, e); }
bool Rsp::diferenca() const { return t_ && t_->c.exec->diferenca(); }
CpuTraduzida* Rsp::cpu() const { return t_ ? &t_->c : nullptr; }
std::string Rsp::status() const {
    if (!t_) return "interpretador\n";
    return t_->c.status() + "Microcódigo: " + std::to_string(t_->paginas.size()) + " páginas de 256 bytes guardadas\n";
}
void Rsp::fechar() {
    if (!t_) return;
    guardar_estado();
    t_->c.fechar();
    t_.reset();
    for (uint32_t k = 0; k < 1024; k++) decodificar(k);
    ops_velhas_ = false;
}

// O DMA só anda quando alguém olha (MFC0, MTC0 e o fim da fatia).
void Rsp::acertar_dma() {
    const uint32_t agora = t_->c.ctx.ciclos, n = agora - t_->dma_em;
    t_->dma_em = agora;
    if (n) andar_dma(n);
}

void Rsp::configurar(const OpcoesCpu& o, bool traduz, const std::string& pasta) {
    fechar();
    if (!traduz) return;
    t_ = std::make_unique<Traduzido>();
    CpuTraduzida& c = t_->c;
    jit::Mapa& m = c.mapa;
    m.preparar(14, 8);
    m.grande_endian = true;
    m.ligar(0, 0x1000, e.dmem, true, true);
    m.ram = e.dmem, m.mascara_ram = 0xFFF, m.local = true;
    m.chip = this;
    m.chip_ler = [](void*, uint32_t) -> uint32_t { return 0; };
    m.chip_esc = [](void*, uint32_t, uint32_t) {};
    m.chip_ler_larg = [](void* p, uint32_t a, uint32_t) -> uint32_t {
        Rsp& r = *static_cast<Rsp*>(p);
        const uint32_t k = a >> 2 & 15;
        r.acertar_dma();
        return k & 8 ? r.lig.rdp_ler(r.lig.dono, k & 7) : r.ler_reg(k);
    };
    m.chip_esc_larg = [](void* p, uint32_t a, uint32_t v, uint32_t) {
        Rsp& r = *static_cast<Rsp*>(p);
        const uint32_t k = a >> 2 & 15;
        r.acertar_dma();
        if (a == rsp_jit::kParar) {
            r.e.status |= 3;
            if (r.e.status & 0x40) r.lig.irq(r.lig.dono, true);
        } else if (k & 8) r.lig.rdp_esc(r.lig.dono, k & 7, v);
        else r.esc_reg(k, v);
        // Parou, passo a passo, microcódigo novo, ou um DMA que ainda copia mais: a fatia acaba aqui (ver traduzido).
        if ((r.e.status & 0x21) || r.sujas_ || r.e.atual.vezes || r.e.espera.le || r.e.espera.escreve) r.t_->c.exec->sair();
    };
    // Laços de espera: o DMA acaba em hora certa; o resto do RSP e do RDP só muda pela CPU, entre fatias. Fora: o semáforo
    // (ler tem efeito), os endereços que andam com o DMA e o relógio do RDP.
    m.espera = true;
    m.fixas = {{0x3010, 0x301C, 0xFFFFFFFFu, true}, {0x3020, 0x3030}};
    m.vale = [](void* p, uint32_t) -> uint32_t {
        const Rsp& r = *static_cast<Rsp*>(p);
        if (!r.e.atual.le && !r.e.atual.escreve) return jit::kValeAteOFim;
        const uint32_t foi = r.t_->c.ctx.ciclos - r.t_->dma_em;
        return r.e.dma_falta > foi ? r.e.dma_falta - foi : 0;
    };
    c.abrir_cache(o, pasta, t_->t);
    rsp_jit::de_estado(c.ctx, e);
    sujas_ = 0xFFFF;
    ligar_microcodigo();
    c.criar(o, t_->t, t_->r, 16u << 20);
    ops_velhas_ = true;
}

void Rsp::ligar_microcodigo() {
    CpuTraduzida& c = t_->c;
    for (; sujas_; sujas_ &= sujas_ - 1) {
        const uint32_t k = (uint32_t)std::countr_zero(sujas_), pg = (rsp_jit::kCodigo >> 8) + k;
        const uint8_t* de = e.imem + 256 * k;
        if (c.mapa.ler[pg] && !std::memcmp(c.mapa.ler[pg], de, 256)) continue;
        if (t_->paginas.size() >= Traduzido::kMaxPaginas) {   // um programa que gera código sem fim: começa de novo
            c.exec->esquecer_tudo();
            for (uint32_t q = 0; q < 16; q++) c.mapa.ler[(rsp_jit::kCodigo >> 8) + q] = nullptr;
            t_->paginas.clear();
            sujas_ = 0xFFFF;
            c.exec->mapa_mudou(rsp_jit::kCodigo >> 8, 16);
            ligar_microcodigo();
            return;
        }
        const uint64_t h = xxh3(de, 256);
        uint8_t* p = nullptr;
        for (auto [i, f] = t_->paginas.equal_range(h); i != f && !p; ++i)
            if (!std::memcmp(i->second->b, de, 256)) p = i->second->b;
        if (!p) {
            auto nova = std::make_unique<Traduzido::Pagina>();
            std::memcpy(p = nova->b, de, 256);
            t_->paginas.emplace(h, std::move(nova));
        }
        c.mapa.ler[pg] = p;
        if (c.exec) c.exec->mapa_mudou(pg, 1);
    }
}

uint32_t Rsp::traduzido(uint32_t ciclos) {
    CpuTraduzida& c = t_->c;
    const uint32_t ini = c.ctx.ciclos;
    t_->dma_em = ini;
    uint32_t foi = 0;
    while (foi < ciclos && !(e.status & 1) && !c.exec->diferenca()) {
        if (e.status & 0x20) {   // passo a passo: pelo interpretador
            guardar_estado();
            if (ops_velhas_) for (uint32_t k = 0; k < 1024; k++) decodificar(k);
            ops_velhas_ = false;
            const uint32_t n = interpretar(ciclos - foi);
            rsp_jit::de_estado(c.ctx, e);
            c.ctx.ciclos += n, t_->dma_em = c.ctx.ciclos, foi += n;
            continue;
        }
        if (sujas_) ligar_microcodigo();
        uint32_t n = ciclos - foi;
        // Um DMA com mais linhas (ou outro na fila) copia a próxima quando esta acaba.
        if (e.atual.vezes || e.espera.le || e.espera.escreve) n = std::min(n, std::max(e.dma_falta, 1u));
        const uint32_t antes = c.ctx.ciclos;
        t_->rodando = true;
        c.exec->rodar(antes + n);
        t_->rodando = false;
        acertar_dma();
        e.instrucoes += c.ctx.ciclos - antes;
        foi = c.ctx.ciclos - ini;
    }
    if (foi < ciclos) andar_dma(ciclos - foi), foi = ciclos;
    return foi;
}

uint32_t Rsp::rodar(uint32_t ciclos) {
    if (e.status & 1) {
        andar_dma(ciclos);
        return ciclos;
    }
    if (t_) return traduzido(ciclos);
    const uint32_t n = interpretar(ciclos);
    if (e.status & 1) andar_dma(ciclos - n);
    return ciclos;
}

}  // namespace rhemu::n64
