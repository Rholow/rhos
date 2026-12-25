#include "rsp.hpp"

#include <algorithm>
#include <bit>
#include <cstring>

namespace rhemu::n64 {
namespace {
using V8 = Rsp::V8;
using R8 = Rsp::R8;
typedef int16_t S8 __attribute__((vector_size(16)));

enum Fn : uint8_t {
    FNada, FSll, FSrl, FSra, FSllv, FSrlv, FSrav, FJr, FJalr, FBreak, FAdd, FSub, FAnd, FOr, FXor, FNor, FSlt, FSltu,
    FBltz, FBgez, FBltzal, FBgezal, FJ, FJal, FBeq, FBne, FBlez, FBgtz, FAddi, FSlti, FSltiu, FAndi, FOri, FXori, FLui,
    FLb, FLh, FLw, FLbu, FLhu, FSb, FSh, FSw, FMfc0, FMtc0, FMfc2, FCfc2, FMtc2, FCtc2, FLwc2, FSwc2,
    FVet,  // FVet + função da unidade vetorial (0-63)
};

struct Tabelas {
    uint16_t inverso[512], raiz[512];
    Tabelas() {
        inverso[0] = 0xFFFF;
        for (uint32_t i = 1; i < 512; i++) inverso[i] = (uint16_t)(((1ull << 34) / (i + 512) + 1) >> 8);
        for (uint32_t i = 0; i < 512; i++) raiz[i] = raiz_rsp(i);
    }
};
const Tabelas kTab;

inline uint32_t w32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
inline V8 com_sinal(R8 a) { return __builtin_convertvector((S8)a, V8); }
inline V8 sem_sinal(R8 a) { return __builtin_convertvector(a, V8); }
inline R8 estreitar(V8 a) { return __builtin_convertvector(a, R8); }
inline V8 escolher(V8 m, V8 a, V8 b) { return (m & a) | (~m & b); }  // m = 0 ou -1
inline V8 prender(V8 a) {  // -32768..32767
    a = escolher(a > 32767, V8{} + 32767, a);
    return escolher(a < -32768, V8{} - 32768, a);
}
inline V8 de_bits(uint32_t b) {
    const V8 k = {1, 2, 4, 8, 16, 32, 64, 128};
    return ((V8{} + (int32_t)b) & k) != 0;
}
inline uint8_t em_bits(V8 m) {
    const V8 k = {1, 2, 4, 8, 16, 32, 64, 128};
    m &= k;
    return (uint8_t)(m[0] | m[1] | m[2] | m[3] | m[4] | m[5] | m[6] | m[7]);
}
inline uint8_t byte_de(const R8& v, uint32_t b) { return (uint8_t)(b & 1 ? v[b >> 1 & 7] : v[b >> 1 & 7] >> 8); }
inline void por_byte(R8& v, uint32_t b, uint8_t x) {
    const uint32_t i = b >> 1 & 7;
    v[i] = (uint16_t)(b & 1 ? (v[i] & 0xFF00) | x : (v[i] & 0x00FF) | x << 8);
}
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

V8 Rsp::com_elemento(uint32_t t, uint32_t el) const {
    const R8 a = e.v[t];
    if (el >= 8) return V8{} + (int16_t)a[el - 8];
    if (el < 2) return com_sinal(a);
    typedef uint16_t M8 __attribute__((vector_size(16)));
    static const M8 k[6] = {{0, 0, 2, 2, 4, 4, 6, 6}, {1, 1, 3, 3, 5, 5, 7, 7}, {0, 0, 0, 0, 4, 4, 4, 4},
                            {1, 1, 1, 1, 5, 5, 5, 5}, {2, 2, 2, 2, 6, 6, 6, 6}, {3, 3, 3, 3, 7, 7, 7, 7}};
    return com_sinal(__builtin_shuffle(a, k[el - 2]));
}

void Rsp::reiniciar() {
    std::memset(static_cast<void*>(&e), 0, sizeof e);
    e.status = 1;
    e.npc = 4;
    sair_ = false;
    estado_mudou();
}
void Rsp::estado_mudou() {
    for (uint32_t k = 0; k < 1024; k++) decodificar(k);
}
void Rsp::escreveu_imem(uint32_t o) { decodificar(o >> 2 & 1023); }

void Rsp::decodificar(uint32_t k) {
    const uint32_t i = w32(e.imem + 4 * k), op = i >> 26, fn = i & 63;
    Op& o = ops_[k];
    o = {FNada, (uint8_t)(i >> 21 & 31), (uint8_t)(i >> 16 & 31), (uint8_t)(i >> 11 & 31), (int16_t)i};
    const auto por = [&](Fn f, uint32_t destino) {
        o.f = destino ? (uint8_t)f : (uint8_t)FNada;
    };
    switch (op) {
        case 0:
            o.imm = i >> 6 & 31;
            switch (fn) {
                case 0x00: por(FSll, o.d); break;
                case 0x02: por(FSrl, o.d); break;
                case 0x03: por(FSra, o.d); break;
                case 0x04: por(FSllv, o.d); break;
                case 0x06: por(FSrlv, o.d); break;
                case 0x07: por(FSrav, o.d); break;
                case 0x08: o.f = FJr; break;
                case 0x09: o.f = FJalr; break;
                case 0x0D: o.f = FBreak; break;
                case 0x20: case 0x21: por(FAdd, o.d); break;
                case 0x22: case 0x23: por(FSub, o.d); break;
                case 0x24: por(FAnd, o.d); break;
                case 0x25: por(FOr, o.d); break;
                case 0x26: por(FXor, o.d); break;
                case 0x27: por(FNor, o.d); break;
                case 0x2A: por(FSlt, o.d); break;
                case 0x2B: por(FSltu, o.d); break;
                default: break;
            }
            break;
        case 0x01:
            switch (o.t) {
                case 0x00: o.f = FBltz; break;
                case 0x01: o.f = FBgez; break;
                case 0x10: o.f = FBltzal; break;
                case 0x11: o.f = FBgezal; break;
                default: break;
            }
            break;
        case 0x02: o.f = FJ, o.imm = (int32_t)(i << 2 & 0xFFC); break;
        case 0x03: o.f = FJal, o.imm = (int32_t)(i << 2 & 0xFFC); break;
        case 0x04: o.f = FBeq; break;
        case 0x05: o.f = FBne; break;
        case 0x06: o.f = FBlez; break;
        case 0x07: o.f = FBgtz; break;
        case 0x08: case 0x09: por(FAddi, o.t); break;
        case 0x0A: por(FSlti, o.t); break;
        case 0x0B: por(FSltiu, o.t); break;
        case 0x0C: por(FAndi, o.t), o.imm = (int32_t)(i & 0xFFFF); break;
        case 0x0D: por(FOri, o.t), o.imm = (int32_t)(i & 0xFFFF); break;
        case 0x0E: por(FXori, o.t), o.imm = (int32_t)(i & 0xFFFF); break;
        case 0x0F: por(FLui, o.t), o.imm = (int32_t)(i << 16); break;
        case 0x10:
            if (o.s == 0) o.f = FMfc0;  // ler o semáforo tem efeito mesmo com destino $0
            else if (o.s == 4) o.f = FMtc0;
            break;
        case 0x12:
            if (o.s & 16) {  // conta vetorial: s = elemento, t = vt, d = vs, imm = vd
                o.f = (uint8_t)(FVet + fn), o.s &= 15, o.imm = i >> 6 & 31;
                break;
            }
            o.imm = i >> 7 & 15;
            if (o.s == 0) por(FMfc2, o.t);
            else if (o.s == 2) por(FCfc2, o.t);
            else if (o.s == 4) o.f = FMtc2;
            else if (o.s == 6) o.f = FCtc2;
            break;
        case 0x20: por(FLb, o.t); break;
        case 0x21: por(FLh, o.t); break;
        case 0x23: case 0x27: por(FLw, o.t); break;
        case 0x24: por(FLbu, o.t); break;
        case 0x25: por(FLhu, o.t); break;
        case 0x28: o.f = FSb; break;
        case 0x29: o.f = FSh; break;
        case 0x2B: o.f = FSw; break;
        case 0x32: case 0x3A:  // d = tipo; imm = deslocamento | elemento << 16
            o.f = op == 0x32 ? FLwc2 : FSwc2;
            o.imm = (int32_t)(((int32_t)(i << 25) >> 25 & 0xFFFF) | (i >> 7 & 15) << 16);
            break;
        default: break;
    }
}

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
// Os dados vão na hora em que a linha começa: há programa que usa o começo dela antes de o resto chegar.
void Rsp::copiar_linha() {
    const Dma& d = e.atual;
    const uint32_t n = d.tam + 8;
    e.dma_falta = n / 8 + 6;
    uint8_t* sp = d.sp & 0x1000 ? e.imem : e.dmem;
    if (d.escreve) lig.escreveu(lig.dono, d.ram, n);
    else lig.vai_ler(lig.dono, d.ram, n);
    for (uint32_t i = 0; i < n; i += 8) {
        const uint32_t a = (d.sp + i) & 0xFF8, r = (d.ram + i) & 0xFFFFF8;
        if (d.escreve) {
            if (r < tam_ram_) std::memcpy(ram_ + r, sp + a, 8);
        } else {
            if (r < tam_ram_) std::memcpy(sp + a, ram_ + r, 8);
            else std::memset(sp + a, 0, 8);
            if (d.sp & 0x1000) decodificar(a >> 2), decodificar((a >> 2) + 1);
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
uint32_t Rsp::rodar(uint32_t ciclos) {
    uint32_t* r = e.r;
    uint8_t* m = e.dmem;
    uint32_t n = 0;
    sair_ = false;
    if (e.status & 1) {
        andar_dma(ciclos);
        return ciclos;
    }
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
            case FLwc2: carregar(o); break;
            case FSwc2: guardar(o); break;
            default: vetorial(o); break;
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
    if (e.status & 1) andar_dma(ciclos - n);
    return n;
}

// ---- memória ↔ vetores
void Rsp::carregar(const Op& o) {
    const uint32_t el = (uint32_t)o.imm >> 16;
    const uint32_t imm = (uint32_t)(int32_t)(int16_t)o.imm, b = e.r[o.s];
    uint8_t* m = e.dmem;
    R8& v = e.v[o.t];
    const auto seguidos = [&](uint32_t a, uint32_t ini, uint32_t fim) {
        for (uint32_t k = ini; k < fim; k++) por_byte(v, k & 15, m[a++ & 0xFFF]);
    };
    switch (o.d) {
        case 0: por_byte(v, el, m[(b + imm) & 0xFFF]); break;
        case 1: seguidos(b + imm * 2, el, std::min(el + 2, 16u)); break;
        case 2: seguidos(b + imm * 4, el, std::min(el + 4, 16u)); break;
        case 3: seguidos(b + imm * 8, el, std::min(el + 8, 16u)); break;
        case 4: {
            const uint32_t a = b + imm * 16;
            if (!el && !(a & 15)) {
                R8 t;
                std::memcpy(&t, m + (a & 0xFFF), 16);
                v = t << 8 | t >> 8;
            } else {
                seguidos(a, el, std::min(16 + el - (a & 15), 16u));
            }
            break;
        }
        case 5: {
            const uint32_t a = b + imm * 16;
            for (uint32_t k = 16 - ((a & 15) - el), p = a & ~15u; (int32_t)k < 16; k++) por_byte(v, k & 15, m[p++ & 0xFFF]);
            break;
        }
        case 6: case 7: {
            const uint32_t a = b + imm * 8, i = (a & 7) - el, p = a & ~7u;
            for (uint32_t k = 0; k < 8; k++) v[k] = (uint16_t)(m[(p + ((i + k) & 15)) & 0xFFF] << (o.d == 6 ? 8 : 7));
            break;
        }
        case 8: {
            const uint32_t a = b + imm * 16, i = (a & 7) - el, p = a & ~7u;
            for (uint32_t k = 0; k < 8; k++) v[k] = (uint16_t)(m[(p + ((i + k * 2) & 15)) & 0xFFF] << 7);
            break;
        }
        case 9: {
            const uint32_t a = b + imm * 16, i = (a & 7) - el, p = a & ~7u;
            R8 t{};
            for (uint32_t k = 0; k < 4; k++) {
                t[k] = (uint16_t)(m[(p + ((i + k * 4) & 15)) & 0xFFF] << 7);
                t[k + 4] = (uint16_t)(m[(p + ((i + k * 4 + 8) & 15)) & 0xFFF] << 7);
            }
            for (uint32_t k = el; k < std::min(el + 8, 16u); k++) por_byte(v, k, byte_de(t, k));
            break;
        }
        case 10: {
            uint32_t a = b + imm * 16;
            for (uint32_t k = 16 - el; k < el + 16; k++) por_byte(v, k & 15, m[a & 0xFFF]), a += 4;
            break;
        }
        case 11: {
            const uint32_t a = b + imm * 16, ini = a & ~7u, base = o.t & ~7u;
            uint32_t p = (el + (a & 8)) & 15;
            for (uint32_t k = 0, q = el >> 1; k < 8; k++, q = (q + 1) & 7) {
                por_byte(e.v[base + q], 2 * k, m[(ini + p) & 0xFFF]), p = (p + 1) & 15;
                por_byte(e.v[base + q], 2 * k + 1, m[(ini + p) & 0xFFF]), p = (p + 1) & 15;
            }
            break;
        }
        default: break;
    }
}
void Rsp::guardar(const Op& o) {
    const uint32_t el = (uint32_t)o.imm >> 16;
    const uint32_t imm = (uint32_t)(int32_t)(int16_t)o.imm, b = e.r[o.s];
    uint8_t* m = e.dmem;
    const R8& v = e.v[o.t];
    const auto seguidos = [&](uint32_t a, uint32_t n) {
        for (uint32_t k = el; k < el + n; k++) m[a++ & 0xFFF] = byte_de(v, k & 15);
    };
    switch (o.d) {
        case 0: m[(b + imm) & 0xFFF] = byte_de(v, el); break;
        case 1: seguidos(b + imm * 2, 2); break;
        case 2: seguidos(b + imm * 4, 4); break;
        case 3: seguidos(b + imm * 8, 8); break;
        case 4: {
            const uint32_t a = b + imm * 16;
            if (!el && !(a & 15)) {
                const R8 t = v << 8 | v >> 8;
                std::memcpy(m + (a & 0xFFF), &t, 16);
            } else {
                seguidos(a, 16 - (a & 15));
            }
            break;
        }
        case 5: {
            const uint32_t a = b + imm * 16, n = a & 15, base = 16 - n;
            for (uint32_t k = el, p = a & ~15u; k < el + n; k++) m[p++ & 0xFFF] = byte_de(v, (k + base) & 15);
            break;
        }
        case 6: case 7: {
            uint32_t a = b + imm * 8;
            for (uint32_t k = el; k < el + 8; k++)
                m[a++ & 0xFFF] = (uint8_t)(((k & 15) < 8) == (o.d == 6) ? v[k & 7] >> 8 : v[k & 7] >> 7);
            break;
        }
        case 8: {
            const uint32_t a = b + imm * 16, i = a & 7, p = a & ~7u;
            for (uint32_t k = 0; k < 8; k++)
                m[(p + ((i + k * 2) & 15)) & 0xFFF] = (uint8_t)(byte_de(v, (el + k * 2) & 15) << 1 | byte_de(v, (el + k * 2 + 1) & 15) >> 7);
            break;
        }
        case 9: {
            const uint32_t a = b + imm * 16, i = a & 7, p = a & ~7u;
            static const int8_t kOrdem[16] = {0, 6, -1, -1, 1, 7, -1, -1, 4, -1, -1, 3, 5, -1, -1, 0};
            const int q = kOrdem[el];
            for (int k = 0; k < 4; k++)
                m[(p + ((i + (uint32_t)k * 4) & 15)) & 0xFFF] = q < 0 ? 0 : (uint8_t)(v[(q & 4) | ((q + k) & 3)] >> 7);
            break;
        }
        case 10: {
            const uint32_t a = b + imm * 16, p = a & ~7u;
            for (uint32_t k = el, i = a & 7; k < el + 16; k++, i++) m[(p + (i & 15)) & 0xFFF] = byte_de(v, k & 15);
            break;
        }
        case 11: {
            const uint32_t a = b + imm * 16, p = a & ~7u, base = o.t & ~7u;
            uint32_t q = 16 - (el & ~1u), i = (a & 7) - (el & ~1u);
            for (uint32_t k = 0; k < 8; k++) {
                m[(p + (i++ & 15)) & 0xFFF] = byte_de(e.v[base + k], q++ & 15);
                m[(p + (i++ & 15)) & 0xFFF] = byte_de(e.v[base + k], q++ & 15);
            }
            break;
        }
        default: break;
    }
}

// ---- contas
void Rsp::divisao(const Op& o, bool raiz, bool baixo) {
    const int16_t x = (int16_t)e.v[o.t][o.s & 7];
    const int32_t ent = baixo && e.divdp ? (int32_t)((uint32_t)(uint16_t)e.divin << 16 | (uint16_t)x) : x;
    const int32_t masc = ent >> 31;
    int32_t dado = ent ^ masc, res;
    if (ent > -32768) dado -= masc;
    if (!dado) res = 0x7FFFFFFF;
    else if (ent == -32768) res = (int32_t)0xFFFF0000;
    else {
        const uint32_t d = (uint32_t)std::countl_zero((uint32_t)dado);
        const uint32_t i = ((uint32_t)dado << d & 0x7FC00000) >> 22;
        const uint32_t t = (0x10000u | (raiz ? kTab.raiz[(i & 0x1FE) | (d & 1)] : kTab.inverso[i])) << 14;
        res = (int32_t)(t >> (raiz ? (31 - d) >> 1 : 31 - d)) ^ masc;
    }
    e.divdp = 0;
    e.divout = (int16_t)(res >> 16);
    e.acc_baixo = com_elemento(o.t, o.s) & 0xFFFF;
    e.v[o.imm][o.d & 7] = (uint16_t)res;
}

void Rsp::vetorial(const Op& o) {
    const uint32_t f = (uint32_t)o.f - FVet;
    const V8 um = V8{} + 1, m16 = V8{} + 0xFFFF;
    R8& vd = e.v[o.imm];
    V8& alto = e.acc_alto;
    V8& baixo = e.acc_baixo;
    const auto s = [&] { return com_sinal(e.v[o.d]); };
    const auto su = [&] { return sem_sinal(e.v[o.d]); };
    const auto t = [&] { return com_elemento(o.t, o.s); };
    const auto tu = [&] { return com_elemento(o.t, o.s) & m16; };
    // acumulador += p << 0 (p de 32 bits com sinal)
    const auto somar = [&](V8 p) {
        baixo += p & m16;
        alto += (p >> 16) + (baixo >> 16);
        baixo &= m16;
    };
    const auto preso_baixo = [&] { return escolher(alto < -32768, V8{}, escolher(alto > 32767, m16, baixo)); };
    const auto resultado = [&](V8 x) { vd = estreitar(x & m16); };
    const auto comparou = [&](V8 cond, V8 a, V8 b) {
        e.vccl = em_bits(cond), e.vcch = 0, e.vcol = e.vcoh = 0;
        baixo = escolher(cond, a, b) & m16;
        resultado(baixo);
    };
    switch (f) {
        case 0x00: case 0x01: {  // VMULF, VMULU
            const V8 p = s() * t();
            const V8 l = ((p << 1) & m16) + 0x8000;
            alto = (p >> 15) + (l >> 16), baixo = l & m16;
            resultado(f ? escolher(alto < 0, V8{}, escolher(alto > 32767, m16, alto)) : prender(alto));
            break;
        }
        case 0x08: case 0x09: {  // VMACF, VMACU
            const V8 p = s() * t();
            baixo += (p << 1) & m16;
            alto += (p >> 15) + (baixo >> 16), baixo &= m16;
            resultado(f & 1 ? escolher(alto < 0, V8{}, escolher(alto > 32767, m16, alto)) : prender(alto));
            break;
        }
        case 0x02: case 0x0A: {  // VRNDP, VRNDN
            V8 p = t(), a = {}, l = {};
            if (o.d & 1) a = p;
            else a = p >> 16, l = p & m16;
            const V8 quer = f == 2 ? alto >= 0 : alto < 0;
            baixo += l & quer;
            alto += (a & quer) + (baixo >> 16), baixo &= m16;
            resultado(prender(alto));
            break;
        }
        case 0x03: {  // VMULQ
            V8 p = s() * t();
            p += (p < 0) & 31;
            alto = p, baixo = V8{};
            resultado(prender(p >> 1) & ~15);
            break;
        }
        case 0x0B: {  // VMACQ
            const V8 livre = (alto & 32) == 0;
            alto += ((alto < 0) & livre & 32) - ((alto >= 32) & livre & 32);
            resultado(prender(alto >> 1) & ~15);
            break;
        }
        case 0x04: {  // VMUDL
            typedef uint32_t U8 __attribute__((vector_size(32)));
            baixo = (V8)((U8)(su() * tu()) >> 16), alto = V8{};
            resultado(baixo);
            break;
        }
        case 0x05: { const V8 p = s() * tu(); alto = p >> 16, baixo = p & m16; resultado(alto); break; }   // VMUDM
        case 0x06: { const V8 p = su() * t(); alto = p >> 16, baixo = p & m16; resultado(baixo); break; }  // VMUDN
        case 0x07: alto = s() * t(), baixo = V8{}, resultado(prender(alto)); break;                        // VMUDH
        case 0x0C: {  // VMADL
            typedef uint32_t U8 __attribute__((vector_size(32)));
            somar((V8)((U8)(su() * tu()) >> 16));
            resultado(preso_baixo());
            break;
        }
        case 0x0D: somar(s() * tu()), resultado(prender(alto)); break;    // VMADM
        case 0x0E: somar(su() * t()), resultado(preso_baixo()); break;    // VMADN
        case 0x0F: alto += s() * t(), resultado(prender(alto)); break;    // VMADH
        case 0x10: { const V8 r = s() + t() - de_bits(e.vcol); baixo = r & m16, e.vcol = e.vcoh = 0; resultado(prender(r)); break; }  // VADD
        case 0x11: { const V8 r = s() - t() + de_bits(e.vcol); baixo = r & m16, e.vcol = e.vcoh = 0; resultado(prender(r)); break; }  // VSUB
        case 0x13: {  // VABS
            const V8 a = s(), b = t(), r = escolher(a < 0, -b, escolher(a > 0, b, V8{}));
            baixo = r & m16;
            resultado(prender(r));
            break;
        }
        case 0x14: { const V8 r = su() + tu(); baixo = r & m16, e.vcol = em_bits(r > 0xFFFF), e.vcoh = 0; resultado(baixo); break; }     // VADDC
        case 0x15: { const V8 r = su() - tu(); baixo = r & m16, e.vcol = em_bits(r < 0), e.vcoh = em_bits(r != 0); resultado(baixo); break; }  // VSUBC
        case 0x1D:  // VSAR
            vd = o.s == 8 ? estreitar(alto >> 16 & m16) : o.s == 9 ? estreitar(alto & m16) : o.s == 10 ? estreitar(baixo) : R8{};
            break;
        case 0x20: { const V8 a = s(), b = t(); comparou((a < b) | ((a == b) & de_bits(e.vcol) & de_bits(e.vcoh)), a, b); break; }     // VLT
        case 0x21: { const V8 a = s(), b = t(); comparou((a == b) & ~de_bits(e.vcoh), a, b); break; }                                 // VEQ
        case 0x22: { const V8 a = s(), b = t(); comparou((a != b) | de_bits(e.vcoh), a, b); break; }                                  // VNE
        case 0x23: { const V8 a = s(), b = t(); comparou((a > b) | ((a == b) & ~(de_bits(e.vcol) & de_bits(e.vcoh))), a, b); break; }  // VGE
        case 0x24: {  // VCL
            const V8 a = su(), b = tu(), co = de_bits(e.vcol), ne = de_bits(e.vcoh), ce = de_bits(e.vce);
            const V8 soma = a + b, zero = (soma & m16) == 0, vai = soma > 0xFFFF;
            const V8 le = escolher(ce, zero | ~vai, zero & ~vai), ge = a >= b;
            const V8 l2 = escolher(co & ~ne, le, de_bits(e.vccl)), g2 = escolher(~co & ~ne, ge, de_bits(e.vcch));
            baixo = escolher(co, escolher(l2, -b, a), escolher(g2, b, a)) & m16;
            e.vccl = em_bits(l2), e.vcch = em_bits(g2), e.vcol = e.vcoh = e.vce = 0;
            resultado(baixo);
            break;
        }
        case 0x25: {  // VCH
            const V8 a = s(), b = t(), troca = (a ^ b) < 0;
            const V8 soma = a + b, dif = a - b, neg = b < 0;
            const V8 le = escolher(troca, soma <= 0, neg), ge = escolher(troca, neg, dif >= 0);
            const V8 r = escolher(troca, soma, dif);
            e.vccl = em_bits(le), e.vcch = em_bits(ge), e.vcol = em_bits(troca);
            e.vcoh = em_bits((r != 0) & ((a & m16) != (~b & m16)));
            e.vce = em_bits(troca & (soma == -1));
            baixo = escolher(troca, escolher(le, -b, a), escolher(ge, b, a)) & m16;
            resultado(baixo);
            break;
        }
        case 0x26: {  // VCR
            const V8 a = s(), b = t(), troca = (a ^ b) < 0, neg = b < 0;
            const V8 le = escolher(troca, a + b + um <= 0, neg), ge = escolher(troca, neg, a - b >= 0);
            e.vccl = em_bits(le), e.vcch = em_bits(ge), e.vcol = e.vcoh = e.vce = 0;
            baixo = escolher(troca, escolher(le, ~b, a), escolher(ge, b, a)) & m16;
            resultado(baixo);
            break;
        }
        case 0x27: baixo = escolher(de_bits(e.vccl), s(), t()) & m16, e.vcol = e.vcoh = 0, resultado(baixo); break;  // VMRG
        case 0x28: baixo = s() & t() & m16, resultado(baixo); break;
        case 0x29: baixo = ~(s() & t()) & m16, resultado(baixo); break;
        case 0x2A: baixo = (s() | t()) & m16, resultado(baixo); break;
        case 0x2B: baixo = ~(s() | t()) & m16, resultado(baixo); break;
        case 0x2C: baixo = (s() ^ t()) & m16, resultado(baixo); break;
        case 0x2D: baixo = ~(s() ^ t()) & m16, resultado(baixo); break;
        case 0x30: divisao(o, false, false); break;
        case 0x31: divisao(o, false, true); break;
        case 0x34: divisao(o, true, false); break;
        case 0x35: divisao(o, true, true); break;
        case 0x32: case 0x36: {  // VRCPH, VRSQH
            const uint16_t x = e.v[o.t][o.s & 7];
            baixo = tu();
            e.divdp = 1, e.divin = (int16_t)x;
            vd[o.d & 7] = (uint16_t)e.divout;
            break;
        }
        case 0x33: { const V8 x = tu(); baixo = x, vd[o.d & 7] = (uint16_t)x[o.d & 7]; break; }  // VMOV
        case 0x37: case 0x3F: break;  // VNOP, VNULL
        default: baixo = (s() + t()) & m16, vd = R8{}; break;  // reservadas: zero no destino
    }
}

}  // namespace rhemu::n64
