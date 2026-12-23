// RH-Emu — testes do leitor de jogos, do Pré-converter e do Otimizar jogos (S3b).
//
//  1. Leitor: imagens montadas aqui (sem nenhum jogo de verdade): NES (vetores), SNES LoROM com e sem
//     cabeçalho de copiadora, GBA (desvio inicial), Mega Drive (.md e .smd intercalado), PS1 em ISO e em
//     BIN/CUE de 2352 bytes (BOOT do SYSTEM.CNF -> PS-X EXE), PS2 (BOOT2 -> ELF, módulos .IRX soltos e dentro
//     de um IOPRP*.IMG), PSP (PARAM.SFO, BOOT.BIN em ELF, EBOOT.BIN criptografado), Saturn ("1st read") e
//     Dreamcast em .gdi (IP.BIN e ISO 9660 no LBA 45000). Formatos ainda não lidos dão erro claro.
//  2. Descoberta num programa de verdade baixado (240p test suite, licença zlib): a pré-conversão acha a
//     maior parte dos blocos que o jogo roda em 600 quadros, e o jogo termina igual com e sem ela.
//  3. Pré-converter com pausa e retomada: o resultado é o mesmo de uma vez só.
//  4. O teste pedido: a ROM de estresse (UxROM, ~60 mil blocos, troca de banco) aberta sem e com
//     pré-conversão; pré-convertida, tem MENOS quadros acima de 33 ms nos primeiros quadros. Exigido no
//     ARM64 pelo qemu com a IR interpretada (como no teste "cache", D-65); no PC x86 só medido.
//  5. Otimizar jogos: um cache com blocos no nível rápido sai todo otimizado, e a sessão seguinte não manda
//     nada para a thread de tradução.
// Uso: teste_preconverter <pasta tests/externos> <pasta temporária> [quadros] [exigir|medir] [cpu]
//      (CI: 3.600 quadros = 1 minuto de jogo no ARM64 pelo qemu; 7.200 = 2 minutos no PC)
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../src/core/cpu6502/tradutor.hpp"
#include "../src/core/jit/cache_disco.hpp"
#include "../src/core/leitor/disco.hpp"
#include "../src/core/leitor/leitor.hpp"
#include "../src/core/nes/nes.hpp"
#include "rhemu/preconversao.hpp"
#include "rhemu/util.hpp"
#include "rom_estresse.hpp"

using namespace rhemu;
namespace fs = std::filesystem;

static int falhas = 0;
static std::string g_cpu;
#define CONFERE(c, ...)               \
    do {                              \
        if (!(c)) {                   \
            std::printf("FALHOU: ");  \
            std::printf(__VA_ARGS__); \
            std::printf("\n");        \
            falhas++;                 \
        }                             \
    } while (0)

static bool ler(const std::string& c, std::vector<uint8_t>& d) {
    std::ifstream f(c, std::ios::binary);
    if (!f) return false;
    d.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}
static void gravar(const std::string& c, const std::vector<uint8_t>& d) {
    std::ofstream f(c, std::ios::binary);
    f.write((const char*)d.data(), (std::streamsize)d.size());
}
static void gravar_texto(const std::string& c, const std::string& t) { gravar(c, std::vector<uint8_t>(t.begin(), t.end())); }

static void p16(std::vector<uint8_t>& d, size_t o, uint32_t v) { d[o] = (uint8_t)v; d[o + 1] = (uint8_t)(v >> 8); }
static void p32(std::vector<uint8_t>& d, size_t o, uint32_t v) {
    for (int k = 0; k < 4; k++) d[o + k] = (uint8_t)(v >> (8 * k));
}
static void b32(std::vector<uint8_t>& d, size_t o, uint32_t v) {
    for (int k = 0; k < 4; k++) d[o + k] = (uint8_t)(v >> (24 - 8 * k));
}
static void texto(std::vector<uint8_t>& d, size_t o, const std::string& t) { std::memcpy(d.data() + o, t.data(), t.size()); }

// ------------------------------------------------------------------ imagens de teste
// ELF de 32 bits little-endian: um PT_LOAD; IRX (tipo 0xFF80) com a seção .iopmod e o nome do módulo.
static std::vector<uint8_t> elf(uint32_t entrada, uint32_t carga, uint32_t tam, const std::string& modulo = "") {
    const bool irx = !modulo.empty();
    std::vector<uint8_t> d(irx ? 52 + 32 + 64 + 80 : 52 + 32 + 64, 0);
    texto(d, 0, "\x7F" "ELF");
    d[4] = 1; d[5] = 1; d[6] = 1;
    p16(d, 16, irx ? 0xFF80 : 2);
    p16(d, 18, 8);  // MIPS
    p32(d, 20, 1);
    p32(d, 24, entrada);
    p32(d, 28, 52);
    p16(d, 40, 52); p16(d, 42, 32); p16(d, 44, 1);
    p32(d, 52, 1);         // PT_LOAD
    p32(d, 52 + 4, 0x80);  // offset
    p32(d, 52 + 8, carga);
    p32(d, 52 + 16, tam);
    p32(d, 52 + 20, tam);
    if (irx) {
        const size_t io = 52 + 32;  // .iopmod
        p32(d, io + 4, entrada);
        p32(d, io + 8, 0x1234);
        texto(d, io + 26, modulo);
        const size_t sh = 52 + 32 + 64;
        p32(d, 32, (uint32_t)sh);
        p16(d, 46, 40); p16(d, 48, 2);
        p32(d, sh + 40 + 4, 0x70000080);
        p32(d, sh + 40 + 16, (uint32_t)io);
        p32(d, sh + 40 + 20, 26 + (uint32_t)modulo.size() + 1);
    }
    return d;
}

