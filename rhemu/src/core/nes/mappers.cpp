// RH-Emu — os mappers do NES depois da S2 (D-386): MMC2, MMC4, MMC5, VRC1 a VRC7, Namco 163/175/340/108, Sunsoft 1 a 5B,
// Bandai FCG, Irem, Jaleco, Taito, Tengen, parecidos do MMC3 e do MMC1, multicarts e licenças menores.
//
// Escrito aqui a partir do comportamento documentado no nesdev e conferido, mapper por mapper, com o Mesen2 (GPL 3.0;
// docs/origem.md). A regra é uma só: escrever() guarda registradores em e_ (e nos do MMC1/MMC3 da S2) e
// atualizar_novo() refaz todas as janelas a partir deles, para o estado salvo voltar sem código próprio.
#include <algorithm>
#include <cstring>

#include "cartucho.hpp"

namespace rhemu::nes {

namespace {
bool um_de(int m, std::initializer_list<int> l) { return std::find(l.begin(), l.end(), m) != l.end(); }
bool e_mmc3(int m) {
    return um_de(m, {12, 37, 44, 45, 47, 49, 52, 74, 114, 115, 118, 119, 134, 165, 182, 189, 191, 192, 194, 195, 196, 197, 205, 224, 238,
                     245, 249, 250});
}
bool e_namco108(int m) { return um_de(m, {76, 88, 95, 154, 206}); }
bool e_vrc24(int m) { return um_de(m, {21, 22, 23, 25, 27}); }
bool e_fcg(int m) { return um_de(m, {16, 153, 157, 159}); }
bool e_txc(int m) { return um_de(m, {36, 132, 136, 147, 172, 173}); }
bool txc_jv001(int m) { return um_de(m, {136, 147, 172, 173}); }
const uint8_t kOrdem114[8] = {0, 3, 1, 5, 6, 7, 2, 4};
uint8_t inverter6(uint8_t v) {
    return (uint8_t)((v & 1) << 5 | (v & 2) << 3 | (v & 4) << 1 | (v & 8) >> 1 | (v & 16) >> 3 | (v & 32) >> 5);
}
}  // namespace

bool Cartucho::mapper_conhecido(int m) {
    return m <= 5 || m == 7 || e_mmc3(m) || e_namco108(m) || e_vrc24(m) || e_fcg(m) || e_txc(m) ||
           um_de(m, {9,   10,  11,  13,  15,  18,  19,  24,  26,  28,  29,  30,  32,  33,  34,  38,  39,  40,  41,  42,  46,  48,  50,
                     54,  57,  58,  60,  61,  62,  64,  65,  66,  67,  68,  69,  70,  71,  72,  73,  75,  77,  78,  79,  80,  82,  85,
                     86,  87,  89,  92,  93,  94,  96,  97,  101, 104, 105, 107, 112, 113, 133, 140, 143, 144, 145, 146, 148, 149, 150,
                     151, 152, 155, 156, 158, 162, 163, 164, 177, 178, 179, 180, 184, 185, 193, 200, 201, 202, 203, 204, 207, 210,
                     212, 213, 218, 221, 225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 240, 241, 242, 243, 246, 255});
}

// ------------------------------------------------------------------ janelas
void Cartucho::p8(int jan, int n) {
    prg_jan[jan + 1] = prg.data() + (size_t)volta(n, bancos(prg, 0x2000)) * 0x2000;
    prg_esc[jan + 1] = false;
}
void Cartucho::p32(int n) {
    const int b = volta(n, bancos(prg, 0x8000)) * 4;
    for (int i = 0; i < 4; i++) p8(i, b + i);
}
void Cartucho::c1(int jan, int n) {
    chr_jan[jan] = chr.data() + (size_t)volta(n, bancos(chr, 0x400)) * 0x400;
    chr_esc[jan] = chr_e_ram;
}
void Cartucho::c1_ram(int jan, int n) {
    chr_jan[jan] = chr2.data() + (size_t)volta(n, bancos(chr2, 0x400)) * 0x400;
    chr_esc[jan] = true;
}
void Cartucho::sem_chr() {
    for (int i = 0; i < 8; i++) chr_jan[i] = vazio_.data(), chr_esc[i] = false;
}
void Cartucho::sram(bool le, bool escreve, int banco) {
    prg_jan[0] = le ? prg_ram.data() + (size_t)volta(banco, bancos(prg_ram, 0x2000)) * 0x2000 : nullptr;
    prg_esc[0] = le && escreve;
    protegida = 0;
}
void Cartucho::telas(int a, int b, int c, int d) {
    const int t[4] = {a, b, c, d};
    for (int i = 0; i < 4; i++) {
        tela_jan[i] = vram.data() + (size_t)t[i] * 0x400 % vram.size();
        tela_esc[i] = true;
    }
}
void Cartucho::espelhar(Espelho e) {
    static const uint8_t t[5][4] = {{0, 0, 1, 1}, {0, 1, 0, 1}, {0, 0, 0, 0}, {1, 1, 1, 1}, {0, 1, 2, 3}};
    const uint8_t* p = t[(int)e];
    telas(p[0], p[1], p[2], p[3]);
}
void Cartucho::espelhar4(int v) {
    static const Espelho t[4] = {Espelho::Vertical, Espelho::Horizontal, Espelho::Tela0, Espelho::Tela1};
    espelhar(t[v & 3]);
}

// ------------------------------------------------------------------ ao carregar e ao ligar
void Cartucho::ligar_novo() {
    using C = SomExtra::Chip;
    conta_ciclos_ = mmc3_ = tem_trava = e_mmc5 = e_96 = pagina_ff = false;
    if (!novo_) return;
    const int m = mapper;
    mmc3_ = e_mmc3(m);
    tem_trava = m == 9 || m == 10 || m == 165;
    e_mmc5 = m == 5;
    e_96 = m == 96;
    pagina_ff = m == 234;
    conta_ciclos_ = e_vrc24(m) || e_fcg(m) || um_de(m, {18, 19, 24, 26, 40, 42, 48, 50, 64, 65, 67, 69, 73, 85, 105, 158});
    auto ram_chr = [&](size_t n) { if (chr_e_ram && chr.size() < n) chr.resize(n); };
    switch (m) {
        case 5:
            if (prg_ram.size() <= 0x2000) prg_ram.assign(0x10000, 0);
            chr2.assign(0x400, 0);  // ExRAM
            tela_vazia_.assign(0x400, 0);
            tela_cheia_.assign(0x400, 0);
            som.ligar(C::Mmc5);
            break;
        case 13: ram_chr(0x4000); break;
        case 28: case 29: case 30: case 96: ram_chr(0x8000); break;
        case 178: prg_ram.assign(0x8000, 0); break;
        case 19:
            prg_ram.assign(0x2080, 0);  // os 128 bytes do som também vão para a bateria
            som.ligar(C::N163);
            som.ram_n163 = prg_ram.data() + 0x2000;
            break;
        case 24: case 26: som.ligar(C::Vrc6); break;
        case 85: som.ligar(C::Vrc7); break;
        case 69: som.ligar(C::S5b); break;
        case 16: case 157: case 159:
            if (m == 16 && submapper == 4) break;
            prg_ram.assign(m == 159 ? 128 : 256, 0);
            bateria = true;
            break;
        case 74: case 191: chr2.assign(0x800, 0); break;
        case 192: case 195: chr2.assign(0x1000, 0); break;
        case 165: chr2.assign(0x1000, 0); break;
        case 194: chr2.assign(0x800, 0); break;
        case 119: chr2.assign(0x2000, 0); break;
        case 77: chr2.assign(0x1800, 0); vram.assign(0x1000, 0); break;
        default: break;
    }
}

void Cartucho::iniciar_novo() {
    const int m = mapper;
    som.ligar(som.chip());
    auto chr_seguida = [&](int ini) { for (int i = 0; i < 8; i++) e_.r[ini + i] = (uint8_t)i; };
    // MMC3: os bancos em ordem, como o Mesen deixa (alguns multicarts não escrevem todos).
    if (mmc3_ || e_namco108(m)) {
        const uint8_t r[8] = {0, 2, 4, 5, 6, 7, 0, 1};
        std::memcpy(r_, r, sizeof r_);
    }
    switch (m) {
        case 5:
            e_.r[4] = 0xFF;
            e_.r[5] = e_.r[6] = 3;
            for (int i = 0; i < 12; i++) e_.chr5[i] = (uint16_t)(i & 7);
            break;
        case 18: case 65: case 69: chr_seguida(4); if (m == 65) e_.r[1] = 1, e_.r[2] = 0xFE; break;
        case 19: case 210:
            for (int i = 0; i < 8; i++) e_.r[i] = (uint8_t)i;
            e_.r[8] = e_.r[10] = 0xE0, e_.r[9] = e_.r[11] = 0xE1;
            e_.r[13] = 1;
            e_.modo = m == 19 ? 0 : (uint8_t)submapper;
            break;
        case 28: e_.r[3] = 0xFF; break;  // começa no último banco
        case 32: chr_seguida(4); break;
        case 60: e_.modo = resets_ & 3; break;
        case 93: case 97: case 185: e_.end = 0; break;  // nenhuma escrita ainda
        case 165: e_.trava[0] = e_.trava[1] = 0; break;
        case 45: e_.r[2] = 0x0F; break;
        case 71: e_.modo = submapper == 1; break;
        case 105: chr0_ = 0x10; break;
        case 156: e_.tela = 2; break;
        case 162: e_.r[0] = 3, e_.r[3] = 7; break;
        case 163: e_.trava[0] = 1; break;
        case 164: e_.r[0] = 0x0F; break;
        case 230: e_.modo = !(resets_ & 1); break;  // o botão Reset troca de jogo
        case 233: e_.modo = resets_ & 1; break;
        case 246: e_.r[3] = 0xFF; break;
        case 16: case 153: case 157: case 159: chr_seguida(0); break;
        default: break;
    }
    if (e_txc(m)) {  // acumulador r0, inversor r1, preparo r2, saída r3, soma r4, inverte r5, Y r6
        e_.r[5] = txc_jv001(m);
    }
}

// ------------------------------------------------------------------ escrita
void Cartucho::escrever_mmc3(uint32_t end, uint8_t v) {
    switch (end & 0xE001) {
        case 0x8000: seletor_ = v; break;
        case 0x8001: r_[seletor_ & 7] = v; break;
        case 0xA000: espelho_reg_ = v; break;
        case 0xA001: e_.ram = v; break;
        case 0xC000: latch_ = v; break;
        case 0xC001: contador_ = 0; recarga_ = true; break;
        case 0xE000: irq_ligado_ = false; irq = false; break;
        default: irq_ligado_ = true; break;
    }
}

void Cartucho::vrc_irq(uint8_t v) {
    e_.irq_ack = v & 1;
    e_.irq_on = (v >> 1) & 1;
    e_.irq_modo = (v >> 2) & 1;
    if (e_.irq_on) e_.cont = e_.recarga, e_.pre = 341;
    irq = false;
}

void Cartucho::escrever_vrc24(uint32_t a, uint8_t v) {
    uint32_t a0, a1;
    if (mapper == 21) a0 = (a >> 1 | a >> 6) & 1, a1 = (a >> 2 | a >> 7) & 1;
    else if (mapper == 22) a0 = (a >> 1) & 1, a1 = a & 1;
    else if (mapper == 23) a0 = (a | a >> 2) & 1, a1 = (a >> 1 | a >> 3) & 1;
    else if (mapper == 25) a0 = (a >> 1 | a >> 3) & 1, a1 = (a | a >> 2) & 1;
    else a0 = a & 1, a1 = (a >> 1) & 1;
    const uint32_t r = (a & 0xF000) | a1 << 1 | a0;
    // VRC2: o 22, o submapper 3 e, sem submapper, o 23 enquanto o jogo não usa os fios do VRC4e.
    const bool vrc2 = mapper == 22 || submapper == 3 || (mapper == 23 && submapper == 0 && !(a & 0x0C));
    switch (r & 0xF000) {
        case 0x8000: e_.r[0] = v & 0x1F; break;
        case 0x9000:
            if ((r & 3) < 2 || vrc2) e_.tela = v & ((mapper == 22 || submapper == 3) ? 1 : 3);
            else e_.modo = (v >> 1) & 1;
            break;
        case 0xA000: e_.r[1] = v & 0x1F; break;
        case 0xF000:
            if (mapper == 22 || submapper == 3) break;
            switch (r & 3) {
                case 0: e_.recarga = (uint16_t)((e_.recarga & 0xF0) | (v & 15)); break;
                case 1: e_.recarga = (uint16_t)((e_.recarga & 0x0F) | (v & 15) << 4); break;
                case 2: vrc_irq(v); break;
                default: e_.irq_on = e_.irq_ack; irq = false; break;
            }
            break;
        default: {
            const uint32_t n = ((r >> 12) - 11) * 2 + ((r >> 1) & 1);
            if (r & 1) e_.r[16 + n] = v & 0x1F;
            else e_.r[8 + n] = v & 0x0F;
            break;
        }
    }
}

void Cartucho::escrever_n163(uint32_t a, uint8_t v) {
    const uint32_t r = a & 0xF800;
    if (mapper == 19) {
        if (r == 0x4800 || r == 0xE000 || r == 0xF800) som.escrever(a, v);
        if (r == 0x5000 || r == 0x5800) {
            e_.cont = r == 0x5000 ? (uint16_t)((e_.cont & 0xFF00) | v) : (uint16_t)((e_.cont & 0xFF) | v << 8);
            e_.irq_on = e_.cont >> 15;
            irq = false;
        }
    }
    if (r < 0x8000) return;
    if (r < 0xE000) {
        if (mapper == 210 && r >= 0xC000) {
            if (r == 0xC000 && e_.modo != 2) e_.modo = 1, e_.ram = v;  // Namco 175: liga a RAM
            return;
        }
        e_.r[(r - 0x8000) >> 11] = v;
    } else if (r == 0xE000) {
        if (mapper == 210 && submapper == 0 && (v & 0xC0)) e_.modo = 2;  // Namco 340: o espelho vem daqui
        e_.r[12] = v;
    } else if (r == 0xE800) {
        e_.r[13] = v;
    } else if (r == 0xF000) {
        e_.r[14] = v;
    } else {
        e_.ram = v;
    }
}

void Cartucho::eeprom(uint8_t scl, uint8_t sda) {
    enum { Parado, End, Le, Grava, DaAck, EsperaAck, Chip };
    const bool c02 = mapper != 159;
    const uint8_t masc = c02 ? 0xFF : 0x7F;
    // O 24C01 manda o bit baixo primeiro; o 24C02, o alto.
    auto pos = [&] { return c02 ? 7 - e_.e_bits : e_.e_bits; };
    auto entra = [&](uint8_t& d) {
        if (e_.e_bits < 8) d = (uint8_t)((d & ~(1 << pos())) | sda << pos()), e_.e_bits++;
    };
    EstadoMapper& e = e_;
    if (e.e_scl && scl && sda < e.e_sda) {
        e.e_modo = c02 ? Chip : End;
        if (!c02) e.e_end = 0;
        e.e_bits = 0;
        e.e_saida = 1;
    } else if (e.e_scl && scl && sda > e.e_sda) {
        e.e_modo = Parado;
        e.e_saida = 1;
    } else if (scl > e.e_scl) {
        switch (e.e_modo) {
            case Chip: entra(e.e_chip); break;
            case End:
                if (c02 || e.e_bits < 7) {
                    entra(e.e_end);
                } else if (e.e_bits == 7) {
                    e.e_bits = 8;
                    e.e_prox = sda ? Le : Grava;
                    if (sda) e.e_dado = prg_ram[e.e_end & masc];
                }
                break;
            case Le:
                if (e.e_bits < 8) e.e_saida = (e.e_dado >> pos()) & 1, e.e_bits++;
                break;
            case Grava: entra(e.e_dado); break;
            case DaAck: e.e_saida = 0; break;
            case EsperaAck:
                if (!sda) {
                    e.e_prox = c02 ? Le : Parado;
                    if (c02) e.e_dado = prg_ram[e.e_end & masc];
                }
                break;
            default: break;
        }
    } else if (scl < e.e_scl) {
        switch (e.e_modo) {
            case Chip:
                if (e.e_bits != 8) break;
                e.e_bits = 0;
                e.e_saida = 1;
                if ((e.e_chip & 0xA0) == 0xA0) {
                    e.e_modo = DaAck;
                    e.e_prox = (e.e_chip & 1) ? Le : End;
                    if (e.e_chip & 1) e.e_dado = prg_ram[e.e_end & masc];
                } else {
                    e.e_modo = Parado;
                }
                break;
            case End:
                if (e.e_bits != 8) break;
                e.e_modo = DaAck;
                e.e_saida = 1;
                if (c02) e.e_bits = 0, e.e_prox = Grava;
                break;
            case Le:
                if (e.e_bits == 8) e.e_modo = EsperaAck, e.e_end = (e.e_end + 1) & masc;
                break;
            case Grava:
                if (e.e_bits != 8) break;
                e.e_modo = DaAck;
                e.e_prox = c02 ? Grava : Parado;
                prg_ram[e.e_end & masc] = e.e_dado;
                e.e_end = (e.e_end + 1) & masc;
                if (c02) e.e_bits = 0, e.e_saida = 1;
                break;
            case DaAck: case EsperaAck:
                e.e_modo = e.e_prox;
                e.e_bits = 0;
                e.e_saida = 1;
                break;
            default: break;
        }
    }
    e.e_scl = scl;
    e.e_sda = sda;
}

void Cartucho::escrever_fcg(uint32_t a, uint8_t v) {
    if (a < 0x6000 || (a < 0x8000 && (mapper != 16 || submapper == 5)) || (a >= 0x8000 && mapper == 16 && submapper == 4)) return;
    const bool direto = mapper == 16 && submapper == 4;  // FCG-1/2: o contador se escreve direto
    switch (a & 15) {
        case 8: e_.r[8] = v & 15; break;
        case 9: e_.tela = v & 3; break;
        case 10:
            e_.irq_on = v & 1;
            if (!direto) e_.cont = e_.recarga;
            irq = false;
            break;
        case 11: { uint16_t& c = direto ? e_.cont : e_.recarga; c = (uint16_t)((c & 0xFF00) | v); break; }
        case 12: { uint16_t& c = direto ? e_.cont : e_.recarga; c = (uint16_t)((c & 0xFF) | v << 8); break; }
        case 13:
            if (mapper == 153) e_.ram = (v >> 5) & 1;
            else if (!direto) eeprom((v >> 5) & 1, (v >> 6) & 1);
            break;
        case 14: case 15: break;
        default: e_.r[a & 7] = v; break;
    }
}

void Cartucho::escrever_mmc5(uint32_t a, uint8_t v) {
    if (a >= 0x5C00 && a < 0x6000) {
        if (e_.r[9] == 3) return;
        chr2[a & 0x3FF] = e_.r[9] <= 1 && !e_.em_quadro ? 0 : v;
        return;
    }
    if (a >= 0x5120 && a <= 0x512B) {
        e_.chr5[a - 0x5120] = (uint16_t)(v | (e_.r[13] & 3) << 8);
        e_.ultimo_chr_b = a > 0x5127;
        return;
    }
    switch (a) {
        case 0x5100: e_.r[5] = v & 3; break;
        case 0x5101: e_.r[6] = v & 3; break;
        case 0x5102: e_.r[7] = v & 3; break;
        case 0x5103: e_.r[8] = v & 3; break;
        case 0x5104: e_.r[9] = v & 3; break;
        case 0x5105: e_.r[10] = v; break;
        case 0x5106: e_.r[11] = v; break;
        case 0x5107: e_.r[12] = v & 3; break;
        case 0x5113: case 0x5114: case 0x5115: case 0x5116: case 0x5117: e_.r[a - 0x5113] = v; break;
        case 0x5130: e_.r[13] = v & 3; break;
        case 0x5200: e_.r[14] = v; break;
        case 0x5201: e_.r[15] = v; break;
        case 0x5202: e_.r[16] = v; break;
        case 0x5203: e_.r[17] = v; break;
        case 0x5204: e_.r[18] = v & 0x80; irq = e_.r[18] && e_.pendente; break;
        case 0x5205: e_.r[19] = v; break;
        case 0x5206: e_.r[20] = v; break;
        default:
            if (a >= 0x5000 && a <= 0x5015) som.escrever(a, v);
            break;
    }
}

void Cartucho::escrever_novo(uint32_t a, uint8_t v) {
    const int m = mapper;
    const uint32_t alto = a & 0xF000;
    const bool cart = a >= 0x8000;
    const bool ram_livre = (e_.ram & 0xC0) == 0x80;  // MMC3: RAM ligada e sem proteção
    uint8_t* r = e_.r;
    if (mmc3_) {
        if (!cart) {
            switch (m) {
                case 12: if (a < 0x6000) r[0] = v; break;
                case 37: if (a >= 0x6000 && ram_livre) r[0] = v & 7; break;
                case 47: if (a >= 0x6000 && ram_livre) r[0] = v & 1; break;
                case 49: if (a >= 0x6000 && ram_livre) r[0] = v; break;
                case 52: if (a >= 0x6000 && ram_livre) r[0] = v; break;
                case 45:
                    if (a < 0x6000) break;
                    r[e_.sel] = v;
                    e_.sel = (e_.sel + 1) & 3;
                    break;
                case 114: if (a >= 0x5000) r[0] = v; break;
                case 115:
                    if (a < 0x4100) break;
                    if (a == 0x5080) r[2] = v;
                    else r[(a & 1)] = v;
                    break;
                case 134: if (a == 0x6001) r[0] = v; break;
                case 189: if (a >= 0x4120) r[0] = v; break;
                case 196: if (a >= 0x6000 && a < 0x7000) r[0] = 1, r[1] = (uint8_t)((v & 15) | v >> 4); break;
                case 205: if (a >= 0x6000) r[0] = v & 3; break;
                case 224: if (a == 0x5000) r[0] = (v >> 2) & 1; break;
                case 238: { static const uint8_t t[4] = {0, 2, 2, 3}; r[0] = t[v & 3]; break; }
                case 249: if (a == 0x5000) r[0] = v; break;
                default: break;
            }
        } else if (m == 114) {
            switch (a & 0xE001) {
                case 0x8001: espelho_reg_ = v; break;
                case 0xA000: seletor_ = (uint8_t)((v & 0xC0) | kOrdem114[v & 7]); r[1] = 1; break;
                case 0xA001: latch_ = v; break;
                case 0xC000: if (r[1]) r[1] = 0, r_[seletor_ & 7] = v; break;
                case 0xC001: recarga_ = true; break;
                case 0xE000: irq_ligado_ = irq = false; break;
                case 0xE001: irq_ligado_ = true; break;
                default: break;
            }
        } else if (m == 182) {
            switch (a & 0xE001) {
                case 0x8001: espelho_reg_ = v; break;
                case 0xA000: seletor_ = (uint8_t)((v & 0xF8) | kOrdem114[v & 7]); break;
                case 0xC000: r_[seletor_ & 7] = v; break;
                case 0xC001: latch_ = v; contador_ = 0; recarga_ = true; break;
                case 0xE000: case 0xE001: escrever_mmc3(a, v); break;
                default: break;
            }
        } else if (m == 196) {
            uint32_t b = (a >> 2 | a >> 3) & 1;
            if (a < 0xC000) b |= (a >> 1) & 1;
            escrever_mmc3((a & 0xFFFE) | b, v);
        } else if (m == 250) {
            escrever_mmc3((a & 0xE000) | ((a >> 10) & 1), (uint8_t)a);
        } else {
            if (m == 44 && (a & 0xE001) == 0xA001) r[0] = std::min<uint8_t>(v & 7, 6);
            escrever_mmc3(a, v);
        }
    } else if (e_namco108(m)) {
        if (m == 154 && cart) e_.tela = (v >> 6) & 1;
        if ((a & 0x8001) == 0x8000) seletor_ = v & 0x3F;
        else if ((a & 0x8001) == 0x8001) r_[seletor_ & 7] = v & 0x3F;
    } else if (e_vrc24(m)) {
        if (cart) escrever_vrc24(a, v);
    } else if (e_fcg(m)) {
        escrever_fcg(a, v);
    } else if (e_txc(m)) {
        const uint8_t masc = txc_jv001(m) ? 0x0F : 0x07;
        uint8_t d = v & 0x0F;
        if (m == 36) d = (v >> 4) & 3;
        else if (m == 136) d = v & 0x3F;
        else if (m == 147) d = (uint8_t)(v >> 2 | (v & 3) << 6);
        else if (m == 172 || m == 173) d = inverter6(v);
        if (cart) {
            r[3] = txc_jv001(m) ? (uint8_t)((r[0] & 0x0F) | (r[1] & 0xF0)) : (uint8_t)((r[0] & 0x0F) | (r[1] & 8) << 1);
            r[6] = !r[5] || (d & 0x10);
        } else {
            if (m == 36 && (a & 0xF200) == 0x4200) r[7] = v;
            switch (a & 0xE103) {
                case 0x4100:
                    if (r[4]) r[0]++;
                    else r[0] = (uint8_t)(((r[0] & ~masc) | (r[2] & masc)) ^ (r[5] ? 0xFF : 0));
                    break;
                case 0x4101: r[5] = d & 1; break;
                case 0x4102: r[2] = d & masc; r[1] = d & (uint8_t)~masc; break;
                case 0x4103: r[4] = d & 1; break;
                default: break;
            }
            r[6] = !r[5] || (d & 0x10);
            if (m == 147 || m == 172 || m == 173) return;  // só a escrita acima de $8000 troca os bancos
        }
    } else switch (m) {
        case 5: escrever_mmc5(a, v); break;
        case 9: case 10: if (a >= 0xA000) r[(a >> 12) - 10] = v; break;
        case 18: {
            if (!cart) break;
            const uint32_t q = ((a >> 12) - 8) * 4 + (a & 3);  // 0 a 31: quatro bits por registrador
            v &= 15;
            if (alto < 0xE000) {
                const uint32_t n = q >> 1;  // 0 a 2: PRG; 4 a 11: CHR
                r[n] = (q & 1) ? (uint8_t)((r[n] & 15) | v << 4) : (uint8_t)((r[n] & 0xF0) | v);
            } else if (alto == 0xE000) {
                r[12 + (a & 3)] = v;
            } else if ((a & 3) == 0) {
                irq = false;
                e_.cont = (uint16_t)(r[12] | r[13] << 4 | r[14] << 8 | r[15] << 12);
            } else if ((a & 3) == 1) {
                irq = false;
                e_.irq_on = v & 1;
                e_.irq_modo = (v & 8) ? 3 : (v & 4) ? 2 : (v & 2) ? 1 : 0;
            } else if ((a & 3) == 2) {
                e_.tela = v & 3;
            }
            break;
        }
        case 19: case 210: escrever_n163(a, v); break;
        case 24: case 26:
            if (!cart) break;
            if (m == 26) a = (a & 0xFFFC) | (a & 1) << 1 | (a >> 1 & 1);
            switch (a & 0xF000) {
                case 0x8000: r[8] = v & 15; break;
                case 0xC000: r[9] = v & 0x1F; break;
                case 0xD000: r[a & 3] = v; break;
                case 0xE000: r[4 + (a & 3)] = v; break;
                case 0xF000:
                    if ((a & 3) == 0) e_.recarga = v;
                    else if ((a & 3) == 1) vrc_irq(v);
                    else if ((a & 3) == 2) e_.irq_on = e_.irq_ack, irq = false;
                    break;
                default:
                    if ((a & 0xF003) == 0xB003) e_.modo = v;
                    else som.escrever(a, v);
                    break;
            }
            break;
        case 28:
            if (cart) {
                if (e_.sel <= 1) e_.tela = (v >> 4) & 1;
                else if (e_.sel == 2) e_.tela = v & 1;
                r[e_.sel] = v;
            } else if (a >= 0x5000 && a < 0x6000) {
                e_.sel = (uint8_t)((v & 0x80) >> 6 | (v & 1));
            }
            break;
        case 32:
            if (alto == 0x8000) r[0] = v & 0x1F;
            else if (alto == 0x9000) e_.modo = submapper == 1 ? 0 : (v >> 1) & 1, e_.tela = v & 1;
            else if (alto == 0xA000) r[1] = v & 0x1F;
            else if (alto == 0xB000) r[4 + (a & 7)] = v;
            break;
        case 33:
            if (!cart) break;
            if (a & 0x2000) r[4 + (a & 3)] = v;
            else if ((a & 0xC000) == 0x8000) r[a & 3] = v;
            break;
        case 34:
            if (cart) { if (chr_e_ram || submapper == 2) r[0] = v; }
            else if (a >= 0x6000) {
                prg_ram[a & 0x1FFF] = v;
                if (a >= 0x7FFD) r[a - 0x7FFD] = v;
            }
            break;
        case 38: if (alto == 0x7000) e_.v = v; break;
        case 40:
            if (!cart) break;
            if ((a & 0xE000) == 0x8000) e_.irq_on = 0, e_.cont = 0, irq = false;
            else if ((a & 0xE000) == 0xA000) e_.irq_on = 1, e_.cont = 4096;
            else if (a >= 0xE000) r[0] = v;
            break;
        case 41:
            if (a >= 0x6000 && a < 0x6800) r[0] = a & 0x3F;
            else if (cart && (r[0] & 4)) r[1] = v & 3;
            break;
        case 42:
            switch (a & 0xE003) {
                case 0x8000: r[1] = v; break;
                case 0xE000: r[0] = v & 15; break;
                case 0xE001: e_.tela = (v >> 3) & 1; break;
                case 0xE002:
                    e_.irq_on = v == 2;
                    if (!e_.irq_on) irq = false, e_.cont = 0;
                    break;
                default: break;
            }
            break;
        case 46: if (cart) r[1] = v; else if (a >= 0x6000) r[0] = v; break;
        case 48:
            if (!cart) break;
            switch (a & 0xE003) {
                case 0x8000: case 0x8001: case 0x8002: case 0x8003: r[a & 3] = v; break;
                case 0xA000: case 0xA001: case 0xA002: case 0xA003: r[4 + (a & 3)] = v; break;
                case 0xC000: irq = false; latch_ = (uint8_t)((v ^ 0xFF) + (submapper == 1)); break;
                case 0xC001: irq = false; contador_ = 0; recarga_ = true; break;
                case 0xC002: irq_ligado_ = true; break;
                case 0xC003: irq_ligado_ = irq = false; e_.irq_on = e_.atraso = 0; break;
                case 0xE000: e_.tela = (v >> 6) & 1; break;
                default: break;
            }
            break;
        case 50:
            if ((a & 0x4120) == 0x4020) r[0] = (uint8_t)((v & 8) | (v & 1) << 2 | (v & 6) >> 1);
            else if ((a & 0x4120) == 0x4120) {
                e_.irq_on = v & 1;
                if (!e_.irq_on) irq = false, e_.cont = 0;
            }
            break;
        case 57: if (cart) r[(a >> 11) & 1] = v; break;
        case 64: case 158:
            if (!cart) break;
            switch (a & 0xE001) {
                case 0x8000: e_.sel = v; break;
                case 0x8001: r[e_.sel & 15] = v; break;
                case 0xA000: e_.tela = v & 1; break;
                case 0xC000: e_.recarga = v; break;
                case 0xC001:
                    if (e_.irq_modo && !(v & 1)) e_.modo = 1;  // falta um relógio do modo antigo
                    e_.irq_modo = v & 1;
                    if (e_.irq_modo) e_.v = 0;
                    e_.recarrega = 1;
                    break;
                case 0xE000: e_.irq_ack = 0; e_.atraso = 0; irq = false; break;
                case 0xE001: e_.irq_ack = 1; break;
                default: break;
            }
            e_.irq_on = e_.irq_modo || e_.modo || e_.atraso;
            break;
        case 65:
            if (alto == 0xB000) { r[4 + (a & 7)] = v; break; }
            switch (a) {
                case 0x8000: r[0] = v; break;
                case 0xA000: r[1] = v; break;
                case 0xC000: r[2] = v; break;
                case 0x9001: e_.tela = v >> 7; break;
                case 0x9003: e_.irq_on = v >> 7; irq = false; break;
                case 0x9004: e_.cont = e_.recarga; irq = false; break;
                case 0x9005: e_.recarga = (uint16_t)((e_.recarga & 0xFF) | v << 8); break;
                case 0x9006: e_.recarga = (uint16_t)((e_.recarga & 0xFF00) | v); break;
                default: break;
            }
            break;
        case 67:
            switch (a & 0xF800) {
                case 0x8800: r[0] = v; break;
                case 0x9800: r[1] = v; break;
                case 0xA800: r[2] = v; break;
                case 0xB800: r[3] = v; break;
                case 0xC800:
                    e_.cont = e_.sel ? (uint16_t)((e_.cont & 0xFF00) | v) : (uint16_t)((e_.cont & 0xFF) | v << 8);
                    e_.sel ^= 1;
                    break;
                case 0xD800: e_.irq_on = (v >> 4) & 1; e_.sel = 0; irq = false; break;
                case 0xE800: e_.tela = v & 3; break;
                case 0xF800: r[4] = v; break;
                default: break;
            }
            break;
        case 68: if (cart) r[(a >> 12) - 8] = v; break;
        case 69:
            if (!cart) break;
            if (a >= 0xC000) { som.escrever(a, v); break; }
            if (a < 0xA000) { e_.sel = v & 15; break; }
            switch (e_.sel) {
                case 8: e_.ram = v; break;
                case 9: case 10: case 11: r[e_.sel - 9] = v & 0x3F; break;
                case 12: e_.tela = v & 3; break;
                case 13: e_.irq_ack = v & 1; e_.irq_on = v >> 7; irq = false; break;
                case 14: e_.cont = (uint16_t)((e_.cont & 0xFF00) | v); break;
                case 15: e_.cont = (uint16_t)((e_.cont & 0xFF) | v << 8); break;
                default: r[4 + e_.sel] = v; break;
            }
            break;
        case 70: case 152:
            if (!cart) break;
            e_.v = v;
            if (v & 0x80) e_.modo = 1;
            break;
        case 71:
            if (!cart) break;
            if (a == 0x9000) e_.modo = 1;  // BF9097 (Fire Hawk): o espelho em $8000–$BFFF
            if (a >= 0xC000 || !e_.modo) r[0] = v;
            else e_.tela = (v >> 4) & 1, e_.sel = 1;
            break;
        case 72: case 92:
            if (!cart) break;
            if (!(e_.v & 0x80) && (v & 0x80)) r[0] = v & 15;
            if (!(e_.v & 0x40) && (v & 0x40)) r[1] = v & 15;
            e_.v = v;
            break;
        case 73:
            switch (alto) {
                case 0x8000: case 0x9000: case 0xA000: case 0xB000: {
                    const int d = (int)((alto >> 12) - 8) * 4;
                    e_.recarga = (uint16_t)((e_.recarga & ~(15 << d)) | (v & 15) << d);
                    break;
                }
                case 0xC000:
                    e_.irq_on = (v >> 1) & 1;
                    if (e_.irq_on) e_.cont = e_.recarga;
                    e_.irq_modo = (v >> 2) & 1;
                    e_.irq_ack = v & 1;
                    irq = false;
                    break;
                case 0xD000: irq = false; e_.irq_on = e_.irq_ack; break;
                case 0xF000: r[0] = v & 7; break;
                default: break;
            }
            break;
        case 75: case 151: if (cart) r[(a >> 12) - 8] = v; break;
        case 80: case 207:
            if (a >= 0x7F00 && a < 0x8000) { if (r[8] == 0xA3) prg_ram[a & 0x7F] = v; }
            else if (a >= 0x7EF0 && a <= 0x7EF5) r[a & 7] = v;
            else if ((a & 0xFFFE) == 0x7EF6) r[6] = v;
            else if ((a & 0xFFFE) == 0x7EF8) r[8] = v;
            else if (a >= 0x7EFA && a <= 0x7EFF) r[9 + ((a - 0x7EFA) >> 1)] = v;
            return atualizar_novo();
        case 82:
            if (a >= 0x7EF0 && a <= 0x7EFC) r[a & 15] = v;
            else if (a >= 0x6000 && a < 0x7400) {
                static const uint8_t chave[3] = {0xCA, 0x69, 0x84};
                const uint32_t q = (a - 0x6000) >> 11;
                if (r[7 + q] == chave[q]) prg_ram[a & 0x1FFF] = v;
            }
            break;
        case 85: {
            if (!cart) break;
            if ((a & 0xF010) == 0x9010) { som.escrever(a, v); break; }
            const uint32_t q = ((a >> 12) - 8) * 2 + ((a & 0x18) ? 1 : 0);
            if (q == 12) e_.modo = v, som.mudo(v & 0x40);           // $E000
            else if (q == 13) e_.recarga = v;                       // $E008 ou $E010
            else if (q == 14) vrc_irq(v);                           // $F000
            else if (q == 15) e_.irq_on = e_.irq_ack, irq = false;
            else r[q] = v;                                          // 0 a 2: PRG; 4 a 11: CHR
            break;
        }
        case 86: if (alto == 0x6000) e_.v = v; break;
        case 87: case 101: case 140: case 184: if (a >= 0x6000 && !cart) e_.v = v; break;
        case 104:
            if (a >= 0xC000) r[0] = (uint8_t)((r[0] & 0xF0) | (v & 15));
            else if (cart && a < 0xA000 && (v & 8)) r[0] = (uint8_t)((r[0] & 15) | ((v << 4) & 0x70)), r[1] = (v << 4) & 0x70;
            break;
        case 105:
            if (!cart) break;
            if (v & 0x80) { shift_ = cont_ = 0; controle_ |= 0x0C; break; }
            shift_ |= (uint8_t)((v & 1) << cont_);
            if (++cont_ < 5) break;
            (a < 0xA000 ? controle_ : a < 0xC000 ? chr0_ : a < 0xE000 ? chr1_ : prg_reg_) = shift_;
            shift_ = cont_ = 0;
            if (e_.sel == 0 && !(chr0_ & 0x10)) e_.sel = 1;
            else if (e_.sel == 1 && (chr0_ & 0x10)) e_.sel = 2;
            e_.irq_on = !(chr0_ & 0x10);
            if (!e_.irq_on) e_.longo = 0, irq = false;
            break;
        case 112:
            if (!cart) break;
            switch (a & 0xE001) {
                case 0x8000: e_.sel = v & 7; break;
                case 0xA000: r[e_.sel] = v; break;
                case 0xC000: r[8] = v; break;
                case 0xE000: e_.tela = v & 1; break;
                default: break;
            }
            break;
        case 79: case 113: case 146: if ((a & 0xE100) == 0x4100) e_.v = v; break;
        case 133: if ((a & 0xE100) == 0x4100) e_.v = v; break;
        case 143: break;
        case 144: if (cart) e_.v = v | (prg_jan[1 + ((a >> 13) & 3)][a & 0x1FFF] & 1); break;
        case 145: if (!cart && (a & 0x4100) == 0x4100) e_.v = v; break;
        case 150: case 243:
            if (cart) break;
            if ((a & 0xC101) == 0x4100) e_.sel = v & 7;
            else if ((a & 0xC101) == 0x4101) r[e_.sel] = v & 7;
            break;
        case 156:
            if (a >= 0xC000 && a < 0xC010) r[(a & 3) | (a & 8) >> 1 | (a & 4) << 1] = v;
            else if (a == 0xC010) r[16] = v;
            else if (a == 0xC014) e_.tela = v & 1;
            break;
        case 162: if (a >= 0x5000 && a < 0x6000) r[(a >> 8) & 3] = v; break;
        case 163:
            if (a < 0x5000 || a >= 0x6000) break;
            if (a == 0x5101) {
                if (r[4] && !v) e_.trava[0] ^= 1;
                r[4] = v;
            } else {
                r[(a >> 8) & 3] = v;
                if ((a & 0x7300) == 0x5000 || (a & 0x7300) == 0x5200) e_.modo = 0;
                else if ((a & 0x7300) == 0x5100 && v == 6) e_.modo = 1;
                if ((a & 0x7300) == 0x5000 && !(v & 0x80) && e_.linha < 128) e_.sel = 2;  // CHR em linha reta
            }
            break;
        case 164:
            if ((a & 0x7300) == 0x5000) r[0] = (uint8_t)((r[0] & 0xF0) | (v & 15));
            else if ((a & 0x7300) == 0x5100) r[0] = (uint8_t)((r[0] & 15) | (v & 15) << 4);
            break;
        case 178: if (a >= 0x4800 && a < 0x5000) r[a & 3] = v; break;
        case 179:
            if (cart) e_.tela = v & 1;
            else if (a >= 0x5000 && a < 0x6000) r[0] = v >> 1;
            break;
        case 193: if (a >= 0x6000 && !cart) r[a & 3] = v; break;
        case 212: case 221:
            if (!cart) break;
            if (m == 221 && a >= 0xC000) r[0] = a & 7;
            else e_.end = (uint16_t)a;
            break;
        case 226: case 233: if (cart) r[a & 1] = v; break;
        case 232: if (cart) r[a >= 0xC000] = v; break;
        case 234: {
            uint8_t t;
            if (cart) ler(a, 0, t);  // conflito de barramento: vale o que está na ROM
            break;
        }
        case 240: if (!cart) e_.v = v; break;
        case 246:
            if (a >= 0x6000 && a < 0x6800) r[a & 7] = v;
            else if (a >= 0x6800 && !cart) prg_ram[a & 0x1FFF] = v;
            break;
        default:  // um registrador só, no endereço, no valor ou nos dois
            if (cart) e_.end = (uint16_t)a, e_.v = v;
            break;
    }
    atualizar_novo();
}

// ------------------------------------------------------------------ leitura fora do mapa direto
bool Cartucho::ler(uint32_t a, uint8_t aberto, uint8_t& v) {
    if (!novo_) return false;
    const int m = mapper;
    uint8_t* r = e_.r;
    if (e_txc(m)) {
        if (a >= 0x6000 || (a & 0x103) != 0x100) return false;
        const uint8_t masc = txc_jv001(m) ? 0x0F : 0x07;
        const uint8_t t = (uint8_t)((r[0] & masc) | ((r[1] ^ (r[5] ? 0xFF : 0)) & ~masc));
        r[6] = !r[5] || (t & 0x10);
        if (m == 36) v = (uint8_t)((aberto & 0xCF) | ((t << 4) & 0x30));
        else if (m == 132) v = (uint8_t)((aberto & 0xF0) | (t & 15));
        else if (m == 136) v = (uint8_t)((aberto & 0xC0) | (t & 0x3F));
        else if (m == 147) v = (uint8_t)((t & 0x3F) << 2 | t >> 6);
        else v = (uint8_t)((aberto & 0xC0) | inverter6(t));
        atualizar_novo();
        return true;
    }
    if (e_fcg(m)) {
        if (a < 0x6000 || a >= 0x8000 || m == 153) return false;
        v = (uint8_t)((aberto & 0xE7) | e_.e_saida << 4);
        return true;
    }
    switch (m) {
        case 5:
            if (a >= 0x5C00 && a < 0x6000) {
                if (e_.r[9] < 2) return false;
                v = chr2[a & 0x3FF];
                return true;
            }
            if (a == 0x5204) {
                v = (uint8_t)((e_.em_quadro ? 0x40 : 0) | (e_.pendente ? 0x80 : 0));
                e_.pendente = 0;
                irq = false;
            } else if (a == 0x5205) v = (uint8_t)(r[19] * r[20]);
            else if (a == 0x5206) v = (uint8_t)((r[19] * r[20]) >> 8);
            else if (a == 0x5015 || a == 0x5010) v = som.ler(a);
            else return false;
            return true;
        case 19:
            if ((a & 0xF800) == 0x4800) v = som.ler(a);
            else if ((a & 0xF800) == 0x5000) v = (uint8_t)e_.cont;
            else if ((a & 0xF800) == 0x5800) v = (uint8_t)(e_.cont >> 8);
            else return false;
            return true;
        case 80: case 207:
            if (a < 0x7F00 || a >= 0x8000 || r[8] != 0xA3) return false;
            v = prg_ram[a & 0x7F];
            return true;
        case 82: {
            static const uint8_t chave[3] = {0xCA, 0x69, 0x84};
            if (a < 0x6000 || a >= 0x7400 || r[7 + ((a - 0x6000) >> 11)] != chave[(a - 0x6000) >> 11]) return false;
            v = prg_ram[a & 0x1FFF];
            return true;
        }
        case 115: if (a < 0x5000 || a >= 0x6000) return false; v = r[2]; return true;
        case 143: if (a >= 0x6000 || a < 0x4100) return false; v = (uint8_t)((~a & 0x3F) | 0x40); return true;
        case 150: case 243:
            if ((a & 0xC101) != 0x4101) return false;
            v = (uint8_t)((aberto & 0xF8) | (r[e_.sel] & 7));
            return true;
        case 163:
            if (a < 0x5000 || a >= 0x6000) return false;
            if ((a & 0x7700) == 0x5100) v = (uint8_t)(r[3] | r[1] | r[0] | (r[2] ^ 0xFF));
            else if ((a & 0x7700) == 0x5500) v = e_.trava[0] ? (uint8_t)(r[3] | r[0]) : 0;
            else v = 4;
            return true;
        case 212:
            if (a < 0x6000 || a >= 0x8000) return false;
            v = (uint8_t)(prg_ram[a & 0x1FFF] | ((a & 0xE010) == 0x6000 ? 0x80 : 0));
            return true;
        case 234:
            if (a < 0xFF00) return false;
            v = prg_jan[4][a & 0x1FFF];
            if (a >= 0xFF80 && a <= 0xFF9F) { if (!(r[0] & 0x3F)) r[0] = v, atualizar_novo(); }
            else if (a >= 0xFFE8 && a <= 0xFFF8) r[1] = v & 0x71, atualizar_novo();
            return true;
        case 238: if (a >= 0x8000) return false; v = r[0]; return true;
        default: return false;
    }
}

// ------------------------------------------------------------------ janelas a partir dos registradores
uint32_t Cartucho::prg_mmc3(int jan, uint32_t p) {
    const uint8_t* r = e_.r;
    switch (mapper) {
        case 37:
            if (r[0] < 3) return p & 7;
            if (r[0] == 3) return (p & 7) | 8;
            if (r[0] == 7) return (p & 7) | 0x20;
            return (p & 15) | 0x10;
        case 44: return (p & (r[0] <= 5 ? 0x0F : 0x1F)) | r[0] * 0x10u;
        case 45: return (p & (0x3F ^ (r[3] & 0x3F))) | r[1];
        case 47: return (p & 15) | r[0] * 0x10u;
        case 49: return (r[0] & 1) ? ((p & 15) | (r[0] >> 6) * 0x10u) : ((r[0] >> 4) & 3) * 4u + (uint32_t)jan;
        case 52: return (r[0] & 8) ? ((p & 15) | (r[0] & 7) << 4) : ((p & 31) | (r[0] & 6) << 4);
        case 134: return (p & 0x1F) | (r[0] & 2) << 4;
        case 205: return (p & (r[0] <= 1 ? 0x1F : 0x0F)) | r[0] * 0x10u;
        case 224: return (p & 0x3F) | r[0] * 0x40u;
        case 245: return prg.size() >= 0x80000 || p < 0x8000 ? ((p & 0x3F) | ((r_[0] & 2) ? 0x40 : 0)) : p;
        case 249:
            if (!(r[0] & 2)) return p;
            if (p < 0x20) return (p & 1) | (p >> 3 & 2) | (p >> 1 & 4) | (p << 2 & 0x18);
            p -= 0x20;
            return (p & 3) | (p >> 1 & 4) | (p >> 4 & 8) | (p >> 2 & 0x10) | (p << 3 & 0x20) | (p << 2 & 0xC0);
        default: return p;
    }
}

void Cartucho::chr_mmc3(int jan, uint32_t p) {
    const uint8_t* r = e_.r;
    auto mista = [&](uint32_t ini, uint32_t fim) {
        if (p >= ini && p <= fim) c1_ram(jan, (int)(p - ini));
        else c1(jan, (int)p);
    };
    switch (mapper) {
        case 12: p |= (r[0] & (jan < 4 ? 1 : 0x10)) ? 0x100 : 0; break;
        case 37: p |= r[0] >= 4 ? 0x80 : 0; break;
        case 44: p = (p & (r[0] <= 5 ? 0x7F : 0xFF)) | r[0] * 0x80u; break;
        case 45: if (!chr_e_ram) p = (p & (0xFFu >> (15 - (r[2] & 15)))) | r[0] | (r[2] & 0xF0) << 4; break;
        case 47: p = (p & 0x7F) | r[0] * 0x80u; break;
        case 49: p = (p & 0x7F) | (r[0] >> 6) * 0x80u; break;
        case 52: p = (r[0] & 0x40) ? ((p & 0x7F) | ((r[0] & 4) | (r[0] >> 4 & 3)) << 7) : ((p & 0xFF) | ((r[0] & 4) | (r[0] >> 4 & 2)) << 7); break;
        case 74: return mista(8, 9);
        case 115: p |= (r[1] & 1) << 8; break;
        case 119: return mista(0x40, 0x7F);
        case 134: p = (p & 0xFF) | (r[0] & 0x20) << 3; break;
        case 191: return mista(0x80, 0xFF);
        case 192: return mista(8, 11);
        case 194: return mista(0, 1);
        case 195: return mista(0, 3);
        case 205: if (r[0] >= 2) p = (p & 0x7F) | 0x100; if (r[0] & 1) p |= 0x80; break;
        case 249: if (r[0] & 2) p = (p & 3) | (p >> 1 & 4) | (p >> 4 & 8) | (p >> 2 & 0x10) | (p << 3 & 0x20) | (p << 2 & 0xC0); break;
        default: break;
    }
    c1(jan, (int)p);
}

void Cartucho::atualizar_mmc3() {
    const int m = mapper;
    const uint8_t* r = e_.r;
    // O fim da ROM conta do último banco; os multicarts cortam pela máscara deles.
    uint32_t p[4] = {r_[6], r_[7], 0xFFFE, 0xFFFF};
    if (seletor_ & 0x40) std::swap(p[0], p[2]);
    for (int i = 0; i < 4; i++) p8(i, (int16_t)(uint16_t)prg_mmc3(i, p[i]));
    const uint32_t c[8] = {(uint32_t)(r_[0] & 0xFE), (uint32_t)(r_[0] | 1), (uint32_t)(r_[1] & 0xFE), (uint32_t)(r_[1] | 1),
                           r_[2], r_[3], r_[4], r_[5]};
    const int troca = (seletor_ & 0x80) ? 4 : 0;
    for (int i = 0; i < 8; i++) chr_mmc3(i ^ troca, c[i]);
    if (espelho_cabecalho_ == Espelho::Quatro) espelhar(Espelho::Quatro);
    else espelhar((espelho_reg_ & 1) != 0);
    // Os que têm registrador em $6000–$7FFF recebem a escrita por escrever().
    const bool reg6 = um_de(m, {37, 47, 49, 52, 114, 115, 134, 189, 196, 205, 238}) || (m == 45 && !(r[3] & 0x40));
    sram(m != 238, !reg6 || (m == 52 && (r[0] & 0x80)));
    switch (m) {
        case 114: case 115:
            if (!(r[0] & 0x80)) break;
            if (m == 115 && (r[0] & 0x20)) p32((r[0] & 15) >> 1);
            else p16(0, r[0] & 15), p16(1, r[0] & 15);
            break;
        case 118: {
            const int a = seletor_ & 0x80 ? 2 : 0;
            if (a) telas(r_[2] >> 7, r_[3] >> 7, r_[4] >> 7, r_[5] >> 7);
            else telas(r_[0] >> 7, r_[0] >> 7, r_[1] >> 7, r_[1] >> 7);
            break;
        }
        case 165:
            for (int i = 0; i < 2; i++) {
                const int n = r_[i == 0 ? (e_.trava[0] ? 1 : 0) : (e_.trava[1] ? 4 : 2)];
                if (n) c4(i, n >> 2);
                else for (int k = 0; k < 4; k++) c1_ram(i * 4 + k, k);
            }
            break;
        case 189: p32((r[0] | r[0] >> 4) & 7); break;
        case 196: if (r[0]) p32(r[1]); break;
        case 197: {
            const int a = troca ? r_[2] : r_[0], b = troca ? r_[0] : r_[2], d = troca ? r_[0] : r_[3];
            for (int i = 0; i < 4; i++) c1(i, a * 2 + i);
            for (int i = 0; i < 2; i++) c1(4 + i, b * 2 + i), c1(6 + i, d * 2 + i);
            break;
        }
        case 245: if (chr_e_ram) c4(0, troca ? 1 : 0), c4(1, troca ? 0 : 1); break;
        default: break;
    }
}

void Cartucho::atualizar_mmc5() {
    const uint8_t* r = e_.r;
    const bool escreve = r[7] == 2 && r[8] == 1;
    auto janela = [&](int jan, uint8_t v) {
        if (v & 0x80) {
            p8(jan, v & 0x7F);
        } else {
            prg_jan[jan + 1] = prg_ram.data() + (size_t)volta(v & 7, bancos(prg_ram, 0x2000)) * 0x2000;
            prg_esc[jan + 1] = escreve;
        }
    };
    sram(true, escreve, r[0] & 7);
    const uint8_t fim = r[4] | 0x80;
    switch (r[5]) {
        case 0: for (int i = 0; i < 4; i++) p8(i, (r[4] & 0x7C) + i); break;
        case 1:
            for (int i = 0; i < 2; i++) janela(i, (uint8_t)((r[2] & 0xFE) + i)), p8(2 + i, (r[4] & 0x7E) + i);
            break;
        case 2:
            for (int i = 0; i < 2; i++) janela(i, (uint8_t)((r[2] & 0xFE) + i));
            janela(2, r[3]);
            janela(3, fim);
            break;
        default: janela(0, r[1]); janela(1, r[2]); janela(2, r[3]); janela(3, fim); break;
    }
    // CHR: o conjunto A (sprites; e tudo com sprites de 8×8) e o B (fundo com sprites de 8×16).
    const int tam = 8 >> r[6];
    for (int i = 0; i < 8; i++) c1(i, e_.chr5[(i / tam) * tam + tam - 1] * tam + i % tam);
    const int n = bancos(chr, 0x400);
    for (int i = 0; i < 8; i++) {
        const int reg = tam == 8 ? 11 : 8 + ((i & 3) / tam) * tam + tam - 1;
        chr_fundo_[i] = chr.data() + (size_t)volta(e_.chr5[reg] * tam + i % tam, n) * 0x400;
    }
    const uint8_t cor = r[12] * 0x55;
    std::fill(tela_cheia_.begin(), tela_cheia_.begin() + 960, r[11]);
    std::fill(tela_cheia_.begin() + 960, tela_cheia_.end(), cor);
    for (int i = 0; i < 4; i++) {
        const int t = (r[10] >> (i * 2)) & 3;
        tela_esc[i] = t < 2 || (t == 2 && r[9] <= 1);
        tela_jan[i] = t < 2 ? vram.data() + t * 0x400 : t == 3 ? tela_cheia_.data() : r[9] <= 1 ? chr2.data() : tela_vazia_.data();
    }
}

void Cartucho::atualizar_novo() {
    const int m = mapper, v = e_.v;
    const uint32_t a = e_.end;
    const uint8_t* r = e_.r;
    auto p16x2 = [&](int n, bool so16) { p16(0, so16 ? n : n & ~1); p16(1, so16 ? n : n | 1); };
    auto tela_chr = [&](int i, int n) {
        tela_jan[i] = chr.data() + (size_t)volta(n, bancos(chr, 0x400)) * 0x400;
        tela_esc[i] = chr_e_ram;
    };
    if (mmc3_) return atualizar_mmc3();
    if (m == 5) return atualizar_mmc5();
    // De fábrica: 32 KB de PRG, 8 KB de CHR, a RAM em $6000 e o espelho do cabeçalho.
    sram(true, true);
    p32(0);
    c8(0);
    espelhar(espelho_cabecalho_);
    if (e_namco108(m)) {
        p8(0, r_[6]), p8(1, r_[7]), p8(2, -2), p8(3, -1);
        if (m == 76) {
            for (int i = 0; i < 4; i++) c2(i, r_[2 + i]);
        } else {
            const int alto = m == 88 || m == 154 ? 0x40 : 0;
            for (int i = 0; i < 2; i++) c1(i * 2, r_[i] & 0x3E), c1(i * 2 + 1, (r_[i] & 0x3F) | 1);
            for (int i = 0; i < 4; i++) c1(4 + i, r_[2 + i] | alto);
        }
        if (m == 95) telas(r_[0] >> 5 & 1, r_[0] >> 5 & 1, r_[1] >> 5 & 1, r_[1] >> 5 & 1);
        if (m == 154) espelhar(e_.tela ? Espelho::Tela1 : Espelho::Tela0);
        return;
    }
    if (e_vrc24(m)) {
        p8(e_.modo ? 2 : 0, r[0]);
        p8(1, r[1]);
        p8(e_.modo ? 0 : 2, -2);
        p8(3, -1);
        for (int i = 0; i < 8; i++) c1(i, (r[8 + i] | r[16 + i] << 4) >> (m == 22));
        return espelhar4(e_.tela);
    }
    if (e_fcg(m)) {
        int fora = 0;
        const bool grande = m == 153 || prg.size() >= 0x80000;
        if (grande) for (int i = 0; i < 8; i++) fora |= (r[i] & 1) << 4;
        p16(0, r[8] | fora);
        p16(1, 15 | fora);
        if (!grande && !chr_e_ram) for (int i = 0; i < 8; i++) c1(i, r[i]);
        const bool sem = m != 153 && !(m == 16 && submapper == 4);
        if (m == 153) sram(e_.ram, true);
        else if (sem || m == 16) sram(false, false);
        return espelhar4(e_.tela);
    }
    if (e_txc(m)) {
        const int s = r[3];
        switch (m) {
            case 36: p32(s & 3); c8(r[7]); break;
            case 132: p32(s >> 2 & 1); c8(s & 3); break;
            case 136: c8(s); break;
            case 147: p32((s & 0x20) >> 4 | (s & 1)); c8((s & 0x1E) >> 1); break;
            case 172: c8(s); espelhar(!r[5]); break;
            default:
                if (chr.size() > 0x2000) c8((s & 1) | (r[6] ? 2 : 0) | (s & 2) << 1);
                else if (!r[6]) sem_chr();
                break;
        }
        return;
    }
    switch (m) {
        case 9:
            p8(0, r[0] & 15), p8(1, -3), p8(2, -2), p8(3, -1);
            c4(0, r[1 + e_.trava[0]] & 0x1F), c4(1, r[3 + e_.trava[1]] & 0x1F);
            espelhar((r[5] & 1) != 0);
            break;
        case 10:
            p16(0, r[0] & 15), p16(1, -1);
            c4(0, r[1 + e_.trava[0]] & 0x1F), c4(1, r[3 + e_.trava[1]] & 0x1F);
            espelhar((r[5] & 1) != 0);
            break;
        case 11: case 144: p32(v & 15), c8(v >> 4); break;
        case 13: c4(0, 0), c4(1, v & 3), espelhar(Espelho::Vertical); break;
        case 15: {
            const int sub = v >> 7, modo = a & 3;
            int b = (v & 0x7F) << 1;
            espelhar((v & 0x40) != 0);
            if (modo == 0) {
                for (int i = 0; i < 4; i++) p8(i, (b + i) ^ sub);
            } else if (modo == 2) {
                for (int i = 0; i < 4; i++) p8(i, b | sub);
            } else {
                b |= sub;
                p8(0, b), p8(1, b + 1);
                b = (modo == 3 ? b : (b | 0x0E)) | sub;
                p8(2, b), p8(3, b + 1);
            }
            if (modo == 0 || modo == 3) for (bool& e : chr_esc) e = false;
            break;
        }
        case 18:
            for (int i = 0; i < 3; i++) p8(i, r[i]);
            p8(3, -1);
            for (int i = 0; i < 8; i++) c1(i, r[4 + i]);
            espelhar4(e_.tela < 2 ? e_.tela ^ 1 : e_.tela);
            break;
        case 19:
            for (int i = 0; i < 12; i++) {
                const bool interna = i < 4 ? !(r[13] & 0x40) : i < 8 ? !(r[13] & 0x80) : true;
                if (r[i] >= 0xE0 && interna) {
                    uint8_t* p = vram.data() + (r[i] & 1) * 0x400;
                    if (i < 8) chr_jan[i] = p, chr_esc[i] = true;
                    else tela_jan[i - 8] = p, tela_esc[i - 8] = true;
                } else if (i < 8) {
                    c1(i, r[i]);
                } else {
                    tela_chr(i - 8, r[i]);
                }
            }
            for (int i = 0; i < 3; i++) p8(i, r[12 + i] & 0x3F);
            p8(3, -1);
            sram(true, true);
            protegida = (e_.ram & 0xF0) == 0x40 ? e_.ram & 15 : 15;
            break;
        case 210:
            for (int i = 0; i < 8; i++) c1(i, r[i]);
            for (int i = 0; i < 3; i++) p8(i, r[12 + i] & 0x3F);
            p8(3, -1);
            if (e_.modo == 2) {
                static const Espelho t[4] = {Espelho::Tela0, Espelho::Vertical, Espelho::Horizontal, Espelho::Tela1};
                espelhar(t[r[12] >> 6]);
            } else if (e_.modo == 1) {
                sram(true, e_.ram & 1);
            }
            break;
        case 24: case 26: {
            p16(0, r[8]), p8(2, r[9]), p8(3, -1);
            const int b = e_.modo, um = (b & 0x20) ? 1 : 0;
            auto par = [&](int i, int n) { c1(i, um ? n & ~1 : n), c1(i + 1, um ? n | 1 : n); };
            if ((b & 3) == 0) for (int i = 0; i < 8; i++) c1(i, r[i]);
            else if ((b & 3) == 1) for (int i = 0; i < 4; i++) par(i * 2, r[i]);
            else {
                for (int i = 0; i < 4; i++) c1(i, r[i]);
                par(4, r[4]), par(6, r[5]);
            }
            // Telas: que registrador vale em cada uma e, com o bit 5, quem dá o bit baixo (A10).
            int n[4];
            const int k = b & 0x2F;
            if (k == 0x20 || k == 0x27) n[0] = r[6] & 0xFE, n[1] = n[0] | 1, n[2] = r[7] & 0xFE, n[3] = n[2] | 1;
            else if (k == 0x23 || k == 0x24) n[0] = r[6] & 0xFE, n[1] = r[7] & 0xFE, n[2] = n[0] | 1, n[3] = n[1] | 1;
            else if (k == 0x28 || k == 0x2F) n[0] = n[1] = r[6] & 0xFE, n[2] = n[3] = r[7] & 0xFE;
            else if (k == 0x2B || k == 0x2C) n[0] = n[2] = r[6] | 1, n[1] = n[3] = r[7] | 1;
            else if (um_de(b & 7, {0, 6, 7})) n[0] = n[1] = r[6], n[2] = n[3] = r[7];
            else if (um_de(b & 7, {1, 5})) for (int i = 0; i < 4; i++) n[i] = r[4 + i];
            else n[0] = n[2] = r[6], n[1] = n[3] = r[7];
            if (b & 0x10) for (int i = 0; i < 4; i++) tela_chr(i, n[i]);
            else telas(n[0] & 1, n[1] & 1, n[2] & 1, n[3] & 1);
            sram(b & 0x80, true);
            break;
        }
        case 28: {
            static const int fora[4] = {0x1FE, 0x1FC, 0x1F8, 0x1F0}, dentro[4] = {1, 3, 7, 15};
            const int t = r[2] >> 4 & 3, f = r[3] << 1, s = r[1] & 15, alta = r[2] >> 2 & 1;
            espelhar4((r[2] & 2) ? (r[2] & 1) : 2 + e_.tela);
            c8(r[0] & 3);
            if (r[2] & 8) {
                p16(alta ? 0 : 1, (f & fora[t]) | (s & dentro[t]));
                p16(alta, (f & 0x1FE) | alta);
            } else {
                p16(0, (f & fora[t]) | ((s << 1) & dentro[t]));
                p16(1, (f & fora[t]) | ((s << 1 | 1) & dentro[t]));
            }
            break;
        }
        case 29: p16(0, v >> 2 & 7), p16(1, -1), c8(v & 3); break;
        case 30:
            p16(0, v & 0x1F), p16(1, -1), c8(v >> 5 & 3);
            if (submapper == 3) espelhar(!(v & 0x80));
            else if (uma_tela_) espelhar(v & 0x80 ? Espelho::Tela1 : Espelho::Tela0);
            break;
        case 32:
            p8(e_.modo ? 2 : 0, r[0]), p8(1, r[1]), p8(e_.modo ? 0 : 2, -2), p8(3, -1);
            for (int i = 0; i < 8; i++) c1(i, r[4 + i]);
            if (submapper == 1) espelhar(Espelho::Tela0);
            else espelhar(e_.tela != 0);
            break;
        case 33: case 48:
            p8(0, r[0] & 0x3F), p8(1, r[1] & 0x3F), p8(2, -2), p8(3, -1);
            c2(0, r[2]), c2(1, r[3]);
            for (int i = 0; i < 4; i++) c1(4 + i, r[4 + i]);
            espelhar(m == 48 ? e_.tela != 0 : (r[0] & 0x40) != 0);
            break;
        case 34:
            p32(chr_e_ram || submapper == 2 ? r[0] : r[0] & 1);
            if (!chr_e_ram) c4(0, r[1] & 15), c4(1, r[2] & 15);
            sram(true, false);
            break;
        case 38: p32(v & 3), c8(v >> 2 & 3), sram(true, false); break;
        case 39: case 241: p32(v); break;
        case 40:
            p8(0, 4), p8(1, 5), p8(2, r[0]), p8(3, 7);
            prg_jan[0] = prg.data() + (size_t)volta(6, bancos(prg, 0x2000)) * 0x2000, prg_esc[0] = false;
            break;
        case 41: p32(r[0] & 7), c8((r[0] >> 1 & 12) | r[1]), espelhar((r[0] & 0x20) != 0), sram(true, false); break;
        case 42:
            for (int i = 0; i < 4; i++) p8(i, i - 4);
            prg_jan[0] = prg.data() + (size_t)volta(r[0], bancos(prg, 0x2000)) * 0x2000, prg_esc[0] = false;
            if (!chr_e_ram) c8(r[1] & 15);
            espelhar(e_.tela != 0);
            break;
        case 46: p32((r[0] & 15) << 1 | (r[1] & 1)), c8((r[0] & 0xF0) >> 1 | (r[1] & 0x70) >> 4), sram(false, false); break;
        case 50:
            p8(0, 8), p8(1, 9), p8(2, r[0]), p8(3, 11);
            prg_jan[0] = prg.data() + (size_t)volta(15, bancos(prg, 0x2000)) * 0x2000, prg_esc[0] = false;
            break;
        case 54: case 201: p32(a & 3), c8(a & 7); break;
        case 57:
            espelhar((r[1] & 8) != 0);
            c8((r[0] & 0x40) >> 3 | ((r[0] | r[1]) & 7));
            p16x2(r[1] >> 5 & 7, !(r[1] & 0x10));
            break;
        case 58: case 213:
            if (m == 213) { c8(a >> 3 & 7), p32(a >> 1 & 3); break; }
            p16x2(a & 7, a & 0x40), c8(a >> 3 & 7), espelhar((a & 0x80) != 0);
            break;
        case 60: p16(0, e_.modo), p16(1, e_.modo), c8(e_.modo); break;
        case 61: p16x2((a & 15) << 1 | (a >> 5 & 1), a & 0x10), espelhar((a & 0x80) != 0); break;
        case 62: p16x2((a & 0x3F00) >> 8 | (a & 0x40), a & 0x20), c8((a & 0x1F) << 2 | (v & 3)), espelhar((a & 0x80) != 0); break;
        case 64: case 158: {
            const bool modo = e_.sel & 0x40;
            p8(0, modo ? r[15] : r[6]), p8(1, modo ? r[6] : r[7]), p8(2, modo ? r[7] : r[15]), p8(3, -1);
            const int t = e_.sel & 0x80 ? 4 : 0;
            c1(0 ^ t, r[0]), c1(2 ^ t, r[1]);
            for (int i = 0; i < 4; i++) c1((4 + i) ^ t, r[2 + i]);
            if (e_.sel & 0x20) c1(1 ^ t, r[8]), c1(3 ^ t, r[9]);
            else c1(1 ^ t, r[0] + 1), c1(3 ^ t, r[1] + 1);
            if (m == 64) espelhar(e_.tela != 0);
            else if (t) telas(r[2] >> 7, r[3] >> 7, r[4] >> 7, r[5] >> 7);
            else telas(r[0] >> 7, r[0] >> 7, r[1] >> 7, r[1] >> 7);
            break;
        }
        case 65:
            p8(0, r[0]), p8(1, r[1]), p8(2, r[2] == 0xFE ? -2 : r[2]), p8(3, -1);
            for (int i = 0; i < 8; i++) c1(i, r[4 + i]);
            espelhar(e_.tela != 0);
            break;
        case 66: p32(v >> 4 & 3), c8(v & 3); break;
        case 67:
            for (int i = 0; i < 4; i++) c2(i, r[i]);
            p16(0, r[4]), p16(1, -1), espelhar4(e_.tela);
            break;
        case 68: {
            for (int i = 0; i < 4; i++) c2(i, r[i]);
            const int n16 = bancos(prg, 0x4000);
            const bool externa = !(r[7] & 8) && n16 > 8;  // o cartucho extra do Nantettatte!! Baseball
            p16(0, externa ? 8 + (r[7] & 7) % (n16 - 8) : r[7] & 7);
            p16(1, n16 > 8 ? 7 : -1);
            espelhar4(r[6]);
            if (r[6] & 0x10) {
                static const uint8_t t[4][4] = {{0, 1, 0, 1}, {0, 0, 1, 1}, {0, 0, 0, 0}, {1, 1, 1, 1}};
                for (int i = 0; i < 4; i++) tela_chr(i, r[4 + t[r[6] & 3][i]] | 0x80);
            }
            sram(r[7] & 0x10, true);
            break;
        }
        case 69:
            for (int i = 0; i < 3; i++) p8(i, r[i]);
            p8(3, -1);
            for (int i = 0; i < 8; i++) c1(i, r[4 + i]);
            espelhar4(e_.tela);
            if (e_.ram & 0x40) sram(e_.ram & 0x80, true, e_.ram & 0x3F);
            else prg_jan[0] = prg.data() + (size_t)volta(e_.ram & 0x3F, bancos(prg, 0x2000)) * 0x2000, prg_esc[0] = false;
            break;
        case 70: case 152:
            p16(0, v >> 4 & 7), p16(1, -1), c8(v & 15);
            if (m == 152 || e_.modo) espelhar(v & 0x80 ? Espelho::Tela1 : Espelho::Tela0);
            break;
        case 71:
            p16(0, r[0]), p16(1, -1);
            if (e_.sel) espelhar(e_.tela ? Espelho::Tela0 : Espelho::Tela1);
            break;
        case 72: p16(0, r[0] & 7), p16(1, -1), c8(r[1]); break;
        case 92: p16(0, 0), p16(1, e_.v || r[0] ? r[0] : -1), c8(r[1]); break;
        case 73: p16(0, r[0]), p16(1, -1); break;
        case 75: case 151:
            p8(0, r[0]), p8(1, r[2]), p8(2, r[4]), p8(3, -1);
            c4(0, (r[6] & 15) | (r[1] & 2) << 3), c4(1, (r[7] & 15) | (r[1] & 4) << 2);
            if (espelho_cabecalho_ != Espelho::Quatro) espelhar((r[1] & 1) != 0);
            break;
        case 77:
            p32(v & 15), c2(0, v >> 4), espelhar(Espelho::Quatro);
            for (int i = 0; i < 6; i++) c1_ram(2 + i, i);
            break;
        case 78:
            p16(0, v & 7), p16(1, -1), c8(v >> 4);
            // Holy Diver (submapper 3; no iNES antigo, o bit de 4 telas) troca o espelho; o outro jogo, a tela.
            if (submapper == 3 || (submapper == 0 && espelho_cabecalho_ == Espelho::Quatro)) espelhar(!(v & 8));
            else espelhar(v & 8 ? Espelho::Tela1 : Espelho::Tela0);
            break;
        case 79: case 146: p32(v >> 3 & 1), c8(v & 7); break;
        case 113: p32(v >> 3 & 7), c8((v & 7) | (v >> 3 & 8)), espelhar(!(v & 0x80)); break;
        case 80: case 207:
            p8(0, r[9]), p8(1, r[10]), p8(2, r[11]), p8(3, -1);
            for (int i = 0; i < 2; i++) c1(i, r[0] + i), c1(2 + i, r[1] + i);
            for (int i = 0; i < 4; i++) c1(4 + i, r[2 + i]);
            if (m == 80) espelhar(!(r[6] & 1));
            else telas(r[0] >> 7, r[0] >> 7, r[1] >> 7, r[1] >> 7);
            sram(false, false);
            break;
        case 82: {
            for (int i = 0; i < 3; i++) p8(i, r[10 + i] >> 2);
            p8(3, -1);
            const int t = r[6] & 2 ? 4 : 0;
            for (int i = 0; i < 2; i++) c1(i ^ t, (r[0] & 0xFE) + i), c1((2 + i) ^ t, (r[1] & 0xFE) + i);
            for (int i = 0; i < 4; i++) c1((4 + i) ^ t, r[2 + i]);
            espelhar(!(r[6] & 1));
            sram(false, false);
            break;
        }
        case 85:
            for (int i = 0; i < 3; i++) p8(i, r[i] & 0x3F);
            p8(3, -1);
            for (int i = 0; i < 8; i++) c1(i, r[4 + i]);
            espelhar4(e_.modo);
            sram(e_.modo & 0x80, true);
            break;
        case 86: p32(v >> 4 & 3), c8((v & 3) | (v >> 4 & 4)), sram(true, false); break;
        case 87: c8((v & 1) << 1 | (v >> 1 & 1)), sram(true, false); break;
        case 101: c8(v), sram(true, false); break;
        case 89: p16(0, v >> 4 & 7), p16(1, -1), c8((v & 7) | (v & 0x80) >> 4), espelhar(v & 8 ? Espelho::Tela1 : Espelho::Tela0); break;
        case 93:
            p16(0, v >> 4 & 7), p16(1, -1);
            if (!(v & 1) && a) sem_chr();
            break;
        case 94: p16(0, v >> 2 & 7), p16(1, -1); break;
        case 96: p32(v & 3), c4(0, (v & 4) | e_.sel), c4(1, (v & 4) | 3); break;
        case 97: {
            static const Espelho t[4] = {Espelho::Tela0, Espelho::Horizontal, Espelho::Vertical, Espelho::Tela1};
            p16(0, -1), p16(1, a ? v & 15 : -1);
            if (a) espelhar(t[v >> 6]);
            break;
        }
        case 104: p16(0, r[0]), p16(1, r[1] | 15); break;
        case 105: {
            static const Espelho t[4] = {Espelho::Tela0, Espelho::Tela1, Espelho::Vertical, Espelho::Horizontal};
            espelhar(t[controle_ & 3]);
            if (e_.sel < 2) break;
            if (!(chr0_ & 8)) { p32(chr0_ >> 1 & 3); break; }
            const int p = (prg_reg_ & 7) | 8;
            if (!(controle_ & 8)) p32(p >> 1);
            else if (controle_ & 4) p16(0, p), p16(1, 15);
            else p16(0, 8), p16(1, p);
            break;
        }
        case 107: p32(v >> 1), c8(v); break;
        case 112:
            p8(0, r[0]), p8(1, r[1]), p8(2, -2), p8(3, -1);
            for (int i = 0; i < 2; i++) c1(i, r[2] + i), c1(2 + i, r[3] + i);
            for (int i = 0; i < 4; i++) c1(4 + i, r[4 + i] | ((r[8] >> (4 + i)) & 1) << 8);
            espelhar(e_.tela != 0);
            break;
        case 133: p32(v >> 2 & 1), c8(v & 3); break;
        case 140: p32(v >> 4 & 3), c8(v & 15), sram(true, false); break;
        case 145: c8(v >> 7), sram(true, false); break;
        case 148: p32(v >> 3 & 1), c8(v & 7); break;
        case 149: c8(v >> 7); break;
        case 150: case 243:
            c8(m == 150 ? (r[4] & 1) << 2 | (r[6] & 3) : (r[2] & 1) | (r[4] & 1) << 1 | (r[6] & 3) << 2);
            p32(r[5] & 3);
            sram(true, false);
            switch (r[7] >> 1 & 3) {
                case 0: telas(0, 0, 0, 1); break;
                case 1: espelhar(Espelho::Horizontal); break;
                case 2: espelhar(Espelho::Vertical); break;
                default: espelhar(Espelho::Tela0); break;
            }
            break;
        case 156:
            p16(0, r[16]), p16(1, -1);
            for (int i = 0; i < 8; i++) c1(i, r[i] | r[8 + i] << 8);
            espelhar4(e_.tela == 2 ? 2 : e_.tela);
            break;
        case 162: {  // Waixing FS304
            const int k = r[3] & 5;
            const int b = k == 0 ? (r[1] & 2) : k == 1 ? 0 : k == 4 ? (r[0] & 2) | (r[1] >> 1 & 1) : (r[0] & 3);
            p32((r[2] & 15) << 4 | (r[0] & 12) | b);
            break;
        }
        case 163:
            p32(e_.modo ? 3 : (r[0] & 15) | (r[2] & 15) << 4);
            if (e_.sel == 1) c4(0, 1), c4(1, 1);
            else if (e_.sel == 0) c4(0, 0), c4(1, 0);
            break;
        case 164: p32(r[0]); break;
        case 177: p32(v), espelhar((v & 0x20) != 0); break;
        case 178: {
            const int b = r[2] << 3 | (r[1] & 7);
            if (r[0] & 2) p16(0, b), p16(1, r[2] << 3 | ((r[0] & 4) ? 6 | (r[1] & 1) : 7));
            else if (r[0] & 4) p16(0, b), p16(1, b);
            else p16(0, b), p16(1, b + 1);
            sram(true, true, r[3] & 3);
            espelhar((r[0] & 1) != 0);
            break;
        }
        case 179: p32(r[0]), espelhar(e_.tela != 0); break;
        case 180: p16(0, 0), p16(1, v & 7); break;
        case 184: c4(0, v & 7), c4(1, 0x80 | (v >> 4 & 7)), sram(true, false); break;
        case 185: {
            const int s = submapper;
            const bool ligada = s >= 4 && s <= 7 ? (v & 3) == s - 4 : (v & 15) != 0 && v != 0x13;
            if (!ligada && a) sem_chr();
            break;
        }
        case 193:
            p8(0, r[3]), p8(1, -3), p8(2, -2), p8(3, -1);
            c2(0, r[0] >> 1), c2(1, (r[0] >> 1) + 1), c2(2, r[1] >> 1), c2(3, r[2] >> 1);
            sram(true, false);
            break;
        case 200: p16(0, a & 7), p16(1, a & 7), c8(a & 7), espelhar(!(a & 8)); break;
        case 202: {
            const int b = a >> 1 & 7;
            c8(b), p16(0, b), p16(1, (a & 9) == 9 ? b + 1 : b), espelhar((a & 1) != 0);
            break;
        }
        case 203: p16(0, v >> 2), p16(1, v >> 2), c8(v & 3); break;
        case 204: {
            const int b = a & 6, n = b == 6 ? b : b + (a & 1);
            p16(0, n), p16(1, b == 6 ? b + 1 : n), c8(n), espelhar((a & 0x10) != 0);
            break;
        }
        case 212:
            if (a & 0x4000) p32(a >> 1 & 3);
            else p16(0, a & 7), p16(1, a & 7);
            c8(a & 7), espelhar((a & 8) != 0), sram(false, false);
            break;
        case 218: {  // sem CHR nenhuma: a PPU lê a memória das telas
            const int bit = espelho_cabecalho_ == Espelho::Vertical ? 1 : espelho_cabecalho_ == Espelho::Horizontal ? 2 : 4;
            for (int i = 0; i < 8; i++) chr_jan[i] = vram.data() + ((i & bit) ? 0x400 : 0), chr_esc[i] = true;
            if (espelho_cabecalho_ == Espelho::Quatro) espelhar(Espelho::Tela0);
            break;
        }
        case 221: {
            const int f = (a & 0xFC) >> 2;
            if (!(a & 2)) p16(0, f | r[0]), p16(1, f | r[0]);
            else if (a & 0x100) p16(0, f | r[0]), p16(1, f | 7);
            else p16(0, f | (r[0] & 6)), p16(1, (f | (r[0] & 6)) + 1);
            espelhar((a & 1) != 0);
            break;
        }
        case 225: case 255: {
            const int alto = a >> 8 & 0x40;
            p16x2((a >> 6 & 0x3F) | alto, a & 0x1000), c8((a & 0x3F) | alto), espelhar((a & 0x2000) != 0);
            break;
        }
        case 226: case 233: {
            const int b = (r[0] & 0x1F) | (m == 226 ? (r[0] & 0x80) >> 2 : e_.modo << 5) | (r[1] & 1) << 6;
            p16x2(b, r[0] & 0x20), espelhar(!(r[0] & 0x40));
            break;
        }
        case 227: {
            const int b = (a >> 2 & 0x1F) | (a & 0x100) >> 3;
            const bool s = a & 1, l = a & 0x200;
            if (a & 0x80) p16x2(b, !s);
            else p16(0, s ? b & 0x3E : b), p16(1, l ? b | 7 : b & 0x38);
            espelhar((a & 2) != 0);
            break;
        }
        case 228: {
            const int chip = std::min<int>(a >> 11 & 3, 2);
            p16x2((a >> 6 & 0x1F) | chip << 5, a & 0x20), c8((a & 15) << 2 | (v & 3)), espelhar((a & 0x2000) != 0);
            break;
        }
        case 229: if (!(a & 0x1E)) p32(0); else p16(0, a & 0x1F), p16(1, a & 0x1F); c8(a & 0xFF), espelhar((a & 0x20) != 0); break;
        case 230:
            if (e_.modo) p16(0, v & 7), p16(1, 7), espelhar(Espelho::Vertical);
            else p16(0, (v & 0x20 ? v & 0x1F : v & 0x1E) + 8), p16(1, (v & 0x20 ? v & 0x1F : (v & 0x1E) + 1) + 8), espelhar(!(v & 0x40));
            break;
        case 231: { const int b = (a >> 5 & 1) | (a & 0x1E); p16(0, b & 0x1E), p16(1, b), espelhar((a & 0x80) != 0); break; }
        case 232: {
            const int b = (submapper == 1 ? (r[0] >> 4 & 1) | (r[0] >> 2 & 2) : r[0] >> 3 & 3) << 2;
            p16(0, b | (r[1] & 3)), p16(1, b | 3);
            break;
        }
        case 234:
            if (r[0] & 0x40) p32((r[0] & 14) | (r[1] & 1)), c8((r[0] << 2 & 0x38) | (r[1] >> 4 & 7));
            else p32(r[0] & 15), c8((r[0] << 2 & 0x3C) | (r[1] >> 4 & 3));
            espelhar((r[0] & 0x80) != 0);
            break;
        case 240: p32(v >> 4), c8(v & 15); break;
        case 242: p32(a >> 3 & 15), espelhar((a & 2) != 0); break;
        case 246:
            for (int i = 0; i < 4; i++) p8(i, r[i]), c2(i, r[4 + i]);
            sram(true, false);
            break;
        default: break;
    }
}

// ------------------------------------------------------------------ contadores por ciclo
namespace {
void relogio_rambo(EstadoMapper& e, uint8_t atraso) {
    if (e.recarrega) {
        e.cont = (uint16_t)(e.recarga + (e.recarga <= 1 ? 1 : 2));
        e.recarrega = 0;
    } else if (e.cont == 0) {
        e.cont = (uint16_t)(e.recarga + 1);
    }
    e.cont = (uint8_t)(e.cont - 1);
    if (e.cont == 0 && e.irq_ack) e.atraso = atraso;
}
}  // namespace

void Cartucho::linha_rambo() {
    if (e_.irq_modo) return;
    relogio_rambo(e_, 2);
    e_.irq_on = e_.modo || e_.atraso;
}

int Cartucho::passo(EstadoMapper& e) const {
    if (!e.irq_on) return 0;
    switch (mapper) {
        case 21: case 23: case 25: case 27: case 24: case 26: case 85:
            e.pre = (int16_t)(e.pre - 3);
            if (!e.irq_modo && e.pre > 0) return 0;
            if (!e.irq_modo) e.pre = (int16_t)(e.pre + 341);
            else if (e.pre <= 0) e.pre = (int16_t)(e.pre + 341);
            if (e.cont == 0xFF) { e.cont = e.recarga; return 1; }
            e.cont++;
            return 0;
        case 73:
            if (e.irq_modo) {
                const uint8_t b = (uint8_t)(e.cont + 1);
                e.cont = (uint16_t)((e.cont & 0xFF00) | (b ? b : (e.recarga & 0xFF)));
                return b == 0;
            }
            if (++e.cont) return 0;
            e.cont = e.recarga;
            return 1;
        case 19:
            if ((++e.cont & 0x7FFF) != 0x7FFF) return 0;
            e.irq_on = 0;
            return 1;
        case 69: return e.cont-- == 0 && e.irq_ack;
        case 16: case 153: case 157: case 159: return e.cont-- == 0;
        case 18: {
            static const uint16_t masc[4] = {0xFFFF, 0x0FFF, 0x00FF, 0x000F};
            const uint16_t k = masc[e.irq_modo], c = (uint16_t)((e.cont & k) - 1);
            e.cont = (uint16_t)((e.cont & ~k) | (c & k));
            return c == 0;
        }
        case 65: if (--e.cont) return 0; e.irq_on = 0; return 1;
        case 67: if (e.cont--) return 0; e.irq_on = 0; return 1;
        case 40: if (--e.cont) return 0; e.irq_on = 0; return 1;
        case 42:
            if (++e.cont >= 0x8000) e.cont = 0;
            return e.cont == 0x6000 ? 1 : e.cont == 0 ? 2 : 0;
        case 48: if (--e.atraso) return 0; e.irq_on = 0; return 1;
        case 50: if (++e.cont != 0x1000) return 0; e.irq_on = 0; return 1;
        case 64: case 158: {
            int s = 0;
            if (e.atraso && --e.atraso == 0) s = 1;
            if (e.irq_modo || e.modo) {
                e.v = (e.v + 1) & 3;
                if (e.v == 0) relogio_rambo(e, 1), e.modo = 0;
            }
            e.irq_on = e.irq_modo || e.modo || e.atraso;
            return s;
        }
        case 105: if (++e.longo < 0x28000000u) return 0; e.irq_on = 0; return 1;  // 5 minutos (chaves de fábrica)
        default: return 0;
    }
}

void Cartucho::avancar_ate(uint32_t ciclo) {
    if (!conta_ciclos_) {
        ciclo_ = ciclo;
        return;
    }
    while ((int32_t)(ciclo - ciclo_) > 0) {
        if (!e_.irq_on) {
            ciclo_ = ciclo;
            return;
        }
        const int s = passo(e_);
        if (s) irq = s == 1;
        ciclo_++;
    }
}

uint32_t Cartucho::ate_irq(uint32_t maximo) const {
    if (!conta_ciclos_ || !e_.irq_on) return maximo;
    EstadoMapper e = e_;
    for (uint32_t i = 1; i <= maximo; i++)
        if (passo(e)) return i;
    return maximo;
}

// ------------------------------------------------------------------ PPU
void Cartucho::padrao_lido(uint32_t end) {
    // `end` é o do byte alto do bloco: $xFD8–$xFDF e $xFE8–$xFEF. No MMC2, o lado esquerdo só vê a primeira linha do bloco.
    const uint32_t b = end & 0x0FF8;
    if (mapper == 165) {
        if (b != 0xFD0 && b != 0xFE8) return;
    } else if (b != 0xFD8 && b != 0xFE8) {
        return;
    }
    const int lado = end >> 12 & 1;
    if (mapper == 9 && !lado && (end & 7)) return;
    const uint8_t t = b == 0xFE8;
    if (e_.trava[lado] == t) return;
    e_.trava[lado] = t;
    atualizar_novo();
}

void Cartucho::tela_lida(uint32_t v) {
    const uint8_t n = v >> 8 & 3;
    if (e_.sel == n) return;
    e_.sel = n;
    atualizar_novo();
}

uint8_t* const* Cartucho::chr_dados() { return e_mmc5 && e_.alto16 && e_.ultimo_chr_b ? chr_fundo_ : chr_jan; }

void Cartucho::comeco_linha(int y, bool render) {
    if (e_mmc5) {
        if (!render || y >= 240) {
            e_.em_quadro = 0;
            return;
        }
        if (!e_.em_quadro) {
            e_.em_quadro = 1;
            e_.linha = 0;
            return;
        }
        if (++e_.linha != e_.r[17]) return;
        e_.pendente = 1;
        if (e_.r[18]) irq = true;
    } else if (mapper == 163) {
        e_.linha = (uint8_t)std::min(y, 255);
        if ((e_.r[0] & 0x80) && (y == 128 || y == 240)) e_.sel = y == 128, atualizar_novo();
    }
}

void Cartucho::mmc5_linha(bool sprite16) { e_.alto16 = sprite16; }

void Cartucho::mmc5_bloco(int coluna, int y, uint32_t v, uint32_t base_fy, uint8_t& pal, uint8_t& lo, uint8_t& hi) {
    const uint8_t* r = e_.r;
    const uint8_t* ex = chr2.data();
    const size_t masc = chr.size();
    auto da_chr = [&](uint32_t banco4, uint32_t end) { return chr[(banco4 << 12 | (end & 0xFFF)) % masc]; };
    if ((r[14] & 0x80) && r[9] <= 1) {
        const bool dentro = (coluna < (r[14] & 0x1F)) != ((r[14] & 0x40) != 0);
        if (dentro && coluna < 32) {
            const uint32_t yy = (uint32_t)(y + r[15]) % 240, bloco = (yy & 0xF8) << 2 | (uint32_t)coluna;
            const uint8_t at = ex[0x3C0 | (bloco & 0x380) >> 4 | (bloco & 0x1F) >> 2];
            pal = at >> ((bloco >> 4 & 4) | (bloco & 2)) & 3;
            const uint32_t e = ex[bloco] * 16u + (yy & 7);
            lo = da_chr(r[16], e), hi = da_chr(r[16], e + 8);
            return;
        }
    }
    const uint32_t vr = 0x2000 | (v & 0x0FFF);
    const uint8_t nome = tela_jan[vr >> 10 & 3][vr & 0x3FF];
    const uint32_t end = base_fy + nome * 16u;
    if (r[9] == 1) {
        const uint8_t a = ex[vr & 0x3FF];
        const uint32_t b = (a & 0x3F) | (uint32_t)(r[13] & 3) << 6;
        pal = a >> 6;
        lo = da_chr(b, end), hi = da_chr(b, end + 8);
        return;
    }
    const uint32_t ea = 0x23C0 | (v & 0x0C00) | (v >> 4 & 0x38) | (v >> 2 & 7);
    pal = tela_jan[ea >> 10 & 3][ea & 0x3FF] >> ((v >> 4 & 4) | (v & 2)) & 3;
    uint8_t* const* c = e_.alto16 ? chr_fundo_ : chr_jan;
    lo = c[end >> 10 & 7][end & 0x3FF], hi = c[end >> 10 & 7][(end + 8) & 0x3FF];
}

}  // namespace rhemu::nes
