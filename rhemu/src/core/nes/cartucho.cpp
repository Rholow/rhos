#include "cartucho.hpp"

#include <algorithm>
#include <cstring>

#include "rhemu/util.hpp"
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
    submapper = nes2 ? a[8] >> 4 : 0;
    bateria = f6 & 2;
    espelho_cabecalho_ = (f6 & 8) ? Espelho::Quatro : (f6 & 1) ? Espelho::Vertical : Espelho::Horizontal;
    uma_tela_ = (f6 & 9) == 8;
    resets_ = 0;
    size_t pos = 16 + ((f6 & 4) ? 512 : 0);
    // No NES 2.0 os tamanhos têm mais 4 bits; com os 4 ligados, o byte é expoente e multiplicador.
    auto tamanho = [&](uint8_t b, uint8_t alto, size_t un) -> size_t {
        if (!nes2) return b * un;
        if (alto == 15) return (b >> 2) > 26 ? 0 : ((size_t)1 << (b >> 2)) * ((b & 3) * 2 + 1);
        return ((size_t)alto << 8 | b) * un;
    };
    size_t n_prg = tamanho(a[4], a[9] & 15, 0x4000);
    const size_t n_chr = tamanho(a[5], a[9] >> 4, 0x2000);
    if (a.size() <= pos) {
        erro = "ROM .nes só com o cabeçalho, sem o jogo";
        return false;
    }
    // D-394: o arquivo menor do que o cabeçalho diz abre com o pedaço que falta em branco.
    constexpr size_t kMaior = 64u << 20;  // um cabeçalho estragado pode pedir gigabytes
    if (n_prg == 0 || n_prg > kMaior) n_prg = std::max<size_t>(a.size() - pos > n_chr ? a.size() - pos - n_chr : 0, 0x4000);
    if (n_chr > kMaior) {
        erro = "cabeçalho .nes estragado (tamanho da ROM de vídeo)";
        return false;
    }
    if (const size_t falta = pos + n_prg + n_chr; a.size() < falta) {
        anotar("NES: o arquivo tem %u bytes e o cabeçalho pede %u; o resto fica em branco", (unsigned)a.size(), (unsigned)falta);
        avisar_dono("O arquivo deste jogo está cortado ou com o cabeçalho errado. Abre assim mesmo, mas pode travar ou "
                    "aparecer errado.");
        std::vector<uint8_t> completa(a);
        completa.resize(falta, 0xFF);
        return carregar(completa, erro);
    }
    prg.assign(a.begin() + pos, a.begin() + pos + n_prg);
    pos += n_prg;
    prg.resize((prg.size() + 0x1FFF) & ~(size_t)0x1FFF, 0xFF);
    chr_e_ram = n_chr == 0;
    if (chr_e_ram) chr.assign(nes2 && a[11] ? std::max<size_t>(0x2000, (size_t)64 << (a[11] & 15)) : 0x2000, 0);
    else chr.assign(a.begin() + pos, a.begin() + pos + n_chr);
    chr.resize((chr.size() + 0x3FF) & ~(size_t)0x3FF, 0);
    size_t n_ram = 0x2000;
    if (nes2) {
        const size_t n = ((a[10] & 15) ? (size_t)64 << (a[10] & 15) : 0) + ((a[10] >> 4) ? (size_t)64 << (a[10] >> 4) : 0);
        n_ram = std::max(n_ram, (n + 0x1FFF) & ~(size_t)0x1FFF);
    }
    prg_ram.assign(n_ram, 0);
    chr2.clear();
    vram.assign(espelho_cabecalho_ == Espelho::Quatro ? 0x1000 : 0x800, 0);
    vazio_.resize(0x400);
    for (size_t i = 0; i < vazio_.size(); i++) vazio_[i] = (uint8_t)i;
    if (mapper == 155) mapper = 1;  // MMC1A: a RAM está sempre ligada, como já fica aqui
    novo_ = !(mapper <= 4 || mapper == 7);
    som.ligar(SomExtra::Chip::Nenhum);
    ligar_novo();
    if (f6 & 4) std::copy_n(a.begin() + 16, 512, prg_ram.begin() + (prg_ram.size() >= 0x1200 ? 0x1000 : 0));  // "trainer"
    if (!mapper_conhecido(mapper)) {
        anotar("NES: o mapper %d não é conhecido; o jogo abre como NROM", mapper);
        avisar_dono("Este cartucho usa um circuito (mapper " + std::to_string(mapper) +
                    ") que o RH-Emu não conhece. O jogo abre assim mesmo, mas pode travar ou aparecer errado.");
    }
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
    if (novo_) {
        e_ = EstadoMapper{};
        iniciar_novo();
    }
    atualizar();
}

void Cartucho::atualizar() {
    if (novo_) {
        atualizar_novo();
        return;
    }
    uint32_t prg_banco[4], chr_banco[8];
    Espelho espelho;
    sram(true, true, mapper == 1 && prg_ram.size() > 0x2000 ? (prg_ram.size() > 0x4000 ? chr0_ >> 2 : chr0_ >> 3) & 3 : 0);
    const uint32_t n8 = (uint32_t)(prg.size() / 0x2000);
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
        default:  // 7
            for (int i = 0; i < 4; i++) prg_banco[i] = (prg_reg_ & 7) * 4 + i;
            espelho = (prg_reg_ & 0x10) ? Espelho::Tela1 : Espelho::Tela0;
            chr8(0);
            break;
    }
    for (int i = 0; i < 4; i++) p8(i, (int)prg_banco[i]);
    for (int i = 0; i < 8; i++) c1(i, (int)chr_banco[i]);
    espelhar(espelho);
}

void Cartucho::escrever(uint32_t end, uint8_t v) {
    if (novo_) {
        escrever_novo(end, v);
        return;
    }
    if (end < 0x8000) return;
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
    if (mapper == 64 || mapper == 158) {
        linha_rambo();
        return;
    }
    if (mapper != 4 && mapper != 48 && !mmc3_) return;
    const bool mudou = contador_ > 0 || recarga_;
    if (contador_ == 0 || recarga_) {
        contador_ = latch_;
        recarga_ = false;
    } else {
        contador_--;
    }
    if (contador_ || !irq_ligado_) return;
    if (mapper == 48) e_.atraso = submapper == 1 ? 6 : 22, e_.irq_on = 1;   // TC0690: a IRQ sai um pouco depois
    else if ((mapper != 12 && mapper != 114) || mudou) irq = true;         // esses dois usam a revisão A do MMC3
}

void Cartucho::estado(Serial& s) {
    s.vetor(prg_ram);
    s.vetor(vram);
    if (chr_e_ram) s.vetor(chr);
    s.bytes(r_, sizeof r_);
    s.campo(shift_); s.campo(cont_); s.campo(controle_); s.campo(chr0_); s.campo(chr1_); s.campo(prg_reg_);
    s.campo(seletor_); s.campo(latch_); s.campo(contador_); s.campo(espelho_reg_); s.campo(recarga_);
    s.campo(irq_ligado_); s.campo(irq);
    if (novo_) {
        s.campo(e_);
        if (!chr2.empty()) s.vetor(chr2);
        som.estado(s);
    }
    if (!s.salvando()) atualizar();
}

}  // namespace rhemu::nes
