// RH-Emu — laços de espera (D-245 a D-248): o que o tradutor acha e pula, e o que ele não pode pular.
//   cpu: nos processadores do GBA (ARM e Thumb), DS (ARM9), PS1, N64, PSP, Saturn (SH-2) e Dreamcast (SH-4), uma máquina que
//        pula, uma que roda todas as voltas e uma que compara com o interpretador andam juntas, em fatias sorteadas, e têm de
//        ficar iguais (registradores, PC, ciclos, memória e as leituras com efeito) depois de cada fatia;
//   console: programas nossos, montados aqui, nos sete consoles inteiros: a imagem, o som e a RAM com e sem laco_espera têm
//        de ser iguais; a espera pelo vídeo tem de ser pulada, e a que lê algo com efeito ou grava, não.
// Uso: teste_espera cpu | console <pasta temporária> <pasta tests/externos> [console]
#include <filesystem>
#include <fstream>
#include <random>

#include "../src/core/arm/interpretador.hpp"
#include "../src/core/arm/tradutor.hpp"
#include "../src/core/mips/allegrex_interp.hpp"
#include "../src/core/mips/allegrex_tradutor.hpp"
#include "../src/core/mips/interpretador.hpp"
#include "../src/core/mips/r3000.hpp"
#include "../src/core/mips/tradutor.hpp"
#include "../src/core/mips/vr4300_cpu.hpp"
#include "../src/core/sh/interpretador.hpp"
#include "../src/core/sh/tradutor.hpp"
#include "maquina32.hpp"
#undef CONFERE
#include "consoles.hpp"
#include "ps1_disco.hpp"
#include "sat_disco.hpp"

using namespace rhemu;
namespace fs = std::filesystem;

namespace {
enum class Cpu { Arm, Thumb, Mips, Sh };

// Um montador com as poucas instruções que um laço de espera usa. Registradores 0 a 7 (nos MIPS, $t0 a $t7).
struct Montador {
    Cpu cpu;
    uint32_t base;                 // endereço da primeira instrução
    std::vector<uint8_t> d;        // código, na ordem de bytes do console
    bool grande;
    struct Salto { size_t em; int rotulo; };
    struct Const { size_t em; uint32_t v; };
    std::vector<Salto> saltos;
    std::vector<Const> consts;
    std::vector<size_t> rotulos;

    Montador(Cpu c, uint32_t b, bool g) : cpu(c), base(b), grande(g) {}
    void por(uint32_t v, uint32_t n) { for (uint32_t k = 0; k < n; k++) d.push_back((uint8_t)(v >> 8 * (grande ? n - 1 - k : k))); }
    uint32_t le(size_t o, uint32_t n) const { uint32_t v = 0; for (uint32_t k = 0; k < n; k++) v |= (uint32_t)d[o + k] << 8 * (grande ? n - 1 - k : k); return v; }
    void troca(size_t o, uint32_t v, uint32_t n) { for (uint32_t k = 0; k < n; k++) d[o + k] = (uint8_t)(v >> 8 * (grande ? n - 1 - k : k)); }
    uint32_t r(int k) const { return (uint32_t)(cpu == Cpu::Mips ? k + 8 : k); }
    int rotulo() { rotulos.push_back(~size_t(0)); return (int)rotulos.size() - 1; }
    void aqui(int l) { rotulos[(size_t)l] = d.size(); }
    int marca() { const int l = rotulo(); aqui(l); return l; }

