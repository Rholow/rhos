#include "w65816.hpp"

#include "../jit/executor.hpp"

namespace rhemu::w65816 {
using jit::Contexto;

namespace {

uint32_t aj_sair(Contexto* c, uint32_t, uint32_t) {
    if (c->executor) static_cast<jit::Executor*>(c->executor)->sair();
    return 0;
}

uint32_t aj_adc(Contexto*, uint32_t a, uint32_t v) { return adc(a, v); }
uint32_t aj_sbc(Contexto*, uint32_t a, uint32_t v) { return sbc(a, v); }

}  // namespace

void instalar_ajudas(Contexto& ctx) {
    ctx.ajudas[AjSair] = aj_sair;
    ctx.ajudas[AjAdc] = aj_adc;
    ctx.ajudas[AjSbc] = aj_sbc;
}

uint32_t adc(uint32_t arg, uint32_t value) {
    const int a = arg & 0xFFFF, c = (arg >> 16) & 1;
    const bool d = (arg >> 17) & 1, largo = (arg >> 18) & 1;
    int result;
    uint32_t v, cc;
    if (!largo) {
        value &= 0xFF;
        if (d) {
            result = (a & 0xf) + (value & 0xf) + c;
            if (result > 0x9) result = ((result + 0x6) & 0xf) + 0x10;
            result = (a & 0xf0) + (value & 0xf0) + result;
        } else {
            result = (a & 0xff) + value + c;
        }
        v = (a & 0x80) == (int)(value & 0x80) && (int)(value & 0x80) != (result & 0x80);
        if (d && result > 0x9f) result += 0x60;
        cc = result > 0xff;
        return (uint32_t)(result & 0xff) | cc << 16 | v << 17;
    }
    value &= 0xFFFF;
    if (d) {
        result = (a & 0xf) + (value & 0xf) + c;
        if (result > 0x9) result = ((result + 0x6) & 0xf) + 0x10;
        result = (a & 0xf0) + (value & 0xf0) + result;
        if (result > 0x9f) result = ((result + 0x60) & 0xff) + 0x100;
        result = (a & 0xf00) + (value & 0xf00) + result;
        if (result > 0x9ff) result = ((result + 0x600) & 0xfff) + 0x1000;
        result = (a & 0xf000) + (value & 0xf000) + result;
    } else {
        result = a + (int)value + c;
    }
    v = (a & 0x8000) == (int)(value & 0x8000) && (int)(value & 0x8000) != (result & 0x8000);
    if (d && result > 0x9fff) result += 0x6000;
    cc = result > 0xffff;
    return (uint32_t)(result & 0xffff) | cc << 16 | v << 17;
}

uint32_t sbc(uint32_t arg, uint32_t value) {
    const int a = arg & 0xFFFF, c = (arg >> 16) & 1;
    const bool d = (arg >> 17) & 1, largo = (arg >> 18) & 1;
    int result;
    uint32_t v, cc;
    if (!largo) {
        value = (value & 0xFF) ^ 0xFF;
        if (d) {
            result = (a & 0xf) + (value & 0xf) + c;
            if (result < 0x10) result = (result - 0x6) & ((result - 0x6 < 0) ? 0xf : 0x1f);
            result = (a & 0xf0) + (value & 0xf0) + result;
        } else {
            result = (a & 0xff) + value + c;
        }
        v = (a & 0x80) == (int)(value & 0x80) && (int)(value & 0x80) != (result & 0x80);
        if (d && result < 0x100) result -= 0x60;
        cc = result > 0xff;
        return (uint32_t)(result & 0xff) | cc << 16 | v << 17;
    }
    value = (value & 0xFFFF) ^ 0xFFFF;
    if (d) {
        result = (a & 0xf) + (value & 0xf) + c;
        if (result < 0x10) result = (result - 0x6) & ((result - 0x6 < 0) ? 0xf : 0x1f);
        result = (a & 0xf0) + (value & 0xf0) + result;
        if (result < 0x100) result = (result - 0x60) & ((result - 0x60 < 0) ? 0xff : 0x1ff);
        result = (a & 0xf00) + (value & 0xf00) + result;
        if (result < 0x1000) result = (result - 0x600) & ((result - 0x600 < 0) ? 0xfff : 0x1fff);
        result = (a & 0xf000) + (value & 0xf000) + result;
    } else {
        result = a + (int)value + c;
    }
    v = (a & 0x8000) == (int)(value & 0x8000) && (int)(value & 0x8000) != (result & 0x8000);
    if (d && result < 0x10000) result -= 0x6000;
    cc = result > 0xffff;
    return (uint32_t)(result & 0xffff) | cc << 16 | v << 17;
}

uint8_t ler_p(const Contexto& c) {
    return (uint8_t)((c.regs[FN] & 1) << 7 | (c.regs[FV] & 1) << 6 | (c.regs[FM] & 1) << 5 | (c.regs[FX] & 1) << 4 |
                     (c.regs[FD] & 1) << 3 | (c.regs[FI] & 1) << 2 | (c.regs[FZ] & 1) << 1 | (c.regs[FC] & 1));
}

void reiniciar(Contexto& c) {
    const uint32_t vel = c.regs[VEL_RAPIDA] ? c.regs[VEL_RAPIDA] : 8;
    for (int r = 0; r <= kRegsVisiveis; r++) c.regs[r] = 0;
    c.regs[VEL_RAPIDA] = vel;
    c.regs[S] = 0x1FD;
    c.regs[FE] = c.regs[FM] = c.regs[FX] = c.regs[FI] = 1;
    c.pc = montar_pc(0, c.pc, 1, 1, 1);
}

uint32_t entrar_interrupcao(Contexto& c, jit::Barramento& b, bool nmi) {
    // leitura do PC (descartada) e ciclo interno, como o LakeSnes
    uint32_t ciclos = velocidade(c.pc & 0xFFFFFF, c.regs[VEL_RAPIDA]) + interno(c.regs[VEL_RAPIDA]);
    const bool e = c.regs[FE] & 1;
    auto empilhar = [&](uint32_t v) {
        ciclos += velocidade(c.regs[S] & 0xFFFF, c.regs[VEL_RAPIDA]);
        b.esc(c.regs[S] & 0xFFFF, v & 0xFF, 8);
        c.regs[S] = (c.regs[S] - 1) & 0xFFFF;
        if (e) c.regs[S] = (c.regs[S] & 0xFF) | 0x100;
    };
    // como o cpu_doInterrupt do LakeSnes (que empilha o K também no modo de emulação)
    const uint32_t pc = c.pc & 0xFFFF;
    empilhar(c.pc >> 16);
    empilhar(pc >> 8);
    empilhar(pc);
    empilhar(ler_p(c));
    c.regs[FI] = 1;
    c.regs[FD] = 0;
    const uint32_t vec = nmi ? 0xFFEA : 0xFFEE;
    ciclos += 2 * velocidade(vec, c.regs[VEL_RAPIDA]);
    const uint32_t novo = b.ler(vec, 8) | b.ler(vec + 1, 8) << 8;
    c.regs[ESPERA] = 0;
    c.pc = montar_pc(0, novo, c.regs[FE], c.regs[FM], c.regs[FX]);
    c.ciclos += ciclos;
    return ciclos;
}

}  // namespace rhemu::w65816
