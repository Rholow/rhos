// RH-Emu — SH-4 (Dreamcast) e SH-2 (Saturn), S5:
//  1. o interpretador de referência contra o SingleStepTests/sh4 (instrução por instrução, com a memória);
//  2. o tradutor contra a referência, com programas aleatórios: desvios com e sem delay slot, troca de banco e de modo
//     da FPU, divisão, MAC, exceção e volta.
// Uso: teste_sh <pasta do sh4> [programas]
#include "externos.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>

#include "../src/core/jit/fp_host.hpp"
#include "../src/core/sh/interpretador.hpp"
#include "../src/core/sh/tradutor.hpp"
#include "maquina32.hpp"

using namespace rhemu;
using namespace teste;
namespace S = rhemu::sh;
namespace fs = std::filesystem;

namespace {

// ------------------------------------------------------------------ SingleStepTests
struct Ciclo { uint32_t faz, bpc, bval, eend, etam, lend, ltam; uint64_t eval, lval; };
struct Caso { uint32_t ini[69], fim[69]; Ciclo c[4]; uint32_t op[5]; };
template <class T> T tira(const uint8_t*& p) { T v; std::memcpy(&v, p, sizeof v); p += sizeof v; return v; }

struct Bus final : jit::Barramento {
    const Caso* t = nullptr;
    int passo = 0, lidas = 0;
    uint32_t so_baixo = ~0u;
    std::string erro;
    uint32_t ler(uint32_t e, uint32_t larg) override {
        if (!lidas) { lidas = 1; return (passo < 2 ? t->op[passo] : t->c[passo].bval) & 0xFFFF; }  // o valor anotado falha em alguns casos
        const Ciclo& k = t->c[(passo + 1) & 3];  // o acesso é anotado no ciclo seguinte
        if (!passo || passo == 3) { if (erro.empty()) erro = "leitura fora de hora"; return 0; }
        if (!(k.faz & 1)) { if (erro.empty()) erro = "leitura a mais"; return 0; }
        if (((e ^ k.lend) & so_baixo) && !(k.ltam == 8 && e == k.lend + 4) && erro.empty()) erro = "leitura no endereço errado";
        if (k.ltam == 8) return (uint32_t)(e == k.lend ? k.lval : k.lval >> 32);
        return (uint32_t)k.lval & (larg == 32 ? ~0u : (1u << larg) - 1);
    }
    void esc(uint32_t e, uint32_t v, uint32_t larg) override {
        if (e == S::kLdtlb) return;   // a LDTLB, que o console atende (D-383)
        const Ciclo& k = t->c[(passo + 1) & 3];
        if (!(k.faz & 2)) { if (erro.empty()) erro = "escrita a mais"; return; }
        const uint32_t m = larg == 32 ? ~0u : (1u << larg) - 1;
        const uint32_t quer = k.etam == 8 && e != k.eend ? (uint32_t)(k.eval >> 32) : (uint32_t)k.eval;
        if ((e != k.eend && !(k.etam == 8 && e == k.eend + 4)) || (v & m) != (quer & m))
            if (erro.empty()) {
                char s[96];
                std::snprintf(s, sizeof s, "escreveu %X em %X, esperado %X em %X", (unsigned)v, (unsigned)e, (unsigned)quer, (unsigned)k.eend);
                erro = s;
            }
    }
    uint32_t espiar(uint32_t) override { return 0; }
};

bool perto(uint32_t a, uint32_t b) {
    if (a == b) return true;
    float x, y;
    std::memcpy(&x, &a, 4), std::memcpy(&y, &b, 4);
    if (std::isnan(x) && std::isnan(y)) return true;
    // Quem gerou os testes estourou para infinito também arredondando para zero.
    if (std::isinf(y)) x = std::signbit(x) == std::signbit(y) && std::fabs(x) > 3.4028e38f ? y : x;
    if (x == y) return true;
    const float d = std::fabs(x - y);
    return d <= 1e-6f || d <= std::fabs(x) * 1e-5f;
}

// FIPR e FTRV: o gerador somou em double. A folga é a do maior termo da soma.
bool perto_soma(uint32_t a, uint32_t b, const Caso& t, uint32_t o, int j) {
    const auto f = [](uint32_t v) { float x; std::memcpy(&x, &v, 4); return (double)x; };
    const uint32_t *fr = t.ini + 40, *xf = t.ini + 24, n = o >> 8 & 15;
    double s = 0;
    for (uint32_t k = 0; k < 4; k++)
        s += std::fabs((o >> 4 & 15) == 14 ? f(fr[(n & 12) + k]) * f(fr[4 * (n & 3) + k]) : f(xf[4 * k + (uint32_t)(j & 3)]) * f(fr[(n & 12) + k]));
    return !(s < 3.4e38) || std::fabs(f(a) - f(b)) <= s * 1e-6;
}

template <S::Modelo K>
void passo_a_passo(const fs::path& pasta, int& arquivos, int& casos, const std::vector<std::string>& so) {
    S::InterpretadorSh<K> ref;
    jit::Contexto c;
    S::instalar_ajudas<K>(c);
    static const char* const nomes[] = {"PC", "GBR", "SR", "SSR", "SPC", "VBR", "SGR", "DBR", "MACL", "MACH", "PR", "FPSCR", "FPUL"};
    static const uint16_t onde[] = {0, S::GBR, 0, S::SSR, S::SPC, S::VBR, S::SGR, S::DBR, S::MACL, S::MACH, S::PR, S::FPSCR, S::FPUL};
    std::vector<fs::path> v;
    for (const auto& e : fs::directory_iterator(pasta))
        if (e.path().extension() == ".bin") v.push_back(e.path());
    std::sort(v.begin(), v.end());
    for (const auto& arq : v) {
        const std::string nome = arq.filename().string().substr(0, 16);
        if (!so.empty() && std::none_of(so.begin(), so.end(), [&](auto& s) { return arq.filename().string().rfind(s, 0) == 0; })) continue;
        std::ifstream f(arq, std::ios::binary);
        const std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), {});
        const uint8_t *p = d.data(), *fim = p + d.size();
        int ruins = 0;
        bool usou = false;
        while (p + 788 <= fim) {
            Caso t{};
            const uint8_t* q = p;
            p += tira<int32_t>(q);
            for (uint32_t* e : {t.ini, t.fim}) {
                tira<uint64_t>(q);
                for (int j = 0; j < 69; j++) e[j] = tira<uint32_t>(q);
            }
            tira<uint64_t>(q), tira<uint32_t>(q);
            for (Ciclo& k : t.c) {
                k.faz = tira<uint32_t>(q), k.bpc = tira<uint32_t>(q), k.bval = tira<uint32_t>(q), k.eend = tira<uint32_t>(q);
                k.eval = tira<uint64_t>(q), k.etam = tira<uint32_t>(q), k.lend = tira<uint32_t>(q);
                k.lval = tira<uint64_t>(q), k.ltam = tira<uint32_t>(q);
            }
            tira<uint64_t>(q);
            for (uint32_t& o : t.op) o = tira<uint32_t>(q);
            // O SH-2 não tem banco, FPU nem as instruções novas: confere só o que existe nele.
            if constexpr (K == S::Modelo::Sh2) {
                const uint32_t o = t.op[1], a = o >> 12, z = o & 15, y = o >> 4 & 15;
                const bool nao = a == 15 || (a == 0 && ((z == 2 && y > 2) || (z == 3 && y > 2) || (z == 8 && y > 2) || (z == 10 && y > 2) || o == 0x002B || o == 0x001B)) ||
                                 (a == 4 && (z == 12 || z == 13 || ((z == 3 || z == 7 || z == 14) && y != 1 && y != 2) || ((z == 2 || z == 6 || z == 10) && y > 2))) || (o >> 8) == 0xC3;
                if (nao) break;
            }
            if (t.op[1] == 0x001B || (K == S::Modelo::Sh4 && (t.op[1] >> 8) == 0xC3)) break;  // SLEEP espera no console; o gerador não fez o TRAPA
            // DIV1 Rn,Rn: o emulador que gerou os testes não segue o manual, que lê Rm antes de deslocar.
            if ((t.op[1] & 0xF00F) == 0x3004 && (t.op[1] >> 8 & 15) == (t.op[1] >> 4 & 15)) continue;
            usou = true;
            S::reiniciar(c, 0, K);
            uint32_t* r = c.regs;
            const uint32_t* e = t.ini + 56;
            for (int j = 0; j < 16; j++) r[j] = t.ini[j], r[S::XF + j] = t.ini[24 + j], r[S::FR + j] = t.ini[40 + j];
            for (int j = 0; j < 8; j++) r[S::RB + j] = t.ini[16 + j];
            const uint32_t sr = e[2] & (K == S::Modelo::Sh4 ? 0x700083F3u : 0x3F3u);
            r[S::T] = sr & 1, r[S::Q] = sr >> 8 & 1, r[S::M] = sr >> 9 & 1, r[S::SR] = sr & ~0x301u;
            for (int j = 3; j < 13; j++) r[onde[j]] = e[j];
            r[S::GBR] = e[1];
            r[S::FPSCR] = e[11] & 0x3FFFFF;
            if constexpr (K == S::Modelo::Sh2) r[S::FPSCR] = 0;
            c.fp_modo = S::modo_fp(r[S::FPSCR]);
            c.pc = K == S::Modelo::Sh4 ? (e[0] & ~S::kPcModo) | S::modo_pc(r[S::FPSCR]) : e[0];
            Bus bus;
            bus.t = &t;
            // Os bits 28 e 30 do PC são o modo da FPU: contas com o PC só valem nos 28 de baixo (os jogos rodam em 0x0C, 0x8C e 0xA0).
            const uint32_t so_pc = K == S::Modelo::Sh4 ? 0x0FFFFFFF : ~0u, o = t.op[1], a = o >> 12;
            const uint32_t so_sr = K == S::Modelo::Sh4 ? 0x700083F3u : 0x3F3u;
            const bool rel_pc = a == 9 || a == 13;
            if (rel_pc) bus.so_baixo = so_pc;
            {
                const jit::FpDoConsole fp(true, c.fp_modo);
                for (int k = 0; k < 4; k++) {
                    bus.passo = k, bus.lidas = 0;
                    if (((c.pc ^ t.c[k].bpc) & so_pc) && bus.erro.empty()) { char z[80]; std::snprintf(z, sizeof z, "buscou em %X, esperado %X", (unsigned)c.pc, (unsigned)t.c[k].bpc); bus.erro = z; }
                    ref.passo(c, bus);
                }
            }
            if (r[S::ATRASO]) continue;  // desvio para si mesmo: o gerador já fez o delay slot
            std::string erro = bus.erro;
            const auto confere = [&](const char* n, int k, uint32_t tem, uint32_t quer, bool fp) {
                if (erro.empty() && !(fp ? perto(tem, quer) : tem == quer)) {
                    char s[96];
                    std::snprintf(s, sizeof s, "%s%d = %08X, esperado %08X", n, k, (unsigned)tem, (unsigned)quer);
                    erro = s;
                }
            };
            const uint32_t* w = t.fim + 56;
            // RTE: pelo manual o delay slot já usa o banco novo; o emulador que gerou os testes usa o antigo.
            const bool rte = o == 0x002B;
            for (int j = rte ? 8 : 0; j < 16; j++) confere("R", j, (r[j] ^ t.fim[j]) & ((o >> 8) == 0xC7 && !j ? so_pc : (o & 0xF0FF) == 2 && j == (int)(o >> 8 & 15) ? so_sr : ~0u) ? r[j] : t.fim[j], t.fim[j], false);
            if (K == S::Modelo::Sh4) {
                for (int j = rte ? 8 : 0; j < 8; j++) confere("banco ", j, r[S::RB + j], t.fim[16 + j], false);
                const bool d64 = r[S::FPSCR] & S::kFpPR;
                for (int j = 0; j < 16; j++) {
                    // Em double só a metade de cima serve para "perto".
                    if (d64 && (j & 1) && (r[S::FR + j - 1] == t.fim[40 + j - 1] || r[S::FR + j - 1] + 1 == t.fim[40 + j - 1])) continue;
                    const bool soma = (o & 0xF0FF) == 0xF0ED || (o & 0xF3FF) == 0xF1FD;
                    if (soma && perto_soma(r[S::FR + j], t.fim[40 + j], t, o, j)) continue;
                    confere("FR", j, r[S::FR + j], t.fim[40 + j], true), confere("XF", j, r[S::XF + j], t.fim[24 + j], true);
                }
            }
            confere(nomes[0], 0, c.pc & so_pc, w[0] & so_pc, false);
            confere("SR", 0, S::sr_de(r), w[2] & (K == S::Modelo::Sh4 ? 0x700083F3u : 0x3F3u), false);
            for (int j : {1, 5, 8, 9}) confere(nomes[j], 0, r[onde[j]], w[j], false);
            confere("PR", 0, r[S::PR] & so_pc, w[10] & so_pc, false);
            if (K == S::Modelo::Sh4)
                for (int j : {3, 4, 6, 7, 11, 12}) confere(nomes[j], 0, r[onde[j]], j == 11 ? w[j] & 0x3FFFFF : w[j], j == 12);
            casos++;
            if (!erro.empty() && !ruins++) std::printf("  %s (%04X, FPSCR %X): %s\n", arq.filename().string().c_str(), (unsigned)t.op[1], (unsigned)t.ini[67], erro.c_str());
        }
        arquivos += usou;
        CONFERE(!ruins, "%s: %d casos diferentes (%s)", arq.filename().string().c_str(), ruins, K == S::Modelo::Sh4 ? "SH-4" : "SH-2");
    }
}

