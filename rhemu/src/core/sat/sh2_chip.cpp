// RH-Emu — periféricos do SH-2. Ver sh2_chip.hpp.
#include "sh2_chip.hpp"

#include <algorithm>

namespace rhemu::sat {
namespace {
constexpr uint32_t kDivFrt[4] = {3, 5, 7, 63};                      // 63: relógio de fora, que o Saturn não liga
constexpr uint32_t kDivWdt[8] = {1, 6, 7, 8, 9, 10, 12, 13};
uint32_t junta(uint32_t velho, uint32_t v, uint32_t o, uint32_t larg) {   // escrita parcial num registrador de 32 bits
    if (larg == 32) return v;
    const uint32_t d = larg == 16 ? (2 - (o & 2)) * 8 : (3 - (o & 3)) * 8, m = (larg == 16 ? 0xFFFFu : 0xFFu) << d;
    return (velho & ~m) | (v << d & m);
}
}  // namespace

void Sh2Chip::reiniciar(bool mestre, uint64_t t) {
    e = {};
    e.mestre = mestre;
    e.t_frc = e.t_wdt = t;
    e.ocra = e.ocrb = 0xFFFF;
    e.tier = 1, e.tocr = 0xE0, e.wtcsr = 0x18, e.rstcsr = 0x1F;
    e.sci[1] = 0xFF, e.sci[3] = 0xFF, e.sci[4] = 0x84;
    e.bsc[0] = mestre ? 0x3F0 : 0x83F0, e.bsc[1] = 0xFC, e.bsc[2] = 0xAAFF;
    for (Dma& d : e.dma) d.fim = kNunca;
}

void Sh2Chip::frt(uint64_t t) {
    const uint32_t s = kDivFrt[e.tcr & 3];
    uint64_t n = s < 60 && t > e.t_frc ? (t >> s) - (e.t_frc >> s) : 0;
    e.t_frc = std::max(t, e.t_frc);
    const bool zera = e.ftcsr & 1;
    while (n) {
        const bool curto = zera && e.frc <= e.ocra;
        const uint32_t ate = curto ? e.ocra + 1u - e.frc : 0x10000u - e.frc, p = (uint32_t)std::min<uint64_t>(n, ate), f = e.frc + p;
        if (e.ocra > e.frc && e.ocra <= f) e.ftcsr |= 8;
        if (e.ocrb > e.frc && e.ocrb <= f) e.ftcsr |= 4;
        n -= p;
        e.frc = (uint16_t)f;
        if (p == ate) {
            if (!curto) e.ftcsr |= 2;
            e.frc = 0;
            if (!e.ocra) e.ftcsr |= 8;
            if (!e.ocrb) e.ftcsr |= 4;
            const uint32_t volta = zera ? e.ocra + 1u : 0x10000u;
            if (n > 2 * (uint64_t)volta) n = n % volta + volta;
        }
    }
}
void Sh2Chip::wdt(uint64_t t) {
    if (e.wtcsr & 0x20) {
        const uint32_t s = kDivWdt[e.wtcsr & 7];
        const uint64_t n = e.wtcnt + ((t >> s) - (e.t_wdt >> s));
        if (n > 0xFF) (e.wtcsr & 0x40 ? e.rstcsr : e.wtcsr) |= 0x80;
        e.wtcnt = (uint8_t)n;
    }
    e.t_wdt = std::max(t, e.t_wdt);
}
uint64_t Sh2Chip::evento(uint64_t) const {
    uint64_t ev = kNunca;
    if (const uint32_t s = kDivFrt[e.tcr & 3]; s < 60) {
        const uint64_t base = e.t_frc >> s;
        const bool curto = (e.ftcsr & 1) && e.frc <= e.ocra;
        const uint32_t volta = curto ? e.ocra + 1u : 0x10000u;
        const auto ate = [&](uint32_t x) { return base + (x > e.frc ? x - e.frc : volta - e.frc + x); };
        if ((e.tier & 8) && !(e.ftcsr & 8)) ev = std::min(ev, ate(e.ocra) << s);
        if ((e.tier & 4) && !(e.ftcsr & 4)) ev = std::min(ev, ate(e.ocrb) << s);
        if ((e.tier & 2) && !(e.ftcsr & 2)) ev = std::min(ev, (base + 0x10000 - e.frc) << s);
    }
    if ((e.wtcsr & 0xE0) == 0x20) { const uint32_t s = kDivWdt[e.wtcsr & 7]; ev = std::min(ev, ((e.t_wdt >> s) + 0x100 - e.wtcnt) << s); }
    return std::min({ev, e.dma[0].fim, e.dma[1].fim});
}
uint32_t Sh2Chip::ftcsr_vale(uint64_t t) const {
    Sh2Chip c = *this;   // os mesmos instantes de evento(), com todos os avisos do FRT ligados e o resto desligado
    c.e.tier |= 14, c.e.wtcsr = 0, c.e.dma[0].fim = c.e.dma[1].fim = kNunca;
    const uint64_t ev = c.evento(t);
    return ev == kNunca ? 0xFFFFFFFFu : ev <= t ? 0 : (uint32_t)std::min<uint64_t>(ev - t, 1u << 30);
}
void Sh2Chip::captura(uint64_t t) {
    frt(t);
    e.icr = e.frc, e.ftcsr |= 0x80;
}

void Sh2Chip::dividir(bool longo) {
    const int32_t d = (int32_t)e.dvsr;
    const int64_t n = longo ? (int64_t)((uint64_t)e.dvdnth << 32 | e.dvdntl) : (int32_t)e.dvdntl;
    bool estoura = d == 0;
    int64_t q = 0, r = 0;
    if (!estoura) {
        if (n == INT64_MIN && d == -1) estoura = true;
        else q = n / d, r = n % d, estoura = q > INT32_MAX || q < INT32_MIN;
    }
    if (estoura) {
        e.dvcr |= 1;
        // O chip desiste depois de três passos: o resto fica como estava ali.
        int64_t a = (int32_t)e.dvdnth;
        uint32_t b = e.dvdntl;
        bool qb = a < 0, m = d < 0;
        for (int k = 0; k < 3; k++) {
            a = (int64_t)((uint64_t)a << 1 | b >> 31), b = b << 1 | (uint32_t)(qb == m);
            a += qb == m ? -(int64_t)d : (int64_t)d;
            qb = a < 0;
        }
        e.dvdnth = (uint32_t)a;
        e.dvdntl = e.dvcr & 2 ? b : (n < 0) != (d < 0) ? 0x80000000u : 0x7FFFFFFFu;
    } else e.dvdntl = (uint32_t)q, e.dvdnth = (uint32_t)r;
    e.dvdnt = e.dvdntl, e.dvdntuh = e.dvdnth, e.dvdntul = e.dvdntl;
}

uint32_t Sh2Chip::pedido(uint32_t& nivel) const {
    uint32_t v = 0;
    nivel = 0;
    const auto ve = [&](uint32_t n, uint32_t x) { if (n > nivel) nivel = n, v = x; };
    if (e.nmi) return nivel = 16, 11;
    if (e.irl) ve(e.irl, (e.icr_int & 1) ? e.irl_vetor : 64u + e.irl / 2);
    if ((e.dvcr & 3) == 3) ve(e.ipra >> 12, e.vcrdiv & 0x7F);
    for (const Dma& d : e.dma) if ((d.chcr & 6) == 6) ve(e.ipra >> 8 & 15, d.vcr & 0x7F);
    if ((e.wtcsr & 0xC0) == 0x80) ve(e.ipra >> 4 & 15, e.vcrwdt >> 8 & 0x7F);
    const uint32_t f = e.ftcsr & e.tier, nf = e.iprb >> 8 & 15;
    if (f & 0x80) ve(nf, e.vcrc >> 8 & 0x7F);
    else if (f & 0x0C) ve(nf, e.vcrc & 0x7F);
    else if (f & 0x02) ve(nf, e.vcrd >> 8 & 0x7F);
    return v;
}

uint32_t Sh2Chip::ler8(uint32_t o, uint64_t t) {
    const auto meio = [&](uint16_t v) { return (uint32_t)(o & 1 ? v & 0xFF : v >> 8); };
    if (o >= 0x10 && o < 0x1A) frt(t);
    if (o >= 0x80 && o < 0x84) wdt(t);
    switch (o) {
        case 0x00: case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: return e.sci[o];
        case 0x10: return e.tier;
        case 0x11: return e.ftcsr;
        case 0x12: tmp_ = (uint8_t)e.frc; return e.frc >> 8;
        case 0x13: return tmp_;
        case 0x14: case 0x15: return meio(e.tocr & 0x10 ? e.ocrb : e.ocra);
        case 0x16: return e.tcr;
        case 0x17: return e.tocr;
        case 0x18: case 0x19: return meio(e.icr);
        case 0x60: case 0x61: return meio(e.iprb);
        case 0x62: case 0x63: return meio(e.vcra);
        case 0x64: case 0x65: return meio(e.vcrb);
        case 0x66: case 0x67: return meio(e.vcrc);
        case 0x68: case 0x69: return meio(e.vcrd);
        case 0x71: return e.dma[0].drcr;
        case 0x72: return e.dma[1].drcr;
        case 0x80: return e.wtcsr | 0x18u;
        case 0x81: return e.wtcnt;
        case 0x83: return e.rstcsr;
        case 0x91: return e.sbycr;
        case 0x92: return e.ccr;
        case 0xE0: case 0xE1: return meio(e.icr_int);
        case 0xE2: case 0xE3: return meio(e.ipra);
        case 0xE4: case 0xE5: return meio(e.vcrwdt);
        default: return 0;
    }
}
uint32_t Sh2Chip::ler(uint32_t o, uint32_t larg, uint64_t t) {
    if (o < 0x100) {
        if (larg == 8) return ler8(o, t);
        if (larg == 16) { const uint32_t a = ler8(o & ~1u, t); return a << 8 | ler8(o | 1, t); }
        return ler(o & ~3u, 16, t) << 16 | ler(o | 2, 16, t);
    }
    uint32_t v = 0;
    const uint32_t r = o & 0xFC;
    if (r < 0x40) {
        switch (r & 0x1C) {
            case 0x00: v = e.dvsr; break;
            case 0x04: v = e.dvdnt; break;
            case 0x08: v = e.dvcr; break;
            case 0x0C: v = e.vcrdiv; break;
            case 0x10: v = e.dvdnth; break;
            case 0x14: v = e.dvdntl; break;
            case 0x18: v = e.dvdntuh; break;
            default: v = e.dvdntul; break;
        }
    } else if (r < 0x80) v = e.ubc[(r - 0x40) / 4];
    else if (r < 0xA0) { const Dma& d = e.dma[r >> 4 & 1]; v = (r & 12) == 0 ? d.sar : (r & 12) == 4 ? d.dar : (r & 12) == 8 ? d.tcr : d.chcr; }
    else if (r == 0xA0) v = e.dma[0].vcr;
    else if (r == 0xA8) v = e.dma[1].vcr;
    else if (r == 0xB0) v = e.dmaor;
    else if (r >= 0xE0) v = r == 0xE0 ? (e.bsc[0] & 0x7FFF) | (e.mestre ? 0 : 0x8000) : e.bsc[(r - 0xE0) / 4];
    return larg == 32 ? v : larg == 16 ? v >> (2 - (o & 2)) * 8 & 0xFFFF : v >> (3 - (o & 3)) * 8 & 0xFF;
}

void Sh2Chip::esc8(uint32_t o, uint8_t v, uint64_t t) {
    const auto meio = [&](uint16_t& r, uint16_t m) { r = (uint16_t)((o & 1 ? (r & 0xFF00) | v : (r & 0xFF) | v << 8) & m); };
    if (o >= 0x10 && o < 0x1A) frt(t);
    switch (o) {
        case 0x00: case 0x01: case 0x02: case 0x03: e.sci[o] = v; break;
        case 0x04: e.sci[4] = (uint8_t)((e.sci[4] & (v | 6)) | 0x84); break;   // nada na porta serial: ela está sempre livre
        case 0x10: e.tier = (v & 0x8E) | 1; break;
        case 0x11: e.ftcsr = (uint8_t)((e.ftcsr & v & 0x8E) | (v & 1)); break;
        case 0x12: case 0x14: tmp_ = v; break;
        case 0x13: e.frc = (uint16_t)(tmp_ << 8 | v); break;
        case 0x15: (e.tocr & 0x10 ? e.ocrb : e.ocra) = (uint16_t)(tmp_ << 8 | v); break;
        case 0x16: e.tcr = v & 0x83; break;
        case 0x17: e.tocr = (v & 0x13) | 0xE0; break;
        case 0x60: case 0x61: meio(e.iprb, 0xFF00); break;
        case 0x62: case 0x63: meio(e.vcra, 0x7F7F); break;
        case 0x64: case 0x65: meio(e.vcrb, 0x7F7F); break;
        case 0x66: case 0x67: meio(e.vcrc, 0x7F7F); break;
        case 0x68: case 0x69: meio(e.vcrd, 0x7F00); break;
        case 0x71: e.dma[0].drcr = v & 3; break;
        case 0x72: e.dma[1].drcr = v & 3; break;
        case 0x91: e.sbycr = v & 0xDF; break;
        case 0x92: e.ccr = v & 0xCF; break;
        case 0xE0: case 0xE1: { const uint16_t nmil = e.icr_int & 0x8000; meio(e.icr_int, 0x0101); e.icr_int |= nmil; break; }
        case 0xE2: case 0xE3: meio(e.ipra, 0xFFF0); break;
        case 0xE4: case 0xE5: meio(e.vcrwdt, 0x7F7F); break;
        default: break;
    }
}
void Sh2Chip::esc(uint32_t o, uint32_t v, uint32_t larg, uint64_t t) {
    if (o < 0x100) {
        if (larg == 32) return esc(o & ~3u, v >> 16, 16, t), esc(o | 2, v & 0xFFFF, 16, t);
        if (larg == 8) { if (o < 0x80 || o >= 0x84) esc8(o, (uint8_t)v, t); return; }
        o &= ~1u;
        if (o == 0x80) {          // WDT: a chave vai no byte de cima
            wdt(t);
            if (v >> 8 == 0x5A) e.wtcnt = (uint8_t)v;
            else if (v >> 8 == 0xA5) {
                e.wtcsr = (uint8_t)((e.wtcsr & v & 0x80) | (v & 0x67));
                if (!(v & 0x20)) e.wtcnt = 0;
            }
        } else if (o == 0x82) {
            if (v >> 8 == 0xA5 && !(v & 0x80)) e.rstcsr &= 0x7F;
            else if (v >> 8 == 0x5A) e.rstcsr = (uint8_t)((e.rstcsr & 0x80) | (v & 0x60) | 0x1F);
        } else esc8(o, (uint8_t)(v >> 8), t), esc8(o | 1, (uint8_t)v, t);
        return;
    }
    const uint32_t r = o & 0xFC;
    if (r < 0x40) {
        switch (r & 0x1C) {
            case 0x00: e.dvsr = junta(e.dvsr, v, o, larg); break;
            case 0x04: e.dvdnt = e.dvdntl = junta(e.dvdnt, v, o, larg), e.dvdnth = (uint32_t)((int32_t)e.dvdntl >> 31), dividir(false); break;
            case 0x08: e.dvcr = junta(e.dvcr, v, o, larg) & 3; break;
            case 0x0C: e.vcrdiv = junta(e.vcrdiv, v, o, larg) & 0xFFFF; break;
            case 0x10: e.dvdnth = junta(e.dvdnth, v, o, larg); break;
            case 0x14: e.dvdntl = junta(e.dvdntl, v, o, larg), dividir(true); break;
            case 0x18: e.dvdntuh = junta(e.dvdntuh, v, o, larg); break;
            default: e.dvdntul = junta(e.dvdntul, v, o, larg); break;
        }
    } else if (r < 0x80) e.ubc[(r - 0x40) / 4] = junta(e.ubc[(r - 0x40) / 4], v, o, larg);
    else if (r < 0xA0) {
        Dma& d = e.dma[r >> 4 & 1];
        if ((r & 12) == 0) d.sar = junta(d.sar, v, o, larg);
        else if ((r & 12) == 4) d.dar = junta(d.dar, v, o, larg);
        else if ((r & 12) == 8) d.tcr = junta(d.tcr, v, o, larg) & 0xFFFFFF;
        else {
            const uint32_t n = junta(d.chcr, v, o, larg);
            d.chcr = (n & 0xFFFD) | (d.chcr & n & 2);   // TE só se apaga
            if (!(d.chcr & 1)) d.fim = kNunca;
        }
    }
    else if (r == 0xA0) e.dma[0].vcr = junta(e.dma[0].vcr, v, o, larg);
    else if (r == 0xA8) e.dma[1].vcr = junta(e.dma[1].vcr, v, o, larg);
    else if (r == 0xB0) { const uint32_t n = junta(e.dmaor, v, o, larg); e.dmaor = (n & 9) | (e.dmaor & n & 6); }
    else if (r >= 0xE0 && larg != 8) {   // o controlador do barramento só aceita com a chave 0xA55A em cima
        if (larg == 32 && v >> 16 != 0xA55A) return;
        e.bsc[(r - 0xE0) / 4] = v & 0xFFFF;
    }
}

}  // namespace rhemu::sat