    void li(int a, uint32_t v) {
        if (cpu == Cpu::Mips) return por(0x3C000000 | r(a) << 16 | v >> 16, 4), por(0x34000000 | r(a) << 21 | r(a) << 16 | (v & 0xFFFF), 4);
        consts.push_back({d.size(), v});   // a constante fica no fim do programa
        if (cpu == Cpu::Arm) por(0xE59F0000 | r(a) << 12, 4);
        else por(cpu == Cpu::Thumb ? 0x4800 | r(a) << 8 : 0xD000 | r(a) << 8, 2);
    }
    void ld(int a, int e) {
        if (cpu == Cpu::Mips) por(0x8C000000 | r(e) << 21 | r(a) << 16, 4), por(0, 4);   // o R3000 entrega na segunda instrução
        else if (cpu == Cpu::Arm) por(0xE5900000 | r(e) << 16 | r(a) << 12, 4);
        else por(cpu == Cpu::Thumb ? 0x6800 | r(e) << 3 | r(a) : 0x6002 | r(a) << 8 | r(e) << 4, 2);
    }
    void st(int a, int e) {
        if (cpu == Cpu::Mips) por(0xAC000000 | r(e) << 21 | r(a) << 16, 4);
        else if (cpu == Cpu::Arm) por(0xE5800000 | r(e) << 16 | r(a) << 12, 4);
        else por(cpu == Cpu::Thumb ? 0x6000 | r(e) << 3 | r(a) : 0x2002 | r(e) << 8 | r(a) << 4, 2);
    }
    void mais1(int a) {
        if (cpu == Cpu::Mips) por(0x25000001 | (r(a) - 8) << 21 | r(a) << 16, 4);
        else if (cpu == Cpu::Arm) por(0xE2800001 | r(a) << 16 | r(a) << 12, 4);
        else por(cpu == Cpu::Thumb ? 0x3001 | r(a) << 8 : 0x7001 | r(a) << 8, 2);
    }
    // Salta se (a & m) for zero (`com` = false) ou não for (`com` = true).
    void se(int a, int m, bool com, int l) {
        if (cpu == Cpu::Mips) {
            por(0x00000824 | r(a) << 21 | r(m) << 16, 4);   // and $at
            saltos.push_back({d.size(), l}), por(com ? 0x14200000 : 0x10200000, 4), por(0, 4);
        } else if (cpu == Cpu::Arm) {
            por(0xE1100000 | r(a) << 16 | r(m), 4);
            saltos.push_back({d.size(), l}), por(com ? 0x1A000000 : 0x0A000000, 4);
        } else if (cpu == Cpu::Thumb) {
            por(0x4200 | r(m) << 3 | r(a), 2);
            saltos.push_back({d.size(), l}), por(com ? 0xD100 : 0xD000, 2);
        } else {
            por(0x2008 | r(a) << 8 | r(m) << 4, 2);
            saltos.push_back({d.size(), l}), por(com ? 0x8B00 : 0x8900, 2);
        }
    }
    void vai(int l) {
        saltos.push_back({d.size(), l});
        if (cpu == Cpu::Mips) por(0x10000000, 4), por(0, 4);
        else if (cpu == Cpu::Arm) por(0xEA000000, 4);
        else if (cpu == Cpu::Thumb) por(0xE000, 2);
        else por(0xA000, 2), por(9, 2);
    }
    const std::vector<uint8_t>& fechar() {
        while ((base + d.size()) & 3) por(cpu == Cpu::Sh ? 9 : 0, 2);
        for (const Const& c : consts) {
            const uint32_t pc = base + (uint32_t)c.em, onde = base + (uint32_t)d.size();
            if (cpu == Cpu::Arm) troca(c.em, le(c.em, 4) | (onde - pc - 8), 4);
            else troca(c.em, le(c.em, 2) | (onde - ((pc + 4) & ~3u)) / 4, 2);
            por(c.v, 4);
        }
        for (const Salto& s : saltos) {
            const int32_t o = (int32_t)rotulos[(size_t)s.rotulo] - (int32_t)s.em;
            if (cpu == Cpu::Mips) troca(s.em, le(s.em, 4) | ((uint32_t)(o / 4 - 1) & 0xFFFF), 4);
            else if (cpu == Cpu::Arm) troca(s.em, le(s.em, 4) | ((uint32_t)(o / 4 - 2) & 0xFFFFFF), 4);
            else troca(s.em, le(s.em, 2) | ((uint32_t)(o / 2 - 2) & ((le(s.em, 2) & 0xF000) == (cpu == Cpu::Thumb ? 0xE000u : 0xA000u) ? 0x7FF | (cpu == Cpu::Sh ? 0x800u : 0u) : 0xFFu)), 2);
        }
        return d;
    }
};

// ------------------------------------------------------------------ cpu
constexpr uint32_t kBase = 0x02000000, kDados = 0x02400000, kChip = 0x05000000;
constexpr uint32_t kA = kDados, kB = kDados + 4, kConta = kDados + 8, kOutra = kDados + 12;   // RAM
constexpr uint32_t kFixo = kChip, kMuda = kChip + 0x10, kEfeito = kChip + 0x20, kSemTabela = kChip + 0x30;

enum Caso { UmBloco, UmBlocoChip, DoisBlocos, TresBlocos, Muda, ComEscrita, ComContador, ComEfeito, SemTabela, kCasos };
const char* const kNomes[kCasos] = {"1 bloco (RAM)", "1 bloco (chip)", "2 blocos", "3 blocos", "valor que muda sozinho", "com escrita", "com contador", "chip com efeito", "chip fora da tabela"};

// `seg`: o segmento dos endereços (no VR4300, KSEG0; o resto da memória dele passa pela TLB).
Montador laco(Cpu cpu, bool grande, Caso k, uint32_t seg) {
    enum { T, U, A, B, M, S, N, C };
    Montador m(cpu, kBase | seg, grande);
    m.li(A, seg | (k == UmBlocoChip ? kFixo : k == Muda ? kMuda : k == ComEfeito ? kEfeito : k == SemTabela ? kSemTabela : kA));
    m.li(B, seg | (k == DoisBlocos ? kFixo : kB)), m.li(C, seg | (k == TresBlocos ? kMuda : kOutra)), m.li(S, seg | kConta), m.li(M, 1), m.li(N, 0);
    const int l = m.marca(), fora = m.rotulo();
    m.ld(T, A);
    if (k == DoisBlocos || k == TresBlocos) m.se(T, M, true, fora), m.ld(U, B);
    if (k == TresBlocos) m.se(U, M, true, fora), m.ld(U, C);
    if (k == ComEscrita) m.st(T, C);
    if (k == ComContador) m.mais1(N);
    m.se(k == DoisBlocos || k == TresBlocos ? U : T, M, false, l);
    m.aqui(fora);
    m.mais1(N), m.st(N, S), m.vai(l);
    m.fechar();
    return m;
}

struct Chip { uint32_t fixo = 0, efeitos = 0; const jit::Contexto* c = nullptr; };
template <class Trad, class Ref>
struct Maq : teste::Maquina32<Trad, Ref> {
    Chip chip;
    Maq(bool grande, jit::Motor motor, bool pula, bool compara) : teste::Maquina32<Trad, Ref>(false, grande, 16, motor) {
        jit::Mapa& m = this->mapa;
        chip.c = &this->ctx;
        m.chip = &chip;
        m.chip_ler = [](void* p, uint32_t e) -> uint32_t { return ler_chip(p, e & ~3u) >> (e & 3) * 8 & 0xFF; };
        m.chip_ler_larg = [](void* p, uint32_t e, uint32_t) -> uint32_t { return ler_chip(p, e); };
        m.chip_esc_larg = [](void*, uint32_t, uint32_t, uint32_t) {};
        m.espera = pula;
        m.fixas = {{kFixo, kFixo + 4, 0x1FFFFFFF}, {kMuda, kMuda + 4, 0x1FFFFFFF, true}};
        m.vale = [](void* p, uint32_t) -> uint32_t { return 128 - (static_cast<Chip*>(p)->c->ciclos & 127); };
        this->exec->comparar(compara);
    }
    static uint32_t ler_chip(void* p, uint32_t e) {
        Chip& c = *static_cast<Chip*>(p);
        switch (e & 0x1FFFFFFF) {
            case kFixo: return c.fixo;
            case kMuda: return c.c->ciclos >> 7;
            case kEfeito: return ++c.efeitos >> 6;
            case kSemTabela: return c.c->ciclos >> 9;
        }
        return 0;
    }
};

template <class Trad, class Ref, class Ini>
void cpu(const char* nome, Cpu c, bool grande, jit::Motor motor, Ini ini, uint32_t seg = 0) {
    for (int k = 0; k < kCasos; k++) {
        const Montador prog = laco(c, grande, (Caso)k, seg);
        Maq<Trad, Ref> pula(grande, motor, true, false), roda(grande, motor, false, false), compara(grande, motor, true, true);
        Maq<Trad, Ref>* todas[3] = {&pula, &roda, &compara};
        for (auto* m : todas) {
            m->bloco(kBase | seg, prog.d.data(), prog.d.size());
            for (uint32_t e : {kA, kB, kConta, kOutra}) m->esc(e | seg, 0, 4);
            ini(m->ctx);
            m->ctx.ciclos = 0xFFFF8000u;   // os ciclos dão a volta em 32 bits no meio do teste
        }
        std::mt19937 rng((uint32_t)k + 1);
        bool ok = true;
        const int fatias = 400;
        for (int f = 0; f < fatias && ok; f++) {
            const uint32_t passo = 1 + rng() % (rng() % 4 ? 3000 : 40), a = rng() % 4 == 0, b = rng() % 6 == 0, x = rng() % 4 == 0;
            for (auto* m : todas) {
                m->esc(kA | seg, a, 4), m->esc(kB | seg, b, 4), m->chip.fixo = x;
                m->exec->rodar(m->ctx.ciclos + passo);
            }
            for (auto* m : {&roda, &compara}) {
                ok = ok && !m->exec->diferenca() && !std::memcmp(m->ctx.regs, pula.ctx.regs, 4 * jit::kRegsEstado) && m->ctx.pc == pula.ctx.pc && m->ctx.ciclos == pula.ctx.ciclos &&
                     m->ler(kConta | seg, 4) == pula.ler(kConta | seg, 4) && m->ler(kOutra | seg, 4) == pula.ler(kOutra | seg, 4) && (m == &compara || m->chip.efeitos == pula.chip.efeitos);
                CONFERE(ok, "%s, %s: diferente na fatia %d (%s): pc %08X e %08X, ciclos %u e %u\n%s", nome, kNomes[k], f, m == &roda ? "sem pular" : "comparando", (unsigned)pula.ctx.pc,
                        (unsigned)m->ctx.pc, (unsigned)pula.ctx.ciclos, (unsigned)m->ctx.ciclos, m->exec->relatorio().c_str());
            }
        }
        const uint32_t achados = pula.exec->estatistica().lacos_espera, conta = (uint32_t)pula.ler(kConta | seg, 4);
        const uint64_t pulados = pula.ctx.espera_pulados, total = pula.ctx.ciclos + 0x8000u;
        const bool acha = k != ComEscrita && k != ComContador, salta = k <= Muda;
        std::printf("  %-14s %-24s %u laço(s), %4.1f%% dos ciclos pulados, %u voltas de fora\n", nome, kNomes[k], achados, 100.0 * (double)pulados / (double)total, conta);
        CONFERE(acha ? achados > 0 : achados == 0, "%s, %s: %u laços achados", nome, kNomes[k], achados);
        CONFERE(salta ? pulados > total / (k == TresBlocos ? 20 : 5) : pulados == 0, "%s, %s: %llu de %llu ciclos pulados", nome, kNomes[k], (unsigned long long)pulados, (unsigned long long)total);
        CONFERE(conta > 10, "%s, %s: o laço não saiu (%u)", nome, kNomes[k], conta);
        CONFERE(!roda.ctx.espera_pulados && !compara.ctx.espera_pulados && !roda.exec->estatistica().lacos_espera, "%s, %s: pulou desligado", nome, kNomes[k]);
    }
}
struct TradV5 : arm::Tradutor { TradV5() : arm::Tradutor(arm::Variante::V5TE) {} };
struct RefV5 : arm::Interpretador { RefV5() : arm::Interpretador(arm::Variante::V5TE) {} };

void cpus(jit::Motor motor) {
    std::printf("Motor: %s\n", jit::nome_motor(motor));
    const auto gba = [](bool t) { return [t](jit::Contexto& c) { arm::reiniciar(c, kBase | (t ? 1u : 0u), true), c.regs[arm::CTRL] = arm::M_SYS | (t ? arm::T_BIT : 0);
        for (int l = 0; l < jit::kLinhasEspera; l++) for (int k = 0; k < 16; k++) c.espera[l][k] = (int8_t)((l * 5 + k * 3) % 7); }; };   // as esperas da memória do GBA
    cpu<arm::Tradutor, arm::Interpretador>("ARM7 (ARM)", Cpu::Arm, false, motor, gba(false));
    cpu<arm::Tradutor, arm::Interpretador>("ARM7 (Thumb)", Cpu::Thumb, false, motor, gba(true));
    for (bool t : {false, true})
        cpu<TradV5, RefV5>(t ? "ARM9 (Thumb)" : "ARM9 (ARM)", t ? Cpu::Thumb : Cpu::Arm, false, motor, [t](jit::Contexto& c) {
            arm::reiniciar(c, kBase | (t ? 1u : 0u), arm::Variante::V5TE), c.regs[arm::CTRL] = arm::M_SYS | (t ? arm::T_BIT : 0); });
    cpu<mips::Tradutor, mips::Interpretador>("R3000A", Cpu::Mips, false, motor, [](jit::Contexto& c) { mips::reiniciar(c, kBase), c.regs[mips::SR] = 0; });
    cpu<vr4300::Tradutor, vr4300::Interpretador>("VR4300", Cpu::Mips, true, motor, [](jit::Contexto& c) { vr4300::reiniciar(c, kBase | 0x80000000); }, 0x80000000);
    cpu<allegrex::Tradutor, allegrex::Interpretador>("Allegrex", Cpu::Mips, false, motor, [](jit::Contexto& c) { allegrex::reiniciar(c, kBase); });
    cpu<sh::TradutorSh2, sh::InterpretadorSh2>("SH-2", Cpu::Sh, true, motor, [](jit::Contexto& c) { sh::reiniciar(c, kBase, sh::Modelo::Sh2); });
    cpu<sh::TradutorSh<sh::Modelo::Sh4>, sh::InterpretadorSh<sh::Modelo::Sh4>>("SH-4", Cpu::Sh, false, motor, [](jit::Contexto& c) { sh::reiniciar(c, kBase, sh::Modelo::Sh4); });
}

// ------------------------------------------------------------------ console
std::string gravar(const std::string& arq, const std::vector<uint8_t>& d) {
    fs::create_directories(fs::path(arq).parent_path());
    std::ofstream(arq, std::ios::binary).write(reinterpret_cast<const char*>(d.data()), (std::streamsize)d.size());
    return arq;
}
void p32(std::vector<uint8_t>& d, size_t o, uint32_t v) { if (d.size() < o + 4) d.resize(o + 4); std::memcpy(&d[o], &v, 4); }
void copia(std::vector<uint8_t>& d, size_t o, const std::vector<uint8_t>& s) { if (d.size() < o + s.size()) d.resize(o + s.size()); std::memcpy(&d[o], s.data(), s.size()); }

enum class Tipo { Video, Efeito, Escrita };
// Espera o bit `masc` de `reg` ligar e desligar (ou, com `limpa`, liga e grava `limpa` de volta para apagar) e soma 1 em `conta`.
void espera_video(Montador& m, uint32_t reg, uint32_t masc, uint32_t conta, Tipo tipo, uint32_t limpa = 0) {
    enum { T, U, A, M = 4, S, N, C };
    m.li(A, reg), m.li(U, conta + 8), m.li(M, masc), m.li(S, conta), m.li(N, 0), m.li(C, limpa);
    const int volta = m.marca(), liga = m.marca();
    m.ld(T, A);
    if (tipo == Tipo::Escrita) m.st(T, U);
    m.se(T, M, false, liga);
    if (limpa) m.st(C, A);
    else {
        const int desliga = m.marca();
        m.ld(T, A);
        if (tipo == Tipo::Escrita) m.st(T, U);
        m.se(T, M, true, desliga);
    }
    m.mais1(N), m.st(N, S), m.vai(volta);
}

std::vector<uint8_t> rom_gba(uint32_t reg, Tipo t) {
    Montador m(Cpu::Arm, 0x080000C0, false);
    m.li(0, 0x04000100), m.li(1, 0x00800000), m.st(1, 0);   // contador 0 ligado
    espera_video(m, reg, t == Tipo::Efeito ? 0x80 : 1, 0x02000000, t);
    std::vector<uint8_t> r(0x400);
    p32(r, 0, 0xEA00002E), copia(r, 0xC0, m.fechar());
    return r;
}
std::vector<uint8_t> rom_nds(uint32_t reg, Tipo t) {
    std::vector<uint8_t> r(0x4000);
    std::memcpy(r.data(), "ESPERA", 6);
    for (uint32_t k = 0; k < 2; k++) {
        const uint32_t end = k ? 0x02380000 : 0x02000000, em = 0x1000 + k * 0x1000;
        Montador m(Cpu::Arm, end, false);
        m.li(0, 0x04000100), m.li(1, 0x00800000), m.st(1, 0);
        espera_video(m, reg, t == Tipo::Efeito ? 0x80 : 1, 0x02300000 + 16 * k, t);
        copia(r, em, m.fechar());
        const uint32_t v[4] = {em, end, end, 0x800};
        for (uint32_t i = 0; i < 4; i++) p32(r, 0x20 + 16 * k + 4 * i, v[i]);
    }
    return r;
}
std::vector<uint8_t> rom_n64(uint32_t reg, uint32_t masc, Tipo t) {
    Montador m(Cpu::Mips, 0x80000400, true);
    const uint32_t vi[14] = {0x3002, 0x300000, 320, 2, 0, 0x03E52239, 525, 0x0C15, 0x0C150C15, 0x006C02EC, 0x002501FF, 0x000E0204, 0x200, 0x400};
    for (uint32_t k = 0; k < 14; k++) m.li(0, 0xA4400000 + 4 * k), m.li(1, vi[k]), m.st(1, 0);
    espera_video(m, reg, masc, 0xA0100000, t);
    std::vector<uint8_t> r(0x101000);
    const auto g = [&](size_t o, uint32_t v) { for (int k = 0; k < 4; k++) r[o + (size_t)k] = (uint8_t)(v >> (24 - 8 * k)); };
    g(0, 0x80371240), g(4, 0xF), g(8, 0x80000400);
    std::memcpy(&r[0x20], "ESPERA DO RH-EMU    ", 20), std::memcpy(&r[0x3B], "NEDE", 4);
    // Os primeiros 4 KB vão para a memória do RSP: de lá o programa se copia para a RAM.
    copia(r, 0x40, m.fechar());
    return r;
}
std::vector<uint8_t> elf_dc(uint32_t reg, uint32_t masc, Tipo t) {
    Montador m(Cpu::Sh, 0x8C010000, false);
    m.li(0, 0xFFD80004), m.li(1, 1), m.st(1, 0);   // contador 0 ligado
    espera_video(m, reg, masc, 0x8C300000, t);
    const auto& p = m.fechar();
    std::vector<uint8_t> d = dc_disco::elf();
    d.resize(84), copia(d, 84, p), p32(d, 68, (uint32_t)p.size());
    return d;
}
// O mestre espera o TVSTAT e chama o escravo a cada quadro pelo MINIT; o escravo espera o FTCSR.
std::string disco_sat(const std::string& pasta, uint32_t reg, uint32_t masc, Tipo t) {
    enum { T, U, A, B, M, S, N, C };
    Montador e(Cpu::Sh, 0x06006000, true), m(Cpu::Sh, 0x06004000, true);
    e.li(A, 0xFFFFFE11), e.li(M, 0x80), e.li(S, 0x06040010), e.li(N, 0), e.li(U, 0);
    const int le = e.marca();
    e.por(0x6000 | T << 8 | A << 4, 2), e.se(T, M, false, le);   // mov.b @r2,r0
    e.por(0x2000 | A << 8 | U << 4, 2), e.mais1(N), e.st(N, S), e.vai(le);   // mov.b r1,@r2 apaga
    e.fechar();
    const auto byte = [&](uint32_t end, uint32_t v) { m.li(A, end), m.li(T, v), m.por(0x2000 | A << 8 | T << 4, 2); };
    m.li(A, 0x25F80000), m.li(T, 0x80000000), m.st(T, A);   // tela ligada
    m.li(A, 0x06000250), m.li(T, 0x06006000), m.st(T, A);
    for (uint32_t cmd : {3u, 2u}) {   // desliga e liga o escravo
        byte(0x20100063, 1), byte(0x2010001F, cmd);
        m.li(A, 0x2010001C + 0x44), m.li(M, 0x01), m.li(N, 0);
        const int l = m.marca();
        m.ld(T, A), m.se(T, M, true, l);   // o SF é o byte de baixo de 0x20100060
    }
    m.li(A, reg), m.li(M, masc), m.li(S, 0x06040000), m.li(N, 0), m.li(C, 0x21000000), m.li(B, 0x06040004);
    const int volta = m.marca(), liga = m.marca();
    m.ld(T, A);
    if (t == Tipo::Escrita) m.st(T, B);
    m.se(T, M, false, liga);
    const int desliga = m.marca();
    m.ld(T, A);
    if (t == Tipo::Escrita) m.st(T, B);
    m.se(T, M, true, desliga);
    m.por(0x2001 | C << 8 | N << 4, 2), m.mais1(N), m.st(N, S), m.vai(volta);   // mov.w r6,@r7
    m.fechar();
    std::vector<uint8_t> p = m.d;
    CONFERE(p.size() < 0x2000, "programa grande demais");
    copia(p, 0x2000, e.d), p.resize(0x2800);
    sat_disco::Bytes d = sat_disco::dados();
    std::memcpy(&d[20 * 2048], p.data(), p.size());
    fs::create_directories(pasta);
    gravar(pasta + "/teste.bin", sat_disco::cru(d));
    const std::string cue = "FILE \"teste.bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n";
    return gravar(pasta + "/teste.cue", {cue.begin(), cue.end()});
}
std::vector<uint8_t> exe_ps1(uint32_t reg, uint32_t masc, Tipo t) {
    Montador m(Cpu::Mips, 0x80010000, false);
    m.por(0x40806000, 4), m.por(0, 4), m.por(0, 4);   // sem interrupções: a BIOS não apaga o I_STAT antes
    espera_video(m, reg, masc, 0x80100000, t, t == Tipo::Efeito ? 0 : ~1u);
    const auto& p = m.fechar();
    std::vector<uint32_t> w(p.size() / 4);
    std::memcpy(w.data(), p.data(), p.size());
    return ps1_disco::exe_de(w.data(), w.size(), 0x80010000);
}
// Um jogo de PSP não fala com chip: ele espera um aviso na RAM (aqui, o teste escreve 1 a cada quadro).
std::vector<uint8_t> elf_psp(Tipo t) {
    enum { T, Z, A = 2, M = 4, S, N, C };
    Montador m(Cpu::Mips, 0x08804000, false);
    m.li(A, 0x08900000), m.li(M, 1), m.li(S, 0x08900010), m.li(N, 0), m.li(C, 0x08900020), m.li(Z, 0);
    const int l = m.marca();
    m.ld(T, A);
    if (t == Tipo::Escrita) m.st(T, C);
    m.se(T, M, false, l);
    m.st(Z, A), m.mais1(N), m.st(N, S), m.vai(l);
    const auto& p = m.fechar();
    std::vector<uint8_t> d(0x100);
    std::memcpy(d.data(), "\x7f" "ELF\1\1\1", 7);
    const uint32_t cab[][2] = {{16, 2 | 8 << 16}, {20, 1}, {24, 0x08804000}, {28, 52}, {36, 0x10A23001}, {40, 52 | 32 << 16}, {44, 1 | 40 << 16},
                               {52, 1}, {56, 0x100}, {60, 0x08804000}, {64, 0x70000000}, {68, (uint32_t)p.size()}, {72, 0x1000}, {76, 7}, {80, 16}};
    for (auto [o, v] : cab) p32(d, o, v);
    copia(d, 0x100, p);
    return d;
}

struct Lacos { uint64_t achados, pulados, segundo; };
std::vector<Lacos> lacos(const std::string& s) {
    std::vector<Lacos> r;
    for (size_t p = 0; (p = s.find("Laços de espera: ", p)) != s.npos; p++) {
        Lacos l{};
        const size_t a = s.find("segundo (", p);
        l.achados = std::strtoull(s.c_str() + p + std::strlen("Laços de espera: "), nullptr, 10);
        if (const size_t b = s.find("achados; ", p); b != s.npos) l.segundo = std::strtoull(s.c_str() + b + 9, nullptr, 10);
        if (a != s.npos) l.pulados = std::strtoull(s.c_str() + a + 9, nullptr, 10);
        r.push_back(l);
    }
    return r;
}

struct Programa {
    std::string nucleo, o_que, arq;
    std::vector<int> pula;      // por processador: 1 = tem de pular a maior parte, 0 = não pode pular nada, -1 = tanto faz
    std::vector<uint32_t> conta;   // onde cada processador soma (na RAM de memoria_conquistas)
    int arranque = 10, quadros = 30;
    consoles::Opcoes ops = {};
};
void console(const Programa& p, const Pastas& pastas) {
    struct Volta { std::vector<uint64_t> quadros; uint64_t som, ram; std::vector<Lacos> l; std::vector<uint32_t> conta; };
    const bool grande = p.nucleo == "n64" || p.nucleo == "saturn";
    const auto roda = [&](const char* espera, const char* comparar, int quadros, Volta& v) {
        consoles::Jogo j;
        consoles::Opcoes ops = p.ops;
        ops.push_back({"laco_espera", espera}), ops.push_back({"comparar", comparar});
        if (!j.abrir(p.nucleo, p.arq, ops, pastas)) return false;
        const auto anda = [&](int n) {
            for (int k = 0; k < n; k++) {
                if (p.nucleo == "psp") const_cast<uint8_t*>(j.n->memoria_conquistas()[0].p)[0x00900000] = 1;   // o aviso
                if (!j.rodar(1)) return false;
            }
            return true;
        };
        if (!anda(p.arranque)) return false;
        const std::vector<Lacos> antes = lacos(j.n->status());
        if (!anda(quadros)) return false;
        v.l = lacos(j.n->status());
        for (size_t k = 0; k < v.l.size() && k < antes.size(); k++) v.l[k].pulados -= antes[k].pulados;
        v.quadros = j.quadros, v.som = j.c.hash_som, v.ram = 0;
        const auto mem = j.n->memoria_conquistas();
        for (const auto& m : mem) v.ram = v.ram * 31 + xxh3(m.p, m.tamanho);
        for (uint32_t e : p.conta) {
            uint32_t x = 0;
            for (const auto& m : mem) if (m.p && e >= m.inicio && e < m.inicio + m.tamanho) for (uint32_t b = 0; b < 4; b++) x |= (uint32_t)m.p[e - m.inicio + b] << 8 * (grande ? 3 - b : b);
            v.conta.push_back(x);
        }
        return true;
    };
    const std::string nome = p.nucleo + ", " + p.o_que;
    Volta com, sem, comp;
    if (!roda("1", "0", p.quadros, com) || !roda("0", "0", p.quadros, sem) || !roda("1", "1", 12, comp)) return;
    CONFERE(com.quadros == sem.quadros && com.som == sem.som && com.ram == sem.ram && com.conta == sem.conta, "%s: com e sem laco_espera saem diferentes", nome.c_str());
    CONFERE(com.l.size() >= p.pula.size(), "%s: o status não fala dos laços", nome.c_str());
    std::printf("  %-24s", nome.c_str());
    for (size_t k = 0; k < com.l.size() && k < p.pula.size(); k++) {
        std::printf(" cpu %zu: %llu laços, %llu ciclos pulados;", k, (unsigned long long)com.l[k].achados, (unsigned long long)com.l[k].pulados);
        if (p.pula[k] == 1) CONFERE(com.l[k].achados > 0 && com.l[k].pulados > (uint64_t)p.quadros * 100000, "%s: cpu %zu não pulou a espera", nome.c_str(), k);
        if (p.pula[k] == 0) CONFERE(com.l[k].pulados == 0, "%s: cpu %zu pulou o que não podia", nome.c_str(), k);
    }
    if (p.quadros >= 60) CONFERE(com.l[0].segundo > 1000000, "%s: %llu ciclos pulados por segundo", nome.c_str(), (unsigned long long)com.l[0].segundo);
    for (const Lacos& l : sem.l) CONFERE(!l.pulados, "%s: pulou desligado", nome.c_str());
    for (const Lacos& l : comp.l) CONFERE(!l.pulados, "%s: pulou comparando", nome.c_str());
    for (uint32_t c : com.conta) {
        std::printf(" conta %u", c);
        CONFERE(c > (uint32_t)p.quadros / 3, "%s: o programa não andou (%u)", nome.c_str(), c);
    }
    std::printf("\n");
}

void todos(const std::string& tmp, const std::string& ext, const std::string& so) {
    fs::create_directories(tmp);
    const auto roda = [&](const char* n) { return so.empty() || so == n; };
    const auto arq = [&](const char* n) { return tmp + "/" + n; };
    const Tipo V = Tipo::Video, F = Tipo::Efeito, E = Tipo::Escrita;
    const Pastas nada{tmp, tmp, tmp};
    // GBA: DISPSTAT; o contador 0; DISPSTAT gravando na RAM.
    if (roda("gba")) {
        console({"gba", "DISPSTAT", gravar(arq("video.gba"), rom_gba(0x04000004, V)), {1}, {0x8000}, 10, 70}, nada);
        console({"gba", "contador", gravar(arq("efeito.gba"), rom_gba(0x04000100, F)), {0}, {0x8000}}, nada);
        console({"gba", "com escrita", gravar(arq("escrita.gba"), rom_gba(0x04000004, E)), {0}, {0x8000}}, nada);
    }
    // DS: os dois processadores ao mesmo tempo.
    if (roda("nds")) {
        console({"nds", "DISPSTAT", gravar(arq("video.nds"), rom_nds(0x04000004, V)), {1, 1}, {0x300000, 0x300010}}, nada);
        console({"nds", "contador", gravar(arq("efeito.nds"), rom_nds(0x04000100, F)), {0, 0}, {0x300000, 0x300010}}, nada);
        console({"nds", "com escrita", gravar(arq("escrita.nds"), rom_nds(0x04000004, E)), {0, 0}, {0x300000, 0x300010}}, nada);
    }
    // N64: VI_CURRENT, que muda sozinho a cada linha; o semáforo do RSP, que muda ao ser lido.
    if (roda("n64")) {
        console({"n64", "VI_CURRENT", gravar(arq("video.z64"), rom_n64(0xA4400010, 0x100, V)), {1}, {0x100000}}, nada);
        console({"n64", "semáforo", gravar(arq("efeito.z64"), rom_n64(0xA404001C, 1, F)), {0}, {}}, nada);
        console({"n64", "com escrita", gravar(arq("escrita.z64"), rom_n64(0xA4400010, 0x100, E)), {0}, {0x100000}}, nada);
    }
    // Dreamcast: SPG_STATUS; a contagem do TMU.
    const consoles::Opcoes livre = {{"bios", "livre"}};
    if (roda("dc")) {
        console({"dc", "SPG_STATUS", gravar(arq("video.elf"), elf_dc(0xA05F810C, 0x2000, V)), {1}, {0x300000}, 10, 30, livre}, nada);
        console({"dc", "contador", gravar(arq("efeito.elf"), elf_dc(0xFFD8000C, 0x1000, F)), {0}, {0x300000}, 10, 30, livre}, nada);
        console({"dc", "com escrita", gravar(arq("escrita.elf"), elf_dc(0xA05F810C, 0x2000, E)), {0}, {0x300000}, 10, 30, livre}, nada);
    }
    // Saturn: TVSTAT no mestre e FTCSR no escravo; a trava do HV, que muda o que se lê depois.
    if (roda("saturn")) {
        console({"saturn", "TVSTAT e FTCSR", disco_sat(tmp + "/sat-video", 0x25F80004, 0x00080000, V), {1, 1}, {0x140000, 0x140010}, 60, 30, livre}, nada);
        console({"saturn", "trava do HV", disco_sat(tmp + "/sat-efeito", 0x25F80000, 0x80000000, F), {0, -1}, {}, 60, 30, livre}, nada);
        console({"saturn", "com escrita", disco_sat(tmp + "/sat-escrita", 0x25F80004, 0x00080000, E), {0, 1}, {0x140000, 0x140010}, 60, 30, livre}, nada);
    }
    // PS1 (com a BIOS livre do pacote de testes): I_STAT; GPUSTAT, que anda com o tempo e não está na tabela.
    Pastas ps1 = nada;
    ps1.bios = ext + "/ps1/bios";
    if (roda("ps1") && consoles::tem(ps1.bios + "/openbios.bin")) {
        console({"ps1", "I_STAT", gravar(arq("video.exe"), exe_ps1(0x1F801070, 1, V)), {1}, {0x100000}, 200}, ps1);
        console({"ps1", "GPUSTAT", gravar(arq("efeito.exe"), exe_ps1(0x1F801814, 0x80000000, F)), {0}, {0x100000}, 200}, ps1);
        console({"ps1", "com escrita", gravar(arq("escrita.exe"), exe_ps1(0x1F801070, 1, E)), {0}, {0x100000}, 200}, ps1);
    }
    if (roda("psp")) {
        console({"psp", "aviso na RAM", gravar(arq("video-psp.elf"), elf_psp(V)), {1}, {0x900010}}, nada);
        console({"psp", "com escrita", gravar(arq("escrita-psp.elf"), elf_psp(E)), {0}, {0x900010}}, nada);
    }
}
}  // namespace

int main(int argc, char** argv) {
    const std::string modo = argc > 1 ? argv[1] : "cpu";
    if (modo == "cpu") {
        cpus(jit::Motor::InterpretadorIR);
        if (jit::motor_padrao() != jit::Motor::InterpretadorIR) cpus(jit::motor_padrao());
    } else if (argc > 3) {
        todos(argv[2], argv[3], argc > 4 ? argv[4] : "");
    } else {
        std::printf("uso: teste_espera cpu | console <pasta temporária> <pasta tests/externos> [console]\n");
        return 2;
    }
    const int f = consoles::falhas + teste::falhas;
    std::printf("teste_espera %s: %s\n", modo.c_str(), f ? "FALHOU" : "passou");
    return f ? 1 : 0;
}
