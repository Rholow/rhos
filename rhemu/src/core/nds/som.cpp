#include "som.hpp"

#include <algorithm>

namespace rhemu::nds {

namespace {
constexpr int16_t kPasso[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253,
    279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026,
    4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
constexpr int8_t kIndice[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
constexpr uint32_t masc_end = 0x07FFFFFC;
int32_t limitar(int32_t v) { return std::clamp(v, -0x8000, 0x7FFF); }
}  // namespace

void Som::comecar(int k) {
    Canal& c = e.canal[k];
    c.conta = 0, c.valor = 0, c.indice = 0, c.ruido = 0x7FFF;
    c.pos = (c.cnt >> 29 & 3) == 3 ? -1 : (c.cnt >> 29 & 3) == 2 ? -11 : -3;   // o console demora a começar
}

void Som::passo(int k) {
    Canal& c = e.canal[k];
    const uint32_t fmt = c.cnt >> 29 & 3, pnt = c.tmr_pnt >> 16, total = pnt + c.len, modo = c.cnt >> 27 & 3;
    c.pos++;
    if (fmt == 3) {
        if (k >= 14) {
            const bool x = c.ruido & 1;
            c.ruido >>= 1;
            if (x) c.ruido ^= 0x6000;
            c.valor = x ? -0x7FFF : 0x7FFF;
        } else if (k >= 8) {
            c.valor = (c.pos & 7) < 7 - (int)(c.cnt >> 24 & 7) ? -0x7FFF : 0x7FFF;
        }
        return;
    }
    if (c.pos < 0) return;
    const uint32_t por_palavra = fmt == 0 ? 4 : fmt == 1 ? 2 : 8, cab = fmt == 2 ? 1 : 0;
    if (total <= cab) return;
    if ((uint32_t)c.pos >= (total - cab) * por_palavra) {
        if (modo == 1) {
            c.pos = (int32_t)((std::max(pnt, cab) - cab) * por_palavra);
            if (fmt == 2) c.valor = c.laco_valor, c.indice = c.laco_indice;
        } else {
            c.cnt &= 0x7FFFFFFF;
            if (!(c.cnt & 0x8000)) c.valor = 0;
            return;
        }
    }
    const uint32_t p = (uint32_t)c.pos, sad = c.sad & masc_end;
    if (fmt == 0) {
        c.valor = (int32_t)(mem8(sad + p) << 24) >> 16;
    } else if (fmt == 1) {
        c.valor = (int16_t)(mem8(sad + 2 * p) | mem8(sad + 2 * p + 1) << 8);
    } else {
        if (!p) {
            c.valor = (int16_t)(mem8(sad) | mem8(sad + 1) << 8);
            c.indice = std::min<int32_t>((int32_t)(mem8(sad + 2) & 0x7F), 88);
        }
        if (p == (std::max(pnt, 1u) - 1) * 8) c.laco_valor = c.valor, c.laco_indice = c.indice;
        const uint32_t n = mem8(sad + 4 + p / 2) >> (p & 1) * 4 & 15;
        const int32_t s = kPasso[c.indice];
        int32_t d = s >> 3;
        if (n & 1) d += s >> 2;
        if (n & 2) d += s >> 1;
        if (n & 4) d += s;
        c.valor = n & 8 ? std::max(c.valor - d, -0x7FFF) : std::min(c.valor + d, 0x7FFF);
        c.indice = std::clamp(c.indice + kIndice[n & 7], 0, 88);
    }
}

void Som::capturar(int k, int32_t v) {
    Captura& c = e.cap[k];
    const uint32_t bytes = std::max(c.len & 0xFFFF, 1u) * 4, a = c.dad & masc_end;
    if (c.cnt & 8) gravar_(dono_, a + c.pos, (uint32_t)(v >> 8) & 0xFF, 8), c.pos++;
    else gravar_(dono_, a + c.pos, (uint32_t)v & 0xFFFF, 16), c.pos += 2;
    if (c.pos >= bytes) {
        c.pos = 0;
        if (c.cnt & 4) c.cnt &= ~0x80u;
    }
}

void Som::andar(uint64_t t, std::vector<int16_t>& saida) {
    for (; e.t + kCiclosAmostra <= t; e.t += kCiclosAmostra) {
        int64_t esq = 0, dir = 0;
        int32_t bruto[16];
        int64_t par_e[2] = {}, par_d[2] = {};   // canais 1 e 3, que podem sair direto
        for (int k = 0; k < 16; k++) {
            Canal& c = e.canal[k];
            bruto[k] = 0;
            if (!(c.cnt >> 31) && !(c.cnt & 0x8000 && c.valor)) continue;
            if (c.cnt >> 31) {
                const uint32_t per = 0x10000 - (c.tmr_pnt & 0xFFFF);
                for (c.conta += kCiclosAmostra / 2; c.conta >= per && c.cnt >> 31;) c.conta -= per, passo(k);
            }
            static const uint8_t kDiv[4] = {4, 3, 2, 0};
            const int32_t vol = (int32_t)(c.cnt & 127), v = c.valor * (1 << kDiv[c.cnt >> 8 & 3]) * (vol == 127 ? 128 : vol);   // 27 bits
            bruto[k] = v;
        }
        for (int k = 0; k < 16; k++) {
            if (!bruto[k]) continue;
            int32_t pan = (int32_t)(e.canal[k].cnt >> 16 & 127);
            if (pan == 127) pan = 128;
            const int64_t l = (int64_t)bruto[k] * (128 - pan) >> 10, r = (int64_t)bruto[k] * pan >> 10;
            if (k == 1 || k == 3) {
                par_e[k >> 1] = l, par_d[k >> 1] = r;
                if ((e.cap[k >> 1].cnt & 0x81) == 0x81 && !(e.canal[k - 1].cnt >> 31)) continue;   // somado a um canal parado
                if (e.cntg >> (12 + (k >> 1)) & 1) continue;
            }
            esq += l, dir += r;
        }
        for (int k = 0; k < 2; k++) {
            Captura& c = e.cap[k];
            if (!(c.cnt & 0x80)) continue;
            const uint32_t per = 0x10000 - (e.canal[2 * k + 1].tmr_pnt & 0xFFFF);
            int64_t v = c.cnt & 2 ? (int64_t)bruto[2 * k] + ((c.cnt & 1) ? bruto[2 * k + 1] : 0) : (k ? dir : esq);
            v = c.cnt & 2 ? v >> 11 : v >> 8;
            for (c.conta += kCiclosAmostra / 2; c.conta >= per && (c.cnt & 0x80);) c.conta -= per, capturar(k, limitar((int32_t)v));
        }
        const auto sai = [&](uint32_t s, int64_t mist, const int64_t* p) { return s == 0 ? mist : s == 1 ? p[0] : s == 2 ? p[1] : p[0] + p[1]; };
        int64_t l = 0, r = 0;
        if (e.cntg & 0x8000) {
            const int64_t m = (e.cntg & 127) == 127 ? 128 : e.cntg & 127;
            l = sai(e.cntg >> 8 & 3, esq, par_e) * m >> 15, r = sai(e.cntg >> 10 & 3, dir, par_d) * m >> 15;
        }
        const int32_t b = ((int32_t)e.bias - 0x200) * 64;   // o nível médio fora do lugar vira degrau, como no console
        saida.push_back((int16_t)limitar((int32_t)l + b)), saida.push_back((int16_t)limitar((int32_t)r + b));
    }
}

uint32_t Som::ler(uint32_t o) const {
    if (o < 0x100) return (o & 15) == 0 ? e.canal[o >> 4].cnt : 0;
    switch (o) {
        case 0x100: return e.cntg;
        case 0x104: return e.bias;
        case 0x108: return e.cap[0].cnt | e.cap[1].cnt << 8;
        case 0x110: return e.cap[0].dad;
        case 0x118: return e.cap[1].dad;
    }
    return 0;
}
void Som::esc(uint32_t o, uint32_t v, uint32_t m) {
    const auto poe = [&](uint32_t& r, uint32_t vale) { r = (r & ~(m & vale)) | (v & m & vale); };
    if (o < 0x100) {
        Canal& c = e.canal[o >> 4];
        switch (o & 15) {
            case 0: {
                const bool antes = c.cnt >> 31;
                poe(c.cnt, 0xFF7F837F);
                if (!antes && c.cnt >> 31) comecar((int)(o >> 4));
                else if (antes && !(c.cnt >> 31)) c.valor = 0;
                return;
            }
            case 4: return poe(c.sad, masc_end);
            case 8: return poe(c.tmr_pnt, 0xFFFFFFFF);
            case 12: return poe(c.len, 0x3FFFFF);
        }
        return;
    }
    switch (o) {
        case 0x100: return poe(e.cntg, 0xBF7F);
        case 0x104: return poe(e.bias, 0x3FF);
        case 0x108:
            for (int k = 0; k < 2; k++) {
                if (!(m >> (8 * k) & 0xFF)) continue;
                Captura& c = e.cap[k];
                const uint32_t antes = c.cnt;
                c.cnt = v >> (8 * k) & 0x8F;
                if (!(antes & 0x80) && (c.cnt & 0x80)) c.pos = 0, c.conta = 0;
            }
            return;
        case 0x110: case 0x118: return poe(e.cap[(o - 0x110) / 8].dad, masc_end);
        case 0x114: case 0x11C: return poe(e.cap[(o - 0x114) / 8].len, 0xFFFF);
    }
}

}  // namespace rhemu::nds