// ------------------------------------------------------------------ programas aleatórios
constexpr uint32_t kBase = 0x0C010000, kDados = 0x0C200000, kTrat = 0x0C300000;

template <S::Modelo K>
struct Gerador {
    static constexpr bool S4 = K == S::Modelo::Sh4;
    std::mt19937& rng;
    std::vector<uint16_t> p{};
    size_t alvo = 0;  // até onde um desvio de antes pode cair
    uint32_t a(uint32_t n) { return rng() % n; }
    uint32_t reg() { return a(12); }
    void por(uint32_t v) { p.push_back((uint16_t)v); }
    uint32_t nm(uint32_t op, uint32_t f) { return op << 12 | reg() << 8 | reg() << 4 | f; }
    uint32_t alu() {
        switch (a(12)) {
            case 0: { static const uint8_t f[] = {7, 8, 9, 10, 11, 12, 13, 14, 15}; return nm(2, f[a(9)]); }
            case 1: case 2: { static const uint8_t f[] = {0, 2, 3, 4, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 15}; return nm(3, f[a(15)]); }
            case 3: { static const uint8_t f[] = {0x00, 0x20, 0x01, 0x21, 0x04, 0x24, 0x05, 0x25, 0x10, 0x11, 0x15, 0x08, 0x18, 0x28, 0x09, 0x19, 0x29}; return 0x4000 | reg() << 8 | f[a(17)]; }
            case 4: if (S4) return nm(4, 12 + a(2)); [[fallthrough]];
            case 5: { static const uint8_t f[] = {3, 7, 8, 9, 10, 11, 12, 13, 14, 15}; return nm(6, f[a(10)]); }
            case 6: return 0x7000 | reg() << 8 | a(256);
            case 7: return 0xE000 | reg() << 8 | a(256);
            case 8: return 0x8800 | a(256);
            case 9: return 0xC800 | a(4) << 8 | a(256);
            case 10: {
                static const uint8_t f2[] = {0x02, 0x12, 0x0A, 0x1A, 0x2A, 0x29, 0x07}, f4[] = {0x32, 0x42, 0x82, 0xF2, 0x3A, 0x5A, 0x6A, 0xFA};
                const uint32_t f = S4 && a(2) ? f4[a(8)] : f2[a(7)];
                return f == 7 ? nm(0, 7) : reg() << 8 | f;
            }
            default: {
                static const uint16_t f[] = {0x0008, 0x0018, 0x0028, 0x0019, 0x0009, 0x0048, 0x0058, 0x400A, 0x401A, 0x405A, 0x403E, 0x40BE};
                const uint32_t v = f[a(S4 ? 12 : 5)];
                return v >= 0x4000 ? v | reg() << 8 : v;
            }
        }
    }
    uint32_t fpu() {
        const uint32_t n = a(16), m = a(16);
        switch (a(6)) {
            case 0: case 1: { static const uint8_t f[] = {0, 1, 2, 3, 4, 5, 12, 14}; return 0xF000 | n << 8 | m << 4 | f[a(8)]; }
            case 2: { static const uint8_t f[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 14}; return 0xF00D | n << 8 | (uint32_t)f[a(13)] << 4; }
            case 3: return a(2) ? 0xF1FD | a(4) << 10 : 0xF0FD | a(8) << 9;
            case 4: return a(3) ? 0xF000 | n << 8 | m << 4 | 12 : 0xFBFD;
            default: return 0xF3FD;
        }
    }
    // Acesso à memória; quem usa R0 como índice põe antes um valor pequeno.
    uint32_t mem() {
        const uint32_t r = reg(), t = a(3), ptr = 12 + t;  // r12 bytes, r13 de 16, r14 de 32 bits
        switch (a(S4 ? 14 : 11)) {
            case 0: return 0x2000 | ptr << 8 | r << 4 | t;
            case 1: return 0x2004 | ptr << 8 | r << 4 | t;
            case 2: return 0x6000 | r << 8 | ptr << 4 | t;
            case 3: return 0x6004 | r << 8 | ptr << 4 | t;
            case 4: return t == 2 ? 0x1000 | 14 << 8 | r << 4 | a(16) : (0x8000 | t << 8) | ptr << 4 | a(16);
            case 5: return t == 2 ? 0x5000 | r << 8 | 14 << 4 | a(16) : (0x8400 | t << 8) | ptr << 4 | a(16);
            case 6: if (p.size() < alvo) return alu(); por(0xE000 | (4 * a(32)));  return a(2) ? 0x0004 | ptr << 8 | r << 4 | t : 0x000C | r << 8 | ptr << 4 | t;
            case 7: if (a(3)) return 0xC000 | (a(2) ? 0x400 : 0) | t << 8 | a(256); if (p.size() < alvo) return alu(); por(0xE000 | a(128)); return 0xCC00 | a(4) << 8 | a(256);
            case 8: return a(2) ? 0x9000 | r << 8 | a(256) : 0xD000 | r << 8 | a(256);
            case 9: return a(2) ? 0x000F | 14 << 8 | 14 << 4 : 0x400F | 13 << 8 | 13 << 4;
            case 10: {
                static const uint8_t g[] = {0x02, 0x12, 0x03, 0x06, 0x16, 0x1B, 0x52, 0x56, 0x62, 0x33, 0x37, 0x83, 0x87, 0xF2};
                const uint32_t f = g[a(S4 ? 14 : 6)];
                return 0x4000 | (f == 0x1B ? 12 : 14) << 8 | f;
            }
            case 11: if (p.size() < alvo) return alu(); por(0xE000 | (8 * a(16))); return a(2) ? 0xF006 | a(16) << 8 | 15 << 4 : 0xF007 | 15 << 8 | a(16) << 4;
            case 12: { static const uint8_t f[] = {8, 9}; return 0xF000 | a(16) << 8 | 15 << 4 | f[a(2)]; }
            default: { static const uint8_t f[] = {10, 11}; return 0xF000 | 15 << 8 | a(16) << 4 | f[a(2)]; }
        }
    }
    uint32_t slot() { uint32_t v; do v = a(3) ? alu() : S4 ? fpu() : alu(); while (v == 0xF3FD); return v; }
    void enche(int n) { for (int k = 0; k < n; k++) por(alu()); }
    void desvio() {
        const uint32_t s = 3 + a(6);
        switch (a(S4 ? 9 : 8)) {
            case 0: por(0x8900 | a(2) << 9 | s); break;
            case 1: case 2: por(0x8D00 | a(2) << 9 | s), por(slot()); break;
            case 3: por(0xA000 | a(2) << 12 | s), por(slot()); break;
            // Daqui para baixo nenhum desvio de antes pode cair no meio da sequência: 12 instruções comuns antes.
            case 4: enche(12), por(0xE000 | 2 * s), por(0x0003 | a(2) << 5), por(slot()); break;
            case 5: case 6: {
                enche(12);
                if (p.size() & 1) por(9);
                const uint32_t q = a(3);  // mova: destino alinhado
                por(0xC700 | (3 + a(4)));
                if (q == 2) por(0x402A), por(0x000B);
                else por(q ? 0x402B : 0x400B);
                por(slot());
                break;
            }
            case 7: enche(12), por(0xC300 | a(32)); break;  // o tratador volta com RTE
            default: {
                enche(12);
                por(9), por(0x0302 - 0x0200 + 0x0000);  // STC SR,R1
                if (a(2)) por(0xE020), por(0x4028), por(0x4018), por(0x210A), por(0x410E);       // troca o banco
                else p.pop_back(), por(0x016A), por(0xE008), por(0x4028), por(0x210A), por(0x416A);  // troca o PR do FPSCR
            }
        }
        alvo = p.size() + 14;
    }
    void programa(size_t n) {
        while (p.size() < n) {
            const uint32_t k = a(12);
            if (k == 0) desvio();
            else if (k < 5) por(alu());
            else if (k < 8 || !S4) { const uint32_t v = a(2) || S4 ? mem() : alu(); por(v); }
            else por(fpu());
        }
        enche(20);
        por(0xAFFE), por(9);  // bra para si mesmo
    }
};

