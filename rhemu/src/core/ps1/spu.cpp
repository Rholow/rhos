#include "spu.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace rhemu::ps1 {

namespace {
inline int32_t vezes(int32_t a, int32_t v) { return (int32_t)((int64_t)a * v >> 15); }
inline int32_t lim16(int32_t v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

struct Degrau { int32_t inc, passo; };
struct Tabelas {
    Degrau adsr[2][128];
    int16_t gauss[512];
    Tabelas() {
        for (int d = 0; d < 2; d++)
            for (int r = 0; r < 128; r++) {
                Degrau& x = adsr[d][r];
                const int p = d ? -8 + (r & 3) : 7 - (r & 3);
                if (r < 48) x = {0x8000, p * (1 << (11 - (r >> 2)))};
                else x = {std::max(1, 0x8000 >> ((r >> 2) - 11)), p};
            }
        // Curva do interpolador do SPU (a mesma conta do ares para chegar na tabela do aparelho).
        constexpr double pi = 3.14159265358979323846;
        double t[512], soma = 0;
        for (int n = 0; n < 512; n++) {
            const double k = 0.5 + n;
            const double s = std::sin(pi * k * 2.048 / 1024);
            const double a = (std::cos(pi * k * 2.000 / 1023) - 1) * 0.50, b = (std::cos(pi * k * 4.000 / 1023) - 1) * 0.08;
            t[511 - n] = s * (a + b + 1.0) / k;
        }
        for (double x : t) soma += x;
        for (double& x : t) x *= 0x7F80 * 128 / soma;
        for (int f = 0; f < 128; f++) {
            const double d = (t[f] + t[f + 256] + t[511 - f] + t[255 - f] - 0x7F80) / 4;
            for (int k : {f, f + 256, 511 - f, 255 - f}) gauss[k] = (int16_t)std::nearbyint(t[k] - d);
        }
    }
};
const Tabelas& tab() {
    static const Tabelas t;
    return t;
}

// Registradores de volume da reverberação (índice em reg[]).
enum { dAPF1 = 0xE0, dAPF2, vIIR, vCOMB1, vCOMB2, vCOMB3, vCOMB4, vWALL, vAPF1, vAPF2, mLSAME, mRSAME, mLCOMB1, mRCOMB1,
       mLCOMB2, mRCOMB2, dLSAME, dRSAME, mLDIFF, mRDIFF, mLCOMB3, mRCOMB3, mLCOMB4, mRCOMB4, dLDIFF, dRDIFF, mLAPF1,
       mRAPF1, mLAPF2, mRAPF2, vLIN, vRIN };
constexpr int kCnt = 0xD5, kTipo = 0xD6;
}  // namespace

void Spu::reiniciar() {
    std::memset(static_cast<void*>(&e), 0, sizeof e);
    tab();
    som_.clear();
}

// ---------------------------------------------------------------- transferência

void Spu::bloco_da_fila(bool escreve) {
    const uint32_t tipo = e.reg[kTipo] >> 1 & 7;
    // Cada tipo repete parte das palavras do bloco (o 2 é o normal).
    if (escreve) {
        uint16_t d[8];
        for (uint16_t& x : d) x = e.fila.tirar();
        for (int k = 0; k < 8; k++, e.destino += 2)
            ram_esc(e.destino, d[tipo == 2 ? k : tipo == 3 ? k & ~1 : tipo == 4 ? k & ~3 : tipo == 5 ? 0 : 7]);
    } else {
        const int p = tipo == 2 ? 1 : tipo == 3 ? 2 : tipo == 4 ? 4 : 8;
        const uint32_t extra = tipo >= 2 && tipo <= 5 ? 0 : 14;
        for (int k = 0; k < 8; k += p) {
            const uint16_t v = ram_ler(e.destino + (uint32_t)k * 2 + extra);
            for (int r = 0; r < p; r++) e.fila.por(v);
        }
        e.destino += 16;
    }
    e.destino &= 0x7FFFF;
}

void Spu::despejar() {
    while (e.fila.n >= 8) bloco_da_fila(true);
    if ((e.reg[kTipo] >> 1 & 7) == 2)
        while (!e.fila.vazia()) ram_esc(e.destino, e.fila.tirar()), e.destino = (e.destino + 2) & 0x7FFFF;
}

uint32_t Spu::dma_ler() {
    if (e.fila.vazia()) bloco_da_fila(false);
    uint32_t v = e.fila.tirar();
    v |= (uint32_t)e.fila.tirar() << 16;
    if (e.fila.vazia()) e.pede = false;
    return v;
}

void Spu::dma_escrever(uint32_t v) {
    if (e.fila.cheia()) bloco_da_fila(true);
    e.fila.por((uint16_t)v);
    e.fila.por((uint16_t)(v >> 16));
    if (e.fila.cheia()) e.pede = false;
}

void Spu::andar(uint64_t t) {
    while (e.t + 256 <= t) {
        e.t += 256;
        const uint32_t m = modo();
        if (m == 2 && !e.fila.vazia()) {
            if (e.fila.n >= 8) bloco_da_fila(true);
            else despejar();
        }
        if (m == 3 && e.fila.n <= 24) bloco_da_fila(false);
        if (m == 2 && e.fila.n < 8) e.pede = true;
        if (m == 3 && e.fila.cheia()) e.pede = true;
        if (e.passo == 0) amostra();
        e.passo = (uint8_t)((e.passo + 1) % 3);
    }
}

// ---------------------------------------------------------------- vozes

bool Spu::vez(uint32_t inc) const { return inc >= 0x8000 || !(e.relogio & (0x8000 / std::max(1u, inc) - 1)); }

void Spu::por_volume(Volume& v, uint16_t r) {
    if (!(r & 0x8000)) {
        v.ativo = false;
        v.atual = (int16_t)(r << 1);
        return;
    }
    v.ritmo = r & 0x7F;
    v.negativo = r >> 12 & 1, v.desce = r >> 13 & 1, v.exponencial = r >> 14 & 1;
    v.ativo = v.ritmo != 0x7F;
}

void Spu::andar_volume(Volume& v) {
    if (!v.ativo) return;
    const bool tira = v.exponencial && v.desce ? true : v.desce != v.negativo;
    auto [inc, passo] = tab().adsr[tira][v.ritmo];
    if (v.exponencial) {
        if (v.desce) passo = vezes(passo, v.atual);
        else if (v.atual > 0x6000) {
            if (v.ritmo < 40) passo >>= 2;
            else if (v.ritmo >= 44) inc >>= 2;
            else passo >>= 1, inc >>= 1;
        }
    }
    if (!vez((uint32_t)inc)) return;
    int32_t p = v.atual + passo;
    if (!v.desce) p = lim16(p);
    else if (v.negativo) p = std::min(0, std::max(-0x8000, p));
    else p = std::max(0, p);
    v.atual = (int16_t)p;
    v.ativo = v.desce ? v.atual != 0 : v.atual != (v.negativo ? -0x8000 : 0x7FFF);
}

void Spu::fase(Voz& v, int n, FaseVoz f) {
    v.fase = f;
    const uint16_t a = e.reg[n * 8 + 4], s = e.reg[n * 8 + 5];
    uint8_t r = 0;
    uint8_t masc = 0x7F;
    bool desce = false, expo = false;
    v.alvo = 0;
    switch (f) {
        case Desligada: break;
        case Ataque: v.alvo = 0x7FFF, r = a >> 8 & 0x7F, expo = a >> 15; break;
        case Queda: v.alvo = (uint16_t)std::min(0x7FFF, ((a & 15) + 1) << 11), r = (uint8_t)((a >> 4 & 15) << 2), desce = expo = true; break;
        case Sustenta: r = s >> 6 & 0x7F, desce = s >> 14 & 1, expo = s >> 15; break;
        case Solta: r = (uint8_t)((s & 31) << 2), desce = true, expo = s >> 5 & 1, masc = 0x7C; break;
    }
    v.env = {r >= 48 && (r & masc) == masc, r, desce, expo};
}

void Spu::envelope(Voz& v, int n) {
    if (!v.env.parado) {
        auto [inc, passo] = tab().adsr[v.env.desce][v.env.ritmo];
        if (v.env.exponencial) {
            if (v.env.desce) passo = vezes(passo, v.vol_adsr);
            else if (v.vol_adsr > 0x6000) {
                if (v.env.ritmo < 40) passo >>= 2;
                else if (v.env.ritmo >= 44) inc >>= 2;
                else passo >>= 1, inc >>= 1;
            }
        }
        if (vez((uint32_t)inc)) v.vol_adsr = (int16_t)std::clamp(v.vol_adsr + passo, 0, 0x7FFF);
    }
    if (v.fase == Sustenta) return;
    const bool passou = !v.env.desce ? v.vol_adsr >= v.alvo : v.fase == Queda ? v.vol_adsr < v.alvo : v.vol_adsr <= v.alvo;
    if (passou) fase(v, n, v.fase == Ataque ? Queda : v.fase == Queda ? Sustenta : Desligada);
}

void Spu::decodificar(Voz& v) {
    static const int32_t pos[5] = {0, 60, 115, 98, 122}, neg[5] = {0, 0, -52, -55, -60};
    const uint32_t a = v.atual;
    const uint16_t cab = ram_ler(a);
    v.fim_laco = cab >> 8 & 1;
    v.repete_laco = cab >> 9 & 1;
    if ((cab >> 10 & 1) && !v.ignora_laco) v.repete = a;
    if ((e.reg[kCnt] & 0x40)) for (uint32_t k = 8; k < 16; k += 8) conferir((a + k) & 0x7FFFF);
    if (v.fase == Desligada) return;  // calada até o próximo KON: só o endereço anda
    const int desl = (cab & 15) > 12 ? 9 : cab & 15, filtro = std::min(cab >> 4 & 7, 4);
    v.am[0] = v.am[28], v.am[1] = v.am[29], v.am[2] = v.am[30];
    int32_t s1 = v.ant[0], s2 = v.ant[1];
    for (uint32_t k = 0; k < 28; k++) {
        const uint8_t b = e.ram[(a + 2 + (k >> 1)) & 0x7FFFF];
        const int32_t nib = (int16_t)((k & 1 ? b >> 4 : b & 15) << 12) >> desl;
        const int32_t s = lim16(nib + (s1 * pos[filtro] >> 6) + (s2 * neg[filtro] >> 6));
        s2 = s1;
        s1 = s;
        v.am[3 + k] = (int16_t)s;
    }
    v.ant[0] = (int16_t)s1, v.ant[1] = (int16_t)s2;
}

int32_t Spu::interpolar(const Voz& v) const {
    const int16_t* g = tab().gauss;
    const uint32_t f = v.conta >> 4 & 255;
    const int16_t* s = &v.am[v.conta >> 12 & 31];  // s[3] = amostra atual
    return (g[255 - f] * s[0] >> 15) + (g[511 - f] * s[1] >> 15) + (g[256 + f] * s[2] >> 15) + (g[f] * s[3] >> 15);
}

int32_t Spu::voz(Voz& v, int n, int32_t modula, int32_t& esq, int32_t& dir) {
    esq = dir = 0;
    if (v.atraso) {
        if (v.atraso == 4) v.endx = false;
        if (--v.atraso && (ram_ler(v.atual) >> 10 & 1)) v.repete = v.atual;
        return v.ultima = 0;
    }
    if (v.primeira) {
        v.primeira = false;
        v.conta += 0x1000;
    }
    if (v.fase != Desligada) conferir(v.atual);
    if (!v.tem) {
        decodificar(v);
        v.tem = true;
    }
    int32_t s = 0;
    if (v.vol_adsr) {
        const bool usa_ruido = e.reg[0xCA + (n >> 4)] >> (n & 15) & 1;
        s = vezes(usa_ruido ? e.ruido : interpolar(v), v.vol_adsr);
    }
    v.ultima = (int16_t)s;
    if (v.fase != Desligada) envelope(v, n);
    uint32_t passo = v.taxa;
    if (n && (e.reg[0xC8 + (n >> 4)] >> (n & 15) & 1)) passo = (uint16_t)vezes((int16_t)passo, lim16(modula) + 0x8000);
    v.conta += std::min(passo, 0x3FFFu);
    if (v.conta >> 12 >= 28) {
        v.conta -= 28 << 12;
        v.tem = false;
        v.atual = (v.atual + 16) & 0x7FFFF;
        if (v.fim_laco) {
            v.endx = true;
            v.atual = v.repete & 0x7FFF0;
            if (!v.repete_laco) {
                v.atraso = 0;
                if (v.fase != Desligada) v.fase = Desligada, v.vol_adsr = 0;
            }
        }
    }
    if (s) {
        esq = vezes(s, v.vol[0].atual);
        dir = vezes(s, v.vol[1].atual);
    }
    andar_volume(v.vol[0]);
    andar_volume(v.vol[1]);
    return v.ultima;
}

void Spu::ruido() {
    static const uint8_t freq[4] = {0, 84, 140, 180};
    const uint32_t f = freq[e.reg[kCnt] >> 8 & 3];
    e.conta_ruido += 0x10000 + f;
    if ((e.conta_ruido & 0xFFFF) >= 210) e.conta_ruido += 0x10000 - f;
    const uint32_t lim = (0x8000u >> (e.reg[kCnt] >> 10 & 15)) << 16;
    if (e.conta_ruido < lim) return;
    e.conta_ruido %= lim;
    // Bit novo: 1 ^ (15) ^ (12) ^ (11) ^ (10) do nível.
    const uint32_t n = (uint16_t)e.ruido;
    const uint32_t b = 1 ^ (n >> 15 & 1) ^ (n >> 12 & 1) ^ (n >> 11 & 1) ^ (n >> 10 & 1);
    e.ruido = (int16_t)(n << 1 | b);
}

void Spu::amostra() {
    int32_t cde = 0, cdd = 0;
    cd_.amostra(cde, cdd);
    cde = (int16_t)cde, cdd = (int16_t)cdd;
    int32_t l = 0, r = 0, rl = 0, rr = 0, modula = 0;
    const uint32_t eon = e.reg[0xCC] | (uint32_t)e.reg[0xCD] << 16;
    for (int n = 0; n < 24; n++) {
        Voz& v = e.v[n];
        int32_t a, b;
        modula = voz(v, n, modula, a, b);
        l += a, r += b;
        if (eon >> n & 1) rl += a, rr += b;
        if (v.koff) {
            v.koff = false;
            if (v.fase != Desligada && v.fase != Solta) fase(v, n, Solta);
        }
        if (v.kon) {
            v.kon = false;
            v.conta = 0;
            v.atual = v.inicio & 0x7FFF0;
            v.tem = v.ignora_laco = false;
            v.ant[0] = v.ant[1] = 0;
            std::fill(std::begin(v.am), std::end(v.am), (int16_t)0);
            v.atraso = 4;
            v.primeira = true;
            v.vol_adsr = 0;
            fase(v, n, Ataque);
        }
    }
    const uint16_t c = e.reg[kCnt];
    if ((c & 0xC000) != 0xC000) l = r = rl = rr = 0;
    ruido();
    e.relogio++;
    const bool conta_irq = e.reg[kTipo] & 0xC;
    auto capturar = [&](uint32_t canal, int32_t v) {
        const uint32_t a = canal * 0x400 + e.captura;
        if (conta_irq) conferir(a);
        w16(a, (uint16_t)(int16_t)v);
    };
    capturar(0, cde);
    capturar(1, cdd);
    if (c & 1) {
        cde = vezes(cde, (int16_t)e.reg[0xD8]);
        cdd = vezes(cdd, (int16_t)e.reg[0xD9]);
        l += cde, r += cdd;
        if (c & 4) rl += cde, rr += cdd;
    }
    rl = lim16(rl), rr = lim16(rr);
    reverberar(rl, rr);
    l = vezes(lim16(l + rl), e.geral[0].atual);
    r = vezes(lim16(r + rr), e.geral[1].atual);
    andar_volume(e.geral[0]);
    andar_volume(e.geral[1]);
    capturar(2, e.v[1].ultima);
    capturar(3, e.v[3].ultima);
    e.captura = (e.captura + 2) & 0x3FF;
    som_.push_back((int16_t)lim16(l));
    som_.push_back((int16_t)lim16(r));
}

// ---------------------------------------------------------------- reverberação (22,05 kHz)

uint32_t Spu::end_rev(uint32_t a) const {  // em meias-palavras
    const uint32_t base = (uint32_t)e.reg[0xD1] << 2;
    uint32_t o = e.rev_pos + (a & 0x3FFFF);
    if (o & 0x40000) o += base;
    return o & 0x3FFFF;
}

int16_t Spu::rev_ler(int r, int32_t menos) {
    uint32_t o = end_rev((uint32_t)e.reg[r] << 2);
    if (menos) o = o <= ((uint32_t)e.reg[0xD1] << 2) ? 0x3FFFF : o - 1;
    return (int16_t)ram_ler(o * 2);
}

void Spu::rev_esc(int r, int32_t v) { ram_esc(end_rev((uint32_t)e.reg[r] << 2) * 2, (uint16_t)(int16_t)lim16(v)); }

namespace {
const int16_t kFiltro[20] = {-1, 2, -10, 35, -103, 266, -616, 1332, -2960, 10246, 10246, -2960, 1332, -616, 266, -103, 35, -10, 2, -1};
}

void Spu::conta_reverb() {
    int32_t ent[2];
    const uint32_t p0 = (e.rev_n - 39u) & 63;
    for (int c = 0; c < 2; c++) {
        const int16_t* f = &e.desce[c][p0];
        int32_t s = 0x4000 * f[19];
        for (int n = 0; n < 20; n++) s += kFiltro[n] * f[n * 2];
        ent[c] = lim16(s >> 15);
    }
    auto v = [&](int r) { return (int32_t)(int16_t)e.reg[r]; };
    if (e.reg[kCnt] & 0x80) {
        const int32_t in[2] = {ent[0] * v(vLIN) >> 15, ent[1] * v(vRIN) >> 15};
        const int32_t iir = v(vIIR);
        auto filtra = [&](int destino, int fonte, int canal) {
            const int32_t x = lim16((rev_ler(fonte) * v(vWALL) >> 15) + in[canal]);
            return std::pair{destino, x};
        };
        const std::pair<int, int32_t> q[4] = {filtra(mLSAME, dLSAME, 0), filtra(mRSAME, dRSAME, 1), filtra(mLDIFF, dRDIFF, 0),
                                              filtra(mRDIFF, dLDIFF, 1)};
        int32_t res[4];
        for (int k = 0; k < 4; k++) {
            const int32_t a = rev_ler(q[k].first, 1);
            const int64_t m = iir == -32768 ? (a == -32768 ? 0 : (int64_t)a * -65536) : (int64_t)a * (32768 - iir);
            res[k] = lim16((int32_t)((q[k].second * iir >> 14) + (m >> 14)) >> 1);
        }
        for (int k = 0; k < 4; k++) rev_esc(q[k].first, res[k]);
        for (int c = 0; c < 2; c++) {
            const int32_t acc = lim16(((rev_ler(mLCOMB1 + c) * v(vCOMB1) >> 14) + (rev_ler(mLCOMB2 + c) * v(vCOMB2) >> 14) +
                                       (rev_ler(mLCOMB3 + c) * v(vCOMB3) >> 14) + (rev_ler(mLCOMB4 + c) * v(vCOMB4) >> 14)) >> 1);
            const int32_t a1 = (int16_t)ram_ler(end_rev((uint32_t)(e.reg[mLAPF1 + c] - e.reg[dAPF1]) << 2) * 2);
            const int32_t a2 = (int16_t)ram_ler(end_rev((uint32_t)(e.reg[mLAPF2 + c] - e.reg[dAPF2]) << 2) * 2);
            rev_esc(mLAPF1 + c, acc - (a1 * v(vAPF1) >> 15));
            rev_esc(mLAPF2 + c, (v(vAPF1) * acc >> 15) - (a1 * (int16_t)(0x8000 ^ v(vAPF1)) >> 15) - (a2 * v(vAPF2) >> 15));
        }
    }
    for (int c = 0; c < 2; c++) {
        const int16_t s = (int16_t)((rev_ler(mLAPF1 + c) + rev_ler(mLAPF2 + c)) >> 1);
        const uint32_t i = e.rev_n >> 1;
        e.sobe[c][i] = e.sobe[c][i | 0x20] = s;
    }
    e.rev_pos = (e.rev_pos + 1) & 0x3FFFF;
    if (!e.rev_pos) e.rev_pos = (uint32_t)e.reg[0xD1] << 2;
}

void Spu::reverberar(int32_t& l, int32_t& r) {
    const uint32_t n = e.rev_n;
    e.desce[0][n] = e.desce[0][n | 0x40] = (int16_t)l;
    e.desce[1][n] = e.desce[1][n | 0x40] = (int16_t)r;
    if (n & 1) conta_reverb();
    int32_t s[2];
    for (int c = 0; c < 2; c++) {
        const int16_t* f = &e.sobe[c][((n - 39u) & 63) >> 1];
        if (n & 1) {
            s[c] = f[9];
        } else {
            int32_t a = 0;
            for (int k = 0; k < 20; k++) a += kFiltro[k] * f[k];
            s[c] = lim16(a >> 14);
        }
    }
    e.rev_n = (uint8_t)((n + 1) & 63);
    l = vezes(s[0], (int16_t)e.reg[0xC2]);
    r = vezes(s[1], (int16_t)e.reg[0xC3]);
}

// ---------------------------------------------------------------- registradores

uint16_t Spu::ler(uint32_t off) {
    const uint32_t r = off >> 1 & 0xFF;
    if (off >= 0x200) {  // 1F801E00: volume atual de cada voz
        const uint32_t n = r >> 1;
        return n < 24 ? (uint16_t)e.v[n].vol[r & 1].atual : 0;
    }
    if (r < 0xC0) {
        const Voz& v = e.v[r >> 3];
        if ((r & 7) == 6) return (uint16_t)v.vol_adsr;
        if ((r & 7) == 7) return (uint16_t)(v.repete >> 3);
        return e.reg[r];
    }
    auto bits = [&](int de, auto f) {
        uint16_t b = 0;
        for (int k = 0; k < 16 && de + k < 24; k++) b |= (uint16_t)(f(e.v[de + k]) << k);
        return b;
    };
    switch (r) {
        case 0xCE: case 0xCF: return bits((r & 1) * 16, [](const Voz& v) { return (int)v.endx; });
        case 0xD4: return 0;
        case 0xD7: {
            const uint32_t m = modo();
            uint16_t s = e.reg[kCnt] & 0x3F;
            s |= (uint16_t)(e.irq << 6 | (pode_ler() || pode_escrever()) << 7 | pode_escrever() << 8 | pode_ler() << 9);
            s |= (uint16_t)(((m == 2 && !e.fila.vazia()) || (m == 3 && !e.fila.cheia())) << 10);
            s |= (uint16_t)((e.captura >> 9 & 1) << 11);
            return s;
        }
        case 0xDC: return (uint16_t)e.geral[0].atual;
        case 0xDD: return (uint16_t)e.geral[1].atual;
        default: return e.reg[r];
    }
}

void Spu::escrever(uint32_t off, uint16_t d) {
    if (off >= 0x200) return;
    const uint32_t r = off >> 1 & 0xFF;
    const uint16_t antes = e.reg[r];
    e.reg[r] = d;
    if (r < 0xC0) {
        const int n = (int)(r >> 3);
        Voz& v = e.v[n];
        switch (r & 7) {
            case 0: case 1: por_volume(v.vol[r & 1], d); break;
            case 2: v.taxa = d; break;
            case 3: v.inicio = (uint32_t)d << 3; break;
            case 4: case 5: fase(v, n, v.fase); break;
            case 6: v.vol_adsr = (int16_t)d; break;
            case 7:
                v.repete = (uint32_t)d << 3;
                if (v.atraso <= 1) v.ignora_laco = true;
                break;
        }
        return;
    }
    const int de = (r & 1) * 16;
    switch (r) {
        case 0xC0: case 0xC1: por_volume(e.geral[r & 1], d); break;
        case 0xC4: case 0xC5:
            for (int k = 0; k < 16 && de + k < 24; k++) if (d >> k & 1) e.v[de + k].kon = true;
            break;
        case 0xC6: case 0xC7:
            for (int k = 0; k < 16 && de + k < 24; k++) if (d >> k & 1) e.v[de + k].koff = true;
            break;
        case 0xCE: case 0xCF:
            for (int k = 0; k < 16 && de + k < 24; k++) e.v[de + k].endx = d >> k & 1;
            break;
        case 0xD1: e.rev_pos = (uint32_t)d << 2; break;
        case 0xD3: e.destino = (uint32_t)d << 3; break;
        case 0xD4: e.fila.por(d); break;
        case kCnt: {
            const uint32_t m0 = antes >> 4 & 3, m = d >> 4 & 3;
            if (m0 == 2 && m != 2) despejar();
            if (m0 != m) e.pede = m == 2 && e.fila.vazia();
            if (m == 0) e.fila.limpar();
            if (m == 1) despejar();
            if (!(d & 0x40)) {
                e.irq = false;
                irq_.baixar(IrqSpu);
            }
            break;
        }
        case 0xD7: e.reg[r] = antes; break;
        default: break;
    }
}

}  // namespace rhemu::ps1
