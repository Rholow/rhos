// RH-Emu — cartucho, CIC e PIF do Nintendo 64. Ver cartucho.hpp.
#include "cartucho.hpp"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <string_view>

#include "saves.inc"

namespace rhemu::n64 {
namespace {
uint32_t palavra(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

// A soma que o IPL2 faz do começo da ROM com a semente do CIC: só bate com a do CIC que o cartucho tem (do ares).
uint64_t soma_ipl2(uint32_t semente, const uint8_t* rom) {
    const auto rl = [](uint32_t v, uint32_t n) { return v << (n & 31) | v >> (-n & 31); };
    const auto rr = [](uint32_t v, uint32_t n) { return v >> (n & 31) | v << (-n & 31); };
    const auto soma = [](uint32_t a, uint32_t b, uint32_t c) {
        const uint64_t p = (uint64_t)a * (b ? b : c);
        const uint32_t d = (uint32_t)(p >> 32) - (uint32_t)p;
        return d ? d : a;
    };
    uint32_t d = palavra(rom), prox = d, ant, s[16];
    std::fill(s, s + 16, (0x6C078965u * semente + 1) ^ d);
    for (uint32_t n = 1;; n++) {
        ant = d, d = prox;
        s[0] += soma(1007 - n, d, n);
        s[1] = soma(s[1], d, n);
        s[2] ^= d;
        s[3] += soma(d + 5, 0x6C078965, n);
        s[9] = ant < d ? soma(s[9], d, n) : s[9] + d;
        s[4] += rr(d, ant);
        s[7] = soma(s[7], rl(d, ant), n);
        s[6] = d < s[6] ? (s[3] + s[6]) ^ (d + n) : (s[4] + d) ^ s[6];
        s[5] += rl(d, ant >> 27);
        s[8] = soma(s[8], rr(d, ant >> 27), n);
        if (n == 1008) break;
        prox = palavra(rom + 4 * n);
        s[15] = soma(soma(s[15], rl(d, ant >> 27), n), rl(prox, d >> 27), n);
        s[14] = soma(soma(s[14], rr(d, ant), n), rr(prox, d), n);
        s[13] += rr(d, d) + rr(prox, prox);
        s[10] = soma(s[10] + d, prox, n);
        s[11] = soma(s[11] ^ d, prox, n);
        s[12] += s[8] ^ d;
    }
    uint32_t b[4] = {s[0], s[0], s[0], s[0]};
    for (uint32_t n = 0; n < 16; n++) {
        const uint32_t v = s[n];
        b[0] += rr(v, v);
        b[1] = v < b[0] ? b[1] + v : soma(b[1], v, n);
        b[2] = (v >> 1 & 1) == (v & 1) ? b[2] + v : soma(b[2], v, n);
        b[3] = v & 1 ? b[3] ^ v : soma(b[3], v, n);
    }
    return ((uint64_t)soma(b[0], b[1], 16) << 32 | (b[3] ^ b[2])) & 0xFFFFFFFFFFFFull;
}
int achar_cic(const uint8_t* rom, uint32_t& semente) {
    static const struct { uint8_t semente; uint16_t cic; uint64_t soma; } k[] = {
        {0x3F, 6101, 0x45CC73EE317Aull}, {0x3F, 7102, 0x44160EC5D9AFull}, {0x3F, 6102, 0xA536C0F1D859ull}, {0x78, 6103, 0x586FD4709867ull},
        {0x91, 6105, 0x8618A45BC2D3ull}, {0x85, 6106, 0x2BBAD4E6EB74ull}, {0xAC, 5101, 0x93E983A8F152ull}, {0xDD, 5167, 0x083C6C77E0B1ull}};
    uint32_t feita = 0;
    uint64_t v = 0;
    for (const auto& x : k) {
        if (x.semente != feita) feita = x.semente, v = soma_ipl2(feita, rom + 0x40);
        if (v == x.soma) return semente = x.semente, x.cic;
    }
    return 0;
}
bool na_lista(std::string_view lista, const std::string& id) {
    for (size_t k = 0; k + 3 <= lista.size(); k += 3) if (lista.substr(k, 3) == id) return true;
    return false;
}
uint8_t bcd(int v) { return (uint8_t)(v / 10 << 4 | v % 10); }

uint8_t crc_endereco(uint32_t a) {
    uint32_t c = 0;
    for (int k = 0; k < 16; k++, a <<= 1) {
        const uint32_t x = c & 0x10 ? 0x15 : 0;
        c = ((c << 1 | (a >> 15 & 1)) ^ x) & 31;
    }
    return (uint8_t)c;
}
uint8_t crc_dados(const uint8_t* d) {
    uint32_t c = 0;
    for (int i = 0; i < 33; i++)
        for (int j = 7; j >= 0; j--) {
            const uint32_t x = c & 0x80 ? 0x85 : 0;
            c = ((c << 1 | (i < 32 ? d[i] >> j & 1 : 0)) ^ x) & 255;
        }
    return (uint8_t)c;
}
}  // namespace

bool preparar_rom(std::vector<uint8_t>& rom, InfoRom& info) {
    if (rom.size() < 0x1040) return false;
    rom.resize((rom.size() + 3) & ~size_t(3));
    // As três ordens de bytes em que as ROMs circulam. O começo é sempre 80 37 12 40 (o 40 varia).
    if (rom[1] == 0x80 && rom[0] == 0x37) for (size_t k = 0; k + 1 < rom.size(); k += 2) std::swap(rom[k], rom[k + 1]);
    else if (rom[3] == 0x80 && rom[2] == 0x37) for (size_t k = 0; k + 3 < rom.size(); k += 4) std::swap(rom[k], rom[k + 3]), std::swap(rom[k + 1], rom[k + 2]);
    if (rom[0] != 0x80) return false;
    info = {};
    if (const int c = achar_cic(rom.data(), info.semente)) info.cic = c;
    const char regiao = (char)rom[0x3E];
    info.pal = std::string_view("DFHILPSUWXYZ").find(regiao) != std::string_view::npos && regiao;
    info.id.assign(rom.begin() + 0x3B, rom.begin() + 0x3E);
    info.nome.assign(rom.begin() + 0x20, rom.begin() + 0x34);
    while (!info.nome.empty() && (uint8_t)info.nome.back() <= ' ') info.nome.pop_back();
    const std::string& id = info.id;
    const bool japao = regiao == 'J';
    TipoSave& s = info.save;
    if (id[1] == 'E' && id[2] == 'D') {   // programas caseiros: o próprio cabeçalho diz
        static const TipoSave t[8] = {TipoSave::Nenhum, TipoSave::Eeprom512, TipoSave::Eeprom2k, TipoSave::Sram, TipoSave::Sram, TipoSave::Flash, TipoSave::Sram, TipoSave::Nenhum};
        s = t[rom[0x3F] >> 4 & 7], info.relogio = rom[0x3F] & 1;
    } else if (id == "NK4") s = japao && rom[0x3F] < 2 ? TipoSave::Sram : TipoSave::Eeprom2k;
    else if (id == "ND3" || id == "ND4") s = japao ? TipoSave::Eeprom2k : TipoSave::Nenhum;
    else if (id == "NDK" || id == "NWT") s = japao ? TipoSave::Eeprom512 : TipoSave::Nenhum;
    else if (id == "NSM" || id == "NWR" || na_lista(kEeprom512, id)) s = TipoSave::Eeprom512;
    else if (na_lista(kEeprom2k, id)) s = TipoSave::Eeprom2k;
    else if (na_lista(kFlash, id)) s = TipoSave::Flash;
    else if (na_lista(kSram, id)) s = TipoSave::Sram;
    if (id == "NAF") info.relogio = true;
    return true;
}

// ---------------------------------------------------------------- PIF
void Pif::reiniciar() {
    const int64_t d = e.relogio_desvio;
    std::memset(static_cast<void*>(&e), 0, sizeof e);   // com o enchimento, que vai no estado salvo
    e.relogio_desvio = d;
    std::fill(e.skip, e.skip + 5, 1);
    std::memset(motor, 0, sizeof motor);
}
// Um Controller Pak vazio, com a etiqueta e as tabelas que os jogos conferem.
void Pif::formatar_pak(uint8_t* p) {
    std::memset(p, 0, 0x8000);
    p[0] = 0x81;
    for (int k = 1; k < 32; k++) p[k] = (uint8_t)k;
    uint8_t id[32] = {0xFF, 0xFF, 0xFF, 0xFF, 5, 0x1A, 0x5F, 0x13};
    std::memset(id + 8, 0xFF, 16);
    id[25] = 1, id[26] = 1;
    uint16_t a = 0, b = 0xFFF2;
    for (int k = 0; k < 28; k += 2) a = (uint16_t)(a + (id[k] << 8 | id[k + 1]));
    b = (uint16_t)(b - a);
    id[28] = (uint8_t)(a >> 8), id[29] = (uint8_t)a, id[30] = (uint8_t)(b >> 8), id[31] = (uint8_t)b;
    for (int o : {0x20, 0x60, 0x80, 0xC0}) std::memcpy(p + o, id, 32);
    for (int o : {0x100, 0x200}) {
        for (int k = 5; k < 128; k++) p[o + 2 * k + 1] = 3;
        uint32_t s = 0;
        for (int k = 10; k < 256; k++) s += p[o + k];
        p[o + 1] = (uint8_t)s;
    }
}

void Pif::escreveu(bool dma) {
    uint8_t& c = e.ram[63];
    if (dma && (c & 1)) {
        c &= ~1;
        std::fill(e.skip, e.skip + 5, 1);
        int canal = 0;
        for (int o = 0; canal < 5 && o < 64;) {
            const uint8_t env = e.ram[o++];
            if (env == 0xFE) break;
            if (env == 0xFF) continue;
            if (env == 0 || env == 0xFD) { canal++; continue; }
            const int ini = o - 1;
            const int rec = o < 64 ? e.ram[o++] & 63 : 0;
            o += (env & 63) + rec;
            if (o < 64) e.onde[canal] = (uint8_t)ini, e.skip[canal] = 0, canal++;
        }
        return;
    }
    // O fim da partida: o IPL3 e o jogo avisam o PIF por estes bits.
    if (c & 0x20) c = (uint8_t)((c & ~0x20) | 0x80);
    if (c & 8) c = 0;
}
void Pif::vai_ler() {
    if (e.ram[63] & 2) {   // desafio do CIC 6105
        uint8_t m[30];
        for (int k = 0; k < 30; k++) m[k] = e.ram[0x30 + k / 2] >> (k & 1 ? 0 : 4) & 15;
        if (info.cic == 6105) {
            static const uint8_t t[32] = {4, 7, 10, 7, 14, 5, 14, 1, 12, 15, 8, 15, 6, 3, 6, 9, 4, 1, 10, 7, 14, 5, 14, 1, 12, 9, 8, 5, 6, 3, 12, 9};
            uint8_t chave = 11, qual = 0;
            for (uint8_t& x : m) {
                const uint8_t v = (chave + 5 * x) & 15;
                x = v, chave = t[qual << 4 | v];
                uint8_t mod = v >> 3, mag = v & 7;
                if (mod) mag = ~mag & 7;
                if (mag % 3 != 1) mod ^= 1;
                if (qual) {
                    if (v == 1 || v == 9) mod = 1;
                    if (v == 11 || v == 14) mod = 0;
                }
                qual = mod;
            }
        } else {
            for (uint8_t& x : m) x = ~x & 15;
        }
        for (int k = 0; k < 15; k++) e.ram[0x30 + k] = (uint8_t)(m[2 * k] << 4 | m[2 * k + 1]);
        return;
    }
    for (int canal = 0; canal < 5; canal++) {
        if (e.skip[canal]) continue;
        int o = e.onde[canal];
        const uint8_t b = e.ram[o];
        if (b & 0xC0) continue;
        const int env = b & 63, rec = e.ram[o + 1] & 63, r = o + 1;
        o += 2;
        uint8_t in[64] = {}, out[64] = {};
        std::memcpy(in, e.ram + o, (size_t)env);
        o += env;
        const int v = canal < 4 ? conversa(canal, env, rec, in, out) : cartucho(env, rec, in, out);
        e.ram[r] = (uint8_t)(rec | (v & 1 ? 0 : 0x80) | (v & 2 ? 0x40 : 0));
        if (v & 1) std::memcpy(e.ram + o, out, (size_t)std::min(rec, 64 - o));
    }
}
uint32_t Pif::demora() const {
    uint32_t n = 13600;
    int canal = 0;
    for (int o = 0; o < 64 && canal < 5;) {
        const uint8_t env = e.ram[o++];
        if (env == 0xFE || env == 0xFF || env == 0 || env == 0xFD) {
            n += 1420;
            if (env == 0xFE) break;
            canal += env != 0xFF;
            continue;
        }
        if (o >= 64) break;
        o += 1 + (env & 63) + (e.ram[o] & 63);
        n += canal == 4 ? 20000 : controle[canal].ligado ? 22000 : 18000;
        canal++;
    }
    return n;
}
int Pif::conversa(int canal, int env, int rec, const uint8_t* in, uint8_t* out) {
    const ControleN64& c = controle[canal];
    if (!c.ligado || !env) return 0;
    uint8_t* pak = saves->pak[canal];
    switch (in[0]) {
        case 0x00: case 0xFF: out[0] = 5, out[1] = 0, out[2] = 1; return 1;
        case 0x01: out[0] = (uint8_t)(c.botoes >> 8), out[1] = (uint8_t)c.botoes, out[2] = (uint8_t)c.x, out[3] = (uint8_t)c.y; return rec > 4 ? 3 : 1;
        case 0x02: {
            if (env < 3 || rec < 1) return 0;
            const uint32_t a = (uint32_t)(in[1] << 8 | in[2]) & ~31u;
            const bool ruim = crc_endereco(a) != (in[2] & 31);
            if (rumble) std::memset(out, !ruim && a >= 0x8000 && a < 0x9000 ? 0x80 : 0, 32);   // 0x80: "sou um Rumble Pak"
            else if (!ruim && a < 0x8000) std::memcpy(out, pak + a, 32);
            if (rec >= 33) out[32] = (uint8_t)(crc_dados(out) ^ (ruim ? 0xFF : 0));
            return 1;
        }
        case 0x03: {
            if (env < 4 || rec < 1) return 0;
            const uint32_t a = (uint32_t)(in[1] << 8 | in[2]) & ~31u;
            const bool ruim = crc_endereco(a) != (in[2] & 31);
            const int n = std::min(env - 3, 32);
            if (rumble) {   // 0xC000 em diante: o motor (1 liga, 0 desliga); 0x8000 é só o jogo procurando o Rumble Pak
                if (!ruim && a >= 0xC000 && n > 0) motor[canal] = in[3] & 1;
            } else if (!ruim && a < 0x8000) std::memcpy(pak + a, in + 3, (size_t)n);
            out[0] = (uint8_t)((n == 32 ? crc_dados(in + 3) : 0) ^ (ruim ? 0xFF : 0));
            return 1;
        }
        default: return 0;
    }
}
void Pif::relogio(uint8_t* out) const {
    const time_t t = std::time(nullptr) + (time_t)e.relogio_desvio;
    const tm* p = std::localtime(&t);
    const tm d = p ? *p : tm{};
    out[0] = bcd(d.tm_sec), out[1] = bcd(d.tm_min), out[2] = bcd(d.tm_hour) | 0x80, out[3] = bcd(d.tm_mday);
    out[4] = bcd(d.tm_wday), out[5] = bcd(d.tm_mon + 1), out[6] = bcd(d.tm_year % 100), out[7] = bcd(d.tm_year / 100);
}
int Pif::cartucho(int env, int rec, const uint8_t* in, uint8_t* out) {
    const bool g = info.save == TipoSave::Eeprom2k;
    if (!env) return 0;
    if (in[0] <= 5 || in[0] == 0xFF) {
        if (!g && info.save != TipoSave::Eeprom512) return 0;
        const uint32_t masc = g ? 0x7FF : 0x1FF;
        if (in[0] == 0 || in[0] == 0xFF) return out[1] = g ? 0xC0 : 0x80, out[2] = e.eeprom_ocupada ? 0x80 : 0, 1;
        if (in[0] == 4 && env >= 2) {
            for (int k = 0; k < rec; k++) out[k] = e.eeprom_ocupada ? 0xFF : saves->eeprom[(uint32_t)(in[1] * 8 + k) & masc];
            return 1;
        }
        if (in[0] == 5 && env >= 2 && rec >= 1) {
            out[0] = e.eeprom_ocupada ? 0x80 : 0;
            if (!e.eeprom_ocupada) {
                for (int k = 0; k < env - 2; k++) saves->eeprom[(uint32_t)(in[1] * 8 + k) & masc] = in[2 + k];
                e.eeprom_ocupada = 1;   // o console conta os 6 ms
            }
            return 1;
        }
        return 0;
    }
    if (!info.relogio) return 0;
    const uint8_t estado = e.relogio_ctl[1] & 4 ? 0x80 : 0;
    if (in[0] == 6 && rec >= 3) return out[1] = 0x10, out[2] = estado, 1;
    if (in[0] == 7 && env >= 2 && rec >= 9) {
        if ((in[1] & 3) == 0) std::memcpy(out, e.relogio_ctl, 2);
        else if ((in[1] & 3) == 2) relogio(out);
        return out[8] = estado, 1;
    }
    if (in[0] == 8 && env >= 10 && rec >= 1) {
        if ((in[1] & 3) == 0) std::memcpy(e.relogio_ctl, in + 2, 2), e.relogio_trava = in[2] & 3;
        else if ((in[1] & 3) == 2 && !(e.relogio_trava & 2)) {
            const auto de = [&](int k, int m) { const int v = in[2 + k] & m; return (v >> 4) * 10 + (v & 15); };
            tm d{};
            d.tm_sec = de(0, 0x7F), d.tm_min = de(1, 0x7F), d.tm_hour = de(2, 0x3F), d.tm_mday = de(3, 0x3F), d.tm_mon = de(5, 0x1F) - 1;
            d.tm_year = de(6, 0xFF) + 100 * de(7, 0xFF), d.tm_isdst = -1;
            const time_t t = std::mktime(&d);
            if (t != (time_t)-1) e.relogio_desvio = (int64_t)t - (int64_t)std::time(nullptr);
        }
        return out[0] = e.relogio_ctl[1] & 4 ? 0x80 : 0, 1;
    }
    return 0;
}

// ---------------------------------------------------------------- FlashRAM (MX29L1101)
// As gravações acabam na hora; o estado devolvido é sempre "pronto, deu certo".
enum : uint8_t { ModoLer, ModoEstado, ModoId, ModoPagina };
void FlashN64::reiniciar() {
    e = {};
    std::memset(e.pagina, 0xFF, sizeof e.pagina);
}
uint16_t FlashN64::ler(uint32_t o) const {
    static const uint16_t id[4] = {0x1111, 0x8001, 0x00C2, 0x001D};
    switch (e.modo) {
        case ModoEstado: return 0x8C;
        case ModoId: return id[o >> 1 & 3];
        case ModoPagina: return (uint16_t)(e.pagina[o & 0x7E] << 8 | e.pagina[(o & 0x7E) + 1]);
        default: o &= 0x1FFFE; return (uint16_t)(mem[o] << 8 | mem[o + 1]);
    }
}
void FlashN64::escrever(uint32_t o, uint16_t v) {
    if (e.modo == ModoPagina) e.pagina[o & 0x7E] = (uint8_t)(v >> 8), e.pagina[(o & 0x7E) + 1] = (uint8_t)v;
}
void FlashN64::comando(uint32_t v) {
    switch (v >> 24) {
        case 0x3C: e.apagar = 2; break;
        case 0x4B: e.apagar = 1, e.setor = (v & 0x3FF) >> 7; break;
        case 0x78:
            if (e.apagar == 2) std::memset(mem, 0xFF, 0x20000);
            else if (e.apagar == 1) std::memset(mem + (uint32_t)e.setor * 0x4000, 0xFF, 0x4000);
            if (e.apagar) e.apagar = 0, e.modo = ModoEstado;
            break;
        case 0xA5:
            for (uint32_t k = 0; k < 128; k++) mem[(v & 0x3FF) * 128 + k] &= e.pagina[k];
            std::memset(e.pagina, 0xFF, sizeof e.pagina);
            e.modo = ModoEstado;
            break;
        case 0xB4: e.modo = ModoPagina; break;
        case 0xD2: e.modo = ModoEstado; break;
        case 0xE1: e.modo = ModoId; break;
        case 0xF0: e.modo = ModoLer; break;
        default: break;
    }
}
}  // namespace rhemu::n64