template <S::Modelo K>
void aleatorios(int rodadas, uint32_t semente) {
    constexpr bool S4 = K == S::Modelo::Sh4;
    std::mt19937 rng(semente);
    uint64_t instr = 0;
    int chegaram = 0;
    for (int k = 0; k < rodadas && !falhas; k++) {
        Maquina32<S::TradutorSh<K>, S::InterpretadorSh<K>> mq(true, !S4);
        Gerador<K> g{rng};
        g.programa(3000);
        for (size_t j = 0; j < g.p.size(); j++) mq.esc(kBase + 2 * (uint32_t)j, g.p[j], 2);
        for (uint32_t e = 0; e < 0x20000; e += 4) mq.esc(kDados + e, valor(rng), 4);
        for (uint32_t j = 0; j < 256; j++) mq.esc(kTrat + 4 * j, kTrat + 0x400, 4);  // tabela do SH-2
        for (uint32_t e : {kTrat + 0x100, kTrat + 0x400}) mq.esc(e, 0x002B, 2), mq.esc(e + 2, 9, 2);
        if (S4)  // as mesmas páginas nos outros modos do FPSCR
            for (uint32_t m : {S::kPcPR, S::kPcSZ, S::kPcModo})
                for (uint32_t e : {kBase, kTrat}) {
                    uint8_t* pg = mq.pagina(e);
                    const uint32_t i = (e | m) >> mq.mapa.bits_pagina;
                    mq.mapa.ler[i] = mq.mapa.esc[i] = pg;
                    mq.exec->mapa_mudou(i, 1);
                }
        S::reiniciar(mq.ctx, kBase, K);
        uint32_t* r = mq.ctx.regs;
        for (int j = 0; j < 12; j++) r[j] = valor(rng);
        r[12] = kDados + 0x8000, r[13] = kDados + 0xA000, r[14] = kDados + 0x10000, r[15] = kDados + 0x18000;
        r[S::GBR] = kDados + 0x400, r[S::VBR] = kTrat;
        if (S4) {
            for (int j = 0; j < 8; j++) r[S::RB + j] = valor(rng);
            for (int j = 0; j < 32; j++) r[S::FR + j] = valor(rng);
            S::por_fpscr(mq.ctx, 0x40000 * (k & 1) | (k >> 1 & 1));
        }
        const uint32_t fim = kBase + 2 * (uint32_t)(g.p.size() - 2);
        const auto pc = [&] { return S4 ? mq.ctx.pc & ~S::kPcModo : mq.ctx.pc; };
        uint32_t antes = 0;
        for (int f = 0; f < 9000 && pc() != fim && !mq.exec->diferenca(); f++) {
            if (pc() < fim && pc() >= kBase) antes = pc();
            mq.exec->rodar(mq.ctx.ciclos + 1 + rng() % 200);
        }
        if (mq.exec->diferenca()) {
            CONFERE(false, "programa %d:\n%s", k, mq.exec->relatorio().c_str());
            break;
        }
        if (pc() != fim) std::printf("  programa %d parou em %X (fim %X, antes %X)\n", k, (unsigned)pc(), (unsigned)fim, (unsigned)antes);
        chegaram += pc() == fim;
        instr += mq.exec->estatistica().instrucoes_comparadas;
    }
    std::printf("%s: %d programas aleatórios (%d até o fim), %llu instruções comparadas (%s)\n", S4 ? "SH-4" : "SH-2", rodadas, chegaram,
                (unsigned long long)instr, jit::nome_motor(jit::motor_padrao()));
    CONFERE(chegaram == rodadas, "nem todo programa chegou ao fim");
}
// Os dois SH-2 do Saturn na mesma memória: o mestre escreve uma função na RAM, chama o escravo pela caixa de correio,
// espera a resposta e troca a função. O escravo só acerta se os blocos dele caírem quando o outro escreve.
void dois_processadores(bool comparar) {
    using M = Maquina32<S::TradutorSh2, S::InterpretadorSh2>;
    M a(comparar, true), b(comparar, true);
    constexpr uint32_t kMestre = 0x06000000, kEscravo = 0x06010000, kFuncao = 0x06020000, kCaixa = 0x06030000;
    const auto por = [&](uint32_t e, std::initializer_list<uint32_t> v) { for (uint32_t x : v) a.esc(e, x, 2), e += 2; };
    // Mestre: r1 = função, r2 = caixa, r3 = "mov #n,r0" (muda a cada volta), r4 = voltas, r8 = soma das respostas.
    por(kMestre, {0x2131,          // mov.w r3,@r1      escreve a função
                  0xE001, 0x2202,  // mov #1,r0 / mov.l r0,@r2   pedido
                  0x6022,          // mov.l @r2,r0      espera
                  0x8801, 0x89FC,  // cmp/eq #1,r0 / bt
                  0x5021, 0x380C,  // mov.l @(4,r2),r0 / add r0,r8
                  0x7301, 0x4410, 0x8BF4,  // add #1,r3 / dt r4 / bf início
                  0xAFFE, 0x0009});
    // Escravo: espera o pedido, chama a função e responde.
    por(kEscravo, {0x6022, 0x8801, 0x8BFC, 0x410B, 0x0009, 0x1201, 0xE000, 0x2202, 0xAFF6, 0x0009});
    por(kFuncao, {0xE000, 0x000B, 0x0009});
    for (uint32_t e : {kMestre, kEscravo, kFuncao, kCaixa}) {
        const uint32_t pg = e >> b.mapa.bits_pagina;
        b.mapa.ler[pg] = b.mapa.esc[pg] = a.pagina(e);
        b.exec->mapa_mudou(pg, 1);
    }
    a.exec->juntar(*b.exec);
    S::reiniciar(a.ctx, kMestre, S::Modelo::Sh2), S::reiniciar(b.ctx, kEscravo, S::Modelo::Sh2);
    for (M* m : {&a, &b}) m->ctx.regs[1] = kFuncao, m->ctx.regs[2] = kCaixa;
    a.ctx.regs[3] = 0xE000, a.ctx.regs[4] = 100;
    for (int f = 0; f < 4000 && a.ctx.pc != kMestre + 22; f++)
        a.exec->rodar(a.ctx.ciclos + 32), b.exec->rodar(b.ctx.ciclos + 32);
    CONFERE(!a.exec->diferenca() && !b.exec->diferenca(), "%s%s", a.exec->relatorio().c_str(), b.exec->relatorio().c_str());
    CONFERE(a.ctx.pc == kMestre + 22 && a.ctx.regs[8] == 4950, "dois SH-2: soma %u, esperado 4950", (unsigned)a.ctx.regs[8]);
    std::printf("Dois SH-2%s: 100 funções trocadas, %u blocos do escravo derrubados pelo mestre\n", comparar ? " (comparando)" : "", (unsigned)b.exec->estatistica().invalidados);
}
}  // namespace

