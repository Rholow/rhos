#include "serie.hpp"

#include <algorithm>
#include <cstring>
#include <ctime>

namespace rhemu::nds {

uint32_t crc16(uint32_t crc, const uint8_t* p, size_t n) {
    for (; n; n--) {
        crc ^= *p++;
        for (int k = 0; k < 8; k++) crc = crc & 1 ? crc >> 1 ^ 0xA001 : crc >> 1;
    }
    return crc & 0xFFFF;
}

// ------------------------------------------------------------------ firmware, toque e energia
void Spi::montar_firmware(std::vector<uint8_t> dono, uint32_t idioma, const std::u16string& apelido) {
    if (dono.size() >= kTamFirmware) {
        firmware = std::move(dono);
        return;
    }
    firmware.assign(kTamFirmware, 0xFF);
    uint8_t* f = firmware.data();
    const auto p16 = [&](uint32_t o, uint32_t v) { f[o] = (uint8_t)v, f[o + 1] = (uint8_t)(v >> 8); };
    std::memset(f, 0, 0x28);
    std::memcpy(f + 8, "RHEM", 4);
    f[0x1D] = 0x20;                              // DS Lite
    p16(0x20, 0x3FE00 / 8);
    // Rede sem fio: um endereço que não é de ninguém (bit "administrado localmente") e os canais 1 a 13.
    std::memset(f + 0x2C, 0, 0x138);
    p16(0x2C, 0x138), f[0x2F] = 3;
    static const uint8_t mac[6] = {0x02, 0x52, 0x48, 0x45, 0x4D, 0x55};
    std::memcpy(f + 0x36, mac, 6);
    p16(0x3C, 0x3FFE), p16(0x3E, 0xFFFF);
    f[0x40] = 2, f[0x41] = 0x18, f[0x42] = 0x0C, f[0x43] = 1;
    p16(0x2A, crc16(0, f + 0x2C, 0x138));
    for (uint32_t a : {0x3FE00u, 0x3FF00u}) {
        uint8_t* u = f + a;
        std::memset(u, 0, 0x74);
        p16(a, 5);
        u[2] = 10, u[3] = 1, u[4] = 1;           // cor preferida e aniversário
        const size_t n = std::min<size_t>(apelido.size(), 10);
        for (size_t k = 0; k < n; k++) p16(a + 6 + 2 * (uint32_t)k, apelido[k]);
        p16(a + 0x1A, (uint32_t)n);
        // Calibração: 16 passos do conversor por ponto da tela.
        p16(a + 0x58, 32 * 16), p16(a + 0x5A, 32 * 16), u[0x5C] = 33, u[0x5D] = 33;
        p16(a + 0x5E, 224 * 16), p16(a + 0x60, 160 * 16), u[0x62] = 225, u[0x63] = 161;
        p16(a + 0x64, 0xFC30 | (idioma & 7));
        p16(a + 0x70, a == 0x3FE00 ? 0 : 1);
        p16(a + 0x72, crc16(0xFFFF, u, 0x70));
    }
}
const uint8_t* Spi::ajustes() const {
    const uint32_t base = (uint32_t)(firmware[0x20] | firmware[0x21] << 8) * 8 & (uint32_t)(firmware.size() - 1) & ~0xFFu;
    const uint8_t *a = &firmware[base], *b = &firmware[std::min<size_t>(base + 0x100, firmware.size() - 0x100)];
    const auto bom = [](const uint8_t* u) { return crc16(0xFFFF, u, 0x70) == (uint32_t)(u[0x72] | u[0x73] << 8); };
    if (!bom(b)) return a;
    if (!bom(a)) return b;
    return ((a[0x70] + 1) & 0x7F) == (b[0x70] & 0x7F) ? b : a;
}
uint8_t Spi::trocar(uint32_t ap, uint8_t v, bool segura) {
    uint8_t r = 0;
    const uint32_t n = e.n++;
    if (ap == 1) {
        const uint32_t masc = (uint32_t)firmware.size() - 1;
        if (!n) {
            e.comando = v, e.end = 0;
            if (v == 6) e.liberado = 1;
            if (v == 4) e.liberado = 0;
        } else {
            switch (e.comando) {
                case 0x9F: r = n == 1 ? 0x20 : n == 2 ? 0x40 : n == 3 ? (firmware.size() > kTamFirmware ? 0x13 : 0x12) : 0; break;
                case 5: r = (uint8_t)(e.liberado << 1); break;
                case 3: case 0x0B:
                    if (n < 4) e.end = e.end << 8 | v;
                    else if (e.comando == 3 || n > 4) r = firmware[e.end++ & masc];
                    break;
                case 0x0A: case 2:
                    if (n < 4) e.end = e.end << 8 | v;
                    else if (e.liberado) {
                        uint8_t& d = firmware[e.end & masc];
                        d = e.comando == 2 ? d & v : v;
                        e.end = (e.end & ~0xFFu) | ((e.end + 1) & 0xFF);
                    }
                    break;
            }
        }
        if (!segura && e.comando != 6 && e.comando != 5) e.liberado = 0;
    } else if (ap == 2) {
        // O conversor manda 12 bits: um bit vazio, 7 bits, depois 5 bits.
        if (e.fase == 1) r = (uint8_t)(e.amostra >> 5 & 0x7F), e.fase = 2;
        else if (e.fase == 2) r = (uint8_t)(e.amostra << 3), e.fase = 0;
        if (v & 0x80) {
            const uint16_t x = (uint16_t)(e.x * 16), y = (uint16_t)(e.y * 16);
            switch (v >> 4 & 7) {
                case 0: e.amostra = 0x2F8; break;
                case 1: e.amostra = e.toca ? y : 0xFFF; break;
                case 3: e.amostra = e.toca ? 0x400 : 0; break;      // aperto firme
                case 4: e.amostra = e.toca ? 0x480 : 0xFFF; break;
                case 5: e.amostra = e.toca ? x : 0; break;
                case 6: e.amostra = 0x800; break;                   // microfone em silêncio
                case 7: e.amostra = 0x360; break;
                default: e.amostra = 0;
            }
            if (v & 8) e.amostra &= 0xFF0;
            e.fase = 1;
        }
    } else if (ap == 0) {
        if (!n) e.reg_energia = v;
        else {
            const uint32_t k = std::min<uint32_t>(e.reg_energia & 0x7F, 4);
            if (e.reg_energia & 0x80) r = k == 1 ? 0 : k == 4 ? (uint8_t)(0x40 | e.energia[4]) : e.energia[k];
            else e.energia[k] = v & (k == 0 ? 0x7F : k == 4 ? 7 : 3);
        }
    }
    if (!segura) e.n = 0;
    return r;
}

// ------------------------------------------------------------------ relógio
static uint64_t bcd(int v) { return (uint64_t)(v / 10 % 10 << 4 | v % 10); }
void Relogio::esc(uint16_t v, uint16_t masc) {
    const uint16_t antes = e.reg;
    uint16_t novo = (uint16_t)((antes & ~masc) | (v & masc));
    if (!(novo & 0x10)) novo = (uint16_t)((novo & ~1) | (antes & 1));   // o pino de dados é do relógio
    e.reg = novo;
    const bool cs = novo & 4, sck = novo & 2;
    if (!cs) {
        e.bits = 0, e.comando = 0, e.entra = 0;
        return;
    }
    if (!(antes & 4)) return;
    if ((antes & 2) && !sck && e.bits >= 8 && (e.comando & 0x80)) {   // desce: o relógio põe o próximo bit
        e.reg = (uint16_t)((e.reg & ~1) | (e.sai & 1));
        e.sai >>= 1;
        return;
    }
    if (!sck || (antes & 2)) return;
    const uint32_t sio = novo & 1;
    if (e.bits < 8) {
        e.comando |= (uint8_t)(sio << e.bits);
        if (++e.bits < 8) return;
        if ((e.comando & 15) != 6) {   // veio do bit de cima para o de baixo
            uint32_t x = 0;
            for (int k = 0; k < 8; k++) x |= (uint32_t)(e.comando >> k & 1) << (7 - k);
            e.comando = (uint8_t)x;
        }
        const std::time_t s = std::time(nullptr);
        const std::tm* t = std::localtime(&s);
        int h = t->tm_hour;
        const bool h24 = e.situacao1 & 2;
        const uint64_t hora = (bcd(h24 ? h : h % 12) | (h >= 12 ? 0x40 : 0)) | bcd(t->tm_min) << 8 | bcd(std::min(t->tm_sec, 59)) << 16;
        switch (e.comando >> 4 & 7) {
            case 0: e.sai = e.situacao1; e.situacao1 &= 0x0F; break;
            case 4: e.sai = e.situacao2; break;
            case 2: e.sai = bcd(t->tm_year % 100) | bcd(t->tm_mon + 1) << 8 | bcd(t->tm_mday) << 16 | bcd(t->tm_wday) << 24 | hora << 32; break;
            case 6: e.sai = hora; break;
            case 1: e.sai = (e.situacao2 & 4) ? (uint64_t)(e.alarme[0] | e.alarme[1] << 8 | e.alarme[2] << 16) : e.alarme[2]; break;
            case 5: e.sai = (uint64_t)(e.alarme[3] | e.alarme[4] << 8 | e.alarme[5] << 16); break;
            case 3: e.sai = e.ajuste; break;
            default: e.sai = e.livre;
        }
        return;
    }
    if (e.comando & 0x80) return;
    const uint32_t k = e.bits - 8u;
    if (k < 56) e.entra |= (uint64_t)sio << k, e.bits++;
    if (k % 8 != 7) return;
    const uint8_t b = (uint8_t)(e.entra >> (k - 7));
    switch (e.comando >> 4 & 7) {   // a data e a hora são as do aparelho: escrever nelas não muda nada
        case 0: e.situacao1 = b & 0x0E; break;
        case 4: e.situacao2 = b; break;
        case 1: if (!(e.situacao2 & 4)) e.alarme[2] = b; else if (k / 8 < 3) e.alarme[k / 8] = b; break;
        case 5: if (k / 8 < 3) e.alarme[3 + k / 8] = b; break;
        case 3: e.ajuste = b; break;
        case 7: e.livre = b; break;
    }
}

// ------------------------------------------------------------------ save
namespace {
constexpr char kMarca[4] = {'R', 'H', 'D', 'S'};   // depois dos dados, com o tipo: o save diz o próprio tamanho
}
void Save::abrir(Tipo t) {
    tipo = t;
    mem.assign(kTam[Flash1m] + 8, 0xFF);
    reiniciar();
}
const char* Save::nome() const {
    static const char* k[kTipos] = {"nenhum", "EEPROM 512 B", "EEPROM 8 KB", "FRAM 32 KB", "EEPROM 64 KB", "EEPROM 128 KB", "flash 256 KB", "flash 512 KB", "flash 1 MB", "ainda não usado"};
    return k[tipo];
}
std::span<uint8_t> Save::memoria() {
    if (tipo == Nenhum || mem.empty()) return {};
    if (tipo != Descobrir) {
        uint8_t* m = mem.data() + kTam[tipo];
        std::memcpy(m, kMarca, 4), m[4] = tipo, m[5] = m[6] = m[7] = 0;
    }
    return {mem.data(), kTam[tipo] + 8};
}
void Save::olhar_o_que_veio() {
    if (tipo != Descobrir) return;
    for (int t = Eep512; t < Descobrir; t++)
        if (!std::memcmp(&mem[kTam[t]], kMarca, 4) && mem[kTam[t] + 4] == t) {
            tipo = (Tipo)t;
            return;
        }
    size_t n = mem.size();
    while (n && mem[n - 1] == 0xFF) n--;   // um .sav de outro programa: o menor tipo em que o conteúdo cabe
    if (!n) return;
    for (int t : {Eep512, Eep8k, Eep64k, Flash256k, Flash512k, Flash1m})
        if (n <= kTam[t]) { tipo = (Tipo)t; return; }
}
void Save::escolher(uint32_t bytes, uint32_t dados) {
    tipo = bytes == 1 ? Eep512 : bytes == 3 ? Flash256k : dados > 32 ? Eep64k : Eep8k;
}
void Save::gravar() {
    if (!e.liberado || !e.quantos || tipo == Nenhum) return;
    if (tipo == Descobrir) {
        // Quantos bytes são de endereço: os dados costumam ser uma página inteira (16, 32, 128 ou 256).
        const uint32_t q = e.quantos;
        if (q == 17) escolher(1, 16);
        else if (q == 259 || (q > 130 && (q & 15) == 3)) escolher(3, 256);
        else if (q == 34 || q == 130 || q == 66 || q == 18 || q <= 3) escolher(q <= 2 ? 1 : 2, q - 2);
        else if (q > 1 && q <= 17 && !((q - 1) & (q - 2))) escolher(1, q - 1);
        else escolher(q >= 131 ? 3 : 2, q - 2);
    }
    const uint32_t b = bytes_end();
    if (e.quantos <= b) return;
    uint32_t a = 0;
    for (uint32_t k = 0; k < b; k++) a = a << 8 | e.fila[k];
    if (tipo == Eep512 && e.comando == 0x0A) a |= 0x100;
    // Um endereço que não cabe mostra que a memória é maior do que parecia.
    while (tipo >= Flash256k && tipo < Flash1m && (a & 0xFFFFFF) >= kTam[tipo]) tipo = (Tipo)(tipo + 1);
    if (tipo == Eep8k && a >= 0x2000) tipo = Eep64k;
    static const uint16_t kPag[kTipos] = {1, 16, 32, 0, 128, 256, 256, 256, 256, 1};
    const uint32_t masc = kTam[tipo] - 1, pag = kPag[tipo] ? kPag[tipo] - 1u : masc;
    for (uint32_t k = b; k < e.quantos; k++) {
        uint8_t& d = mem[a & masc];
        d = tipo >= Flash256k && e.comando == 2 ? d & e.fila[k] : e.fila[k];
        a = (a & ~pag) | ((a + 1) & pag);
    }
}
void Save::soltar() {
    if (e.n && (e.comando == 2 || e.comando == 0x0A)) gravar(), e.liberado = 0;
    if (e.n && (e.comando == 0xD8 || e.comando == 0xDB) && e.liberado && e.quantos >= 3) {
        if (tipo == Descobrir) tipo = Flash256k;
        const uint32_t a = (uint32_t)(e.fila[0] << 16 | e.fila[1] << 8 | e.fila[2]) & (kTam[tipo] - 1), t = e.comando == 0xD8 ? 0x10000 : 0x100;
        if (tipo >= Flash256k) std::memset(&mem[a & ~(t - 1)], 0xFF, t);
        e.liberado = 0;
    }
    e.n = 0, e.quantos = 0;
}
uint8_t Save::trocar(uint8_t v, bool segura) {
    if (tipo == Nenhum) return 0xFF;
    uint8_t r = 0xFF;
    const uint32_t n = e.n++;
    if (!n) {
        e.comando = v, e.end = 0, e.quantos = 0;
        olhar_o_que_veio();
        if (v == 6) e.liberado = 1;
        if (v == 4) e.liberado = 0;
    } else {
        switch (e.comando) {
            case 5: r = (uint8_t)(e.situacao | e.liberado << 1 | (tipo == Eep512 ? 0xF0 : 0)); break;
            case 1: if (n == 1) e.situacao = v & 0x0C, e.liberado = 0; break;
            case 0x9F: {
                if (tipo < Flash256k || tipo == Descobrir) break;   // EEPROM não responde
                r = n == 1 ? 0x20 : n == 2 ? 0x40 : n == 3 ? (uint8_t)(0x12 + tipo - Flash256k) : 0;
                break;
            }
            case 3: case 0x0B: {
                if (tipo == Descobrir) break;                       // vazio
                const bool alto = e.comando == 0x0B, meio = tipo == Eep512;
                const uint32_t b = bytes_end() + (alto && !meio);
                if (n <= bytes_end()) e.end = e.end << 8 | v;
                if (n == bytes_end() && meio && alto) e.end |= 0x100;
                if (n > b) r = mem[e.end++ & (kTam[tipo] - 1)];
                break;
            }
            case 2: case 0x0A: case 0xD8: case 0xDB:
                if (e.quantos < sizeof e.fila) e.fila[e.quantos++] = v;
                break;
        }
    }
    if (!segura) soltar();
    return r;
}

// ------------------------------------------------------------------ KEY1
namespace {
struct Key1 {
    uint32_t k[0x412], cod[3];
    static uint32_t troca(uint32_t v) { return v >> 24 | (v >> 8 & 0xFF00) | (v << 8 & 0xFF0000) | v << 24; }
    uint32_t f(uint32_t z) const { return ((k[0x12 + (z >> 24)] + k[0x112 + (z >> 16 & 255)]) ^ k[0x212 + (z >> 8 & 255)]) + k[0x312 + (z & 255)]; }
    void cifrar(uint32_t* p) const {
        uint32_t y = p[0], x = p[1];
        for (int i = 0; i < 16; i++) { const uint32_t z = k[i] ^ x; x = y ^ f(z), y = z; }
        p[0] = x ^ k[16], p[1] = y ^ k[17];
    }
    void abrir(uint32_t* p) const {
        uint32_t y = p[0], x = p[1];
        for (int i = 17; i > 1; i--) { const uint32_t z = k[i] ^ x; x = y ^ f(z), y = z; }
        p[0] = x ^ k[1], p[1] = y ^ k[0];
    }
    void aplicar() {
        cifrar(cod + 1), cifrar(cod);
        for (int i = 0; i < 18; i++) k[i] ^= troca(cod[i & 1]);
        uint32_t s[2] = {};
        for (int i = 0; i < 0x412; i += 2) cifrar(s), k[i] = s[1], k[i + 1] = s[0];
    }
    Key1(uint32_t id, int nivel, const uint8_t* bios) {
        std::memcpy(k, bios + 0x30, sizeof k);
        cod[0] = id, cod[1] = id / 2, cod[2] = id * 2;
        if (nivel >= 1) aplicar();
        if (nivel >= 2) aplicar();
        cod[1] *= 2, cod[2] /= 2;
        if (nivel >= 3) aplicar();
    }
};
}  // namespace
bool abrir_area_segura(uint8_t* area, size_t n, uint32_t codigo, std::span<const uint8_t> bios7) {
    if (n < 0x800 || bios7.size() < 0x1078) return false;
    uint32_t w[0x200];
    std::memcpy(w, area, sizeof w);
    Key1(codigo, 2, bios7.data()).abrir(w);
    const Key1 k(codigo, 3, bios7.data());
    for (int i = 0; i < 0x200; i += 2) k.abrir(w + i);
    if (std::memcmp(w, "encryObj", 8)) return false;
    w[0] = w[1] = 0xE7FFDEFF;
    std::memcpy(area, w, sizeof w);
    return true;
}

}  // namespace rhemu::nds
