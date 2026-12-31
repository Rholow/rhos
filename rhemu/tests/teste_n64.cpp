// RH-Emu — o Nintendo 64 inteiro, pelo mesmo núcleo do app (Prompt 5 da v0.3, D-123 e D-124).
//   lista: programas livres de teste (PeterLemon/N64, domínio público), com a tela conferida pelo hash. Cada hash da lista foi
//          aceito depois de comparar a tela com a foto que acompanha o programa;
//   placa: os mesmos, com o RDP no sombreador (OpenGL): a tela tem de ser igual;
//   console: uma ROM nossa, montada aqui, que confere controle, EEPROM, SRAM, FlashRAM, Controller Pak e o estado salvo;
//   comparar: o tradutor contra o interpretador, instrução por instrução.
// Uso: teste_n64 <modo> <pasta temporária> [pasta dos programas] [lista] [pasta src/core] [--parte k de] [--gravar]
#include "externos.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>

#include "consoles.hpp"
#include "programa_rsp.hpp"
#include "../src/core/cpu_traduzida.hpp"
#include "../src/core/n64/rsp.hpp"
#include <random>
#ifdef RHEMU_COM_EGL
#include "placa_gl.hpp"
#endif

using namespace consoles;
namespace fs = std::filesystem;
namespace rhemu { uint8_t* ram_n64(Core& c); }
namespace rhemu::n64 { uint16_t raiz_rsp(uint32_t i); }

