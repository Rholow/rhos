#include "ppu.hpp"

#include <algorithm>
#include <cmath>

#include "cartucho.hpp"
#include "serial.hpp"

namespace rhemu::nes {

namespace {
// Paleta calculada a partir do sinal NTSC do 2C02 (níveis de tensão medidos e publicados pela comunidade
// do nesdev; a conta é nossa). Sem tabela copiada.
void calcular_paleta(uint32_t* cores) {
    const double baixo[4] = {0.350, 0.518, 0.962, 1.550};
    const double alto[4] = {1.094, 1.506, 1.962, 1.962};
    const double preto = 0.518, branco = 1.962;
    const double pi = 3.14159265358979323846;
    for (int p = 0; p < 64; p++) {
        const int matiz = p & 15, nivel = (p >> 4) & 3;
        double lo = baixo[nivel], hi = alto[nivel];
        if (matiz == 0) lo = hi;
        if (matiz > 12) hi = lo;
        double y = 0, i = 0, q = 0;
        for (int k = 0; k < 12; k++) {
            double s = ((matiz + k) % 12) < 6 ? hi : lo;
            s = (s - preto) / (branco - preto);
            const double ang = pi * (k + 3.9) / 6.0;
            y += s;
            i += s * std::cos(ang);
            q += s * std::sin(ang);
        }
        // A média de s·cos dá metade da amplitude da croma: o demodulador dobra (aqui 1,8 — um pouco
        // menos que 2 para não estourar os tons mais fortes).
        y /= 12;
        i *= 1.8 / 12;
        q *= 1.8 / 12;
        if (matiz >= 14) y = i = q = 0;
        auto canal = [](double v) {
            v = std::clamp(v, 0.0, 1.0);
            v = std::pow(v, 1.0 / 1.1);  // leve correção de gama
            return (uint32_t)std::lround(v * 255.0);
        };
        const uint32_t r = canal(y + 0.946882 * i + 0.623557 * q);
        const uint32_t g = canal(y - 0.274788 * i - 0.635691 * q);
        const uint32_t b = canal(y - 1.108545 * i + 1.709007 * q);
        cores[p] = 0xFF000000u | (r << 16) | (g << 8) | b;
    }
}
}  // namespace

Ppu::Ppu() : imagem_(256 * 240, 0xFF000000u) { calcular_paleta(cores_); }

void Ppu::reiniciar() {
    ctrl_ = mask_ = status_ = oam_addr_ = buffer_ = aberto_ = 0;
    v_ = t_ = 0;
    x_ = 0;
    w_ = false;
    nmi = false;
}

uint8_t Ppu::ler_vram(uint32_t a) {
    a &= 0x3FFF;
    if (a < 0x2000) {
        uint8_t* const* banco = cart->chr_jan;  // (o GCC 13 dá um falso aviso de limite com chr_jan[...] direto)
        return banco[(a >> 10) & 7][a & 0x3FF];
    }
    if (a < 0x3F00) return cart->tela_jan[(a >> 10) & 3][a & 0x3FF];
    uint32_t i = a & 0x1F;
    if ((i & 0x13) == 0x10) i &= 0x0F;
    return paleta_[i];
}

uint8_t Ppu::ler_dados(uint32_t a) {
    a &= 0x3FFF;
    if (a >= 0x2000) return ler_vram(a);
    return cart->chr_dados()[a >> 10][a & 0x3FF];
}

void Ppu::esc_vram(uint32_t a, uint8_t v) {
    a &= 0x3FFF;
    if (a < 0x2000) {
        if (cart->chr_esc[(a >> 10) & 7]) cart->chr_jan[(a >> 10) & 7][a & 0x3FF] = v;
        return;
    }
    if (a < 0x3F00) {
        if (cart->tela_esc[(a >> 10) & 3]) cart->tela_jan[(a >> 10) & 3][a & 0x3FF] = v;
        return;
    }
    uint32_t i = a & 0x1F;
    if ((i & 0x13) == 0x10) i &= 0x0F;
    paleta_[i] = v & 0x3F;
}

void Ppu::mudar_v(uint16_t novo) {
    const bool subiu = !(v_ & 0x1000) && (novo & 0x1000);
    v_ = novo;
    if (subiu && (vblank_ || !render_ligado())) cart->linha();
}

uint8_t Ppu::ler_reg(uint32_t reg) {
    switch (reg & 7) {
        case 2: {
            const uint8_t r = (status_ & 0xE0) | (aberto_ & 0x1F);
            status_ &= 0x7F;
            w_ = false;
            aberto_ = r;
            return r;
        }
        case 4: aberto_ = oam_[oam_addr_]; return aberto_;
        case 7: {
            const uint32_t a = v_ & 0x3FFF;
            uint8_t r;
            if (a < 0x3F00) {
                r = buffer_;
                buffer_ = ler_dados(a);
                if (cart->tem_trava && a < 0x2000) cart->padrao_lido(a);
            } else {
                r = (ler_vram(a) & 0x3F) | (aberto_ & 0xC0);
                buffer_ = ler_vram(a - 0x1000);
            }
            mudar_v((v_ + ((ctrl_ & 4) ? 32 : 1)) & 0x7FFF);
            aberto_ = r;
            return r;
        }
        default: return aberto_;
    }
}

void Ppu::esc_reg(uint32_t reg, uint8_t v) {
    aberto_ = v;
    switch (reg & 7) {
        case 0: {
            const uint8_t antes = ctrl_;
            ctrl_ = v;
            t_ = (uint16_t)((t_ & 0xF3FF) | ((v & 3) << 10));
            if (!(antes & 0x80) && (v & 0x80) && (status_ & 0x80)) nmi = true;
            break;
        }
        case 1: mask_ = v; break;
        case 3: oam_addr_ = v; break;
        case 4: oam_[oam_addr_++] = v; break;
        case 5:
            if (!w_) {
                t_ = (uint16_t)((t_ & 0xFFE0) | (v >> 3));
                x_ = v & 7;
            } else {
                t_ = (uint16_t)((t_ & 0x8C1F) | ((v & 7) << 12) | ((v & 0xF8) << 2));
            }
            w_ = !w_;
            break;
        case 6:
            if (!w_) {
                t_ = (uint16_t)((t_ & 0x00FF) | ((v & 0x3F) << 8));
            } else {
                t_ = (uint16_t)((t_ & 0xFF00) | v);
                mudar_v(t_);
            }
            w_ = !w_;
            break;
        case 7:
            esc_vram(v_, v);
            mudar_v((v_ + ((ctrl_ & 4) ? 32 : 1)) & 0x7FFF);
            break;
    }
}

void Ppu::esc_oam_dma(const uint8_t* p) {
    for (int i = 0; i < 256; i++) oam_[(oam_addr_ + i) & 0xFF] = p[i];
}

void Ppu::incrementar_y() {
    if ((v_ & 0x7000) != 0x7000) {
        v_ += 0x1000;
        return;
    }
    v_ &= ~0x7000;
    uint16_t y = (v_ & 0x03E0) >> 5;
    if (y == 29) {
        y = 0;
        v_ ^= 0x0800;
    } else if (y == 31) {
        y = 0;
    } else {
        y++;
    }
    v_ = (uint16_t)((v_ & ~0x03E0) | (y << 5));
}

void Ppu::linha_visivel(int y) {
    uint32_t* saida = imagem_.data() + y * 256;
    const uint8_t cinza = (mask_ & 1) ? 0x30 : 0x3F;
    if (!render_ligado()) {
        if (sem_imagem) return;
        const uint32_t c = cores_[paleta_[0] & cinza];
        std::fill(saida, saida + 256, c);
        return;
    }
    if (cart->e_mmc5) cart->mmc5_linha(ctrl_ & 0x20);
    // --- sprites --- (antes do fundo, como o console busca: a última leitura deles pode trocar a CHR do MMC2)
    // Prompt O (D-476): no quadro pulado, o que o jogo pode ver fica (mais de 8 sprites, a batida do sprite 0 e as leituras que o
    // cartucho acompanha); só a mistura das cores sai.
    if (sem_imagem && !(cart->e_mmc5 || cart->e_96 || cart->tem_trava) && !pode_bater(y)) {
        contar_sprites(y);
        incrementar_y();
        v_ = (uint16_t)((v_ & ~0x041F) | (t_ & 0x041F));
        return;
    }
    uint8_t spr[256];
    bool spr_frente[256];
    bool spr0[256];
    std::fill(spr, spr + 256, 0);
    std::fill(spr0, spr0 + 256, false);
    if (mask_ & 0x10) {
        const int alt = (ctrl_ & 0x20) ? 16 : 8;
        int achados = 0;
        for (int s = 0; s < 64; s++) {
            const uint8_t* o = &oam_[s * 4];
            int lin = y - (o[0] + 1);
            if (lin < 0 || lin >= alt) continue;
            if (++achados > 8) {
                status_ |= 0x20;
                break;
            }
            const uint8_t atr = o[2];
            if (atr & 0x80) lin = alt - 1 - lin;
            uint32_t end;
            if (alt == 16) {
                const uint8_t t = o[1];
                end = ((t & 1) ? 0x1000 : 0) + (t & 0xFE) * 16 + (lin >= 8 ? 16 : 0) + (lin & 7);
            } else {
                end = ((ctrl_ & 0x08) ? 0x1000 : 0) + o[1] * 16 + lin;
            }
            const uint8_t lo = ler_vram(end), hi = ler_vram(end + 8);
            if (cart->tem_trava) cart->padrao_lido(end + 8);
            for (int px = 0; px < 8; px++) {
                const int xx = o[3] + px;
                if (xx > 255) break;
                const int b = (atr & 0x40) ? px : 7 - px;
                const uint8_t c = ((lo >> b) & 1) | (((hi >> b) & 1) << 1);
                if (!c || spr[xx]) continue;
                if (xx < 8 && !(mask_ & 0x04)) continue;
                spr[xx] = (uint8_t)(0x10 | ((atr & 3) << 2) | c);
                spr_frente[xx] = !(atr & 0x20);
                spr0[xx] = s == 0;
            }
        }
    }

    // --- fundo ---
    uint8_t fundo[256 + 16];
    if (mask_ & 0x08) {
        uint16_t v = v_;
        const uint32_t fy = (v >> 12) & 7;
        const uint32_t base = (ctrl_ & 0x10) ? 0x1000 : 0;
        uint8_t* p = fundo;
        for (int tile = 0; tile < 33; tile++) {
            uint8_t pal, lo, hi;
            if (cart->e_mmc5) {
                cart->mmc5_bloco(tile, y, v, base + fy, pal, lo, hi);
            } else {
                const uint8_t nome = ler_vram(0x2000 | (v & 0x0FFF));
                const uint8_t atrib = ler_vram(0x23C0 | (v & 0x0C00) | ((v >> 4) & 0x38) | ((v >> 2) & 0x07));
                pal = (atrib >> (((v >> 4) & 4) | (v & 2))) & 3;
                const uint32_t end = base + nome * 16 + fy;
                if (cart->e_96) cart->tela_lida(v);
                lo = ler_vram(end), hi = ler_vram(end + 8);
                if (cart->tem_trava) cart->padrao_lido(end + 8);
            }
            for (int b = 7; b >= 0; b--) {
                const uint8_t c = ((lo >> b) & 1) | (((hi >> b) & 1) << 1);
                *p++ = c ? (uint8_t)((pal << 2) | c) : 0;
            }
            if ((v & 0x1F) == 31) {
                v &= ~0x1F;
                v ^= 0x0400;
            } else {
                v++;
            }
        }
        if (!(mask_ & 0x02)) std::fill(fundo + x_, fundo + x_ + 8, 0);
    } else {
        std::fill(fundo, fundo + sizeof fundo, 0);
    }
    const uint8_t* fd = fundo + ((mask_ & 0x08) ? x_ : 0);

    // --- mistura ---
    for (int x = 0; x < 256; x++) {
        const uint8_t f = fd[x];
        const uint8_t s = spr[x];
        uint8_t idx;
        if (s && f && spr0[x] && x != 255) status_ |= 0x40;
        if (s && (!f || spr_frente[x])) idx = s;
        else idx = f;
        if (!sem_imagem) saida[x] = cores_[(idx & 3 ? paleta_[idx] : paleta_[0]) & cinza];
    }
    // fim da linha: incrementa Y e copia o horizontal de t
    incrementar_y();
    v_ = (uint16_t)((v_ & ~0x041F) | (t_ & 0x041F));
}

// O sprite 0 ainda pode bater no fundo nesta linha?
bool Ppu::pode_bater(int y) const {
    const int lin = y - (oam_[0] + 1);
    return !(status_ & 0x40) && (mask_ & 0x18) == 0x18 && lin >= 0 && lin < ((ctrl_ & 0x20) ? 16 : 8);
}
void Ppu::contar_sprites(int y) {
    if (!(mask_ & 0x10) || (status_ & 0x20)) return;
    const int alt = (ctrl_ & 0x20) ? 16 : 8;
    int achados = 0;
    for (int s = 0; s < 64; s++) {
        const int lin = y - (oam_[s * 4] + 1);
        if (lin >= 0 && lin < alt && ++achados > 8) {
            status_ |= 0x20;
            return;
        }
    }
}

void Ppu::linha_pre_render() {
    if (!render_ligado()) return;
    v_ = (uint16_t)((v_ & ~0x7BE0) | (t_ & 0x7BE0));
    v_ = (uint16_t)((v_ & ~0x041F) | (t_ & 0x041F));
}

void Ppu::comecar_vblank() {
    vblank_ = true;
    status_ |= 0x80;
    if (ctrl_ & 0x80) nmi = true;
}

void Ppu::terminar_vblank() {
    vblank_ = false;
    status_ &= 0x1F;
}

void Ppu::estado(Serial& s) {
    s.campo(ctrl_); s.campo(mask_); s.campo(status_); s.campo(oam_addr_); s.campo(buffer_); s.campo(aberto_);
    s.campo(v_); s.campo(t_); s.campo(x_); s.campo(w_); s.campo(nmi);
    s.bytes(oam_, sizeof oam_);
    s.bytes(paleta_, sizeof paleta_);
}

}  // namespace rhemu::nes