static std::vector<uint8_t> psx_exe(uint32_t pc, uint32_t carga) {
    std::vector<uint8_t> d(0x800 + 0x800, 0);
    texto(d, 0, "PS-X EXE");
    p32(d, 0x10, pc);
    p32(d, 0x14, 0x8001F000);
    p32(d, 0x18, carga);
    p32(d, 0x1C, 0x800);
    return d;
}

struct ArqIso { std::string caminho; std::vector<uint8_t> dados; };

// ISO 9660 mínimo: descritor primário no setor base+16, uma pasta por setor, arquivos em seguida.
static std::vector<uint8_t> montar_iso(const std::vector<ArqIso>& arqs, uint32_t base = 0, const std::vector<uint8_t>& setor0 = {}) {
    std::vector<std::string> pastas = {""};
    for (auto& a : arqs)
        for (size_t p = a.caminho.find('/'); p != std::string::npos; p = a.caminho.find('/', p + 1))
            if (std::find(pastas.begin(), pastas.end(), a.caminho.substr(0, p)) == pastas.end())
                pastas.push_back(a.caminho.substr(0, p));
    std::map<std::string, uint32_t> lba;
    uint32_t prox = 18;
    for (auto& p : pastas) lba[p] = base + prox++;
    std::vector<uint32_t> lba_arq;
    for (auto& a : arqs) {
        lba_arq.push_back(base + prox);
        prox += std::max<uint32_t>(1, (uint32_t)((a.dados.size() + 2047) / 2048));
    }
    std::vector<uint8_t> img((size_t)prox * 2048, 0);
    if (!setor0.empty()) std::memcpy(img.data(), setor0.data(), std::min<size_t>(2048, setor0.size()));
    auto registro = [](std::vector<uint8_t>& d, size_t o, const std::string& nome, uint32_t l, uint32_t tam, bool pasta) {
        const size_t n = 33 + nome.size() + ((nome.size() % 2) == 0 ? 1 : 0);
        d[o] = (uint8_t)n;
        p32(d, o + 2, l);
        b32(d, o + 6, l);
        p32(d, o + 10, tam);
        b32(d, o + 14, tam);
        d[o + 25] = pasta ? 2 : 0;
        d[o + 28] = 1;
        d[o + 32] = (uint8_t)nome.size();
        std::memcpy(d.data() + o + 33, nome.data(), nome.size());
        return n;
    };
    // PVD e terminador
    uint8_t* pvd = img.data() + 16 * 2048;
    pvd[0] = 1;
    std::memcpy(pvd + 1, "CD001", 5);
    pvd[6] = 1;
    std::memset(pvd + 8, ' ', 64);
    std::memcpy(pvd + 8, "PLAYSTATION", 11);
    std::memcpy(pvd + 40, "RHEMU_TESTE", 11);
    {
        std::vector<uint8_t> r(34, 0);
        registro(r, 0, std::string(1, '\0'), lba[""], 2048, true);
        std::memcpy(pvd + 156, r.data(), 34);
    }
    uint8_t* fim = img.data() + 17 * 2048;
    fim[0] = 255;
    std::memcpy(fim + 1, "CD001", 5);
    for (auto& p : pastas) {
        std::vector<uint8_t> d(2048, 0);
        size_t o = 0;
        o += registro(d, o, std::string(1, '\0'), lba[p], 2048, true);
        o += registro(d, o, std::string(1, '\1'), lba[""], 2048, true);
        for (size_t i = 0; i < arqs.size(); i++) {
            const auto& c = arqs[i].caminho;
            const auto b = c.find_last_of('/');
            if ((b == std::string::npos ? "" : c.substr(0, b)) == p)
                o += registro(d, o, (b == std::string::npos ? c : c.substr(b + 1)) + ";1", lba_arq[i], (uint32_t)arqs[i].dados.size(), false);
        }
        for (auto& q : pastas) {
            if (q.empty()) continue;
            const auto b = q.find_last_of('/');
            if ((b == std::string::npos ? "" : q.substr(0, b)) == p)
                o += registro(d, o, b == std::string::npos ? q : q.substr(b + 1), lba[q], 2048, true);
        }
        std::memcpy(img.data() + (size_t)(lba[p] - base) * 2048, d.data(), 2048);
    }
    for (size_t i = 0; i < arqs.size(); i++)
        std::memcpy(img.data() + (size_t)(lba_arq[i] - base) * 2048, arqs[i].dados.data(), arqs[i].dados.size());
    return img;
}

// Setores de 2048 -> 2352 (modo 1: dados em 16; modo 2 forma 1: em 24).
static std::vector<uint8_t> cru(const std::vector<uint8_t>& iso, int modo) {
    std::vector<uint8_t> r(iso.size() / 2048 * 2352, 0);
    for (size_t s = 0; s < iso.size() / 2048; s++) {
        uint8_t* o = r.data() + s * 2352;
        o[0] = 0;
        std::memset(o + 1, 0xFF, 10);
        o[11] = 0;
        o[15] = (uint8_t)modo;
        std::memcpy(o + (modo == 2 ? 24 : 16), iso.data() + s * 2048, 2048);
    }
    return r;
}

