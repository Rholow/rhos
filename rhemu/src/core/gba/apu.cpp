#include "apu.hpp"

#include <algorithm>
#include <cstring>

namespace rhemu::gba {

namespace {
// Começo dos registradores de cada canal, a partir de 0x60: {comprimento/duty, envelope, freq. baixa, freq. alta}.
constexpr uint8_t kR[4][4] = {{0x02, 0x03, 0x04, 0x05}, {0x08, 0x09, 0x0C, 0x0D}, {0x12, 0x13, 0x14, 0x15}, {0x18, 0x19, 0x1C, 0x1D}};
}  // namespace

void Apu::reiniciar(uint64_t t) {
    std::memset(&e, 0, sizeof e);
    e.t = t;
    e.seq_falta = 32768;
    e.amostra_falta = kCiclosAmostra;
    e.lfsr = 0x7FFF;
    for (auto& c : e.c) c.falta = 16;
    e.reg[0x29] = 2;  // SOUNDBIAS = 0x200
}

uint32_t Apu::periodo(int k) const {
    if (k == 3) {
        const uint32_t p = e.reg[0x1C], r = p & 7, s = p >> 4;
        return (r ? 64 * r : 32) << s;
    }
    return (2048 - e.c[k].freq) * (k == 2 ? 8 : 16);
}

// Área do canal k em n ciclos (nível de -1 a 1), andando o contador dele.
float Apu::integrar(int k, uint32_t n) {
    Estado::Canal& c = e.c[k];
    if (!c.ligado) return 0;
    static const uint8_t kDuty[4] = {0x01, 0x03, 0x0F, 0xFC};
    const uint8_t* r = kR[k];
    int64_t soma = 0;
    int32_t escala = 15;
    const uint32_t duty = kDuty[e.reg[r[0]] >> 6], ctl3 = e.reg[0x10], vol3 = e.reg[0x13];
    while (n) {
        const uint32_t p = std::min(n, c.falta);
        int32_t v = 0;
        if (k < 2) {
            v = (duty >> c.passo & 1) ? (int32_t)c.vol : -(int32_t)c.vol;
        } else if (k == 2) {
            const uint32_t b = ((ctl3 >> 6 & 1) + ((ctl3 & 0x20) ? c.passo >> 5 : 0)) & 1, i = c.passo & 31;
            const int32_t a = 2 * (int32_t)(e.onda[b][i / 2] >> ((i & 1) ? 0 : 4) & 15) - 15;
            static const int8_t kVol[8] = {0, 4, 2, 1, 3, 3, 3, 3};  // quartos
            v = a * kVol[vol3 >> 5];
            escala = 60;
        } else {
            v = (e.lfsr & 1) ? -(int32_t)c.vol : (int32_t)c.vol;
        }
        soma += (int64_t)v * p;
        n -= p;
        if (c.falta -= p) continue;
        c.falta = periodo(k);
        if (k < 2) {
            c.passo = (c.passo + 1) & 7;
        } else if (k == 2) {
            c.passo = (c.passo + 1) & 63;
        } else {
            const uint32_t b = (e.lfsr ^ e.lfsr >> 1) & 1;
            e.lfsr = e.lfsr >> 1 | b << 14;
            if (e.reg[0x1C] & 8) e.lfsr = (e.lfsr & ~0x40u) | b << 6;
        }
    }
    return (float)soma / (float)escala;
}

uint32_t Apu::sweep(bool grava) {
    const uint8_t r = e.reg[0];
    const uint32_t d = e.sweep_freq >> (r & 7), f = (r & 8) ? e.sweep_freq - d : e.sweep_freq + d;
    if (f > 2047) {
        e.c[0].ligado = 0;
    } else if (grava && (r & 7)) {
        e.sweep_freq = e.c[0].freq = f;
        e.reg[4] = (uint8_t)f;
        e.reg[5] = (uint8_t)((e.reg[5] & 0xF8) | f >> 8);
    }
    return f;
}

void Apu::passo_seq() {
    const uint32_t p = e.seq_passo;
    e.seq_passo = (p + 1) & 7;
    if (!(p & 1))
        for (int k = 0; k < 4; k++)
            if ((e.reg[kR[k][3]] & 0x40) && e.c[k].compr && --e.c[k].compr == 0) e.c[k].ligado = 0;
    if ((p & 3) == 2 && e.sweep_ligado && --e.sweep_t == 0) {
        const uint32_t t = e.reg[0] >> 4 & 7;
        e.sweep_t = t ? t : 8;
        if (t && sweep(true) <= 2047) sweep(false);
    }
    if (p == 7)
        for (int k : {0, 1, 3}) {
            Estado::Canal& c = e.c[k];
            const uint8_t r = e.reg[kR[k][1]];
            if (!(r & 7) || !c.env_ativo || --c.env_t) continue;
            c.env_t = r & 7;
            if (r & 8 ? c.vol < 15 : c.vol > 0) c.vol += (r & 8) ? 1 : (uint32_t)-1;
            else c.env_ativo = 0;
        }
}

void Apu::disparar(int k) {
    Estado::Canal& c = e.c[k];
    const uint8_t env = e.reg[kR[k][1]];
    c.ligado = k == 2 ? e.reg[0x10] >> 7 : (env & 0xF8) != 0;
    if (!c.compr) c.compr = k == 2 ? 256 : 64;
    c.falta = periodo(k);
    c.vol = env >> 4;
    c.env_t = (env & 7) ? env & 7 : 8;
    c.env_ativo = 1;
    if (k == 2) c.passo = 0;
    if (k == 3) e.lfsr = 0x7FFF;
    if (k == 0) {
        const uint8_t s = e.reg[0];
        e.sweep_freq = c.freq;
        e.sweep_t = (s >> 4 & 7) ? s >> 4 & 7 : 8;
        e.sweep_ligado = (s & 0x77) != 0;
        if (s & 7) sweep(false);
    }
}

void Apu::andar(uint64_t t, std::vector<int16_t>& saida) {
    while (e.t < t) {
        uint32_t n = (uint32_t)std::min<uint64_t>(t - e.t, std::min(e.amostra_falta, e.seq_falta));
        e.t += n;
        if (ligado()) {
            const uint16_t h = cnt_h();
            const uint8_t vol = e.reg[0x20], lig = e.reg[0x21];
            static const float kPsg[4] = {0.25f, 0.5f, 1.0f, 0.0f};
            const float g = kPsg[h & 3] * 128.0f / 8.0f;
            const float gd = g * (float)((vol & 7) + 1), ge = g * (float)((vol >> 4 & 7) + 1);
            for (int k = 0; k < 4; k++) {
                const float a = integrar(k, n);
                if (lig >> k & 1) e.ac[1] += a * gd;
                if (lig >> (4 + k) & 1) e.ac[0] += a * ge;
            }
            for (int f = 0; f < 2; f++) {
                const float a = (float)e.f[f].nivel * (float)n * ((h >> (2 + f) & 1) ? 4.0f : 2.0f);
                if (h >> (8 + 4 * f) & 1) e.ac[1] += a;
                if (h >> (9 + 4 * f) & 1) e.ac[0] += a;
            }
        }
        if (!(e.seq_falta -= n)) {
            e.seq_falta = 32768;
            if (ligado()) passo_seq();
        }
        if (!(e.amostra_falta -= n)) {
            e.amostra_falta = kCiclosAmostra;
            for (int l = 0; l < 2; l++) {
                const float x = std::clamp(e.ac[l] / (float)kCiclosAmostra, -512.0f, 511.0f);  // 10 bits
                e.ya[l] = x - e.xa[l] + 0.9985f * e.ya[l];
                e.xa[l] = x;
                e.ac[l] = 0;
                saida.push_back((int16_t)std::clamp(e.ya[l] * 48.0f, -32768.0f, 32767.0f));
            }
        }
    }
}

uint8_t Apu::ler(uint32_t o) const {
    static const uint8_t kMasc[0x30] = {
        0x7F, 0, 0xC0, 0xFF, 0, 0x40, 0, 0, 0xC0, 0xFF, 0, 0, 0, 0x40, 0, 0,        // 60–6F
        0xE0, 0, 0, 0xE0, 0, 0x40, 0, 0, 0, 0xFF, 0, 0, 0xFF, 0x40, 0, 0,           // 70–7F
        0x77, 0xFF, 0x0F, 0x77, 0x80, 0, 0, 0, 0xFE, 0xC3, 0, 0, 0, 0, 0, 0,        // 80–8F
    };
    if (o >= 0x30 && o < 0x40) return e.onda[(e.reg[0x10] >> 6 & 1) ^ 1][o - 0x30];
    if (o >= 0x40) return 0;
    uint8_t v = e.reg[o] & kMasc[o];
    if (o == 0x24)
        for (int k = 0; k < 4; k++) v |= (uint8_t)(e.c[k].ligado << k);
    return v;
}

void Apu::escrever(uint32_t o, uint8_t v) {
    if (o >= 0x40) {
        empurrar(o >= 0x44, v);
        return;
    }
    if (o >= 0x30) {
        e.onda[(e.reg[0x10] >> 6 & 1) ^ 1][o - 0x30] = v;
        return;
    }
    if (o < 0x22 && !ligado()) return;  // desligado: os canais do Game Boy não aceitam nada
    const uint8_t antes = e.reg[o];
    e.reg[o] = v;
    if (o == 0x23) {
        e.reg[o] = v & 0x77;
        for (int f = 0; f < 2; f++)
            if (v >> (3 + 4 * f) & 1) e.f[f].ini = e.f[f].n = 0;
        return;
    }
    if (o == 0x24) {
        e.reg[o] = v & 0x80;
        if (!(v & 0x80)) {
            std::memset(e.reg, 0, 0x22);
            for (auto& c : e.c) c = {16, 0, 0, 0, 0, 0, 0, 0};
            for (auto& f : e.f) f = {};
            e.sweep_ligado = 0;
        } else if (!(antes & 0x80)) {
            e.seq_passo = 0;
        }
        return;
    }
    if (o == 0x10 && !(v & 0x80)) e.c[2].ligado = 0;
    for (int k = 0; k < 4; k++) {
        Estado::Canal& c = e.c[k];
        if (o == kR[k][0]) c.compr = k == 2 ? 256u - v : 64u - (v & 63);
        else if (o == kR[k][1] && k != 2 && !(v & 0xF8)) c.ligado = 0;
        else if (o == kR[k][2] && k != 3) c.freq = (c.freq & 0x700) | v;
        else if (o == kR[k][3]) {
            if (k != 3) c.freq = (c.freq & 0xFF) | (v & 7u) << 8;
            if (v & 0x80) disparar(k);
        }
    }
}

void Apu::empurrar(int f, uint8_t v) {
    Estado::Fila& q = e.f[f];
    if (q.n >= 32) return;
    q.d[(q.ini + q.n) & 31] = (int8_t)v;
    q.n++;
}

bool Apu::tirar(int f) {
    Estado::Fila& q = e.f[f];
    if (q.n) {
        q.nivel = q.d[q.ini];
        q.ini = (q.ini + 1) & 31;
        q.n--;
    }
    return q.n <= 16;
}

}  // namespace rhemu::gba