namespace {
struct Linha { std::string rom; int quadros; std::string hash; int som; };
std::vector<Linha> ler_lista(const std::string& arq) {
    std::vector<Linha> r;
    std::ifstream f(arq);
    for (std::string l; std::getline(f, l);) {
        if (l.empty() || l[0] == '#') continue;
        std::istringstream s(l);
        Linha x;
        s >> x.quadros >> x.hash >> x.som;
        std::getline(s >> std::ws, x.rom);
        r.push_back(x);
    }
    return r;
}
std::string hex(uint64_t v) {
    char b[20];
    std::snprintf(b, sizeof b, "%016llx", (unsigned long long)v);
    return b;
}
// Só os programas que usam o RSP, comparando instrução por instrução (modo rsp-programas).
bool so_rsp = false;
int passar_lista(const std::string& pasta, const std::string& arq, bool placa, int parte, int de, bool gravar) {
    const auto l = ler_lista(arq);
    int feitas = 0;
    for (size_t k = 0, n = 0; k < l.size(); k++) {
        if (so_rsp && l[k].rom.find("RSP") == std::string::npos) continue;
        if ((int)((so_rsp ? n++ : k) % (size_t)de) != parte) continue;
        // Na placa só interessa quem desenha pelo RDP.
        if (placa && (l[k].rom.rfind("CP", 0) == 0 || l[k].rom.rfind("RSPTest/CP", 0) == 0)) continue;
        Jogo j;
        if (!j.abrir("n64", pasta + "/" + l[k].rom, {{"video3d", placa ? "placa" : "processador"}, {"rsp", so_rsp ? "tradutor" : "auto"}, {"comparar", so_rsp ? "1" : "0"}})) continue;
        if (placa) CONFERE(j.n->status().find("OpenGL") != std::string::npos, "%s: não abriu a placa", l[k].rom.c_str());
        j.rodar(l[k].quadros);
        if (placa) CONFERE(j.n->status().find("OpenGL") != std::string::npos, "%s: a placa parou", l[k].rom.c_str());
        const std::string h = hex(j.c.hash());
        feitas++;
        if (gravar) { std::printf("%d %s %d %s\n", l[k].quadros, h.c_str(), l[k].som, l[k].rom.c_str()); continue; }
        CONFERE(h == l[k].hash, "%s: tela %s, esperava %s", l[k].rom.c_str(), h.c_str(), l[k].hash.c_str());
        const double seg = (double)j.c.amostras / 48000, quer = l[k].quadros / j.n->av().fps;
        CONFERE(std::abs(seg - quer) < 0.06, "%s: %.3f s de som em %.3f s", l[k].rom.c_str(), seg, quer);
        if (l[k].som) CONFERE(j.c.rms() > l[k].som, "%s: som fraco (%.1f)", l[k].rom.c_str(), j.c.rms());
    }
    std::printf("n64: %d programas%s\n", feitas, placa ? " na placa" : "");
    return feitas;
}

// ---------------------------------------------------------------- a nossa ROM
// Um montador do tamanho do que ela precisa.
struct Montador {
    std::vector<uint32_t> w;
    void i(uint32_t v) { w.push_back(v); }
    void li(int r, uint32_t v) { i(0x3C000000 | (uint32_t)r << 16 | v >> 16), i(0x34000000 | (uint32_t)r << 21 | (uint32_t)r << 16 | (v & 0xFFFF)); }
    void sw(int r, int off, int b) { i(0xAC000000 | (uint32_t)b << 21 | (uint32_t)r << 16 | ((uint32_t)off & 0xFFFF)); }
    void lw(int r, int off, int b) { i(0x8C000000 | (uint32_t)b << 21 | (uint32_t)r << 16 | ((uint32_t)off & 0xFFFF)); }
    size_t aqui() const { return w.size(); }
    void bne(int r, size_t para) { i(0x14000000 | (uint32_t)r << 21 | (uint32_t)(((int)para - (int)w.size() - 1) & 0xFFFF)), i(0); }
    void beq(int r, size_t para) { i(0x10000000 | (uint32_t)r << 21 | (uint32_t)(((int)para - (int)w.size() - 1) & 0xFFFF)), i(0); }
    void por(uint32_t e, uint32_t v) { li(8, e), li(9, v), sw(9, 0, 8); }
    void espera(uint32_t e, uint32_t m) {   // até os bits apagarem
        li(8, e);
        const size_t a = aqui();
        lw(9, 0, 8), i(0x31290000 | m), bne(9, a);
    }
    void bloco(uint32_t e, std::initializer_list<uint32_t> v) { for (uint32_t x : v) por(e, x), e += 4; }
    void pi(uint32_t ram, uint32_t cart, uint32_t n, bool para_cart) {
        por(0xA4600000, ram), por(0xA4600004, cart), por(para_cart ? 0xA4600008 : 0xA460000C, n - 1), espera(0xA4600010, 3);
    }
    void si(uint32_t ram, bool para_pif) { por(0xA4800000, ram), por(para_pif ? 0xA4800010 : 0xA4800004, 0x1FC007C0), espera(0xA4800018, 3); }
};
// save: 1 = EEPROM de 512, 3 = SRAM, 5 = Flash (o byte dos programas caseiros). Tudo o que ela lê vai para a RAM a partir de 0x100000.
std::string montar_rom(const std::string& pasta, int save) {
    Montador m;
    const uint32_t A = 0xA0100000;
    // Som: 4096 amostras de uma onda quadrada, tocadas sem parar pelo laço do fim.
    m.li(10, 0xA0200000), m.li(11, 1024), m.li(12, 0x20002000);
    const size_t onda = m.aqui();
    m.sw(12, 0, 10), m.i(0x254A0004), m.i(0x256BFFFF), m.i(0x316D001F);   // addiu, addiu, andi t5, t3, 31
    m.i(0x15A00002), m.i(0), m.i(0x000C6023), m.i(0), m.bne(11, onda);     // a cada 32, troca o sinal (subu)
    m.por(0xA4500008, 1), m.por(0xA4500010, 48681812 / 32000 - 1), m.por(0xA4500014, 15);
    // Tela de 320×240 em 16 bits
    m.li(10, 0xA0300000), m.li(11, 320 * 240 / 2), m.li(12, 0xF801003F);
    const size_t pinta = m.aqui();
    m.sw(12, 0, 10), m.i(0x254A0004), m.i(0x256BFFFF), m.bne(11, pinta);
    const uint32_t vi[14] = {0x3002, 0x300000, 320, 2, 0, 0x03E52239, 525, 0x0C15, 0x0C150C15, 0x006C02EC, 0x002501FF, 0x000E0204, 0x200, 0x400};
    for (uint32_t k = 0; k < 14; k++) m.por(0xA4400000 + 4 * k, vi[k]);
    if (save == 1) {   // EEPROM: pergunta o tipo, grava o bloco 5, espera e lê de volta
        m.bloco(A, {0, 0x010300FF, 0xFFFFFE00, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1});
        m.si(0x100000, true), m.si(0x101000, false);
        m.bloco(A + 0x100, {0, 0x0A010505, 0x11223344, 0x55667788, 0xFFFE0000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1});
        m.si(0x100100, true), m.si(0x101100, false);
        m.li(11, 1000000);
        const size_t demora = m.aqui();
        m.i(0x256BFFFF), m.bne(11, demora);
        m.bloco(A + 0x200, {0, 0x02080405, 0xFFFFFFFF, 0xFFFFFFFF, 0xFE000000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1});
        m.si(0x100200, true), m.si(0x101200, false);
    } else if (save == 3) {
        m.bloco(A, {0xDEADBEEF, 0x01234567, 0x89ABCDEF, 0x5A5AA5A5});
        m.pi(0x100000, 0x08001230, 16, true), m.pi(0x101000, 0x08001230, 16, false);
    } else {
        m.por(0xA8010000, 0x4B000080), m.por(0xA8010000, 0x78000000);   // apaga o setor
        m.bloco(A, {0xCAFEBABE, 0x01234567, 0x89ABCDEF, 0x5A5AA5A5});
        m.por(0xA8010000, 0xB4000000), m.pi(0x100000, 0x08000000, 128, true), m.por(0xA8010000, 0xA5000080);
        m.por(0xA8010000, 0xE1000000), m.pi(0x101100, 0x08000000, 8, false);
        m.por(0xA8010000, 0xF0000000), m.pi(0x101000, 0x08004000, 16, false);
    }
    // Controller Pak: grava e lê o endereço 0x2000 (o controle 1)
    m.bloco(A + 0x300, {0xFF230103, 0x200D0001, 0x02030405, 0x06070809, 0x0A0B0C0D, 0x0E0F1011, 0x12131415, 0x16171819, 0x1A1B1C1D, 0x1E1FFFFE, 0, 0, 0, 0, 0, 1});
    m.si(0x100300, true), m.si(0x101300, false);
    m.bloco(A + 0x400, {0xFF032102, 0x200DFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFE, 0, 0, 0, 0, 0, 1});
    m.si(0x100400, true), m.si(0x101400, false);
    // Laço: controles, som e uma conta que mostra que anda
    m.bloco(A + 0x500, {0xFF010401, 0xFFFFFFFF, 0xFF010401, 0xFFFFFFFF, 0xFE000000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1});
    const size_t laco = m.aqui();
    m.si(0x100500, true), m.si(0x101500, false);
    m.li(8, 0xA0101600), m.lw(9, 0, 8), m.i(0x25290001), m.sw(9, 0, 8);
    m.li(8, 0xA450000C), m.lw(9, 0, 8), m.i(0x00094FC2), m.bne(9, laco);   // fila de som cheia
    m.por(0xA4500000, 0x200000), m.por(0xA4500004, 4096);
    m.beq(0, laco);
    std::vector<uint8_t> r(0x101000);
    const auto g = [&](size_t o, uint32_t v) { for (int k = 0; k < 4; k++) r[o + (size_t)k] = (uint8_t)(v >> (24 - 8 * k)); };
    g(0, 0x80371240), g(4, 0xF), g(8, 0x80000400);
    std::memcpy(&r[0x20], "TESTE DO RH-EMU     ", 20);
    std::memcpy(&r[0x3B], "NEDE", 4), r[0x3F] = (uint8_t)(save << 4);
    CONFERE(m.w.size() < 0x3F0, "programa grande demais: %zu", m.w.size());
    for (size_t k = 0; k < m.w.size(); k++) g(0x40 + 4 * k, m.w[k]);
    fs::create_directories(pasta);
    const std::string arq = pasta + "/console-" + std::to_string(save) + ".z64";
    std::ofstream(arq, std::ios::binary).write(reinterpret_cast<const char*>(r.data()), (std::streamsize)r.size());
    return arq;
}
// As exceções de memória (D-385): endereço desalinhado, TLB com e sem ASID, página inválida e só de leitura. Os dois vetores
// anotam o que o processador disse em 0x110000 e continuam no endereço que está em s7.
constexpr uint32_t kAnotado = 0x110000, kLido = 0x118000;
struct Excecao { uint32_t vetor, causa, epc, ruim; };
std::string montar_excecoes(const std::string& pasta, std::vector<Excecao>& quer, std::vector<uint32_t>& lidos) {
    enum { T0 = 8, T1 = 9, T2 = 10, T3 = 11, S0 = 16, S1 = 17, S6 = 22, S7 = 23, K0 = 26, K1 = 27 };
    constexpr uint32_t kProg = 0x80001000;
    const auto mtc0 = [](int r, int c) { return 0x40800000u | (uint32_t)r << 16 | (uint32_t)c << 11; };
    const auto mfc0 = [](int r, int c) { return 0x40000000u | (uint32_t)r << 16 | (uint32_t)c << 11; };
    const auto jr = [](int r) { return 8u | (uint32_t)r << 21; };
    const auto trata = [&](uint32_t vetor) {
        Montador t;
        t.i(0x24000000 | K0 << 16 | vetor), t.sw(K0, 0, S6);
        const int c[3] = {13, 14, 8};
        for (int k = 0; k < 3; k++) t.i(mfc0(K0, c[k])), t.sw(K0, 4 + 4 * k, S6);
        t.i(0x24000000 | S6 << 21 | S6 << 16 | 16), t.i(mtc0(S7, 14)), t.i(0), t.i(0x42000018), t.i(0);   // eret
        return t.w;
    };
    Montador m;
    quer.clear(), lidos.clear();
    const auto pc = [&](size_t mais = 0) { return kProg + 4 * (uint32_t)(m.aqui() + mais); };
    const auto falha = [&](std::initializer_list<uint32_t> is, uint32_t vetor, uint32_t causa, uint32_t ruim, int qual, uint32_t epc = 0) {   // `is`: o que dá a exceção
        m.li(S7, pc(2 + is.size() + 2));
        quer.push_back({vetor, causa, epc ? epc : pc((size_t)qual), ruim});
        for (uint32_t i : is) m.i(i);
        m.li(T3, 0xBAD), m.i(0);   // não pode passar por aqui inteiro
    };
    const auto guarda = [&](int r, uint32_t v) { m.li(T0, 0xA0000000 | (kLido + 4 * (uint32_t)lidos.size())), m.sw(r, 0, T0), lidos.push_back(v); };
    const auto pagina = [&](uint32_t k, uint32_t alto, uint32_t f0, uint32_t f1, uint32_t bits0, uint32_t bits1) {
        m.i(0x24000000 | T0 << 16 | k), m.i(mtc0(T0, 0)), m.i(mtc0(0, 5)), m.li(T0, alto), m.i(mtc0(T0, 10));
        m.li(T0, f0 >> 6 | bits0), m.i(mtc0(T0, 2)), m.li(T0, f1 >> 6 | bits1), m.i(mtc0(T0, 3)), m.i(0x42000002), m.i(0);
    };
    const auto asid = [&](uint32_t a) { m.i(0x24000000 | T0 << 16 | a), m.i(mtc0(T0, 10)), m.i(0); };
    const auto mem = [](uint32_t op, int r, int off, int b) { return op << 26 | (uint32_t)b << 21 | (uint32_t)r << 16 | ((uint32_t)off & 0xFFFF); };
    constexpr uint32_t V = 2, D = 4, G = 1;

    m.li(S6, 0xA0000000 | kAnotado);
    m.i(0x24000000 | S1 << 16 | 3);
    const size_t volta = m.aqui();
    m.li(T0, 0x34000000), m.i(mtc0(T0, 12)), m.i(0);
    // Desalinhados, na memória comum
    m.li(S0, 0x80100000), m.li(T1, 0x11223344), m.i(mem(0x2B, T1, 0, S0)), m.i(mem(0x2B, T1, 4, S0));
    falha({mem(0x23, T2, 2, S0)}, 1, 4 << 2, 0x80100002, 0);
    falha({mem(0x23, T2, 4, S0), mem(0x29, T2, 1, S0)}, 1, 5 << 2, 0x80100001, 1);
    falha({mem(0x37, T2, 4, S0)}, 1, 4 << 2, 0x80100004, 0);
    falha({mem(0x3F, T2, 12, S0)}, 1, 5 << 2, 0x8010000C, 0);
    falha({mem(0x31, 4, -1, S0)}, 1, 4 << 2, 0x800FFFFF, 0);
    falha({0x10000001, mem(0x21, T2, 7, S0)}, 1, 0x80000000 | 4 << 2, 0x80100007, 0);   // no lugar de atraso: a EPC é a do desvio
    m.i(mem(0x22, T3, 0, S0)), m.i(mem(0x26, T3, 3, S0)), guarda(T3, 0x11223344);      // LWL e LWR não dão exceção
    m.li(T2, 0x80002002);
    falha({jr(T2), 0}, 1, 4 << 2, 0x80002002, 0, 0x80002002);
    // Duas páginas no mesmo endereço, uma por ASID, e uma de todos
    m.li(S0, 0x80200000), m.li(T1, 0xAAAA0001), m.sw(T1, 0, S0), m.li(T1, 0xBBBB0002), m.sw(T1, 0x2000, S0), m.li(T1, 0xCCCC0003), m.sw(T1, 0x4000, S0), m.li(T1, 0xDDDD0004), m.sw(T1, 0x1000, S0);
    for (uint32_t k = 0; k < 2; k++) {   // e o mesmo endereço com um programa de cada: jr ra, com o valor no lugar de atraso
        m.li(S0, 0x80200100 + 0x2000 * k), m.li(T1, jr(31)), m.sw(T1, 0, S0), m.li(T1, 0x24000000 | T2 << 16 | (0x111 * (k + 1))), m.sw(T1, 4, S0);
    }
    pagina(0, 0x00400001, 0x200000, 0x201000, V | D, V), pagina(1, 0x00400002, 0x202000, 0, V | D, 0), pagina(2, 0x00800005, 0x204000, 0, V | D | G, G);
    for (uint32_t volta_asid = 0; volta_asid < 2; volta_asid++) for (uint32_t a = 1; a <= 2; a++) {
        asid(a), m.li(S0, 0x00400000), m.lw(T1, 0, S0), guarda(T1, a == 1 ? 0xAAAA0001 : 0xBBBB0002);
        m.li(T2, 0x00400100), m.i(0x0000F809 | (uint32_t)T2 << 21), m.i(0), guarda(T2, 0x111 * a);   // jalr
        m.li(S0, 0x00800000), m.lw(T1, 0, S0), guarda(T1, 0xCCCC0003);
    }
    asid(3), m.li(S0, 0x00400010);
    falha({mem(0x23, T2, 0, S0)}, 0, 2 << 2, 0x00400010, 0);      // de outro programa: falta na TLB, no vetor dela
    falha({mem(0x2B, T2, 4, S0)}, 0, 3 << 2, 0x00400014, 0);
    falha({0x10000001, mem(0x2B, T2, 4, S0)}, 0, 0x80000000 | 3 << 2, 0x00400014, 0);
    m.i(0x42000008), m.i(mfc0(T1, 0)), m.i(0), m.i(0x00094FC2), guarda(T1, 1);   // TLBP também não acha
    asid(1), m.li(S0, 0x00401000), m.lw(T1, 0, S0), guarda(T1, 0xDDDD0004);
    falha({mem(0x2B, T2, 8, S0)}, 1, 1 << 2, 0x00401008, 0);      // só de leitura
    asid(2);
    falha({mem(0x23, T2, 8, S0)}, 1, 2 << 2, 0x00401008, 0);      // inválida
    falha({mem(0x23, T2, 9, S0)}, 1, 4 << 2, 0x00401009, 0);      // o desalinhado vem antes da TLB
    m.li(T2, 0x00C00040);
    falha({jr(T2), 0}, 0, 2 << 2, 0x00C00040, 0, 0x00C00040);     // buscar instrução onde não há página
    m.i(0x24000000 | (uint32_t)S1 << 21 | S1 << 16 | 0xFFFF);
    m.bne(S1, volta);
    m.por(0xA0000000 | (kLido - 4), 0x600D);
    m.beq(0, m.aqui());

    // Quem carrega tudo: o programa na RAM e os vetores nos lugares deles
    Montador c;
    c.pi(0x1000, 0x10001000, ((uint32_t)m.w.size() * 4 + 8) & ~7u, false);
    for (uint32_t k = 0; k < 2; k++) {
        const auto t = trata(k);
        for (size_t j = 0; j < t.size(); j++) c.por(0xA0000000 + 0x180 * k + 4 * (uint32_t)j, t[j]);
    }
    c.li(T0, kProg), c.i(jr(T0)), c.i(0);
    std::vector<uint8_t> r(0x101000);
    const auto g = [&](size_t o, uint32_t v) { for (int k = 0; k < 4; k++) r[o + (size_t)k] = (uint8_t)(v >> (24 - 8 * k)); };
    g(0, 0x80371240), g(4, 0xF), g(8, 0x80000400);
    std::memcpy(&r[0x20], "EXCECOES DO RH-EMU  ", 20), std::memcpy(&r[0x3B], "NEXE", 4);
    CONFERE(c.w.size() < 0x3F0, "programa grande demais: %zu", c.w.size());
    for (size_t k = 0; k < c.w.size(); k++) g(0x40 + 4 * k, c.w[k]);
    for (size_t k = 0; k < m.w.size(); k++) g(0x1000 + 4 * k, m.w[k]);
    fs::create_directories(pasta);
    const std::string arq = pasta + "/excecoes.z64";
    std::ofstream(arq, std::ios::binary).write(reinterpret_cast<const char*>(r.data()), (std::streamsize)r.size());
    return arq;
}
uint32_t le(rhemu::Core& c, uint32_t e) { const uint8_t* p = rhemu::ram_n64(c) + e; return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

// v0.4, Prompt 1 (D-235): a tabela da raiz do RSP, agora por busca binária, igual à conta antiga de 1 em 1.
void tabela_raiz() {
    int iguais = 0;
    for (uint32_t i = 0; i < 512; i++) {
        const uint64_t a = (i + 512) >> (i & 1);
        uint64_t b = 1 << 17;
        while (a * (b + 1) * (b + 1) < (1ull << 44)) b++;
        CONFERE(rhemu::n64::raiz_rsp(i) == (uint16_t)(b >> 1), "raiz do RSP em %u: %04x, a conta antiga dá %04x", i, rhemu::n64::raiz_rsp(i), (unsigned)(uint16_t)(b >> 1));
        iguais += rhemu::n64::raiz_rsp(i) == (uint16_t)(b >> 1);
    }
    std::printf("n64: tabela da raiz do RSP, %d de 512 iguais à conta antiga\n", iguais);
}

void console(const std::string& tmp) {
    tabela_raiz();
    for (const int save : {1, 3, 5}) for (const char* cpu : {"tradutor", "interpretador"}) {
        const std::string rom = montar_rom(tmp, save);
        Jogo j;
        if (!j.abrir("n64", rom, {{"cpu", cpu}})) return;
        const auto quer = [&](const char* o_que, uint32_t e, uint32_t v) { CONFERE(le(*j.n, e) == v, "%s (%s): %08x, esperava %08x", o_que, cpu, le(*j.n, e), v); };
        j.rodar(20);
        std::span<uint8_t> s = j.n->memoria_save();
        const auto no_save = [&](size_t o, uint32_t v) { CONFERE(((uint32_t)s[o] << 24 | (uint32_t)s[o + 1] << 16 | (uint32_t)s[o + 2] << 8 | s[o + 3]) == v, "save %d no arquivo, em %zx", save, o); };
        if (save == 1) {
            quer("tipo da EEPROM", 0x101008, 0x8000FE00), quer("EEPROM", 0x101208, 0x11223344), quer("EEPROM", 0x10120C, 0x55667788), no_save(5 * 8, 0x11223344);
        } else if (save == 3) {
            quer("SRAM", 0x101000, 0xDEADBEEF), quer("SRAM", 0x10100C, 0x5A5AA5A5), no_save(0x800 + 4 * 0x8000 + 0x1230, 0xDEADBEEF);
        } else {
            quer("marca da Flash", 0x101100, 0x11118001), quer("Flash", 0x101000, 0xCAFEBABE), quer("Flash", 0x10100C, 0x5A5AA5A5), no_save(0x800 + 5 * 0x8000 + 128 * 128, 0xCAFEBABE);
        }
        quer("Controller Pak", 0x101408, 0x02030405), no_save(0x800 + 0x2000, 0x00010203);
        CONFERE(j.c.l == 320 && j.c.a == 240, "tela de %u×%u", j.c.l, j.c.a);
        CONFERE((j.c.tela[320 * 100 + 160] & 0xF80000) == 0xF80000 && (j.c.tela[320 * 100 + 161] & 0xF8) == 0xF8, "cores da tela: %06x %06x", j.c.tela[320 * 100 + 160], j.c.tela[320 * 100 + 161]);
        quer("controle parado", 0x101504, 0);
        rhemu::Entrada e;
        e.jogador[0].botoes = 1u << rhemu::BotaoA | 1u << rhemu::BotaoStart | 1u << rhemu::BotaoL2 | 1u << rhemu::BotaoDireita;
        e.jogador[0].analogico[0][0] = 32767, e.jogador[0].analogico[1][1] = -32768;
        e.jogador[1].botoes = 1u << rhemu::BotaoB;
        j.n->definir_entrada(e);
        for (int k = 0; k < 3; k++) j.n->rodar_quadro(j.c);
        quer("controle 1", 0x101504, 0xB1085200), quer("controle 2", 0x10150C, 0x40000000);
        j.c.amostras = 0, j.c.energia = 0;
        j.rodar(60);
        CONFERE(j.c.rms() > 7000 && j.c.rms() < 9000, "som com volume %.0f", j.c.rms());
        // Estado salvo: o mesmo trecho duas vezes
        std::vector<uint8_t> d, d2;
        CONFERE(j.n->salvar_estado(d), "não salvou o estado");
        j.rodar(10);
        const uint32_t conta = le(*j.n, 0x101600);
        CONFERE(j.n->carregar_estado(d), "não carregou o estado");
        CONFERE(j.n->salvar_estado(d2) && d == d2, "o estado muda ao carregar");
        j.rodar(10);
        CONFERE(le(*j.n, 0x101600) == conta && conta > 100, "depois do estado: conta %u, esperava %u", le(*j.n, 0x101600), conta);
        d.resize(d.size() - 1);
        CONFERE(!j.n->carregar_estado(d), "aceitou um estado cortado");
    }
    std::printf("n64: console conferido\n");
}

void excecoes(const std::string& tmp) {
    std::vector<Excecao> quer;
    std::vector<uint32_t> lidos;
    const std::string rom = montar_excecoes(tmp, quer, lidos);
    for (const char* cpu : {"tradutor", "interpretador", "comparar"}) {
        const bool comp = cpu[0] == 'c';
        Jogo j;
        if (!j.abrir("n64", rom, {{"cpu", comp ? "tradutor" : cpu}, {"comparar", comp ? "1" : "0"}})) return;
        j.rodar(20);
        CONFERE(j.n->parada().empty(), "%s", j.n->parada().c_str());
        CONFERE(le(*j.n, kLido - 4) == 0x600D, "%s: o programa não chegou ao fim", cpu);
        for (uint32_t v = 0; v < 3; v++) for (size_t k = 0; k < quer.size(); k++) {
            const uint32_t e = kAnotado + 16 * (uint32_t)(v * quer.size() + k);
            const Excecao t{le(*j.n, e), le(*j.n, e + 4) & 0x8000007C, le(*j.n, e + 8), le(*j.n, e + 12)}, &q = quer[k];
            CONFERE(t.vetor == q.vetor && t.causa == q.causa && t.epc == q.epc && t.ruim == q.ruim, "%s, volta %u, exceção %zu: vetor %u, causa %x, EPC %x, endereço %x; esperava %u, %x, %x, %x", cpu, v, k, t.vetor, t.causa, t.epc, t.ruim, q.vetor, q.causa, q.epc, q.ruim);
        }
        for (size_t k = 0; k < lidos.size(); k++) CONFERE(le(*j.n, kLido + 4 * (uint32_t)k) == lidos[k], "%s: leitura %zu deu %x, esperava %x", cpu, k, le(*j.n, kLido + 4 * (uint32_t)k), lidos[k]);
    }
    std::printf("n64: %zu exceções e %zu leituras pela TLB, 3 vezes, nos três modos\n", quer.size(), lidos.size());
}

// O programa nosso do RSP (D-415): com 40 tarefas para a prova, e sem fim para a medição (rsp.z64).
std::string gravar_rsp(const std::string& tmp, uint32_t tarefas) {
    const auto r = programa_rsp::rom(tarefas);
    fs::create_directories(tmp);
    const std::string arq = tmp + (tarefas ? "/rsp-prova.z64" : "/rsp.z64");
    std::ofstream(arq, std::ios::binary).write(reinterpret_cast<const char*>(r.data()), (std::streamsize)r.size());
    return arq;
}
void programa_do_rsp(const std::string& tmp) {
    gravar_rsp(tmp, 0);
    const std::string rom = gravar_rsp(tmp, 40);
    for (const char* modo : {"interpretador", "tradutor", "comparar"}) {
        Jogo j;
        const bool comp = !std::strcmp(modo, "comparar");
        if (!j.abrir("n64", rom, {{"video3d", "processador"}, {"rsp", comp ? "tradutor" : modo}, {"comparar", comp ? "1" : "0"}})) return;
        // Um estado salvo no meio (o RSP rodando) volta para o mesmo lugar.
        std::vector<uint8_t> d;
        j.rodar(3), j.n->salvar_estado(d), j.rodar(2);
        CONFERE(j.n->carregar_estado(d), "programa do RSP: o estado não voltou");
        j.rodar(40);
        CONFERE(le(*j.n, 0x100000) == 0x600D, "%s: o programa do RSP não chegou ao fim", modo);
        const std::string h = hex(j.c.hash());
        CONFERE(h == "487ffd88284d8deb", "%s: programa do RSP: tela %s", modo, h.c_str());
    }
}

// Microcódigo sorteado (D-416): todas as contas vetoriais, cargas, escritas e desvios, com valores de ponta nos registradores e
// na DMEM, trocando de microcódigo a cada volta. O modo de comparação confere cada instrução; no fim, o mesmo programa pelo
// interpretador do rsp.cpp tem de deixar o mesmo estado (registradores, acumulador, flags, DMEM, RDRAM e DMA).
uint32_t instrucao_do_rsp(std::mt19937& g, uint32_t k, uint32_t n) {
    const auto a = [&](uint32_t m) { return (uint32_t)(g() % m); };
    const uint32_t s = a(32), t = a(32), d = a(32);
    const auto r = [&](uint32_t op) { return op << 26 | s << 21 | t << 16; };
    switch (a(16)) {
        case 0: { static const uint8_t f[] = {0, 2, 3, 4, 6, 7, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2A, 0x2B}; return s << 21 | t << 16 | d << 11 | a(32) << 6 | f[a(16)]; }
        case 1: return r(8 + a(8)) | a(65536);
        case 2: { static const uint8_t f[] = {0x20, 0x21, 0x23, 0x24, 0x25, 0x27, 0x28, 0x29, 0x2B}; return r(f[a(9)]) | a(65536); }
        case 3: case 4: case 5: {   // LWC2, SWC2: quase sempre com o elemento zero, como nos jogos
            const uint32_t el = a(3) ? 0 : a(4) ? a(2) * 8 : a(16);
            return (a(2) ? 0xC8000000u : 0xE8000000u) | s << 21 | t << 16 | a(12) << 11 | el << 7 | a(128);
        }
        case 6: { static const uint8_t f[] = {0, 2, 4, 6}; return 0x48000000u | (uint32_t)f[a(4)] << 21 | t << 16 | d << 11 | a(16) << 7; }
        case 7:
            if (k + 3 >= n || a(3)) return 0;
            { static const uint8_t f[] = {4, 5, 6, 7}; return r(f[a(4)]) | (1 + a(2)); }   // desvio curto para a frente
        case 8: if (a(2)) return 0x40000000u | t << 16 | (a(2) ? 6u : 4u) << 11; [[fallthrough]];
        default: return 0x4A000000u | a(16) << 21 | t << 16 | s << 11 | d << 6 | (a(24) ? a(64) : 0x37);
    }
}
void rsp_sorteado(int programas) {
    std::vector<uint8_t> ram[2] = {std::vector<uint8_t>(1 << 20), std::vector<uint8_t>(1 << 20)};
    struct Lado { std::unique_ptr<rhemu::n64::Rsp> r; } lado[2];
    for (int q = 0; q < 2; q++) {
        lado[q].r = std::make_unique<rhemu::n64::Rsp>(ram[q].data(), 1u << 20);
        auto& l = lado[q].r->lig;
        l.rdp_ler = [](void*, uint32_t k) -> uint32_t { return k * 0x1111; };
        l.rdp_esc = [](void*, uint32_t, uint32_t) {};
        l.irq = [](void*, bool) {};
        l.escreveu = l.vai_ler = [](void*, uint32_t, uint32_t) {};
        lado[q].r->reiniciar();
    }
    rhemu::OpcoesCpu o;
    o.comparar = true;
    lado[1].r->configurar(o, true, "");
    std::mt19937 g(20260731);
    static const uint16_t ponta[] = {0, 1, 0xFFFF, 0x7FFF, 0x8000, 0x8001, 0xFF, 0x100, 0x4000, 0xC000, 0x7FFE, 0xFFFE};
    const auto v16 = [&] { return g() % 3 ? ponta[g() % 12] : (uint16_t)g(); };
    int feitos = 0;
    for (int p = 0; p < programas; p++, feitos++) {
        auto &a = lado[0].r->e, &b = lado[1].r->e;
        lado[1].r->guardar_estado();
        const uint32_t n = 60 + g() % 120, ini = 4 * (g() % 1024);
        for (uint32_t k = 0; k < 4096; k += 2) { const uint16_t x = v16(); a.dmem[k] = (uint8_t)(x >> 8), a.dmem[k + 1] = (uint8_t)x; }
        for (uint32_t k = 0; k < n; k++) {
            const uint32_t w = instrucao_do_rsp(g, k, n), at = (ini + 4 * k) & 0xFFC;
            for (int z = 0; z < 4; z++) a.imem[at + (uint32_t)z] = (uint8_t)(w >> (24 - 8 * z));
        }
        // DMA para a DMEM e de volta, com linhas, e o BREAK.
        programa_rsp::Rsp f;
        f.addi(1, 0, (int)(g() % 512) * 8), f.mtc0(1, 0), f.mtc0(1, 1), f.addi(2, 0, 0x37 + 0x2000 * (int)(g() % 3)), f.mtc0(2, 2 + (int)(g() % 2));
        f.mfc0(3, 6), f.bne(3, 0, f.aqui() - 1), f.nop(), f.v(0, 1, 2, 3), f.fim();
        for (uint32_t k = 0; k < f.w.size(); k++) for (int z = 0; z < 4; z++) a.imem[((ini + 4 * (n + k)) & 0xFFC) + (uint32_t)z] = (uint8_t)(f.w[k] >> (24 - 8 * z));
        for (auto& v : a.v) for (int k = 0; k < 8; k++) v[k] = v16();
        for (int k = 0; k < 8; k++) a.acc_alto[k] = (int32_t)(g() % 4 ? (uint32_t)(int32_t)(int16_t)v16() : (uint32_t)v16() << 16 | v16()), a.acc_baixo[k] = v16();
        for (int k = 1; k < 32; k++) a.r[k] = g() % 3 ? g() & 0xFF8 : g() % 2 ? g() & 0xFFF : (uint32_t)v16() << 16 | v16();
        a.vcol = (uint8_t)g(), a.vcoh = (uint8_t)g(), a.vccl = (uint8_t)g(), a.vcch = (uint8_t)g(), a.vce = (uint8_t)g(), a.divdp = g() & 1;
        a.divin = (int16_t)v16(), a.divout = (int16_t)v16();
        a.pc = ini, a.npc = (ini + 4) & 0xFFC, a.status = 0, a.semaforo = 0;
        std::memcpy(static_cast<void*>(&b), &a, sizeof a);
        for (auto& l : lado) l.r->estado_mudou();
        for (int k = 0; k < 4000 && !(a.status & 1); k++) lado[0].r->rodar(1);
        for (int k = 0; k < 4000 && !(b.status & 1); k++) lado[1].r->rodar(p % 3 ? 1 : 97);   // um bloco por fatia, ou vários
        lado[1].r->guardar_estado();
        if (lado[1].r->diferenca()) { CONFERE(false, "RSP sorteado, programa %d:\n%s", p, lado[1].r->cpu()->exec->relatorio().c_str()); return; }
        std::string o_que;
        if (!(a.status & 1) || !(b.status & 1)) o_que += " não parou";
        if (std::memcmp(a.dmem, b.dmem, 4096)) o_que += " DMEM";
        if (std::memcmp(&a.v, &b.v, sizeof a.v)) o_que += " vetores";
        if (std::memcmp(&a.acc_alto, &b.acc_alto, 64)) o_que += " acumulador";
        if (std::memcmp(a.r, b.r, sizeof a.r)) o_que += " registradores";
        if (a.pc != b.pc || a.npc != b.npc || a.status != b.status) o_que += " pc";
        if (std::memcmp(&a.vcol, &b.vcol, 6) || a.divin != b.divin || a.divout != b.divout) o_que += " flags";
        if (a.atual.le != b.atual.le || a.atual.sp != b.atual.sp || a.atual.ram != b.atual.ram) o_que += " DMA";
        if (a.instrucoes != b.instrucoes) o_que += " instruções";
        if (ram[0] != ram[1]) o_que += " RDRAM";
        if (!o_que.empty()) { CONFERE(false, "RSP sorteado, programa %d: diferente do interpretador:%s", p, o_que.c_str()); return; }
    }
    std::printf("n64: %d microcódigos sorteados, iguais nos dois interpretadores e no tradutor\n%s", feitos, lado[1].r->status().c_str());
}

void comparar(const std::string& pasta, const std::string& arq, int parte, int de) {
    const auto l = ler_lista(arq);
    int n = 0;
    for (size_t k = (size_t)parte; k < l.size(); k += (size_t)de) {
        Jogo j;
        if (!j.abrir("n64", pasta + "/" + l[k].rom, {{"video3d", "processador"}, {"comparar", "1"}})) continue;
        j.rodar(std::min(l[k].quadros, 20));
        CONFERE(j.n->parada().empty(), "%s: %s", l[k].rom.c_str(), j.n->parada().c_str());
        // E o estado no meio do programa: o fim tem de ser o mesmo.
        Jogo a;
        if (!a.abrir("n64", pasta + "/" + l[k].rom, {{"video3d", "processador"}})) continue;
        const int meio = l[k].quadros / 2;
        a.rodar(meio);
        std::vector<uint8_t> d;
        a.n->salvar_estado(d);
        a.rodar(3);
        CONFERE(a.n->carregar_estado(d), "%s: não carregou o estado", l[k].rom.c_str());
        a.rodar(l[k].quadros - meio);
        CONFERE(hex(a.c.hash()) == l[k].hash, "%s: outra tela depois do estado", l[k].rom.c_str());
        n++;
    }
    std::printf("n64: %d programas comparados\n", n);
}
}  // namespace

int main(int argc, char** argv) {
    const std::string modo = argc > 1 ? argv[1] : "", tmp = argc > 2 ? argv[2] : "tmp-n64", pasta = argc > 3 ? argv[3] : "", lista = argc > 4 ? argv[4] : "";
    int parte = 0, de = 1;
    bool gravar = false;
    for (int k = 3; k < argc; k++) {
        const std::string a = argv[k];
        if (a == "--parte" && k + 2 < argc) parte = std::atoi(argv[k + 1]), de = std::atoi(argv[k + 2]);
        if (a == "--gravar") gravar = true;
    }
    if (modo != "console" && modo != "rsp" && !pasta.empty()) pular_sem_externo(pasta);
    if (modo == "console") console(tmp), excecoes(tmp), programa_do_rsp(tmp);
    else if (modo == "lista") CONFERE(passar_lista(pasta, lista, false, parte, de, gravar), "lista vazia");
    else if (modo == "rsp") rsp_sorteado(argc > 3 ? std::atoi(argv[3]) : 20000);
    else if (modo == "rsp-programas") { so_rsp = true; CONFERE(passar_lista(pasta, lista, false, parte, de, false), "lista vazia"); }
    else if (modo == "comparar") comparar(pasta, lista, parte, de);
    else if (modo == "placa") {
#ifdef RHEMU_COM_EGL
        if (!placa_gl::contexto()) { std::printf("sem OpenGL 4.5 nesta máquina: pulado\n"); return 77; }
        if (argc > 5) placa_gl::pasta_dos_sombreadores = argv[5];
        rhemu::g3d::fabrica_computo_de_teste = placa_gl::computo_gl;
        CONFERE(passar_lista(pasta, lista, true, parte, de, gravar), "lista vazia");
#else
        return 77;
#endif
    } else { std::printf("uso: teste_n64 console|lista|placa|comparar ...\n"); return 2; }
    std::printf(falhas ? "%d falha(s)\n" : "teste_n64: tudo certo\n", falhas);
    return falhas != 0;
}