static std::vector<uint8_t> sfo(const std::string& id, const std::string& titulo) {
    const std::string chaves = std::string("DISC_ID\0TITLE\0", 14);
    std::vector<uint8_t> d(20 + 32 + 16 + 64, 0);
    texto(d, 0, std::string("\0PSF", 4));
    p32(d, 4, 0x101);
    p32(d, 8, 20 + 32);
    p32(d, 12, 20 + 32 + 16);
    p32(d, 16, 2);
    // entrada 0: DISC_ID
    p16(d, 20, 0); p16(d, 22, 0x0204); p32(d, 24, (uint32_t)id.size() + 1); p32(d, 28, 16); p32(d, 32, 0);
    // entrada 1: TITLE
    p16(d, 36, 8); p16(d, 38, 0x0204); p32(d, 40, (uint32_t)titulo.size() + 1); p32(d, 44, 64); p32(d, 48, 16);
    texto(d, 52, chaves);
    texto(d, 68, id);
    texto(d, 84, titulo);
    return d;
}

static bool tem_entrada(const leitor::InfoJogo& j, const std::string& nome, uint32_t end) {
    for (auto& e : j.entradas)
        if (e.nome == nome && e.endereco == end) return true;
    return false;
}

static void teste_leitor(const std::string& externos, const std::string& tmp) {
    std::printf("== 1. leitor de jogos ==\n");
    const std::string d = tmp + "/leitor";
    fs::remove_all(d);
    fs::create_directories(d);
    leitor::InfoJogo j;
    std::string erro;

    // NES: a ROM de estresse (vetores no banco fixo).
    gravar(d + "/estresse.nes", rom_estresse());
    CONFERE(leitor::ler_jogo(d + "/estresse.nes", j, erro), "NES: %s", erro.c_str());
    CONFERE(j.sistema == "nes" && j.cpu == "2a03" && j.tem_tradutor, "NES: sistema %s", j.sistema.c_str());
    CONFERE(tem_entrada(j, "reset", 0xC000) && tem_entrada(j, "nmi", 0xC200), "NES: vetores errados");
    std::printf("   %s\n", leitor::descrever(j).c_str());
    std::vector<uint8_t> pee;
    if (ler(externos + "/240pee.nes", pee)) {
        CONFERE(leitor::ler_cartucho(".nes", pee, j, erro), "240pee: %s", erro.c_str());
        std::printf("   240pee: %s\n", leitor::descrever(j).c_str());
    }

    // SNES LoROM: cabeçalho em $7FC0, vetores do modo emulação e nativo.
    std::vector<uint8_t> sfc(0x10000, 0xFF);
    texto(sfc, 0x7FC0, "RH-EMU TESTE SNES    ");
    sfc[0x7FD5] = 0x20;
    p16(sfc, 0x7FDC, 0x1234);
    p16(sfc, 0x7FDE, 0x1234 ^ 0xFFFF);
    p16(sfc, 0x7FFC, 0x8000);  // reset (emulação)
    p16(sfc, 0x7FEA, 0x8100);  // nmi (nativo)
    gravar(d + "/teste.sfc", sfc);
    CONFERE(leitor::ler_jogo(d + "/teste.sfc", j, erro), "SNES: %s", erro.c_str());
    CONFERE(j.sistema == "snes" && j.formato.find("LoROM") != std::string::npos, "SNES: formato %s", j.formato.c_str());
    CONFERE(j.titulo == "RH-EMU TESTE SNES" && tem_entrada(j, "reset", 0x8000) && tem_entrada(j, "nmi (nativo)", 0x8100),
            "SNES: título \"%s\" ou vetores errados", j.titulo.c_str());
    std::vector<uint8_t> smc(512, 0);
    smc.insert(smc.end(), sfc.begin(), sfc.end());
    gravar(d + "/teste.smc", smc);
    CONFERE(leitor::ler_jogo(d + "/teste.smc", j, erro) && tem_entrada(j, "reset", 0x8000), "SNES com cabeçalho de 512 bytes");

    // GBA: B para $080000C0.
    std::vector<uint8_t> gba(0x200, 0);
    p32(gba, 0, 0xEA00002E);
    texto(gba, 0xA0, "RHEMU TESTE");
    texto(gba, 0xAC, "RHTE");
    gba[0xB2] = 0x96;
    gravar(d + "/teste.gba", gba);
    CONFERE(leitor::ler_jogo(d + "/teste.gba", j, erro), "GBA: %s", erro.c_str());
    CONFERE(j.sistema == "gba" && j.serial == "AGB-RHTE" && tem_entrada(j, "desvio inicial", 0x080000C0), "GBA: entrada errada");

    // Mega Drive: PC inicial $200; e o mesmo em .smd intercalado.
    std::vector<uint8_t> md(0x4000, 0);
    b32(md, 0, 0x00FFFE00);
    b32(md, 4, 0x200);
    b32(md, 0x78, 0x300);
    b32(md, 0x70, 0x380);
    texto(md, 0x100, "SEGA MEGA DRIVE ");
    texto(md, 0x150, "RH-EMU TESTE MEGA DRIVE");
    texto(md, 0x180, "GM 00000000-00");
    gravar(d + "/teste.md", md);
    CONFERE(leitor::ler_jogo(d + "/teste.md", j, erro), "MD: %s", erro.c_str());
    CONFERE(j.sistema == "md" && tem_entrada(j, "reset (PC inicial)", 0x200) && tem_entrada(j, "vblank (nível 6)", 0x300),
            "MD: vetores errados");
    std::vector<uint8_t> smd(512 + 0x4000, 0);
    smd[1] = 3; smd[8] = 0xAA; smd[9] = 0xBB;
    for (size_t i = 0; i < 8192; i++) {
        smd[512 + i] = md[i * 2 + 1];
        smd[512 + 8192 + i] = md[i * 2];
    }
    gravar(d + "/teste.smd", smd);
    CONFERE(leitor::ler_jogo(d + "/teste.smd", j, erro) && tem_entrada(j, "reset (PC inicial)", 0x200) &&
                j.formato.find(".smd") != std::string::npos, "MD .smd: %s", erro.c_str());

    // PS1: SYSTEM.CNF -> SLUS_000.01 (PS-X EXE), em ISO e em BIN/CUE de 2352 (modo 2).
    const std::vector<ArqIso> ps1 = {{"SYSTEM.CNF", std::vector<uint8_t>()}, {"SLUS_000.01", psx_exe(0x80010000, 0x80010000)},
                                     {"DADOS/OUTRO.EXE", psx_exe(0x80020000, 0x80020000)}};
    auto ps1b = ps1;
    const std::string cnf1 = "BOOT = cdrom:\\SLUS_000.01;1\r\nTCB = 4\r\nEVENT = 10\r\nSTACK = 801FFFF0\r\n";
    ps1b[0].dados.assign(cnf1.begin(), cnf1.end());
    const auto iso1 = montar_iso(ps1b);
    gravar(d + "/ps1.iso", iso1);
    CONFERE(leitor::ler_jogo(d + "/ps1.iso", j, erro), "PS1 ISO: %s", erro.c_str());
    CONFERE(j.sistema == "ps1" && j.serial == "SLUS-00001" && tem_entrada(j, "início", 0x80010000) && j.executaveis.size() == 2,
            "PS1 ISO: sistema %s serial %s entradas %zu executáveis %zu", j.sistema.c_str(), j.serial.c_str(), j.entradas.size(),
            j.executaveis.size());
    std::printf("   PS1: %s\n", leitor::descrever(j).c_str());
    gravar(d + "/ps1 (faixa 1).bin", cru(iso1, 2));
    gravar_texto(d + "/ps1.cue", "FILE \"ps1 (faixa 1).bin\" BINARY\r\n  TRACK 01 MODE2/2352\r\n    INDEX 01 00:00:00\r\n");
    CONFERE(leitor::ler_jogo(d + "/ps1.cue", j, erro) && j.sistema == "ps1" && tem_entrada(j, "início", 0x80010000) &&
                j.formato.find("CUE") != std::string::npos, "PS1 CUE/BIN: %s (%s)", erro.c_str(), j.formato.c_str());
    gravar(d + "/ps1cru.bin", cru(iso1, 2));
    CONFERE(leitor::ler_jogo(d + "/ps1cru.bin", j, erro) && j.sistema == "ps1", "PS1 .bin sem .cue: %s", erro.c_str());

    // PS2: BOOT2 -> ELF; módulos IRX soltos e num IOPRP300.IMG (ROMDIR).
    std::vector<uint8_t> ioprp(16 * 4, 0);
    const auto cdvd = elf(0x100, 0, 0x2000, "cdvdman");
    texto(ioprp, 0, "RESET");
    p32(ioprp, 12, 0);
    texto(ioprp, 16, "ROMDIR");
    p32(ioprp, 28, 48);
    texto(ioprp, 32, "CDVDMAN");
    p32(ioprp, 44, (uint32_t)cdvd.size());
    // dados: RESET (0 bytes) + ROMDIR (48 bytes: as 3 entradas) + CDVDMAN
    std::vector<uint8_t> img(ioprp.begin(), ioprp.begin() + 48);
    img.insert(img.end(), cdvd.begin(), cdvd.end());
    const std::string cnf2 = "BOOT2 = cdrom0:\\SLUS_200.02;1\nVER = 1.00\nVMODE = NTSC\n";
    const std::vector<ArqIso> ps2 = {{"SYSTEM.CNF", std::vector<uint8_t>(cnf2.begin(), cnf2.end())},
                                     {"SLUS_200.02", elf(0x00100008, 0x00100000, 0x40000)},
                                     {"IOP/SIO2MAN.IRX", elf(0x40, 0, 0x1000, "sio2man")},
                                     {"IOP/PADMAN.IRX", elf(0x44, 0, 0x1800, "padman")},
                                     {"IOP/IOPRP300.IMG", img},
                                     {"MODULOS/OVERLAY.ELF", elf(0x00300000, 0x00300000, 0x1000)}};
    gravar(d + "/ps2.iso", montar_iso(ps2));
    CONFERE(leitor::ler_jogo(d + "/ps2.iso", j, erro), "PS2: %s", erro.c_str());
    size_t irx = 0;
    bool cdvdman = false, sio2man = false;
    for (auto& x : j.executaveis) {
        irx += x.tipo == "IRX";
        cdvdman = cdvdman || (x.nome == "cdvdman" && x.caminho == "IOP/IOPRP300.IMG:CDVDMAN");
        sio2man = sio2man || (x.nome == "sio2man" && x.entrada == 0x40);
    }
    CONFERE(j.sistema == "ps2" && j.cpu == "ee" && j.serial == "SLUS-20002" && tem_entrada(j, "início", 0x00100008) &&
                j.regiao == "NTSC", "PS2: sistema %s serial %s", j.sistema.c_str(), j.serial.c_str());
    CONFERE(irx == 3 && cdvdman && sio2man && j.executaveis.size() == 5, "PS2: %zu IRX, %zu executáveis (cdvdman %d sio2man %d)",
            irx, j.executaveis.size(), cdvdman, sio2man);
    std::printf("   PS2: %s\n", leitor::descrever(j).c_str());

    // PSP: PARAM.SFO, BOOT.BIN (ELF) e EBOOT.BIN criptografado.
    std::vector<uint8_t> eboot(64, 0);
    texto(eboot, 0, "~PSP");
    const std::vector<ArqIso> psp = {{"UMD_DATA.BIN", std::vector<uint8_t>(16, 0x41)},
                                     {"PSP_GAME/PARAM.SFO", sfo("ULUS00000", "RH-EMU TESTE PSP")},
                                     {"PSP_GAME/SYSDIR/BOOT.BIN", elf(0x08804000, 0x08804000, 0x10000)},
                                     {"PSP_GAME/SYSDIR/EBOOT.BIN", eboot}};
    gravar(d + "/psp.iso", montar_iso(psp));
    CONFERE(leitor::ler_jogo(d + "/psp.iso", j, erro), "PSP: %s", erro.c_str());
    CONFERE(j.sistema == "psp" && j.serial == "ULUS00000" && j.titulo == "RH-EMU TESTE PSP" &&
                tem_entrada(j, "início", 0x08804000) && j.executaveis.size() == 2 && !j.executaveis[1].aviso.empty(),
            "PSP: sistema %s serial %s título %s", j.sistema.c_str(), j.serial.c_str(), j.titulo.c_str());

    // Saturn: cabeçalho no setor 0 e o "1st read" (o primeiro arquivo da raiz).
    std::vector<uint8_t> sat0(2048, ' ');
    texto(sat0, 0, "SEGA SEGASATURN ");
    texto(sat0, 0x20, "T-00000G  ");
    texto(sat0, 0x60, "RH-EMU TESTE SATURN");
    b32(sat0, 0xF0, 0x06004000);
    b32(sat0, 0xF4, 0);
    gravar(d + "/saturn.iso", montar_iso({{"0.BIN", std::vector<uint8_t>(5000, 0x09)}, {"ABS.TXT", {}}}, 0, sat0));
    CONFERE(leitor::ler_jogo(d + "/saturn.iso", j, erro), "Saturn: %s", erro.c_str());
    CONFERE(j.sistema == "saturn" && j.serial == "T-00000G" && tem_entrada(j, "1st read", 0x06004000) &&
                !j.executaveis.empty() && j.executaveis[0].caminho == "0.BIN" && j.executaveis[0].tamanho == 5000,
            "Saturn: sistema %s, 1st read %s", j.sistema.c_str(), j.executaveis.empty() ? "-" : j.executaveis[0].caminho.c_str());

    // Dreamcast em .gdi: a faixa 3 começa no LBA 45000, com o IP.BIN no setor 0 e o ISO 9660 nela.
    std::vector<uint8_t> ip(2048, ' ');
    texto(ip, 0, "SEGA SEGAKATANA ");
    texto(ip, 0x40, "T0000M    ");
    texto(ip, 0x60, "1ST_READ.BIN    ");
    texto(ip, 0x80, "RH-EMU TESTE DREAMCAST");
    const auto dc = montar_iso({{"1ST_READ.BIN", std::vector<uint8_t>(7000, 0x0B)}}, 45000, ip);
    gravar(d + "/track03.bin", cru(dc, 1));
    gravar_texto(d + "/dc.gdi", "3\n1 0 4 2352 track01.bin 0\n2 600 0 2352 track02.raw 0\n3 45000 4 2352 track03.bin 0\n");
    CONFERE(leitor::ler_jogo(d + "/dc.gdi", j, erro), "Dreamcast: %s", erro.c_str());
    CONFERE(j.sistema == "dc" && j.cpu == "sh4" && tem_entrada(j, "1st read", 0x8C010000) && !j.executaveis.empty() &&
                j.executaveis[0].tamanho == 7000, "Dreamcast: sistema %s", j.sistema.c_str());

    // N64 (nas três ordens de bytes), DS e 3DS: só o cabeçalho.
    {
        std::vector<uint8_t> z(0x1000, 0);
        const uint8_t ini[] = {0x80, 0x37, 0x12, 0x40, 0, 0, 0, 15, 0x80, 0, 4, 0};
        std::copy(std::begin(ini), std::end(ini), z.begin());
        texto(z, 0x20, "RH-EMU TESTE N64    "), texto(z, 0x3B, "NTSE");
        std::vector<uint8_t> v = z, n = z;
        for (size_t k = 0; k < z.size(); k += 2) std::swap(v[k], v[k + 1]);
        for (size_t k = 0; k < z.size(); k += 4) std::swap(n[k], n[k + 3]), std::swap(n[k + 1], n[k + 2]);
        gravar(d + "/a.z64", z), gravar(d + "/b.v64", v), gravar(d + "/c.n64", n);
        for (const char* a : {"/a.z64", "/b.v64", "/c.n64"}) {
            CONFERE(leitor::ler_jogo(d + a, j, erro), "N64 %s: %s", a, erro.c_str());
            CONFERE(j.sistema == "n64" && j.serial == "NUS-NTSE" && j.titulo == "RH-EMU TESTE N64" && tem_entrada(j, "início", 0x80000400) && j.tem_tradutor,
                    "N64 %s: %s", a, leitor::descrever(j).c_str());
        }
        std::vector<uint8_t> ds(0x4000, 0);
        texto(ds, 0, "RHEMU TESTE"), texto(ds, 12, "ATSE");
        ds[0x15C] = 0x56, ds[0x15D] = 0xCF, ds[0x27] = 2, ds[0x37] = 3;
        gravar(d + "/a.nds", ds);
        CONFERE(leitor::ler_jogo(d + "/a.nds", j, erro) && j.sistema == "nds" && j.serial == "NTR-ATSE" && tem_entrada(j, "ARM9", 0x02000000) &&
                    tem_entrada(j, "ARM7", 0x03000000), "DS: %s", leitor::descrever(j).c_str());
        std::vector<uint8_t> t3(0x6000, 0);
        texto(t3, 0x100, "NCSD"), t3[0x120] = 0x20;
        texto(t3, 0x4100, "NCCH"), texto(t3, 0x4150, "CTR-P-TSTE");
        gravar(d + "/a.3ds", t3);
        CONFERE(leitor::ler_jogo(d + "/a.3ds", j, erro) && j.sistema == "3ds" && j.serial == "CTR-P-TSTE" && j.avisos.size() == 1,
                "3DS: %s", leitor::descrever(j).c_str());
        gravar(d + "/ruim.nds", std::vector<uint8_t>(0x200, 0));
        CONFERE(!leitor::ler_jogo(d + "/ruim.nds", j, erro), "DS sem cabeçalho foi aceito");
    }

    // Formatos ainda não lidos: erro claro, sem travar.
    gravar(d + "/x.chd", std::vector<uint8_t>(4096, 0));
    CONFERE(!leitor::ler_jogo(d + "/x.chd", j, erro) && erro.find("ainda não") != std::string::npos, "CHD: %s", erro.c_str());
    // Console pronto, mas sem pré-conversão (S6: PS2): o trabalho termina dizendo que a tradução é feita jogando.
    auto t = criar_trabalho(TipoTrabalho::PreConverter, d + "/ps2.iso", tmp + "/cache-leitor", 128ull << 20);
    t->passo(100);
    CONFERE(t->estado().fase == EstadoTrabalho::SemTradutor && t->estado().texto.find("ainda sem pré-conversão") != std::string::npos,
            "PS2 sem pré-conversão: %s", t->estado().texto.c_str());
    fs::remove_all(d);
}

