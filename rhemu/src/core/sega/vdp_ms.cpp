// RH-Emu — VDP do Master System e do Game Gear. Derivado do ares (ms/vdp), Copyright (c) 2004-2025 ares team,
// Near et al, licença ISC (third_party/ares/LICENSE). Ver vdp_ms.hpp.
#include "vdp_ms.hpp"

#include <algorithm>
#include <cstring>

namespace rhemu::sega {

namespace {
// Cores do TMS9918A aproximadas pela paleta de 6 bits.
constexpr uint8_t kTms[16] = {0x00, 0x00, 0x08, 0x0C, 0x10, 0x30, 0x01, 0x3C, 0x02, 0x03, 0x05, 0x0F, 0x04, 0x33, 0x15, 0x3F};
constexpr uint32_t rgb6(uint32_t c) {
    return (c & 3) * 85 << 16 | (c >> 2 & 3) * 85 << 8 | (c >> 4 & 3) * 85;
}
}  // namespace

void VdpMs::reiniciar(bool gg, bool pal, bool revisao1) {
    e_ = Estado{};
    e_.gg = gg, e_.pal = pal, e_.rev1 = revisao1;
    // Como a BIOS deixa o VDP antes de abrir o cartucho.
    constexpr uint8_t bios[11] = {0x36, 0x80, 0xFF, 0xFF, 0xFF, 0xFF, 0xFB, 0x00, 0x00, 0x00, 0xFF};
    std::memcpy(e_.reg, bios, sizeof bios);
    e_.conta_linha = 0xFF;
    e_.excesso_ind = 0x1F;
    std::memset(vram_, 0, sizeof vram_);
    std::memset(tela_, 0, sizeof tela_);
    quadro_pronto = false;
    recalcular_cores();
    nova_linha();
}

int VdpMs::linhas() const {
    if (e_.rev1) return 192;
    const int m = modo();
    return m == 11 ? 224 : m == 14 ? 240 : 192;
}

bool VdpMs::evento_com_irq() const {
    const uint32_t v = e_.v + 1u == total() ? 0 : e_.v + 1u;
    const uint32_t l = (uint32_t)linhas();
    if ((e_.reg[1] & 0x20) && v == l + 1) return true;
    return (e_.reg[0] & 0x10) && v <= l && e_.conta_linha == 0;
}

void VdpMs::nova_linha() {
    const uint32_t l = (uint32_t)linhas();
    if (e_.v <= l) {
        if (e_.conta_linha-- == 0) {
            e_.conta_linha = e_.reg[10];
            e_.linha_pend = 1;
        }
    } else {
        e_.conta_linha = e_.reg[10];
    }
    if (e_.v == l + 1) e_.quadro_pend = 1;
    if (e_.v == l) quadro_pronto = true;
    desenhado_ = 256;
    if (e_.v < l) {
        if (e_.v == 0) e_.rolagem_v = e_.reg[9];  // a rolagem vertical só muda entre quadros
        e_.rolagem_h = e_.reg[8];
        desenhado_ = 0;
        montar_sprites();
    }
}

void VdpMs::andar(uint64_t t) {
    while (t >= proximo_evento()) {
        desenhar(desenhado_, 256);
        e_.linha_ini += kCiclosLinha;
        if (++e_.v >= total()) e_.v = 0;
        nova_linha();
    }
}

void VdpMs::desenhar_ate(uint64_t t) {
    andar(t);
    if (desenhado_ < 256) desenhar(desenhado_, (int)std::min<uint64_t>((t - e_.linha_ini) * 3 / 2, 256));
}

// ---- portas

uint8_t VdpMs::ler_dado(uint64_t t) {
    andar(t);
    e_.segundo = 0;
    const uint8_t v = e_.leitura;
    e_.leitura = vram_[e_.end];
    e_.end = (e_.end + 1) & 0x3FFF;
    return v;
}

uint8_t VdpMs::ler_estado(uint64_t t) {
    desenhar_ate(t);  // a colisão aparece quando o ponto é desenhado
    e_.segundo = 0;
    const uint8_t v = uint8_t(e_.quadro_pend << 7 | e_.excesso << 6 | e_.colisao << 5 | (e_.excesso_ind & 0x1F));
    e_.excesso_ind = 0x1F;
    e_.colisao = e_.excesso = 0;
    e_.quadro_pend = e_.linha_pend = 0;
    return v;
}

void VdpMs::escrever_dado(uint8_t v, uint64_t t) {
    desenhar_ate(t);
    e_.segundo = 0;
    e_.leitura = v;
    if (e_.codigo <= 2) {
        vram_[e_.end] = v;
    } else if (!e_.gg) {
        e_.cram[e_.end & 31] = v & 0x3F;
        cores_[e_.end & 31] = cor(e_.end & 31);
    } else if (!(e_.end & 1)) {
        e_.trava_cram = v;
    } else {
        const uint32_t k = e_.end >> 1 & 31;
        e_.cram[k] = uint16_t((v & 15) << 8 | e_.trava_cram);
        cores_[k] = cor(k);
    }
    e_.end = (e_.end + 1) & 0x3FFF;
}

void VdpMs::escrever_controle(uint8_t v, uint64_t t) {
    desenhar_ate(t);
    if (!e_.segundo) {
        e_.segundo = 1;
        e_.end = uint16_t((e_.end & 0x3F00) | v);
        return;
    }
    e_.segundo = 0;
    e_.end = uint16_t((e_.end & 0xFF) | (v & 0x3F) << 8);
    e_.codigo = v >> 6;
    if (e_.codigo == 0) {
        e_.leitura = vram_[e_.end];
        e_.end = (e_.end + 1) & 0x3FFF;
    } else if (e_.codigo == 2) {
        registrador(e_.end >> 8 & 15, (uint8_t)e_.end);
    }
}

void VdpMs::registrador(uint32_t r, uint8_t v) {
    if (r > 10) return;
    const int antes = modo() >> 3;
    e_.reg[r] = v;
    if (r == 0 && !(v & 0x10)) e_.linha_pend = 0;
    if (r <= 1 && antes != modo() >> 3) recalcular_cores();
}

uint8_t VdpMs::contador_v(uint64_t t) {
    andar(t);
    const uint32_t v = e_.v;
    const int m = e_.rev1 ? 0 : modo();
    if (!e_.pal) {
        if (m == 14) return (uint8_t)v;
        return (uint8_t)(v <= (m == 11 ? 234u : 218u) ? v : v - 6);
    }
    if (m == 14) return (uint8_t)(v <= 266 ? v : v - 56);
    return (uint8_t)(v <= (m == 11 ? 258u : 242u) ? v : v - 57);
}

uint8_t VdpMs::contador_h() const {
    uint32_t h = e_.h_trava;
    if (h >= 592) h += 340;
    return (uint8_t)(h >> 2);
}
void VdpMs::travar_h(uint64_t t) {
    andar(t);
    e_.h_trava = uint16_t((t - e_.linha_ini) * 3);
}

// ---- cores

uint32_t VdpMs::cor(uint32_t k) const {
    if (!(e_.reg[0] & 4)) return rgb6(kTms[k & 15]);
    const uint32_t c = e_.cram[k];
    return e_.gg ? (c & 15) * 17 << 16 | (c >> 4 & 15) * 17 << 8 | (c >> 8 & 15) * 17 : rgb6(c);
}
void VdpMs::recalcular_cores() {
    for (uint32_t k = 0; k < 32; k++) cores_[k] = cor(k);
}

// ---- desenho

void VdpMs::montar_sprites() {
    std::memset(spr_, 0, sizeof spr_);
    std::memset(bate_, 0, sizeof bate_);
    const int m = modo(), y0 = e_.v, amplia = e_.reg[1] & 1, grande = e_.reg[1] >> 1 & 1;
    const bool m4 = m & 8;
    if (!m4 && m != 0 && m != 2) return;
    if (m4 && (m == 9 || m == 13)) return;
    const int alt = 8 << amplia << grande, larg = m4 ? 8 << amplia : alt;
    const uint32_t tab = m4 ? (e_.reg[5] & 0x7Eu) << 7 : (e_.reg[5] & 0x7Fu) << 7;
    const int n = m4 ? 64 : 32, limite = m4 ? 8 : 4, fim_y = m4 ? 0xF0 : 0xE0;
    const bool para = !m4 || linhas() == 192;
    int usados = 0;
    for (int k = 0; k < n; k++) {
        int y = vram_[m4 ? tab + (uint32_t)k : tab + (uint32_t)k * 4];
        if (para && y == 0xD0) break;
        if (y >= fim_y) y -= 0x100;
        y++;
        if (y0 < y || y0 >= y + alt) continue;
        if (usados == limite) {
            e_.excesso = 1;
            e_.excesso_ind = (uint8_t)k;
            break;
        }
        usados++;
        int x;
        uint32_t p, c = 0;
        if (m4) {
            x = vram_[tab + 0x80 + (uint32_t)k * 2] - ((e_.reg[0] & 8) ? 8 : 0);
            p = vram_[tab + 0x81 + (uint32_t)k * 2];
            if (grande) p &= 0xFE;
        } else {
            const uint8_t extra = vram_[tab + (uint32_t)k * 4 + 3];
            x = vram_[tab + (uint32_t)k * 4 + 1] - ((extra & 0x80) ? 32 : 0);
            p = vram_[tab + (uint32_t)k * 4 + 2];
            if (grande) p &= 0xFC;
            c = extra & 15;
        }
        const uint32_t ly = (uint32_t)(y0 - y) >> amplia;
        for (int i = 0; i < larg; i++) {
            const int px = x + i;
            if (px < 0 || px > 255) continue;
            const uint32_t lx = (uint32_t)i >> amplia, b = 7 - (lx & 7);
            uint32_t v;
            if (m4) {
                const uint8_t* q = vram_ + ((((p << 3) + ly) << 2 & 0x1FFF) | (e_.reg[6] & 4u) << 11);
                v = (q[0] >> b & 1) | (q[1] >> b & 1) << 1 | (q[2] >> b & 1) << 2 | (q[3] >> b & 1) << 3;
                if (!v) continue;
            } else {
                const uint32_t q = (((p << 3) + (lx >> 3 << 4) + ly) & 0x7FF) | (e_.reg[6] & 7u) << 11;
                if (!(vram_[q] >> b & 1)) continue;
                v = c;
            }
            if (spr_[px] & 15) {
                if (e_.reg[1] & 0x40) bate_[px] = 1;
            } else {
                spr_[px] = (uint8_t)v;
            }
        }
    }
}

void VdpMs::desenhar(int x0, int x1) {
    if (x0 >= x1) return;
    desenhado_ = x1;
    uint32_t* s = tela_ + (size_t)e_.v * kLargura;
    for (int x = x0; x < x1; x++) e_.colisao |= bate_[x];
    if (sem_imagem) return;
    if (!(e_.reg[1] & 0x40)) {
        std::fill(s + x0, s + x1, cores_[16 | (e_.reg[7] & 15)]);
        return;
    }
    if (modo() & 8) desenhar_modo4(x0, x1);
    else desenhar_tms(x0, x1);
    if ((e_.reg[0] & 0x20) && x0 < 8) std::fill(s + x0, s + std::min(x1, 8), cores_[16 | (e_.reg[7] & 15)]);
}

void VdpMs::desenhar_modo4(int x0, int x1) {
    uint32_t* s = tela_ + (size_t)e_.v * kLargura;
    const int m = modo(), alt = linhas();
    const bool sem_fundo = m == 9 || m == 13;
    const uint32_t rol = (e_.reg[0] & 0x40) && e_.v < 16 ? 0 : e_.rolagem_h;
    const uint32_t vazios = e_.rolagem_h & 7u;
    uint32_t coluna = ~0u, q[4] = {}, paleta = 0, prio = 0, vira = 0;
    for (int x = x0; x < x1; x++) {
        uint32_t c = 0, pal = 0, pri = 0;
        if (!sem_fundo && (uint32_t)x >= vazios) {
            const uint32_t h = (uint32_t)(x - (int)rol) & 0xFF;
            if (h >> 3 != coluna) {
                coluna = h >> 3;
                uint32_t v = e_.v, nome;
                if (!(e_.reg[0] & 0x80) || h <= 191) v += e_.rolagem_v;
                if (alt == 192) {
                    v %= 224;
                    nome = (e_.reg[2] & 0x0Eu) << 10 | (v >> 3) << 6 | coluna << 1;
                    if (e_.rev1 && !(e_.reg[2] & 1)) nome &= ~0x400u;
                } else {
                    v &= 0xFF;
                    nome = ((e_.reg[2] & 0x0Cu) << 10 | 0x700) + ((v >> 3) << 6) + (coluna << 1);
                }
                nome &= 0x3FFF;
                const uint32_t p = vram_[nome] | (uint32_t)vram_[nome | 1] << 8;
                vira = p >> 9 & 1;
                paleta = p >> 11 & 1;
                prio = p >> 12 & 1;
                const uint8_t* t = vram_ + ((p & 0x1FF) << 5 | ((p & 0x400) ? 7 - (v & 7) : v & 7) << 2);
                for (int k = 0; k < 4; k++) q[k] = t[k];
            }
            const uint32_t b = vira ? h & 7 : 7 - (h & 7);
            c = (q[0] >> b & 1) | (q[1] >> b & 1) << 1 | (q[2] >> b & 1) << 2 | (q[3] >> b & 1) << 3;
            pal = paleta;
            pri = c ? prio : 0;
        }
        s[x] = cores_[pri || !spr_[x] ? pal << 4 | c : 16u | spr_[x]];
    }
}

void VdpMs::desenhar_tms(int x0, int x1) {
    uint32_t* s = tela_ + (size_t)e_.v * kLargura;
    const int m = modo();
    const uint32_t v = e_.v, fundo = e_.reg[7] & 15u;
    for (int x = x0; x < x1; x++) {
        uint32_t c = 0;
        if (m == 0 || m == 2) {
            const uint32_t p = vram_[(e_.reg[2] & 15u) << 10 | (v >> 3) << 5 | (uint32_t)x >> 3];
            uint32_t pa, ca;
            if (m == 0) {
                pa = (e_.reg[4] & 7u) << 11 | p << 3 | (v & 7);
                ca = (uint32_t)e_.reg[3] << 6 | p >> 3;
            } else {
                // Cada terço da tela tem a sua tabela; os registradores 3 e 4 mascaram o endereço.
                const uint32_t a = (v >> 6) << 11 | p << 3 | (v & 7);
                pa = (a & ((e_.reg[4] & 3u) << 11 | 0x7FF)) | (e_.reg[4] & 4u) << 11;
                ca = (a & ((e_.reg[3] & 0x7Fu) << 6 | 0x3F)) | (e_.reg[3] & 0x80u) << 6;
            }
            const uint32_t k = vram_[ca & 0x3FFF];
            c = (vram_[pa & 0x3FFF] >> (7 - (x & 7)) & 1) ? k >> 4 : k & 15;
        }
        if (spr_[x]) c = spr_[x];
        s[x] = cores_[16 | (c ? c : fundo)];  // cor 0 = transparente: aparece o fundo
    }
}

// ---- estado

void VdpMs::salvar(uint8_t* d) const {
    std::memcpy(d, &e_, sizeof e_);
    std::memcpy(d + sizeof e_, vram_, sizeof vram_);
}
void VdpMs::carregar(const uint8_t* d) {
    std::memcpy(&e_, d, sizeof e_);
    std::memcpy(vram_, d + sizeof e_, sizeof vram_);
    e_.end &= 0x3FFF;
    if (e_.v >= total()) e_.v = 0;
    desenhado_ = 256;
    recalcular_cores();
}

}  // namespace rhemu::sega
