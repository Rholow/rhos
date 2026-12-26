#include "apu.hpp"

#include <algorithm>

#include "serial.hpp"
#include "som_extra.hpp"

namespace rhemu::nes {

namespace {
const uint8_t kComprimento[32] = {10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60, 10, 14, 12, 26, 14,
                                  12, 16,  24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
const uint8_t kDever[4][8] = {{0, 1, 0, 0, 0, 0, 0, 0}, {0, 1, 1, 0, 0, 0, 0, 0}, {0, 1, 1, 1, 1, 0, 0, 0}, {1, 0, 0, 1, 1, 1, 1, 1}};
const uint8_t kTriangulo[32] = {15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0,
                                0,  1,  2,  3,  4,  5,  6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
const uint16_t kRuido[16] = {4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068};
const uint16_t kDmc[16] = {428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54};
constexpr double kCpuHz = 1789773.0;
constexpr double kCiclosPorAmostra = kCpuHz / 48000.0;
}  // namespace

void Apu::Envelope::clock() {
    if (inicio) {
        inicio = false;
        decaimento = 15;
        divisor = volume;
    } else if (divisor == 0) {
        divisor = volume;
        if (decaimento) decaimento--;
        else if (laco) decaimento = 15;
    } else {
        divisor--;
    }
}

uint16_t Apu::Pulso::alvo(bool primeiro) const {
    const uint16_t d = periodo >> sweep_shift;
    if (!sweep_neg) return periodo + d;
    return (uint16_t)(periodo - d - (primeiro ? 1 : 0));
}

uint8_t Apu::Pulso::saida(bool primeiro) const {
    if (!comprimento || periodo < 8 || (!sweep_neg && alvo(primeiro) > 0x7FF)) return 0;
    if (!kDever[ciclo_dever][passo]) return 0;
    return env.saida();
}

Apu::Apu() {
    tab_pulso_[0] = 0;
    for (int i = 1; i < 31; i++) tab_pulso_[i] = (float)(95.52 / (8128.0 / i + 100.0));
    tab_tnd_[0] = 0;
    for (int i = 1; i < 203; i++) tab_tnd_[i] = (float)(163.67 / (24329.0 / i + 100.0));
    reiniciar();
}

void Apu::reiniciar() {
    p_[0] = p_[1] = Pulso{};
    tri_ = Triangulo{};
    ruido_ = Ruido{};
    ruido_.periodo = kRuido[0];
    dmc_ = Dmc{};
    dmc_.periodo = kDmc[0];
    qciclo_ = 0;
    cinco_passos_ = inibe_irq_ = irq_quadro_ = irq_dmc_ = false;
    amostras.clear();
}

void Apu::quarto_quadro() {
    p_[0].env.clock();
    p_[1].env.clock();
    ruido_.env.clock();
    if (tri_.recarga) tri_.linear = tri_.linear_carga;
    else if (tri_.linear) tri_.linear--;
    if (!tri_.controle) tri_.recarga = false;
}

void Apu::meio_quadro() {
    for (int i = 0; i < 2; i++) {
        Pulso& p = p_[i];
        if (!p.env.laco && p.comprimento) p.comprimento--;
        const uint16_t a = p.alvo(i == 0);
        if (p.sweep_div == 0 && p.sweep_ligado && p.sweep_shift && p.periodo >= 8 && a <= 0x7FF) p.periodo = a;
        if (p.sweep_div == 0 || p.sweep_recarga) {
            p.sweep_div = p.sweep_periodo;
            p.sweep_recarga = false;
        } else {
            p.sweep_div--;
        }
    }
    if (!tri_.controle && tri_.comprimento) tri_.comprimento--;
    if (!ruido_.env.laco && ruido_.comprimento) ruido_.comprimento--;
}

void Apu::reiniciar_dmc() {
    dmc_.end_atual = dmc_.end_ini;
    dmc_.restante = dmc_.comp_ini;
}

void Apu::passo_cpu() {
    // contador de quadro
    qciclo_++;
    if (qciclo_ == 7457) quarto_quadro();
    else if (qciclo_ == 14913) { quarto_quadro(); meio_quadro(); }
    else if (qciclo_ == 22371) quarto_quadro();
    else if (!cinco_passos_ && qciclo_ == 29829) {
        quarto_quadro();
        meio_quadro();
        if (!inibe_irq_) irq_quadro_ = true;
    } else if (!cinco_passos_ && qciclo_ >= 29830) qciclo_ = 0;
    else if (cinco_passos_ && qciclo_ == 37281) { quarto_quadro(); meio_quadro(); }
    else if (cinco_passos_ && qciclo_ >= 37282) qciclo_ = 0;

    // temporizadores
    par_ = !par_;
    if (par_) {
        for (Pulso& p : p_) {
            if (p.timer == 0) {
                p.timer = p.periodo;
                p.passo = (p.passo + 1) & 7;
            } else {
                p.timer--;
            }
        }
    }
    if (tri_.timer == 0) {
        tri_.timer = tri_.periodo;
        if (tri_.comprimento && tri_.linear) tri_.passo = (tri_.passo + 1) & 31;
    } else {
        tri_.timer--;
    }
    if (ruido_.timer == 0) {
        ruido_.timer = ruido_.periodo;
        const uint16_t fb = (ruido_.lfsr ^ (ruido_.lfsr >> (ruido_.modo ? 6 : 1))) & 1;
        ruido_.lfsr = (uint16_t)((ruido_.lfsr >> 1) | (fb << 14));
    } else {
        ruido_.timer--;
    }
    if (dmc_.timer == 0) {
        dmc_.timer = dmc_.periodo - 1;
        if (!dmc_.silencio) {
            if (dmc_.shift & 1) { if (dmc_.saida <= 125) dmc_.saida += 2; }
            else if (dmc_.saida >= 2) dmc_.saida -= 2;
        }
        dmc_.shift >>= 1;
        if (dmc_.bits == 0 || --dmc_.bits == 0) {
            dmc_.bits = 8;
            if (dmc_.vazio) dmc_.silencio = true;
            else {
                dmc_.silencio = false;
                dmc_.shift = dmc_.buffer;
                dmc_.vazio = true;
            }
        }
    } else {
        dmc_.timer--;
    }
    if (dmc_.vazio && dmc_.restante) {
        dmc_.buffer = ler_memoria ? ler_memoria(usuario, dmc_.end_atual) : 0;
        dmc_.end_atual = dmc_.end_atual == 0xFFFF ? 0x8000 : dmc_.end_atual + 1;
        dmc_.vazio = false;
        if (--dmc_.restante == 0) {
            if (dmc_.laco) reiniciar_dmc();
            else if (dmc_.irq_ligado) irq_dmc_ = true;
        }
    }

    // mixer
    const uint8_t p1 = p_[0].saida(true), p2 = p_[1].saida(false);
    const uint8_t t = kTriangulo[tri_.passo];
    const uint8_t n = (ruido_.comprimento && !(ruido_.lfsr & 1)) ? ruido_.env.saida() : 0;
    float mix = tab_pulso_[p1 + p2] + tab_tnd_[3 * t + 2 * n + dmc_.saida];
    if (extra) mix += extra->passo();
    acumulado_ += mix;
    n_acum_++;
    frac_ += 1.0;
    if (frac_ >= kCiclosPorAmostra) {
        frac_ -= kCiclosPorAmostra;
        const float x = (float)(acumulado_ / n_acum_);
        acumulado_ = 0;
        n_acum_ = 0;
        const float y = x - passa_alta_ent_ + 0.9961f * passa_alta_sai_;
        passa_alta_ent_ = x;
        passa_alta_sai_ = y;
        const int s = std::clamp((int)(y * 52000.0f), -32768, 32767);
        amostras.push_back((int16_t)s);
        amostras.push_back((int16_t)s);
    }
}

void Apu::avancar_ate(uint32_t ciclo) {
    while ((int32_t)(ciclo - ciclo_) > 0) {
        passo_cpu();
        ciclo_++;
    }
}

void Apu::esc_reg(uint32_t reg, uint8_t v) {
    switch (reg) {
        case 0x4000: case 0x4004: {
            Pulso& p = p_[(reg >> 2) & 1];
            p.ciclo_dever = v >> 6;
            p.env.laco = v & 0x20;
            p.env.constante = v & 0x10;
            p.env.volume = v & 15;
            break;
        }
        case 0x4001: case 0x4005: {
            Pulso& p = p_[(reg >> 2) & 1];
            p.sweep_ligado = v & 0x80;
            p.sweep_periodo = (v >> 4) & 7;
            p.sweep_neg = v & 8;
            p.sweep_shift = v & 7;
            p.sweep_recarga = true;
            break;
        }
        case 0x4002: case 0x4006: {
            Pulso& p = p_[(reg >> 2) & 1];
            p.periodo = (uint16_t)((p.periodo & 0x700) | v);
            break;
        }
        case 0x4003: case 0x4007: {
            Pulso& p = p_[(reg >> 2) & 1];
            p.periodo = (uint16_t)((p.periodo & 0xFF) | ((v & 7) << 8));
            if (p.ligado) p.comprimento = kComprimento[v >> 3];
            p.passo = 0;
            p.env.inicio = true;
            break;
        }
        case 0x4008:
            tri_.controle = v & 0x80;
            tri_.linear_carga = v & 0x7F;
            break;
        case 0x400A: tri_.periodo = (uint16_t)((tri_.periodo & 0x700) | v); break;
        case 0x400B:
            tri_.periodo = (uint16_t)((tri_.periodo & 0xFF) | ((v & 7) << 8));
            if (tri_.ligado) tri_.comprimento = kComprimento[v >> 3];
            tri_.recarga = true;
            break;
        case 0x400C:
            ruido_.env.laco = v & 0x20;
            ruido_.env.constante = v & 0x10;
            ruido_.env.volume = v & 15;
            break;
        case 0x400E:
            ruido_.modo = v & 0x80;
            ruido_.periodo = kRuido[v & 15];
            break;
        case 0x400F:
            if (ruido_.ligado) ruido_.comprimento = kComprimento[v >> 3];
            ruido_.env.inicio = true;
            break;
        case 0x4010:
            dmc_.irq_ligado = v & 0x80;
            if (!dmc_.irq_ligado) irq_dmc_ = false;
            dmc_.laco = v & 0x40;
            dmc_.periodo = kDmc[v & 15];
            break;
        case 0x4011: dmc_.saida = v & 0x7F; break;
        case 0x4012: dmc_.end_ini = (uint16_t)(0xC000 + v * 64); break;
        case 0x4013: dmc_.comp_ini = (uint16_t)(v * 16 + 1); break;
        case 0x4015:
            p_[0].ligado = v & 1;
            p_[1].ligado = v & 2;
            tri_.ligado = v & 4;
            ruido_.ligado = v & 8;
            dmc_.ligado = v & 16;
            if (!p_[0].ligado) p_[0].comprimento = 0;
            if (!p_[1].ligado) p_[1].comprimento = 0;
            if (!tri_.ligado) tri_.comprimento = 0;
            if (!ruido_.ligado) ruido_.comprimento = 0;
            if (!dmc_.ligado) dmc_.restante = 0;
            else if (!dmc_.restante) reiniciar_dmc();
            irq_dmc_ = false;
            break;
        case 0x4017:
            cinco_passos_ = v & 0x80;
            inibe_irq_ = v & 0x40;
            if (inibe_irq_) irq_quadro_ = false;
            qciclo_ = 0;
            if (cinco_passos_) {
                quarto_quadro();
                meio_quadro();
            }
            break;
        default: break;
    }
}

uint8_t Apu::ler_status() {
    uint8_t r = 0;
    if (p_[0].comprimento) r |= 1;
    if (p_[1].comprimento) r |= 2;
    if (tri_.comprimento) r |= 4;
    if (ruido_.comprimento) r |= 8;
    if (dmc_.restante) r |= 16;
    if (irq_quadro_) r |= 0x40;
    if (irq_dmc_) r |= 0x80;
    irq_quadro_ = false;
    return r;
}

void Apu::estado(Serial& s) {
    s.bytes(p_, sizeof p_);
    s.campo(tri_);
    s.campo(ruido_);
    s.campo(dmc_);
    s.campo(ciclo_); s.campo(qciclo_); s.campo(cinco_passos_); s.campo(inibe_irq_); s.campo(irq_quadro_);
    s.campo(irq_dmc_); s.campo(par_);
}

}  // namespace rhemu::nes
