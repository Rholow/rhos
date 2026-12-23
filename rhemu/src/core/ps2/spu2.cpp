#include "spu2.hpp"

#include <algorithm>
#include <cstring>

#include "../ps1/spu_contas.hpp"

namespace rhemu::ps2 {
using ps1::kFiltro;
using ps1::lim16;
using ps1::tab;
using ps1::vezes;

namespace {
// Registradores (bytes a partir do começo do núcleo).
enum : uint32_t {
    PMON = 0x180, NON = 0x184, VMIXL = 0x188, VMIXEL = 0x18C, VMIXR = 0x190, VMIXER = 0x194, MMIX = 0x198, ATTR = 0x19A, IRQA = 0x19C,
    KON = 0x1A0, KOFF = 0x1A4, TSA = 0x1A8, DADOS = 0x1AC, ADMAS = 0x1B0, SSA = 0x1C0, ESA = 0x2E0, REV = 0x2E4, EEA = 0x33C, ENDX = 0x340, STATX = 0x344,
    MVOL = 0x760, EVOL = 0x764, AVOL = 0x768, BVOL = 0x76C, MVOLX = 0x770, COEF = 0x774,
};
// Endereços da reverberação, na ordem dos registradores (os mesmos do PS1, menos os dois últimos "diferentes", trocados).
enum { dAPF1, dAPF2, mLSAME, mRSAME, mLCOMB1, mRCOMB1, mLCOMB2, mRCOMB2, dLSAME, dRSAME, mLDIFF, mRDIFF, mLCOMB3, mRCOMB3, mLCOMB4, mRCOMB4,
       dLDIFF, dRDIFF, mLAPF1, mRAPF1, mLAPF2, mRAPF2 };
enum { vIIR, vCOMB1, vCOMB2, vCOMB3, vCOMB4, vWALL, vAPF1, vAPF2, vLIN, vRIN };
uint32_t bits24(const uint16_t* reg, uint32_t off) { return reg[off >> 1] | (uint32_t)(reg[(off >> 1) + 1] & 255) << 16; }
}  // namespace

void Spu2::ligar(Iop& iop) {
    iop_ = &iop;
    iop.elo.chip_ler = [this](uint32_t e, uint32_t l) -> uint32_t {
        if (e < 0x1F900000 || e >= 0x1F900800) return 0;
        ate(iop_->agora());
        const uint32_t v = ler(e - 0x1F900000);
        return l == 32 ? v | (uint32_t)ler(e + 2 - 0x1F900000) << 16 : l == 8 ? v >> 8 * (e & 1) & 255 : v;
    };
    iop.elo.chip_esc = [this](uint32_t e, uint32_t v, uint32_t l) {
        if (e < 0x1F900000 || e >= 0x1F900800) return;
        ate(iop_->agora());
        escrever(e - 0x1F900000, (uint16_t)v);
        if (l == 32) escrever(e + 2 - 0x1F900000, (uint16_t)(v >> 16));
    };
    iop.elo.dma_spu = [this](int c, uint32_t m, uint32_t n, bool p) { return dma(c, m, n, p); };
}
void Spu2::reiniciar() {
    for (Nucleo& k : n_) k = {};
    std::memset(ram_, 0, sizeof ram_);
    t_ = 0, relogio_ = 0, usado_ = false;
    tab();
    som_.clear();
}
void Spu2::ate(uint64_t t) {
    while (t_ + kPasso <= t) t_ += kPasso, amostra();
}
void Spu2::conferir(uint32_t a) {
    for (int c = 0; c < 2; c++) {
        Nucleo& k = n_[c];
        if ((k.reg[ATTR >> 1] & 0x40) && !k.irq && par(k, IRQA) == a) k.irq = true, iop_->interrupcao(9);
    }
}

// ---------------------------------------------------------------- transferência
uint64_t Spu2::dma(int c, uint32_t madr, uint32_t palavras, bool para_chip) {
    ate(iop_->agora());
    Nucleo& k = n_[c];
    const uint32_t bytes = std::min(palavras * 4, kIopRam);
    uint8_t* r = iop_->ram();
    if (para_chip && (k.reg[ADMAS >> 1] >> c & 1)) {
        usado_ = true;
        if (k.pos >= k.fila.size()) k.fila.clear(), k.pos = 0;
        const size_t ini = k.fila.size();
        k.fila.resize(ini + bytes / 2);
        for (uint32_t i = 0; i < bytes / 2; i++) std::memcpy(&k.fila[ini + i], r + ((madr + 2 * i) & (kIopRam - 1)), 2);
        // Avisa quando a última metade de bloco começa a tocar: é a hora de mandar mais.
        const uint64_t falta = (k.fila.size() - k.pos) / 2;
        return std::max<uint64_t>(1, falta > 256 ? falta - 256 : falta) * kPasso;
    }
    for (uint32_t i = 0; i < bytes / 2; i++) {
        uint8_t* p = r + ((madr + 2 * i) & (kIopRam - 1));
        if (para_chip) std::memcpy(&ram_[k.tsa], p, 2);
        else std::memcpy(p, &ram_[k.tsa], 2);
        conferir(k.tsa);
        k.tsa = (k.tsa + 1) & (kRam - 1);
    }
    return palavras * 3;
}

// ---------------------------------------------------------------- vozes
bool Spu2::vez(uint32_t inc) const { return inc >= 0x8000 || !(relogio_ & (0x8000 / std::max(1u, inc) - 1)); }
void Spu2::por_volume(Volume& v, uint16_t r) {
    if (!(r & 0x8000)) { v.ativo = false, v.atual = (int16_t)(r << 1); return; }
    v.ritmo = r & 0x7F, v.negativo = r >> 12 & 1, v.desce = r >> 13 & 1, v.exponencial = r >> 14 & 1, v.ativo = v.ritmo != 0x7F;
}
void Spu2::andar_volume(Volume& v) {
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
    p = !v.desce ? lim16(p) : v.negativo ? std::clamp(p, -0x8000, 0) : std::max(0, p);
    v.atual = (int16_t)p;
    v.ativo = v.desce ? v.atual != 0 : v.atual != (v.negativo ? -0x8000 : 0x7FFF);
}
void Spu2::fase(Voz& v, FaseVoz f) {
    v.fase = f;
    const uint16_t a = v.adsr1, s = v.adsr2;
    uint8_t r = 0, masc = 0x7F;
    bool desce = false, expo = false;
    v.alvo = 0;
    switch (f) {
        case Desligada: break;
        case Ataque: v.alvo = 0x7FFF, r = a >> 8 & 0x7F, expo = a >> 15; break;
        case Queda: v.alvo = (uint16_t)std::min(0x7FFF, ((a & 15) + 1) << 11), r = (uint8_t)((a >> 4 & 15) << 2), desce = expo = true; break;
        case Sustenta: r = s >> 6 & 0x7F, desce = s >> 14 & 1, expo = s >> 15; break;
        case Solta: r = (uint8_t)((s & 31) << 2), desce = true, expo = s >> 5 & 1, masc = 0x7C; break;
    }
    v.env = {r >= 48 && (r & masc) == masc, desce, expo, r};
}
void Spu2::envelope(Voz& v) {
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
    if (passou) fase(v, v.fase == Ataque ? Queda : v.fase == Queda ? Sustenta : Desligada);
}
void Spu2::decodificar(Nucleo& k, Voz& v) {
    static const int32_t pos[5] = {0, 60, 115, 98, 122}, neg[5] = {0, 0, -52, -55, -60};
    const uint32_t a = v.atual;
    for (uint32_t i = 0; i < 8; i++) conferir((a + i) & (kRam - 1));
    const uint16_t cab = (uint16_t)ram_[a];
    v.fim_laco = cab >> 8 & 1, v.repete_laco = cab >> 9 & 1;
    if ((cab >> 10 & 1) && !v.ignora_laco) v.repete = a;
    if (v.fase == Desligada) return;
    const int desl = (cab & 15) > 12 ? 9 : cab & 15, filtro = std::min(cab >> 4 & 7, 4);
    v.am[0] = v.am[28], v.am[1] = v.am[29], v.am[2] = v.am[30];
    int32_t s1 = v.ant[0], s2 = v.ant[1];
    for (uint32_t q = 0; q < 28; q++) {
        const uint32_t w = (uint16_t)ram_[(a + 1 + (q >> 2)) & (kRam - 1)] >> 4 * (q & 3) & 15;
        const int32_t nib = (int16_t)(w << 12) >> desl;
        const int32_t s = lim16(nib + (s1 * pos[filtro] >> 6) + (s2 * neg[filtro] >> 6));
        s2 = s1, s1 = s;
        v.am[3 + q] = (int16_t)s;
    }
    v.ant[0] = (int16_t)s1, v.ant[1] = (int16_t)s2;
}
void Spu2::voz(Nucleo& k, int n, int32_t modula, int32_t& esq, int32_t& dir) {
    Voz& v = k.v[n];
    esq = dir = 0;
    if (v.atraso) {
        if (v.atraso == 4) v.endx = false;
        if (--v.atraso == 0) v.conta = 0x1000;
        v.ultima = 0;
        return;
    }
    if (v.fase == Desligada && !v.vol_adsr) { v.ultima = 0; return; }   // calada: nada se ouve nem se vê
    if (!v.tem) decodificar(k, v), v.tem = true;
    int32_t s = 0;
    if (v.vol_adsr) {
        const int16_t* g = tab().gauss;
        const uint32_t f = v.conta >> 4 & 255;
        const int16_t* a = &v.am[v.conta >> 12 & 31];
        const int32_t i = (g[255 - f] * a[0] >> 15) + (g[511 - f] * a[1] >> 15) + (g[256 + f] * a[2] >> 15) + (g[f] * a[3] >> 15);
        s = vezes(bits24(k.reg, NON) >> n & 1 ? k.ruido : i, v.vol_adsr);
    }
    v.ultima = (int16_t)s;
    if (v.fase != Desligada) envelope(v);
    uint32_t passo = v.taxa;
    if (n && (bits24(k.reg, PMON) >> n & 1)) passo = (uint16_t)vezes((int16_t)passo, lim16(modula) + 0x8000);
    v.conta += std::min(passo, 0x3FFFu);
    if (v.conta >> 12 >= 28) {
        v.conta -= 28 << 12;
        v.tem = false;
        v.atual = (v.atual + 8) & (kRam - 1);
        if (v.fim_laco) {
            v.endx = true;
            v.atual = v.repete & (kRam - 8);
            if (!v.repete_laco) v.fase = Desligada, v.vol_adsr = 0;
        }
    }
    esq = vezes(s, v.vol[0].atual), dir = vezes(s, v.vol[1].atual);
    andar_volume(v.vol[0]), andar_volume(v.vol[1]);
}
void Spu2::ruido(Nucleo& k) {
    static const uint8_t freq[4] = {0, 84, 140, 180};
    const uint32_t c = k.reg[ATTR >> 1] >> 8 & 63, f = freq[c & 3];
    k.conta_ruido += 0x10000 + f;
    if ((k.conta_ruido & 0xFFFF) >= 210) k.conta_ruido += 0x10000 - f;
    const uint32_t lim = (0x8000u >> (c >> 2)) << 16;
    if (k.conta_ruido < lim) return;
    k.conta_ruido %= lim;
    const uint32_t n = (uint16_t)k.ruido, b = 1 ^ (n >> 15 & 1) ^ (n >> 12 & 1) ^ (n >> 11 & 1) ^ (n >> 10 & 1);
    k.ruido = (int16_t)(n << 1 | b);
}

// ---------------------------------------------------------------- mistura
void Spu2::amostra() {
    int32_t saida[2][2] = {};
    relogio_++;
    for (int c = 0; c < 2; c++) {
        Nucleo& k = n_[c];
        const auto vol = [&](uint32_t r) { return (int32_t)(int16_t)k.reg[(r + 0x28 * (uint32_t)c) >> 1]; };
        const uint32_t ml = bits24(k.reg, VMIXL), mr = bits24(k.reg, VMIXR), mel = bits24(k.reg, VMIXEL), mer = bits24(k.reg, VMIXER), mix = k.reg[MMIX >> 1];
        int32_t seco[2] = {}, molhado[2] = {}, modula = 0;
        for (int n = 0; n < 24; n++) {
            Voz& v = k.v[n];
            int32_t a, b;
            voz(k, n, modula, a, b);
            modula = v.ultima;
            if (ml >> n & 1) seco[0] += a;
            if (mr >> n & 1) seco[1] += b;
            if (mel >> n & 1) molhado[0] += a;
            if (mer >> n & 1) molhado[1] += b;
            if (v.koff) {
                v.koff = false;
                if (v.fase != Desligada && v.fase != Solta) fase(v, Solta);
            }
            if (v.kon) {
                v.kon = false, v.conta = 0, v.atual = v.inicio & (kRam - 8), v.tem = v.ignora_laco = false;
                v.ant[0] = v.ant[1] = 0;
                std::fill(std::begin(v.am), std::end(v.am), (int16_t)0);
                v.atraso = 4, v.vol_adsr = 0;
                fase(v, Ataque);
            }
        }
        ruido(k);
        int32_t ent[2] = {};
        if (k.pos + 1 < k.fila.size()) {
            const size_t bloco = k.pos / 512 * 512, i = k.pos % 512 / 2;
            ent[0] = k.fila[bloco + i];
            ent[1] = bloco + 256 + i < k.fila.size() ? k.fila[bloco + 256 + i] : 0;
            k.pos += 2;
        }
        ent[0] = vezes(ent[0], vol(BVOL)), ent[1] = vezes(ent[1], vol(BVOL + 2));
        const int32_t ext[2] = {c ? vezes(saida[0][0], vol(AVOL)) : 0, c ? vezes(saida[0][1], vol(AVOL + 2)) : 0};
        int32_t s[2], r[2];
        for (int q = 0; q < 2; q++) {
            s[q] = (mix >> (11 - q) & 1 ? lim16(seco[q]) : 0) + (mix >> (7 - q) & 1 ? ent[q] : 0) + (mix >> (3 - q) & 1 ? ext[q] : 0);
            r[q] = lim16((mix >> (9 - q) & 1 ? lim16(molhado[q]) : 0) + (mix >> (5 - q) & 1 ? ent[q] : 0) + (mix >> (1 - q) & 1 ? ext[q] : 0));
        }
        if (k.reg[ATTR >> 1] & 0x80) reverberar(k, r[0], r[1]);
        else r[0] = r[1] = 0;
        for (int q = 0; q < 2; q++) {
            saida[c][q] = vezes(lim16(s[q] + vezes(r[q], vol(EVOL + 2 * (uint32_t)q))), k.geral[q].atual);
            andar_volume(k.geral[q]);
        }
    }
    if (som_.size() < 48000 * 4) som_.push_back((int16_t)saida[1][0]), som_.push_back((int16_t)saida[1][1]);
}

// ---------------------------------------------------------------- reverberação (24 kHz)
uint32_t Spu2::end_rev(const Nucleo& k, int r, int32_t menos) const {
    const uint32_t ini = par(k, ESA), fim = ((uint32_t)(k.reg[EEA >> 1] & 15) << 16) | 0xFFFF, tam = fim > ini ? fim - ini + 1 : 1;
    return ini + (k.rev_pos + ((uint32_t)k.reg[(REV + 4 * (uint32_t)r) >> 1] << 16 | k.reg[(REV + 4 * (uint32_t)r + 2) >> 1]) + tam - (uint32_t)menos) % tam;
}
void Spu2::conta_reverb(Nucleo& k) {
    const uint32_t c0 = (COEF + (&k == n_ ? 0u : 0x28u)) >> 1;
    const auto v = [&](int r) { return (int32_t)(int16_t)k.reg[c0 + (uint32_t)r]; };
    const auto le = [&](int r, int32_t menos = 0) { return (int32_t)ram_[end_rev(k, r, menos)]; };
    const auto esc = [&](int r, int32_t x) { ram_[end_rev(k, r)] = (int16_t)lim16(x); };
    int32_t ent[2];
    const uint32_t p0 = (k.rev_n - 39u) & 63;
    for (int c = 0; c < 2; c++) {
        const int16_t* f = &k.desce[c][p0];
        int32_t s = 0x4000 * f[19];
        for (int n = 0; n < 20; n++) s += kFiltro[n] * f[n * 2];
        ent[c] = lim16(s >> 15);
    }
    const int32_t in[2] = {ent[0] * v(vLIN) >> 15, ent[1] * v(vRIN) >> 15}, iir = v(vIIR);
    const int q[4][3] = {{mLSAME, dLSAME, 0}, {mRSAME, dRSAME, 1}, {mLDIFF, dRDIFF, 0}, {mRDIFF, dLDIFF, 1}};
    int32_t res[4];
    for (int i = 0; i < 4; i++) {
        const int32_t x = lim16((le(q[i][1]) * v(vWALL) >> 15) + in[q[i][2]]), a = le(q[i][0], 1);
        res[i] = lim16((int32_t)((x * iir >> 14) + (((int64_t)a * (32768 - iir)) >> 14)) >> 1);
    }
    for (int i = 0; i < 4; i++) esc(q[i][0], res[i]);
    for (int c = 0; c < 2; c++) {
        const int32_t acc = lim16(((le(mLCOMB1 + c) * v(vCOMB1) >> 14) + (le(mLCOMB2 + c) * v(vCOMB2) >> 14) + (le(mLCOMB3 + c) * v(vCOMB3) >> 14) + (le(mLCOMB4 + c) * v(vCOMB4) >> 14)) >> 1);
        const auto antes = [&](int d) { return (int32_t)(par(k, REV + 4 * (uint32_t)d)); };
        const int32_t a1 = le(mLAPF1 + c, antes(dAPF1)), a2 = le(mLAPF2 + c, antes(dAPF2));
        esc(mLAPF1 + c, acc - (a1 * v(vAPF1) >> 15));
        esc(mLAPF2 + c, (v(vAPF1) * acc >> 15) - (a1 * (int16_t)(0x8000 ^ v(vAPF1)) >> 15) - (a2 * v(vAPF2) >> 15));
        const uint32_t i = k.rev_n >> 1;
        k.sobe[c][i] = k.sobe[c][i | 0x20] = (int16_t)((le(mLAPF1 + c) + le(mLAPF2 + c)) >> 1);
    }
    k.rev_pos++;
    const uint32_t ini = par(k, ESA), fim = ((uint32_t)(k.reg[EEA >> 1] & 15) << 16) | 0xFFFF;
    if (ini + k.rev_pos > fim) k.rev_pos = 0;
}
void Spu2::reverberar(Nucleo& k, int32_t& l, int32_t& r) {
    const uint32_t n = k.rev_n;
    k.desce[0][n] = k.desce[0][n | 0x40] = (int16_t)l;
    k.desce[1][n] = k.desce[1][n | 0x40] = (int16_t)r;
    if (n & 1) conta_reverb(k);
    int32_t s[2];
    for (int c = 0; c < 2; c++) {
        const int16_t* f = &k.sobe[c][((n - 39u) & 63) >> 1];
        if (n & 1) { s[c] = f[9]; continue; }
        int32_t a = 0;
        for (int q = 0; q < 20; q++) a += kFiltro[q] * f[q];
        s[c] = lim16(a >> 14);
    }
    k.rev_n = (uint8_t)((n + 1) & 63);
    l = s[0], r = s[1];
}

// ---------------------------------------------------------------- registradores
uint16_t Spu2::ler(uint32_t a) {
    const int c = a >= 0x400 && a < 0x760 ? 1 : a >= 0x788 && a < 0x7B0 ? 1 : 0;
    Nucleo& k = n_[c];
    const uint32_t o = a < 0x760 ? a & 0x3FE : a & 0x7FE;
    if (a >= 0x7B0) {
        if (o == 0x7C2) return (uint16_t)(n_[0].irq << 2 | n_[1].irq << 3);
        return n_[0].reg[o >> 1];
    }
    if (o < 0x180) {
        const Voz& v = k.v[o >> 4];
        switch (o & 14) {
            case 0: case 2: return v.volr[o >> 1 & 1];
            case 4: return v.taxa;
            case 6: return v.adsr1;
            case 8: return v.adsr2;
            case 10: return (uint16_t)v.vol_adsr;
            default: return (uint16_t)v.vol[o >> 1 & 1].atual;
        }
    }
    if (o >= SSA && o < ESA) {
        const Voz& v = k.v[(o - SSA) / 12];
        const uint32_t q = (o - SSA) % 12, e = q < 4 ? v.inicio : q < 8 ? v.repete : v.atual;
        return (uint16_t)(q & 2 ? e : e >> 16);
    }
    switch (o) {
        case TSA: return (uint16_t)(k.tsa >> 16);
        case TSA + 2: return (uint16_t)k.tsa;
        case ENDX: case ENDX + 2: {
            uint16_t b = 0;
            for (int n = 0, de = o == ENDX ? 0 : 16; n < 16 && de + n < 24; n++) b |= (uint16_t)(k.v[de + n].endx << n);
            return b;
        }
        case STATX: return 0x80;
        default: break;
    }
    const uint32_t g = 0x28 * (uint32_t)c;
    if (o == MVOLX + g || o == MVOLX + 2 + g) return (uint16_t)k.geral[o >> 1 & 1].atual;
    return k.reg[o >> 1];
}
void Spu2::escrever(uint32_t a, uint16_t d) {
    const int c = a >= 0x400 && a < 0x760 ? 1 : a >= 0x788 && a < 0x7B0 ? 1 : 0;
    Nucleo& k = n_[c];
    const uint32_t o = a < 0x760 ? a & 0x3FE : a & 0x7FE;
    if (a >= 0x7B0) {
        n_[0].reg[o >> 1] = d;
        return;
    }
    k.reg[o >> 1] = d;
    if (o < 0x180) {
        Voz& v = k.v[o >> 4];
        switch (o & 14) {
            case 0: case 2: v.volr[o >> 1 & 1] = d, por_volume(v.vol[o >> 1 & 1], d); break;
            case 4: v.taxa = d; break;
            case 6: v.adsr1 = d, fase(v, v.fase); break;
            case 8: v.adsr2 = d, fase(v, v.fase); break;
            case 10: v.vol_adsr = (int16_t)d; break;
            default: break;
        }
        return;
    }
    if (o >= SSA && o < ESA) {
        Voz& v = k.v[(o - SSA) / 12];
        const uint32_t q = (o - SSA) % 12;
        uint32_t& e = q < 4 ? v.inicio : q < 8 ? v.repete : v.atual;
        e = q & 2 ? (e & 0xF0000) | d : (e & 0xFFFF) | (uint32_t)(d & 15) << 16;
        if (q >= 4 && q < 8) v.ignora_laco = true;
        return;
    }
    const auto cada = [&](int de, auto f) { for (int n = 0; n < 16 && de + n < 24; n++) if (d >> n & 1) f(k.v[de + n]); };
    switch (o) {
        case KON: case KON + 2: cada(o == KON ? 0 : 16, [](Voz& v) { v.kon = true; }), usado_ |= d != 0; return;
        case KOFF: case KOFF + 2: cada(o == KOFF ? 0 : 16, [](Voz& v) { v.koff = true; }); return;
        case ENDX: case ENDX + 2: for (int n = 0, de = o == ENDX ? 0 : 16; n < 16 && de + n < 24; n++) k.v[de + n].endx = false; return;
        case TSA: k.tsa = (k.tsa & 0xFFFF) | (uint32_t)(d & 15) << 16; return;
        case TSA + 2: k.tsa = (k.tsa & 0xF0000) | d; return;
        case DADOS: ram_[k.tsa] = (int16_t)d, conferir(k.tsa), k.tsa = (k.tsa + 1) & (kRam - 1); return;
        case ATTR: if (!(d & 0x40)) k.irq = false; return;
        case ADMAS: if (!(d >> c & 1)) k.fila.clear(), k.pos = 0; return;
        case ESA: case ESA + 2: k.rev_pos = 0; return;
        default: break;
    }
    const uint32_t g = 0x28 * (uint32_t)c;
    if (o == MVOL + g || o == MVOL + 2 + g) por_volume(k.geral[o >> 1 & 1], d);
}
}  // namespace rhemu::ps2
