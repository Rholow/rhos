#include "leitor.hpp"

#include "../sistemas.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "../nes/cartucho.hpp"
#include "disco.hpp"
#include "pacote.hpp"
#include "rhemu/util.hpp"

namespace fs = std::filesystem;

namespace rhemu::leitor {

namespace {

uint32_t le16(const uint8_t* p) { return p[0] | p[1] << 8; }
uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

// Texto de um campo de tamanho fixo: só ASCII visível, espaços das pontas fora.
std::string campo(const uint8_t* p, size_t n) {
    std::string s;
    for (size_t i = 0; i < n && p[i]; i++) s += (p[i] >= 0x20 && p[i] < 0x7F) ? (char)p[i] : ' ';
    // espaços repetidos viram um
    std::string r;
    for (char c : s)
        if (!(c == ' ' && !r.empty() && r.back() == ' ')) r += c;
    return aparar(r);
}

std::string hex(uint32_t v, int dig) {
    char b[16];
    std::snprintf(b, sizeof b, "%0*X", dig, v);
    return b;
}

std::string ext_de(const std::string& c) {
    auto u = fs::path(std::u8string(c.begin(), c.end())).extension().u8string();
    std::string e(u.begin(), u.end());
    for (char& x : e)
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
    return e;
}

// ------------------------------------------------------------------ cartuchos
bool ler_nes(const std::vector<uint8_t>& rom, InfoJogo& j, std::string& erro) {
    nes::Cartucho c;
    if (!c.carregar(rom, erro)) return false;
    c.reiniciar();
    j.sistema = "nes";
    j.cpu = "2a03";
    j.formato = ((rom[7] & 0x0C) == 0x08 ? "NES 2.0" : "iNES") + std::string(", mapper ") + std::to_string(c.mapper) +
                ", PRG " + std::to_string(c.prg.size() / 1024) + " KB";
    j.tem_tradutor = true;
    // Vetores no fim da última janela de PRG ($E000–$FFFF) como o cartucho fica ao ligar.
    const uint8_t* v = c.prg_janela(3) + 0x1FFA;
    j.entradas = {{"reset", le16(v + 2)}, {"nmi", le16(v)}, {"irq", le16(v + 4)}};
    return true;
}

int nota_snes(const std::vector<uint8_t>& r, size_t h, uint8_t modo_esperado) {
    if (h + 0x40 > r.size()) return -1;
    const uint8_t* p = r.data() + h;
    int n = 0;
    const uint32_t soma = le16(p + 0x1E), comp = le16(p + 0x1C);
    if ((soma ^ comp) == 0xFFFF) n += 4;
    if ((p[0x15] & 0xEF) == modo_esperado) n += 3;
    int visiveis = 0;
    for (int i = 0; i < 21; i++) visiveis += p[i] >= 0x20 && p[i] < 0x7F;
    if (visiveis >= 18) n += 2;
    const uint32_t reset = le16(p + 0x3C);
    if (reset >= 0x8000) n += 2;
    return n;
}

bool ler_snes(std::vector<uint8_t> r, InfoJogo& j, std::string& erro) {
    if (r.size() % 1024 == 512) r.erase(r.begin(), r.begin() + 512);  // cabeçalho de copiadora
    struct Opcao { size_t h; uint8_t modo; const char* nome; };
    const Opcao ops[] = {{0x7FC0, 0x20, "LoROM"}, {0xFFC0, 0x21, "HiROM"}, {0x40FFC0, 0x25, "ExHiROM"}};
    int melhor = -1;
    const Opcao* o = nullptr;
    for (const Opcao& x : ops) {
        const int n = nota_snes(r, x.h, x.modo);
        if (n > melhor) {
            melhor = n;
            o = &x;
        }
    }
    if (!o || melhor < 4) {
        erro = "cabeçalho de SNES não encontrado";
        return false;
    }
    const uint8_t* p = r.data() + o->h;
    j.sistema = "snes";
    j.cpu = "65816";
    j.formato = std::string("SNES ") + o->nome + ", " + std::to_string(r.size() / 1024) + " KB";
    j.titulo = campo(p, 21);
    if (p[0x1A] == 0x33 && o->h >= 0x10) j.serial = campo(p - 0x0E, 4);  // cabeçalho estendido
    // Vetores no banco 0: modo emulação (o 65816 liga nele) e modo nativo.
    j.entradas = {{"reset", le16(p + 0x3C)},      {"nmi (nativo)", le16(p + 0x2A)}, {"irq (nativo)", le16(p + 0x2E)},
                  {"brk (nativo)", le16(p + 0x26)}, {"cop (nativo)", le16(p + 0x24)}, {"nmi (emulação)", le16(p + 0x3A)},
                  {"irq/brk (emulação)", le16(p + 0x3E)}};
    return true;
}

bool ler_gba(const std::vector<uint8_t>& r, InfoJogo& j, std::string& erro) {
    if (r.size() < 0xC0 || r[0xB2] != 0x96) {
        erro = "cabeçalho de GBA não encontrado";
        return false;
    }
    j.sistema = "gba";
    j.cpu = "arm7tdmi";
    j.formato = "GBA, " + std::to_string(r.size() / 1024) + " KB";
    j.titulo = campo(r.data() + 0xA0, 12);
    const std::string cod = campo(r.data() + 0xAC, 4);
    if (!cod.empty()) j.serial = "AGB-" + cod;
    j.entradas.push_back({"início do cartucho (ARM)", 0x08000000});
    const uint32_t w = le32(r.data());
    if ((w & 0xFF000000) == 0xEA000000) {  // B sempre: o salto por cima do cabeçalho
        int32_t imm = (int32_t)(w << 8) >> 8;
        j.entradas.push_back({"desvio inicial", (uint32_t)(0x08000008 + imm * 4)});
    } else {
        j.avisos.push_back("a primeira instrução não é um desvio (B)");
    }
    return true;
}

bool ler_md(std::vector<uint8_t> r, const std::string& ext, InfoJogo& j, std::string& erro) {
    bool smd = false;
    if (r.size() > 512 && (r.size() - 512) % 16384 == 0 && (ext == ".smd" || (r[8] == 0xAA && r[9] == 0xBB))) {
        // .smd: cabeçalho de 512 bytes e blocos de 16 KB com os bytes ímpares e depois os pares.
        std::vector<uint8_t> o(r.size() - 512);
        for (size_t b = 0; b < o.size(); b += 16384)
            for (size_t i = 0; i < 8192; i++) {
                o[b + i * 2 + 1] = r[512 + b + i];
                o[b + i * 2] = r[512 + b + 8192 + i];
            }
        r.swap(o);
        smd = true;
    }
    if (r.size() < 0x200 || (std::memcmp(r.data() + 0x100, "SEGA", 4) != 0 && std::memcmp(r.data() + 0x101, "SEGA", 4) != 0)) {
        erro = "cabeçalho de Mega Drive (\"SEGA\" em $100) não encontrado";
        return false;
    }
    j.sistema = "md";
    j.cpu = "68000";
    j.formato = std::string(smd ? "Mega Drive (.smd intercalado)" : "Mega Drive") + ", " + std::to_string(r.size() / 1024) + " KB";
    j.titulo = campo(r.data() + 0x150, 48);
    if (j.titulo.empty()) j.titulo = campo(r.data() + 0x120, 48);
    j.serial = campo(r.data() + 0x180, 14);
    j.regiao = campo(r.data() + 0x1F0, 3);
    j.entradas = {{"reset (PC inicial)", be32(r.data() + 4)}, {"vblank (nível 6)", be32(r.data() + 0x78)},
                  {"hblank (nível 4)", be32(r.data() + 0x70)}};
    j.avisos.push_back("o Z80 de som recebe o código do 68000 durante o jogo: só o 68000 é percorrido");
    return true;
}

// Game Boy / Color: cabeçalho em $100 (logo da Nintendo em $104, título em $134, $143 = Color).
bool ler_gb(const std::vector<uint8_t>& r, InfoJogo& j, std::string& erro) {
    if (r.size() < 0x150) {
        erro = "arquivo pequeno demais para Game Boy";
        return false;
    }
    static const uint8_t logo[8] = {0xCE, 0xED, 0x66, 0x66, 0xCC, 0x0D, 0x00, 0x0B};
    if (std::memcmp(r.data() + 0x104, logo, 8) != 0) {
        erro = "cabeçalho de Game Boy (logo em $104) não encontrado";
        return false;
    }
    const uint8_t cgb = r[0x143];
    j.sistema = (cgb == 0x80 || cgb == 0xC0) ? "gbc" : "gb";
    j.cpu = "sm83";
    j.formato = std::string(cgb == 0xC0 ? "Game Boy Color (só Color)" : cgb == 0x80 ? "Game Boy Color (também GB)"
                                                                                    : "Game Boy") +
                ", cartucho tipo $" + hex(r[0x147], 2) + ", " + std::to_string(r.size() / 1024) + " KB";
    j.titulo = campo(r.data() + 0x134, cgb & 0x80 ? 11 : 16);
    j.tem_tradutor = true;
    j.entradas = {{"início ($100)", 0x100}, {"vblank", 0x40}, {"lcd", 0x48}, {"timer", 0x50}, {"serial", 0x58},
                  {"controle", 0x60}};
    return true;
}

// Master System / Game Gear: "TMR SEGA" em $7FF0 (ou $3FF0/$1FF0); o Z80 começa em $0000.
bool ler_sms(const std::vector<uint8_t>& r, const std::string& ext, InfoJogo& j, std::string& erro) {
    if (r.size() < 0x2000) {
        erro = "arquivo pequeno demais para Master System/Game Gear";
        return false;
    }
    size_t h = 0;
    for (size_t c : {0x7FF0u, 0x3FF0u, 0x1FF0u})
        if (c + 16 <= r.size() && std::memcmp(r.data() + c, "TMR SEGA", 8) == 0) {
            h = c;
            break;
        }
    const bool gg = ext == ".gg";
    j.sistema = gg ? "gg" : "sms";
    j.cpu = "z80";
    j.formato = std::string(gg ? "Game Gear" : "Master System") + ", " + std::to_string(r.size() / 1024) + " KB";
    if (h) {
        const uint32_t prod = (r[h + 12] | r[h + 13] << 8 | (r[h + 14] >> 4) << 16);
        j.serial = hex(prod, 5);
        const uint8_t reg = r[h + 15] >> 4;
        j.regiao = reg == 3 ? "SMS Japão" : reg == 4 ? "SMS exportação" : reg == 5 ? "GG Japão" : reg == 6 ? "GG exportação"
                                                                                                         : reg == 7 ? "GG internacional" : "";
    } else {
        j.avisos.push_back("sem o cabeçalho \"TMR SEGA\" (normal em jogos do Japão)");
    }
    j.tem_tradutor = true;
    j.entradas = {{"reset", 0x0000}, {"irq (IM 1)", 0x0038}, {"nmi (pausa)", 0x0066}};
    return true;
}

// ------------------------------------------------------------------ executáveis
// ELF de 32 bits little-endian (MIPS): entrada, carga e tamanho dos segmentos PT_LOAD.
bool ler_elf(const std::vector<uint8_t>& d, Executavel& x) {
    if (d.size() < 52 || std::memcmp(d.data(), "\x7F" "ELF", 4) != 0 || d[4] != 1 || d[5] != 1) return false;
    x.tipo = le16(d.data() + 16) == 0xFF80 ? "IRX" : "ELF";
    x.entrada = le32(d.data() + 24);
    const uint32_t phoff = le32(d.data() + 28), shoff = le32(d.data() + 32);
    const uint32_t phent = le16(d.data() + 42), phnum = le16(d.data() + 44);
    const uint32_t shent = le16(d.data() + 46), shnum = le16(d.data() + 48);
    bool primeira = true;
    for (uint32_t i = 0; i < phnum && phent >= 32; i++) {
        const size_t o = phoff + (size_t)i * phent;
        if (o + 32 > d.size()) break;
        if (le32(d.data() + o) != 1) continue;  // PT_LOAD
        if (primeira) x.carga = le32(d.data() + o + 8);
        primeira = false;
        x.tamanho += le32(d.data() + o + 20);  // memsz
    }
    // IRX: a seção .iopmod (tipo 0x70000080) tem o nome do módulo.
    for (uint32_t i = 0; i < shnum && shent >= 40; i++) {
        const size_t o = shoff + (size_t)i * shent;
        if (o + 40 > d.size()) break;
        if (le32(d.data() + o + 4) != 0x70000080) continue;
        const uint32_t off = le32(d.data() + o + 16), tam = le32(d.data() + o + 20);
        if (off + 26 < d.size() && tam > 26) {
            x.gp = le32(d.data() + off + 8);
            x.nome = campo(d.data() + off + 26, std::min<size_t>(tam - 26, d.size() - off - 26));
        }
    }
    return true;
}

bool ler_psx_exe(const std::vector<uint8_t>& d, Executavel& x) {
    if (d.size() < 0x800 || std::memcmp(d.data(), "PS-X EXE", 8) != 0) return false;
    x.tipo = "PS-X EXE";
    x.entrada = le32(d.data() + 0x10);
    x.gp = le32(d.data() + 0x14);
    x.carga = le32(d.data() + 0x18);
    x.tamanho = le32(d.data() + 0x1C);
    return true;
}

// SYSTEM.CNF: "BOOT = cdrom:\SLUS_000.67;1" (PS1) ou "BOOT2 = cdrom0:\SLUS_203.12;1" (PS2).
bool ler_cnf(const std::vector<uint8_t>& d, std::string& boot, bool& ps2, std::string& vmode) {
    std::string t(d.begin(), d.end()), l;
    ps2 = false;
    for (size_t i = 0; i <= t.size(); i++) {
        if (i == t.size() || t[i] == '\n') {
            const auto ig = l.find('=');
            if (ig != std::string::npos) {
                const std::string k = maiusculas(aparar(l.substr(0, ig)));
                std::string v = aparar(l.substr(ig + 1));
                if (k == "BOOT2" || (k == "BOOT" && boot.empty())) {
                    ps2 = ps2 || k == "BOOT2";
                    if (auto p = v.find(':'); p != std::string::npos) v = v.substr(p + 1);
                    while (!v.empty() && (v[0] == '\\' || v[0] == '/')) v.erase(0, 1);
                    if (auto p = v.find(';'); p != std::string::npos) v.erase(p);
                    boot = aparar(v);
                }
                if (k == "VMODE") vmode = v;
            }
            l.clear();
        } else if (t[i] != '\r') {
            l += t[i];
        }
    }
    return !boot.empty();
}

// "SLUS_203.12" -> "SLUS-20312"
std::string serial_de(const std::string& arq) {
    std::string base = arq;
    if (auto p = base.find_last_of("/\\"); p != std::string::npos) base = base.substr(p + 1);
    std::string r;
    for (char c : base) {
        if (c == '_' || c == '-') r += '-';
        else if (c != '.') r += c;
    }
    if (r.size() < 8 || r[4] != '-') return {};
    return maiusculas(r);
}

// IOPRP*.IMG: arquivo ROMDIR (entradas de 16 bytes: nome[10], ext u16, tamanho u32), módulos alinhados a 16.
void ler_ioprp(const std::vector<uint8_t>& d, const std::string& caminho, InfoJogo& j) {
    if (d.size() < 32 || std::memcmp(d.data(), "RESET", 5) != 0) return;
    size_t pos = 0;
    for (size_t e = 0; e + 16 <= d.size() && d[e]; e += 16) {
        const std::string nome = campo(d.data() + e, 10);
        const uint32_t tam = le32(d.data() + e + 12);
        if (pos + tam > d.size()) break;
        if (tam >= 52 && std::memcmp(d.data() + pos, "\x7F" "ELF", 4) == 0) {
            Executavel x;
            std::vector<uint8_t> m(d.begin() + pos, d.begin() + pos + tam);
            if (ler_elf(m, x)) {
                x.caminho = caminho + ":" + nome;
                if (x.nome.empty()) x.nome = nome;
                j.executaveis.push_back(x);
            }
        }
        pos = (pos + tam + 15) & ~size_t(15);
    }
}

// PARAM.SFO do PSP.
void ler_sfo(const std::vector<uint8_t>& d, InfoJogo& j) {
    if (d.size() < 20 || std::memcmp(d.data(), "\0PSF", 4) != 0) return;
    const uint32_t chaves = le32(d.data() + 8), dados = le32(d.data() + 12), n = le32(d.data() + 16);
    for (uint32_t i = 0; i < n && 20 + i * 16 + 16 <= d.size(); i++) {
        const uint8_t* e = d.data() + 20 + i * 16;
        const uint32_t ko = chaves + le16(e), dl = le32(e + 4), dof = dados + le32(e + 12);
        if (ko >= d.size() || dof + dl > d.size()) continue;
        const std::string k((const char*)d.data() + ko, strnlen((const char*)d.data() + ko, d.size() - ko));
        const std::string v = campo(d.data() + dof, dl);
        if (k == "DISC_ID") j.serial = v;
        else if (k == "TITLE") j.titulo = v;
    }
}

// S5: N64, DS e 3DS. Só o cabeçalho (o jogo pode ter gigabytes).
bool ler_n64(std::vector<uint8_t> r, InfoJogo& j, std::string& erro) {
    if (r.size() < 0x40) return erro = "arquivo de N64 cortado", false;
    // A ordem dos bytes muda com o aparelho que copiou o cartucho; o primeiro número diz qual é.
    const char* ordem = "ordem do cartucho";
    if (r[0] == 0x37 && r[1] == 0x80) {
        for (size_t i = 0; i + 1 < r.size(); i += 2) std::swap(r[i], r[i + 1]);
        ordem = "bytes trocados aos pares";
    } else if (r[0] == 0x40 && r[3] == 0x80) {
        for (size_t i = 0; i + 3 < r.size(); i += 4) std::swap(r[i], r[i + 3]), std::swap(r[i + 1], r[i + 2]);
        ordem = "palavras ao contrário";
    }
    if (r[0] != 0x80 || r[1] != 0x37) return erro = "cabeçalho de N64 não encontrado", false;
    j.sistema = "n64", j.cpu = "vr4300", j.formato = std::string("N64, ") + ordem;
    j.titulo = campo(r.data() + 0x20, 20);
    if (const std::string cod = campo(r.data() + 0x3B, 4); !cod.empty()) j.serial = "NUS-" + cod;
    j.entradas.push_back({"início", (uint32_t)r[8] << 24 | (uint32_t)r[9] << 16 | (uint32_t)r[10] << 8 | r[11]});
    return true;
}
bool ler_nds(const std::vector<uint8_t>& r, InfoJogo& j, std::string& erro) {
    // O endereço do logotipo e a soma dele são sempre os mesmos.
    if (r.size() < 0x160 || r[0x15C] != 0x56 || r[0x15D] != 0xCF) return erro = "cabeçalho de DS não encontrado", false;
    j.sistema = "nds", j.cpu = "arm946e-s", j.formato = "Nintendo DS";
    j.titulo = campo(r.data(), 12);
    if (const std::string cod = campo(r.data() + 12, 4); !cod.empty()) j.serial = "NTR-" + cod;
    j.entradas.push_back({"ARM9", le32(r.data() + 0x24)});
    j.entradas.push_back({"ARM7", le32(r.data() + 0x34)});
    return true;
}
bool ler_3ds(const std::vector<uint8_t>& r, InfoJogo& j, std::string& erro) {
    if (r.size() < 0x200 || std::memcmp(r.data() + 0x100, "NCSD", 4) != 0) return erro = "cabeçalho de 3DS (NCSD) não encontrado", false;
    j.sistema = "3ds", j.cpu = "arm11", j.formato = "Nintendo 3DS";
    const uint64_t p = (uint64_t)le32(r.data() + 0x120) * 0x200;
    if (p + 0x200 <= r.size() && !std::memcmp(r.data() + p + 0x100, "NCCH", 4)) {
        j.serial = campo(r.data() + p + 0x150, 16);
        if (!(r[p + 0x18F] & 4)) j.avisos.push_back("jogo criptografado: o RH-Emu não traz chaves");
    }
    return true;
}
bool so_cabecalho(const std::string& sistema) { return sistema == "n64" || sistema == "nds" || sistema == "3ds"; }

}  // namespace

std::string sistema_pela_extensao(const std::string& caminho) { return sistema_do_caminho(caminho); }

std::string fase_do_tradutor(const std::string& s) {
    const Sistema* x = sistema_por_id(s);
    if (!x) return "sem fase";
    if (x->nucleo) return "pronto";
    if (x->tradutor) return std::string("tradutor pronto; ") + x->fase;
    return x->fase;
}

bool ler_cartucho(const std::string& ext, const std::vector<uint8_t>& rom, InfoJogo& j, std::string& erro) {
    j = InfoJogo();
    std::string e = ext;
    for (char& x : e)
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
    bool ok;
    if (e == ".nes") ok = ler_nes(rom, j, erro);
    else if (e == ".sfc" || e == ".smc") ok = ler_snes(rom, j, erro);
    else if (e == ".gba") ok = ler_gba(rom, j, erro);
    else if (e == ".gb" || e == ".gbc" || e == ".cgb") ok = ler_gb(rom, j, erro);
    else if (e == ".sms" || e == ".gg") ok = ler_sms(rom, e, j, erro);
    else if (e == ".md" || e == ".gen" || e == ".smd" || e == ".bin") ok = ler_md(rom, e, j, erro);
    else if (e == ".z64" || e == ".n64" || e == ".v64") ok = ler_n64(rom, j, erro);
    else if (e == ".nds") ok = ler_nds(rom, j, erro);
    else if (e == ".3ds" || e == ".cci") ok = ler_3ds(rom, j, erro);
    else {
        erro = "extensão de cartucho desconhecida: " + ext;
        return false;
    }
    if (ok) {  // S4: a CPU tem tradutor de entrada (a tabela de sistemas diz)
        const Sistema* x = sistema_por_id(j.sistema);
        j.tem_tradutor = x && x->tradutor;
    }
    return ok;
}

bool ler_disco(Disco& d, InfoJogo& j, std::string& erro) {
    j = InfoJogo();
    j.formato = d.formato();
    uint8_t s0[2048] = {};
    d.ler_setor(d.base_lba(), s0);
    const bool tem_iso = d.iso(erro);
    // Saturn: cabeçalho no setor 0.
    if (std::memcmp(s0, "SEGA SEGASATURN ", 16) == 0) {
        j.sistema = "saturn";
        j.cpu = "sh2";
        j.serial = campo(s0 + 0x20, 10);
        j.titulo = campo(s0 + 0x60, 112);
        j.regiao = campo(s0 + 0x40, 10);
        const uint32_t end = be32(s0 + 0xF0), tam = be32(s0 + 0xF4);
        j.entradas.push_back({"1st read", end});
        Executavel x;
        x.tipo = "binário";
        x.carga = x.entrada = end;
        x.tamanho = tam;
        x.principal = true;
        std::vector<Disco::Arquivo> todos;
        if (tem_iso && d.listar(todos, 64)) {  // o "1st read" é o primeiro arquivo da raiz
            for (auto& a : todos)
                if (!a.pasta && a.caminho.find('/') == std::string::npos) {
                    x.caminho = a.caminho;
                    if (!x.tamanho) x.tamanho = a.tamanho;
                    break;
                }
        }
        j.executaveis.push_back(x);
        erro.clear();
        return true;
    }
    // Dreamcast: IP.BIN no primeiro setor da área de alta densidade.
    if (std::memcmp(s0, "SEGA SEGAKATANA ", 16) == 0) {
        j.sistema = "dc";
        j.cpu = "sh4";
        j.serial = campo(s0 + 0x40, 10);
        j.titulo = campo(s0 + 0x80, 128);
        const std::string boot = campo(s0 + 0x60, 16);
        j.entradas.push_back({"IP.BIN (bootstrap)", 0x8C008300});
        j.entradas.push_back({"1st read", 0x8C010000});
        Executavel x;
        x.caminho = boot;
        x.tipo = "binário";
        x.carga = x.entrada = 0x8C010000;
        x.principal = true;
        Disco::Arquivo a;
        if (tem_iso && d.achar(boot, a)) x.tamanho = a.tamanho;
        else x.aviso = "arquivo de boot não achado no ISO 9660";
        j.executaveis.push_back(x);
        erro.clear();
        return true;
    }
    if (!tem_iso) return false;
    erro.clear();
    Disco::Arquivo a;
    // PSP (UMD)
    if (d.achar("PSP_GAME/PARAM.SFO", a)) {
        j.sistema = "psp";
        j.cpu = "allegrex";
        std::vector<uint8_t> sfo;
        if (d.ler_arquivo(a, sfo, 1 << 20)) ler_sfo(sfo, j);
        for (const char* c : {"PSP_GAME/SYSDIR/BOOT.BIN", "PSP_GAME/SYSDIR/EBOOT.BIN"}) {
            Disco::Arquivo b;
            if (!d.achar(c, b)) continue;
            std::vector<uint8_t> e;
            d.ler_arquivo(b, e, 4096);
            Executavel x;
            x.caminho = c;
            x.tamanho = b.tamanho;
            if (ler_elf(e, x)) {
                x.principal = j.entradas.empty();
                if (x.principal) j.entradas.push_back({"início", x.entrada});
            } else if (e.size() >= 4 && std::memcmp(e.data(), "~PSP", 4) == 0) {
                x.tipo = "PRX criptografado";   // o núcleo abre na memória (D-375); o cabeçalho diz onde ele começa
                if (e.size() >= 0x34) x.entrada = le32(e.data() + 0x30);
                x.principal = j.entradas.empty();
                if (x.principal) j.entradas.push_back({"início", x.entrada});
            } else {
                x.tipo = "binário";
                x.aviso = "sem cabeçalho ELF (vazio ou zerado)";
            }
            j.executaveis.push_back(x);
        }
        if (j.entradas.empty()) j.avisos.push_back("nenhum executável legível no disco");
        return true;
    }
    // PS1 e PS2: SYSTEM.CNF
    std::string boot, vmode;
    bool ps2 = false;
    if (d.achar("SYSTEM.CNF", a)) {
        std::vector<uint8_t> cnf;
        if (d.ler_arquivo(a, cnf, 4096)) ler_cnf(cnf, boot, ps2, vmode);
    }
    if (boot.empty() && d.achar("PSX.EXE", a)) boot = "PSX.EXE";
    if (boot.empty()) {
        erro = "disco sem SYSTEM.CNF, PSX.EXE, PARAM.SFO nem cabeçalho SEGA: sistema desconhecido";
        return false;
    }
    j.sistema = ps2 ? "ps2" : "ps1";
    j.cpu = ps2 ? "ee" : "r3000";
    j.tem_tradutor = true;  // S4: MIPS R3000A; S6: EE
    j.titulo = d.id_volume();
    j.serial = serial_de(boot);
    j.regiao = vmode;
    Executavel x;
    x.caminho = boot;
    x.principal = true;
    if (d.achar(boot, a)) {
        std::vector<uint8_t> e;
        d.ler_arquivo(a, e, 4096);
        const bool ok = ps2 ? ler_elf(e, x) : (ler_psx_exe(e, x) || ler_elf(e, x));
        if (ok) j.entradas.push_back({"início", x.entrada});
        else x.aviso = "cabeçalho do executável não reconhecido";
        if (!x.tamanho) x.tamanho = a.tamanho;
    } else {
        x.aviso = "executável indicado no SYSTEM.CNF não está no disco";
    }
    j.executaveis.push_back(x);
    // Os outros executáveis do disco: no PS2, os módulos do IOP (.IRX, soltos ou num IOPRP*.IMG) e outros
    // ELF; no PS1, outros PS-X EXE.
    std::vector<Disco::Arquivo> todos;
    d.listar(todos, 20000);
    for (const auto& f : todos) {
        if (f.pasta || maiusculas(f.caminho) == maiusculas(boot)) continue;
        const std::string up = maiusculas(f.caminho);
        const auto ponto = up.find_last_of('.');
        const std::string ex = ponto == std::string::npos ? "" : up.substr(ponto);
        const auto barra = up.find_last_of('/');
        const std::string nome = barra == std::string::npos ? up : up.substr(barra + 1);
        if (ps2 && nome.rfind("IOPRP", 0) == 0 && ex == ".IMG") {
            std::vector<uint8_t> img;
            if (d.ler_arquivo(f, img, 8u << 20)) ler_ioprp(img, f.caminho, j);
            continue;
        }
        if (ex != ".IRX" && ex != ".ELF" && ex != ".EXE" && ex != ".BIN") continue;
        std::vector<uint8_t> e;
        if (!d.ler_arquivo(f, e, ps2 ? 64u << 10 : 4096)) continue;
        Executavel y;
        y.caminho = f.caminho;
        y.tamanho = f.tamanho;
        if (ler_elf(e, y) || (!ps2 && ler_psx_exe(e, y))) j.executaveis.push_back(y);
    }
    return true;
}

std::string codigo_do_jogo(const std::string& pedido, const std::string& sistema) {
    std::string erro;
    InfoJogo j;
    const Sistema* x = sistema_por_id(sistema);
    if (!x || !x->disco) {
        if (!ler_jogo(pedido, j, erro)) return {};
        const size_t t = j.serial.find('-');   // NUS-, NTR-, AGB-: sem a parte que é igual em todos
        return t == 3 && (sistema == "n64" || sistema == "nds" || sistema == "gba") ? j.serial.substr(4) : j.serial;
    }
    const std::string caminho = pacote::jogo(pedido);
    Disco d;
    Disco::Arquivo a;
    std::vector<uint8_t> v;
    uint8_t s0[2048] = {};
    if (!d.abrir(caminho, erro)) {   // .pbp do PSP: o PARAM.SFO vem logo depois do cabeçalho
        const auto f = abrir_fonte(caminho, erro);
        if (!f || f->ler(0, s0, 40) != 40 || std::memcmp(s0, "\0PBP", 4)) return {};
        const uint32_t ini = le32(s0 + 8), fim = le32(s0 + 12);
        if (fim <= ini || fim - ini > 1 << 20) return {};
        v.resize(fim - ini);
        if (f->ler(ini, v.data(), v.size()) == v.size()) ler_sfo(v, j);
        return j.serial;
    }
    d.ler_setor(d.base_lba(), s0);
    if (!std::memcmp(s0, "SEGA SEGASATURN ", 16)) return campo(s0 + 0x20, 10);
    if (!std::memcmp(s0, "SEGA SEGAKATANA ", 16)) return campo(s0 + 0x40, 10);
    if (!d.iso(erro)) return {};
    if (d.achar("PSP_GAME/PARAM.SFO", a)) {
        if (d.ler_arquivo(a, v, 1 << 20)) ler_sfo(v, j);
        return j.serial;
    }
    std::string boot, vmode;
    bool ps2 = false;
    if (d.achar("SYSTEM.CNF", a) && d.ler_arquivo(a, v, 4096)) ler_cnf(v, boot, ps2, vmode);
    return serial_de(boot);
}

std::string sistema_do_disco(const std::string& pedido) {
    const pacote::SoOlhar so_olhar;
    const std::string caminho = pacote::jogo(pedido);   // o primeiro disco de um .m3u, ou o jogo dentro de um pacote
    Disco d;
    std::string erro;
    uint8_t s0[2048] = {};
    if (!d.abrir(caminho, erro)) {
        const auto f = abrir_fonte(caminho, erro);   // um .pbp sem disco do PS1 dentro é um programa do PSP
        return f && f->ler(0, s0, 4) == 4 && !std::memcmp(s0, "\0PBP", 4) ? "psp" : "";
    }
    d.ler_setor(d.base_lba(), s0);
    if (!std::memcmp(s0, "SEGA SEGASATURN ", 16)) return "saturn";
    if (!std::memcmp(s0, "SEGA SEGAKATANA ", 16)) return "dc";
    if (!d.iso(erro)) return {};
    Disco::Arquivo a;
    if (d.achar("PSP_GAME/PARAM.SFO", a)) return "psp";
    std::vector<uint8_t> cnf;
    if (d.achar("SYSTEM.CNF", a) && d.ler_arquivo(a, cnf, 2048))
        return maiusculas(std::string(cnf.begin(), cnf.end())).find("BOOT2") != std::string::npos ? "ps2" : "ps1";
    return d.achar("PSX.EXE", a) ? "ps1" : "";
}

bool ler_jogo(const std::string& pedido, InfoJogo& j, std::string& erro) {
    const std::string caminho = pacote::jogo(pedido, &erro);
    if (caminho.empty()) return false;
    const std::string s = sistema_pela_extensao(caminho);
    if (s.empty()) {
        erro = "extensão desconhecida";
        return false;
    }
    if (s == "ps1" && ext_de(caminho) == ".exe") {  // PS-X EXE solto na pasta ps1/
        std::vector<uint8_t> d;
        if (!ler_arquivo(caminho, d, erro)) return false;
        Executavel x;
        if (!ler_psx_exe(d, x)) {
            erro = "não é um PS-X EXE";
            return false;
        }
        j = InfoJogo();
        j.sistema = "ps1";
        j.cpu = "r3000";
        j.formato = "PS-X EXE";
        j.tem_tradutor = true;
        x.caminho = caminho;
        x.principal = true;
        j.entradas.push_back({"início", x.entrada});
        j.executaveis.push_back(x);
        return true;
    }
    const Sistema* sis = sistema_por_id(s);
    if (sis && !sis->disco) {
        // A extensão do sistema decide o leitor (um .bin na pasta md/ é cartucho de Mega Drive).
        std::string e = ext_de(caminho);
        if (e == ".bin") e = std::string(sis->extensoes).substr(0, std::string(sis->extensoes).find(' '));
        std::vector<uint8_t> rom;
        if (so_cabecalho(s)) {
            if (pacote::dentro(caminho)) {
                if (!pacote::ler_inteiro(caminho, rom, erro, 0x8000)) return false;
            } else {
                const auto f = abrir_fonte(caminho, erro);
                if (!f) return false;
                rom.resize(0x8000);
                rom.resize(f->ler(0, rom.data(), rom.size()));
            }
        } else if (!ler_arquivo(caminho, rom, erro)) {
            return false;
        }
        return ler_cartucho(e, rom, j, erro);
    }
    // .bin pode ser cartucho de Mega Drive ou disco: "SEGA" em $100 decide.
    if (ext_de(caminho) == ".bin") {
        std::string e2;
        Disco d;
        if (d.abrir(caminho, e2) && d.formato().find("2352") == std::string::npos) {
            uint8_t s0[2048];
            if (d.ler_setor(0, s0) && std::memcmp(s0 + 0x100, "SEGA", 4) == 0 && !d.iso(e2)) {
                std::vector<uint8_t> rom;
                if (!ler_arquivo(caminho, rom, erro)) return false;
                return ler_cartucho(".bin", rom, j, erro);
            }
        }
    }
    Disco d;
    if (!d.abrir(caminho, erro)) return false;
    return ler_disco(d, j, erro);
}

std::string descrever(const InfoJogo& j) {
    std::string s = j.sistema + " (" + j.formato + "), CPU " + j.cpu;
    if (!j.titulo.empty()) s += ", \"" + j.titulo + "\"";
    if (!j.serial.empty()) s += ", serial " + j.serial;
    s += ". Entradas:";
    for (const auto& e : j.entradas) s += " " + e.nome + "=" + hex(e.endereco, e.endereco > 0xFFFF ? 8 : 4);
    if (j.entradas.empty()) s += " nenhuma";
    if (!j.executaveis.empty()) {
        size_t irx = 0;
        for (const auto& x : j.executaveis) irx += x.tipo == "IRX";
        s += ". Executáveis: " + std::to_string(j.executaveis.size());
        if (irx) s += " (" + std::to_string(irx) + " módulos IRX)";
    }
    s += ". Tradutor: " + fase_do_tradutor(j.sistema) + ".";
    for (const auto& a : j.avisos) s += " Aviso: " + a + ".";
    return s;
}

}  // namespace rhemu::leitor