// ------------------------------------------------------------------ jogar
struct Rodada {
    int lentos = 0;
    double pior_ms = 0, total_ms = 0, abrir_ms = 0;
    uint64_t hash = 0;
    jit::EstatisticaExecutor est;
    size_t blocos_cache = 0;
};

static uint64_t hash_console(const nes::Console& n) {
    uint64_t h = xxh3(n.imagem(), 256 * 240 * 4);
    std::vector<uint8_t> v(0x800 + 44);
    for (uint32_t e = 0; e < 0x800; e++) v[e] = n.ler_ram(e);
    std::memcpy(v.data() + 0x800, n.contexto().regs, 40);
    std::memcpy(v.data() + 0x800 + 40, &n.contexto().pc, 4);
    return h ^ xxh3(v.data(), v.size()) * 3;
}

static Rodada jogar(const std::vector<uint8_t>& rom, const std::string& pasta, int quadros, bool thread = true,
                    const std::string& cpu = "") {
    using relogio = std::chrono::steady_clock;
    Rodada r;
    auto n = std::make_unique<nes::Console>();
    n->definir_cache(pasta, 128ull << 20);
    n->definir_thread(thread);
    if (!cpu.empty()) {
        nes::ModoCpu m;
        if (nes::modo_de_texto(cpu, m)) n->configurar(m, false);
    }
    std::string erro;
    const auto t0 = relogio::now();
    if (!n->carregar(rom, erro)) {
        std::printf("ERRO ao carregar: %s\n", erro.c_str());
        falhas++;
        return r;
    }
    r.abrir_ms = std::chrono::duration<double, std::milli>(relogio::now() - t0).count();
    r.blocos_cache = n->cache() ? n->cache()->blocos() : 0;
    for (int q = 0; q < quadros; q++) {
        const auto a = relogio::now();
        n->quadro();
        const double ms = std::chrono::duration<double, std::milli>(relogio::now() - a).count();
        r.total_ms += ms;
        r.pior_ms = std::max(r.pior_ms, ms);
        if (ms > 33.0) r.lentos++;
    }
    r.hash = hash_console(*n);
    r.est = *n->estatistica();
    n.reset();  // sem esperar a thread: o que mede é a sessão como a pessoa jogaria
    return r;
}

