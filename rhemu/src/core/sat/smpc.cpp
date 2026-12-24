// license:BSD-3-Clause
// copyright-holders:Angelo Salese, R. Belmont
// RH-Emu — SMPC. Ver smpc.hpp.
#include "smpc.hpp"

#include <cstring>
#include <ctime>

namespace rhemu::sat {
namespace {
uint8_t bcd(int v) { return (uint8_t)((v / 10 % 10) << 4 | v % 10); }
int de_bcd(uint8_t v) { return (v >> 4) * 10 + (v & 15); }
constexpr uint64_t kUs = 28;   // ciclos por microssegundo, por alto
}  // namespace

void Smpc::reiniciar(uint64_t t, uint8_t regiao) {
    Estado n{};
    std::memcpy(n.smem, e.smem, 4), std::memcpy(n.relogio, e.relogio, 7), n.ajustado = e.ajustado;
    e = n;
    e.t_cmd = ~0ull, e.t_seg = t + 28'000'000;
    e.regiao = regiao, e.cd = 1, e.sem_reset = 1;
    std::memset(e.oreg, 0xFF, 32);
}
void Smpc::por_hora(uint32_t s) {
    const std::time_t t = (std::time_t)s;
    std::tm d{};
#ifdef _WIN32
    localtime_s(&d, &t);
#else
    localtime_r(&t, &d);
#endif
    const int ano = d.tm_year + 1900;
    e.relogio[0] = bcd(ano / 100), e.relogio[1] = bcd(ano % 100), e.relogio[2] = (uint8_t)(d.tm_wday << 4 | (d.tm_mon + 1));
    e.relogio[3] = bcd(d.tm_mday), e.relogio[4] = bcd(d.tm_hour), e.relogio[5] = bcd(d.tm_min), e.relogio[6] = bcd(d.tm_sec > 59 ? 59 : d.tm_sec);
}
void Smpc::segundo() {
    int v[7];
    for (int k = 0; k < 7; k++) v[k] = de_bcd(e.relogio[k]);
    int mes = e.relogio[2] & 15, sem = e.relogio[2] >> 4;
    const int ano = v[0] * 100 + v[1];
    static constexpr int kDias[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (mes < 1 || mes > 12) mes = 1;
    const int dias = kDias[mes - 1] + (mes == 2 && ano % 4 == 0);
    if (++v[6] >= 60) v[6] = 0, v[5]++;
    if (v[5] >= 60) v[5] = 0, v[4]++;
    if (v[4] >= 24) v[4] = 0, v[3]++, sem = (sem + 1) % 7;
    if (v[3] > dias) v[3] = 1, mes++;
    int a = ano;
    if (mes > 12) mes = 1, a++;
    e.relogio[0] = bcd(a / 100), e.relogio[1] = bcd(a % 100), e.relogio[2] = (uint8_t)(sem << 4 | mes);
    for (int k = 3; k < 7; k++) e.relogio[k] = bcd(v[k]);
}

// A leitura direta das portas: o controle comum, escolhido pelos pinos TH e TR.
uint8_t Smpc::porta(int p) const {
    const Controle& j = c[p];
    const uint8_t fora = (uint8_t)(e.pdr[p] & e.ddr[p]);
    uint8_t v = 0x7F;
    if (j.ligado) {
        const uint8_t pinos = (uint8_t)(fora | (~e.ddr[p] & 0x60));
        const uint16_t b = j.botoes;
        uint8_t d;
        switch (pinos >> 5 & 3) {
            case 0: d = (uint8_t)(b >> 4 & 15); break;                  // R X Y Z
            case 1: d = (uint8_t)(b >> 8 & 15); break;                  // start A C B
            case 2: d = (uint8_t)(b >> 12 & 15); break;                 // direções
            default: d = (uint8_t)((b >> 3 & 1) << 3 | 4); break;       // L e a marca do controle
        }
        v = (uint8_t)(0x70 | d);
    }
    return (uint8_t)((v & ~e.ddr[p]) | fora | (e.pdr[p] & 0x80));
}

uint32_t Smpc::ler(uint32_t o) {
    o &= 0x7F;
    if (!(o & 1)) return 0xFF;
    if (o >= 0x21 && o <= 0x5F) return e.oreg[(o - 0x21) >> 1];
    switch (o) {
        case 0x61: return e.sr;
        case 0x63: return e.sf;
        case 0x75: return porta(0);
        case 0x77: return porta(1);
        default: return 0xFF;
    }
}
void Smpc::esc(uint32_t o, uint8_t v, uint64_t t) {
    o &= 0x7F;
    if (!(o & 1)) return;
    if (o <= 0x0D) {
        const uint8_t antes = e.ireg[0];
        e.ireg[o >> 1] = v;
        if (o == 1 && e.etapa) {
            if (v & 0x40) e.etapa = 0, e.sr &= 0x0F;                       // chega
            else if ((v ^ antes) & 0x80) e.etapa = 2, e.sf = 1, e.t_cmd = t + 200 * kUs;   // o resto, por favor
        }
        return;
    }
    switch (o) {
        case 0x1F:
            e.comreg = v & 31, e.sf = 1;
            e.t_cmd = t + (e.comreg == IntBack ? (e.ireg[0] ? 250 : 20) + (!e.ireg[0] && (e.ireg[1] & 8) ? 700 : 0) : e.comreg == SetTime ? 120 : e.comreg == Ck352 || e.comreg == Ck320 ? 300 : 40) * kUs;
            break;
        case 0x63: e.sf = v & 1; break;
        case 0x75: e.pdr[0] = v; break;
        case 0x77: e.pdr[1] = v; break;
        case 0x79: e.ddr[0] = v & 0x7F; break;
        case 0x7B: e.ddr[1] = v & 0x7F; break;
        case 0x7D: e.iosel = v & 3; break;
        case 0x7F: e.exle = v & 3; break;
        default: break;
    }
}

void Smpc::intback() {
    std::memset(e.oreg, 0xFF, 31);
    e.oreg[0] = (uint8_t)(e.ajustado << 7 | e.sem_reset << 6);
    std::memcpy(&e.oreg[1], e.relogio, 7);
    e.oreg[8] = 0, e.oreg[9] = e.regiao;
    e.oreg[10] = (uint8_t)(0x24 | e.clock352 << 6 | (e.som ? 1 : 0));
    if (e.escravo) e.oreg[10] |= 0x10;
    e.oreg[11] = (uint8_t)(2 | e.cd << 6);
    std::memcpy(&e.oreg[12], e.smem, 4);
}
void Smpc::perifericos() {
    std::memset(e.oreg, 0xFF, 31);
    int n = 0;
    for (const Controle& j : c) {
        if (!j.ligado) { e.oreg[n++] = 0xF0; continue; }
        e.oreg[n++] = 0xF1;
        e.oreg[n++] = j.modo3d ? 0x16 : 0x02;
        e.oreg[n++] = (uint8_t)(j.botoes >> 8), e.oreg[n++] = (uint8_t)(j.botoes | 7);
        if (j.modo3d) e.oreg[n++] = j.x, e.oreg[n++] = j.y, e.oreg[n++] = j.r, e.oreg[n++] = j.l;
    }
}
void Smpc::andar(uint64_t t, uint32_t hz) {
    if (e.t_seg <= t) e.t_seg += hz, segundo();
    if (e.t_cmd > t) return;
    e.t_cmd = ~0ull;
    if (e.etapa == 2) {
        perifericos();
        e.oreg[31] = IntBack;
        e.etapa = 0, e.sf = 0, e.sr = (uint8_t)(0xC0 | e.modo);
        return irq(dono);
    }
    e.oreg[31] = e.comreg;
    switch (e.comreg) {
        case IntBack: {
            const bool per = e.ireg[1] & 8;
            e.modo = e.ireg[1] >> 4;
            if (e.ireg[0]) intback(), e.sr = (uint8_t)(0x4F | per << 5), e.etapa = per;
            else if (per) perifericos(), e.sr = (uint8_t)(0xC0 | e.modo), e.etapa = 0;
            e.oreg[31] = IntBack;
            e.sf = 0;
            return irq(dono);
        }
        case SetTime: std::memcpy(e.relogio, e.ireg, 7), e.ajustado = 1; break;
        case SetSmem: std::memcpy(e.smem, e.ireg, 4); break;
        case ResEnab: e.sem_reset = 0; break;
        case ResDisa: e.sem_reset = 1; break;
        default: comando(dono, e.comreg); break;
    }
    e.sf = 0;
}

}  // namespace rhemu::sat
