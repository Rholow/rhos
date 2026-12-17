#include "cartucho.hpp"

#include <cstring>

#include "serial.hpp"

namespace rhemu::nes {

bool Cartucho::carregar(const std::vector<uint8_t>& a, std::string& erro) {
    if (a.size() < 16 || std::memcmp(a.data(), "NES\x1A", 4) != 0) {
        erro = "não é uma ROM .nes (cabeçalho iNES ausente)";
        return false;
    }
    const uint8_t f6 = a[6];
    uint8_t f7 = a[7];
    const bool nes2 = (f7 & 0x0C) == 0x08;
    if (!nes2 && (a[12] | a[13] | a[14] | a[15])) f7 = 0;  // cabeçalho sujo ("DiskDude!")
    mapper = (f6 >> 4) | (f7 & 0xF0);
    if (nes2) mapper |= (a[8] & 0x0F) << 8;
    bateria = f6 & 2;
    espelho_cabecalho_ = (f6 & 8) ? Espelho::Quatro : (f6 & 1) ? Espelho::Vertical : Espelho::Horizontal;
    size_t pos = 16 + ((f6 & 4) ? 512 : 0);
    const size_t n_prg = (size_t)a[4] * 0x4000, n_chr = (size_t)a[5] * 0x2000;
    if (n_prg == 0 || a.size() < pos + n_prg + n_chr) {
        erro = "ROM .nes cortada ou com tamanho errado";
        return false;
    }
    switch (mapper) {
        case 0: case 1: case 2: case 3: case 4: case 7: break;
        default:
            erro = "mapper " + std::to_string(mapper) + " ainda não suportado (a S2 tem 0, 1, 2, 3, 4 e 7)";
            return false;
    }
    prg.assign(a.begin() + pos, a.begin() + pos + n_prg);
    pos += n_prg;
    chr_e_ram = n_chr == 0;
    if (chr_e_ram) chr.assign(0x2000, 0);
    else chr.assign(a.begin() + pos, a.begin() + pos + n_chr);
    prg_ram.assign(0x2000, 0);
    vram.assign(espelho_cabecalho_ == Espelho::Quatro ? 0x1000 : 0x800, 0);
    reiniciar();
    return true;
}

void Cartucho::reiniciar() {
    std::memset(r_, 0, sizeof r_);
    shift_ = cont_ = 0;
    controle_ = 0x0C;
    chr0_ = chr1_ = prg_reg_ = 0;
    seletor_ = latch_ = contador_ = espelho_reg_ = 0;
    recarga_ = irq_ligado_ = irq = false;
    r_[6] = 0;
    r_[7] = 1;
    atualizar();
}

void Cartucho::atualizar() {
    const uint32_t n8 = (uint32_t)(prg.size() / 0x2000), n1 = (uint32_t)(chr.size() / 0x400);
    auto prg16 = [&](uint32_t a, uint32_t b) {
        prg_banco[0] = a * 2;
        prg_banco[1] = a * 2 + 1;
        prg_banco[2] = b * 2;
        prg_banco[3] = b * 2 + 1;
    };
    auto chr8 = [&](uint32_t b) { for (int i = 0; i < 8; i++) chr_banco[i] = b * 8 + i; };
    auto chr4 = [&](int metade, uint32_t b) { for (int i = 0; i < 4; i++) chr_banco[metade * 4 + i] = b * 4 + i; };
    const uint32_t n16 = n8 / 2;
    espelho = espelho_cabecalho_;
    switch (mapper) {
        case 0:
            prg16(0, n16 > 1 ? 1 : 0);
            chr8(0);
            break;
        case 1: {
            static const Espelho m[4] = {Espelho::Tela0, Espelho::Tela1, Espelho::Vertical, Espelho::Horizontal};
            espelho = m[controle_ & 3];
            const uint32_t fora = (n16 > 16) ? (chr0_ & 0x10) : 0;  // SUROM: 512 KB
            const uint32_t p = prg_reg_ & 0x0F;
            switch ((controle_ >> 2) & 3) {
                case 0: case 1: prg16(fora | (p & 0x0E), fora | (p & 0x0E) | 1); break;
                case 2: prg16(fora, fora | p); break;
                default: prg16(fora | p, fora | (std::min<uint32_t>(n16, 16) - 1)); break;
            }
            if (controle_ & 0x10) {
                chr4(0, chr0_);
                chr4(1, chr1_);
            } else {
                chr8((chr0_ & 0x1E) >> 1);
            }
            break;
        }
        case 2: prg16(prg_reg_, n16 - 1); chr8(0); break;
        case 3: prg16(0, n16 > 1 ? 1 : 0); chr8(prg_reg_); break;
        case 4: {
            if (espelho_cabecalho_ != Espelho::Quatro) espelho = (espelho_reg_ & 1) ? Espelho::Horizontal : Espelho::Vertical;
            if (seletor_ & 0x40) {
                prg_banco[0] = n8 - 2;
                prg_banco[2] = r_[6];
            } else {
                prg_banco[0] = r_[6];
                prg_banco[2] = n8 - 2;
            }
            prg_banco[1] = r_[7];
            prg_banco[3] = n8 - 1;
            const uint32_t c[8] = {(uint32_t)(r_[0] & 0xFE), (uint32_t)(r_[0] | 1), (uint32_t)(r_[1] & 0xFE),
                                   (uint32_t)(r_[1] | 1), r_[2], r_[3], r_[4], r_[5]};
            for (int i = 0; i < 8; i++) chr_banco[(seletor_ & 0x80) ? (i ^ 4) : i] = c[i];
            break;
        }
        case 7:
            for (int i = 0; i < 4; i++) prg_banco[i] = (prg_reg_ & 7) * 4 + i;
            espelho = (prg_reg_ & 0x10) ? Espelho::Tela1 : Espelho::Tela0;
            chr8(0);
            break;
    }
    for (uint32_t& b : prg_banco) b %= n8;
    for (uint32_t& b : chr_banco) b %= n1;
}

void Cartucho::escrever(uint32_t end, uint8_t v) {
    switch (mapper) {
        case 1:
            if (v & 0x80) {
                shift_ = cont_ = 0;
                controle_ |= 0x0C;
                break;
            }
            shift_ |= (v & 1) << cont_;
            if (++cont_ == 5) {
                switch ((end >> 13) & 3) {
                    case 0: controle_ = shift_; break;
                    case 1: chr0_ = shift_; break;
                    case 2: chr1_ = shift_; break;
                    default: prg_reg_ = shift_; break;
                }
                shift_ = cont_ = 0;
            }
            break;
        case 2: case 3: case 7: prg_reg_ = v; break;
        case 4:
            switch (end & 0xE001) {
                case 0x8000: seletor_ = v; break;
                case 0x8001: r_[seletor_ & 7] = v; break;
                case 0xA000: espelho_reg_ = v; break;
                case 0xC000: latch_ = v; break;
                case 0xC001: contador_ = 0; recarga_ = true; break;
                case 0xE000: irq_ligado_ = false; irq = false; break;
                case 0xE001: irq_ligado_ = true; break;
                default: break;
            }
            break;
        default: break;
    }
    atualizar();
}

void Cartucho::linha() {
    if (mapper != 4) return;
    if (contador_ == 0 || recarga_) {
        contador_ = latch_;
        recarga_ = false;
    } else {
        contador_--;
    }
    if (contador_ == 0 && irq_ligado_) irq = true;
}

void Cartucho::estado(Serial& s) {
    s.vetor(prg_ram);
    s.vetor(vram);
    if (chr_e_ram) s.vetor(chr);
    s.bytes(r_, sizeof r_);
    s.campo(shift_); s.campo(cont_); s.campo(controle_); s.campo(chr0_); s.campo(chr1_); s.campo(prg_reg_);
    s.campo(seletor_); s.campo(latch_); s.campo(contador_); s.campo(espelho_reg_); s.campo(recarga_);
    s.campo(irq_ligado_); s.campo(irq);
    if (!s.salvando()) atualizar();
}

}  // namespace rhemu::nes