static bool preconverter(const std::string& jogo, const std::string& pasta, std::string& relatorio, int suspensoes = 0) {
    auto t = criar_trabalho(TipoTrabalho::PreConverter, jogo, pasta, 128ull << 20);
    int passos = 0;
    while (!t->passo(5.0)) {
        if (suspensoes > 0 && ++passos % 40 == 0) {
            t->suspender();  // como uma pausa (o Switch saiu do dock, um jogo foi aberto)
            suspensoes--;
        }
    }
    relatorio = t->relatorio();
    return t->estado().fase == EstadoTrabalho::Pronto;
}

// 2. Cobertura num programa de verdade.
static void teste_240pee(const std::string& externos, const std::string& tmp, bool& sem_rom) {
    std::printf("== 2. descoberta na 240p test suite (600 quadros) ==\n");
    std::vector<uint8_t> rom;
    if (!ler(externos + "/240pee.nes", rom)) {
        std::printf("240pee.nes ausente em %s (rode tests/baixar-externos.sh)\n", externos.c_str());
        sem_rom = true;
        return;
    }
    const std::string jogo = tmp + "/240pee.nes";
    gravar(jogo, rom);
    const std::string sem = tmp + "/cache-240-sem", com = tmp + "/cache-240-com";
    fs::remove_all(sem);
    fs::remove_all(com);
    std::string rel;
    CONFERE(preconverter(jogo, com, rel), "pré-conversão da 240pee não terminou: %s", rel.c_str());
    std::printf("   %s\n", rel.c_str());
    const SituacaoCache s = situacao_cache(jogo, com);
    CONFERE(s.preconvertido && s.existe && s.blocos_pre > 50, "situação: %s", s.texto.c_str());
    std::printf("   biblioteca: %s\n", s.texto.c_str());
    const Rodada a = jogar(rom, sem, 600);
    const Rodada b = jogar(rom, com, 600);
    const uint32_t usados = b.est.traduzidos + b.est.do_cache;
    std::printf("   sem pré-conversão: %u traduzidos ao vivo; com: %u do cache, %u traduzidos ao vivo (%.0f%% achados)\n",
                a.est.traduzidos, b.est.do_cache, b.est.traduzidos, usados ? 100.0 * b.est.do_cache / usados : 0.0);
    CONFERE(a.hash == b.hash, "a 240pee terminou diferente com e sem pré-conversão");
    CONFERE(b.est.do_cache * 2 > usados, "a pré-conversão achou só %u de %u blocos usados", b.est.do_cache, usados);
}