int main(int argc, char** argv) {
    const std::vector<std::string> so(argv + std::min(argc, 3), argv + argc);
    const int rodadas = argc > 2 ? std::atoi(argv[2]) : 60;
    if (argc > 1) pular_sem_externo(argv[1]);
    if (argc > 1 && fs::exists(argv[1])) {
        int arq = 0, casos = 0, arq2 = 0, casos2 = 0;
        passo_a_passo<S::Modelo::Sh4>(argv[1], arq, casos, so);
        passo_a_passo<S::Modelo::Sh2>(argv[1], arq2, casos2, so);
        std::printf("SingleStepTests: SH-4 %d arquivos e %d casos; no modo SH-2 %d arquivos e %d casos\n", arq, casos, arq2, casos2);
        CONFERE(arq > 200 || !so.empty(), "faltam arquivos do SingleStepTests/sh4 (tests/baixar-externos.sh)");
    } else {
        CONFERE(false, "faltam os testes em %s (rode tests/baixar-externos.sh)", argc > 1 ? argv[1] : "?");
    }
    aleatorios<S::Modelo::Sh4>(rodadas * 5, 4);
    aleatorios<S::Modelo::Sh2>(rodadas * 5, 2);
    dois_processadores(false), dois_processadores(true);
    std::printf(falhas ? "%d falha(s)\n" : "teste_sh: tudo certo\n", falhas);
    return falhas != 0;
}