// 3 e 4. ROM de estresse.
static void teste_estresse(const std::string& tmp, int quadros, bool exigir) {
    const std::vector<uint8_t> rom = rom_estresse();
    const std::string jogo = tmp + "/estresse.nes";
    gravar(jogo, rom);
    std::printf("== 3. pré-converter a ROM de estresse com pausa e retomada ==\n");
    const std::string inteira = tmp + "/cache-estresse-inteira", pausada = tmp + "/cache-estresse-pausada";
    fs::remove_all(inteira);
    fs::remove_all(pausada);
    std::string r1, r2;
    const auto t0 = std::chrono::steady_clock::now();
    CONFERE(preconverter(jogo, inteira, r1), "pré-conversão inteira: %s", r1.c_str());
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    CONFERE(preconverter(jogo, pausada, r2, 3), "pré-conversão com pausas: %s", r2.c_str());
    std::printf("   %s (%.0f ms no total)\n", r1.c_str(), ms);
    const SituacaoCache s1 = situacao_cache(jogo, inteira), s2 = situacao_cache(jogo, pausada);
    CONFERE(s1.preconvertido && s2.preconvertido && s1.blocos_pre == s2.blocos_pre && s1.bytes == s2.bytes,
            "com pausas: %zu blocos e %llu bytes; de uma vez: %zu e %llu", s2.blocos_pre, (unsigned long long)s2.bytes,
            s1.blocos_pre, (unsigned long long)s1.bytes);
    CONFERE(s1.blocos_pre > 40000, "a descoberta achou só %zu blocos na ROM de estresse (troca de banco?)", s1.blocos_pre);

    std::printf("== 4. a ROM de estresse sem e com pré-conversão (%d quadros, CPU %s) ==\n", quadros,
                g_cpu.empty() ? "tradutor" : g_cpu.c_str());
    const std::string vazio = tmp + "/cache-estresse-vazio";
    fs::remove_all(vazio);
    const Rodada a = jogar(rom, vazio, quadros, true, g_cpu);
    const Rodada b = jogar(rom, inteira, quadros, true, g_cpu);
    for (auto [nome, r] : {std::pair<const char*, const Rodada*>{"sem pré-conversão", &a}, {"pré-convertida  ", &b}})
        std::printf("   %s: %d quadros acima de 33 ms (pior %.1f ms, média %.2f ms); abrir %.0f ms com %zu blocos; "
                    "%u traduzidos ao vivo, %u do cache (%u antes da 1ª tela)\n",
                    nome, r->lentos, r->pior_ms, r->total_ms / quadros, r->abrir_ms, r->blocos_cache, r->est.traduzidos,
                    r->est.do_cache, r->est.precarregados);
    CONFERE(a.hash == b.hash, "a ROM de estresse terminou diferente com e sem pré-conversão");
    CONFERE(b.est.traduzidos * 20 < a.est.traduzidos + 20, "pré-convertida, ainda traduziu %u blocos ao vivo (sem: %u)",
            b.est.traduzidos, a.est.traduzidos);
    if (!exigir) {
        std::printf("   (só medida neste aparelho; a comparação dos quadros é exigida no ARM64 pelo qemu)\n");
        return;
    }
    CONFERE(b.lentos < a.lentos, "pré-convertida teve %d quadros acima de 33 ms; sem pré-conversão, %d", b.lentos, a.lentos);
    std::printf("   %d -> %d quadros acima de 33 ms\n", a.lentos, b.lentos);
}

// 5. Otimizar jogos.
static void teste_otimizar(const std::string& tmp) {
    std::printf("== 5. Otimizar jogos ==\n");
    const std::string jogo = tmp + "/estresse.nes";
    const std::string pasta = tmp + "/cache-otimizar";
    fs::remove_all(pasta);
    std::vector<uint8_t> rom;
    ler(jogo, rom);
    // Um cache com 3.000 blocos no nível rápido (como depois de uma sessão que acabou antes da thread).
    {
        std::string rel;
        preconverter(jogo, tmp + "/cache-estresse-inteira", rel);
        jit::CacheDisco origem(nes::Console::arquivo_cache(tmp + "/cache-estresse-inteira", rom),
                               nes::Console::assinatura_cache(), 128ull << 20);
        std::string aviso, erro;
        origem.abrir(aviso, false);
        jit::CacheDisco rapido(nes::Console::arquivo_cache(pasta, rom), nes::Console::assinatura_cache(), 128ull << 20);
        int n = 0;
        cpu6502::Tradutor trad(false);
        for (const jit::EntradaCache* e : origem.por_uso()) {
            if (n >= 3000) break;
            jit::EntradaCache x = *e;
            x.nivel = 0;
            x.codigo.clear();
            x.sites.clear();
            x.usos = 3000 - n;  // uso diferente em cada um
            rapido.guardar(std::move(x));
            n++;
        }
        CONFERE(rapido.salvar(erro), "não gravou o cache de teste: %s", erro.c_str());
        // Controle: a mesma coisa, que não vai ser otimizada.
        fs::remove_all(pasta + "-controle");
        fs::create_directories(fs::path(nes::Console::arquivo_cache(pasta + "-controle", rom)).parent_path());
        fs::copy_file(nes::Console::arquivo_cache(pasta, rom), nes::Console::arquivo_cache(pasta + "-controle", rom));
    }
    auto t = criar_trabalho(TipoTrabalho::Otimizar, jogo, pasta, 128ull << 20);
    int passos = 0;
    while (!t->passo(3.0))
        if (++passos == 10) t->suspender();
    std::printf("   %s\n", t->relatorio().c_str());
    CONFERE(t->estado().fase == EstadoTrabalho::Pronto && t->estado().feitos == 3000, "Otimizar: %s",
            t->estado().texto.c_str());
    jit::CacheDisco depois(nes::Console::arquivo_cache(pasta, rom), nes::Console::assinatura_cache(), 128ull << 20);
    std::string aviso;
    depois.abrir(aviso, false);
    CONFERE(depois.blocos() == 3000 && depois.blocos_otimizados() == 3000, "depois do Otimizar: %zu de %zu otimizados",
            depois.blocos_otimizados(), depois.blocos());
    CONFERE(depois.sessao() == 1, "o Otimizar contou como sessão de jogo (sessão %u)", depois.sessao());
    auto t2 = criar_trabalho(TipoTrabalho::Otimizar, jogo, pasta, 128ull << 20);
    t2->passo(100);
    CONFERE(t2->estado().fase == EstadoTrabalho::NadaAFazer, "a 2ª vez ainda tinha trabalho: %s", t2->estado().texto.c_str());
    // A sessão seguinte: sem o Otimizar, os 3.000 blocos rápidos iriam para a thread; com ele, só os novos.
    const Rodada r = jogar(rom, pasta, 3);
    const Rodada c = jogar(rom, pasta + "-controle", 3);
    CONFERE(r.est.precarregados > 0 && c.est.pedidos_fila >= r.est.pedidos_fila + 2900,
            "pedidos à thread na sessão seguinte: %u com o Otimizar, %u sem", r.est.pedidos_fila, c.est.pedidos_fila);
    std::printf("   sessão seguinte: %u blocos antes da 1ª tela; pedidos à thread: %u (sem o Otimizar: %u)\n",
                r.est.precarregados, r.est.pedidos_fila, c.est.pedidos_fila);
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("uso: teste_preconverter <pasta tests/externos> <pasta temporária> [quadros] [exigir|medir] [cpu]\n");
        return 2;
    }
    const std::string externos = argv[1], tmp = argv[2];
    const int quadros = argc > 3 ? std::atoi(argv[3]) : 600;
    const bool exigir = argc > 4 && std::string(argv[4]) == "exigir";
    if (argc > 5) g_cpu = argv[5];
    fs::create_directories(tmp);
    teste_leitor(externos, tmp);
    bool sem_rom = false;
    teste_240pee(externos, tmp, sem_rom);
    teste_estresse(tmp, quadros, exigir);
    teste_otimizar(tmp);
    if (falhas) {
        std::printf("%d falha(s)\n", falhas);
        return 1;
    }
    if (sem_rom) return 77;
    std::printf("preconverter: tudo certo\n");
    return 0;
}
