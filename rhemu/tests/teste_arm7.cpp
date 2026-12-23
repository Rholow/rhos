// RH-Emu — teste do tradutor do ARM7TDMI (GBA), S4:
//  1. jsmolka/gba-tests (MIT): arm.gba e thumb.gba, baixados na hora por tests/baixar-externos.sh, rodam
//     num GBA mínimo (memórias e o DISPSTAT) pelo executor com o modo de comparação ligado do começo ao fim.
//     Passou = r12 em 0 no laço final; falhou = o teste chama a BIOS (SWI) com o número do teste em r12.
//  2. Programas aleatórios ARM e Thumb (gerados aqui): todas as classes de instrução, condições, trocas
//     de modo (MSR), SWI e instrução indefinida (o vetor volta com MOVS PC, LR), em fatias com comparação.
// Uso: teste_arm7 <pasta tests/externos> [rodadas aleatórias]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "../src/core/arm/interpretador.hpp"
#include "../src/core/arm/tradutor.hpp"
#include "../src/core/jit/executor.hpp"

using namespace rhemu;
using namespace rhemu::jit;

static int falhas = 0;
#define CONFERE(c, ...)                                         \
    do {                                                        \
        if (!(c)) {                                             \
            std::printf("FALHOU %s:%d: ", __FILE__, __LINE__);  \
            std::printf(__VA_ARGS__);                           \
            std::printf("\n");                                  \
            falhas++;                                           \
        }                                                       \
    } while (0)

namespace {

// GBA mínimo: BIOS (só os vetores), EWRAM, IWRAM, paleta, VRAM, OAM e cartucho; o chip só tem o DISPSTAT.
struct Gba {
    Mapa mapa;
    Contexto ctx;
    arm::Interpretador ref;
    arm::Tradutor trad;
    std::vector<uint8_t> bios = std::vector<uint8_t>(0x4000), ewram = std::vector<uint8_t>(0x40000),
                         iwram = std::vector<uint8_t>(0x8000), paleta = std::vector<uint8_t>(0x400),
                         vram = std::vector<uint8_t>(0x18000), oam = std::vector<uint8_t>(0x400), rom;
    std::unique_ptr<Executor> exec;
    uint32_t io[0x100] = {};

    Gba(std::vector<uint8_t> cart, bool comparar) : rom(std::move(cart)) {
        rom.resize(std::max<size_t>(0x1000, (rom.size() + 0xFFF) & ~size_t(0xFFF)));
        mapa.preparar(28, 12);
        mapa.ligar(0, 0x4000, bios.data(), true, false);
        for (uint32_t a = 0x02000000; a < 0x03000000; a += 0x40000) mapa.ligar(a, 0x40000, ewram.data(), true, true);
        for (uint32_t a = 0x03000000; a < 0x04000000; a += 0x8000) mapa.ligar(a, 0x8000, iwram.data(), true, true);
        mapa.ligar(0x06000000, 0x18000, vram.data(), true, true);
        for (uint32_t a = 0x08000000; a < 0x0E000000; a += 0x02000000)
            mapa.ligar(a, (uint32_t)std::min<size_t>(rom.size(), 0x02000000), rom.data(), true, false);
        mapa.chip = this;
        mapa.chip_ler = [](void* p, uint32_t e) -> uint32_t { return static_cast<Gba*>(p)->ler_io(e); };
        mapa.chip_esc = [](void* p, uint32_t e, uint32_t v) { static_cast<Gba*>(p)->esc_io(e, v); };
        // S4b: a BIOS só é lida pelo código dela, e cada região tem as suas esperas (valores quaisquer, até negativos).
        mapa.codigo = mapa.ler;
        for (uint32_t k = 0; k < 4; k++) mapa.ler[k] = nullptr;
        ref.mapa = &mapa;
        for (int l = 0; l < kLinhasEspera; l++)
            for (int r = 0; r < 16; r++)
                ctx.espera[l][r] = (int8_t)(l < arm::EspBusca16 ? (l * 5 + r * 3) % 9 - 1  // busca: nunca negativa
                                            : arm::regiao_rapida((uint32_t)r << 24) ? 0 : (l * 5 + r * 3) % 9);
        OpcoesExecutor o;
        o.memoria = 8u << 20;
        exec = std::make_unique<Executor>(trad, ref, ctx, mapa, o);
        exec->comparar(comparar);
    }
    uint32_t ler_io(uint32_t e) {
        if ((e >> 24) == 5) return paleta[e & 0x3FF];
        if ((e >> 24) == 7) return oam[e & 0x3FF];
        if ((e >> 24) != 4 || (e & 0xFFFFFF) >= 0x400) return 0;
        const uint32_t r = e & 0x3FF;
        const uint32_t linha = (ctx.ciclos / 1232) % 228;
        if (r == 4) return (linha >= 160 && linha < 227) ? 1 : 0;  // DISPSTAT: VBlank
        if (r == 6) return linha;                                  // VCOUNT
        return r < 0x100 ? io[r] & 0xFF : 0;
    }
    void esc_io(uint32_t e, uint32_t v) {
        if ((e >> 24) == 5) paleta[e & 0x3FF] = (uint8_t)v;
        else if ((e >> 24) == 7) oam[e & 0x3FF] = (uint8_t)v;
        else if ((e >> 24) == 4 && (e & 0xFFFFFF) < 0x100) io[e & 0xFF] = v;
    }
    uint32_t inst(uint32_t pc) const {  // instrução no cartucho/BIOS (para achar o laço final)
        const uint8_t* p = mapa.codigo[(pc & 0x0FFFFFFF) >> 12];
        if (!p) return 0;
        const uint32_t o = pc & 0xFFF;
        return (pc & 1) ? (uint32_t)(p[o - 1] | p[o] << 8) : (uint32_t)(p[o] | p[o + 1] << 8 | p[o + 2] << 16 | p[o + 3] << 24);
    }
};

std::vector<uint8_t> ler_arquivo(const std::string& f) {
    std::ifstream in(f, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void gba_tests(const std::string& pasta) {
    for (const char* nome : {"arm.gba", "thumb.gba"}) {
        auto rom = ler_arquivo(pasta + "/gba-tests/" + nome);
        if (rom.empty()) {
            std::printf("gba-tests: %s não encontrado (rode tests/baixar-externos.sh); pulado\n", nome);
            continue;
        }
        Gba g(std::move(rom), true);
        for (int j = 0; j < 4; j++) g.bios[8 + j] = (uint8_t)(0xEAFFFFFEu >> (8 * j));  // SWI: para no vetor
        arm::reiniciar(g.ctx, 0x08000000u, true);
        std::string fim = "não terminou";
        for (int f = 0; f < 20000 && !g.exec->diferenca(); f++) {
            g.exec->rodar(g.ctx.ciclos + 3000);
            if (std::getenv("ARM7_PCS") && f % 50 == 0) std::printf("  f=%d pc=%08X r12=%u\n", f, g.ctx.pc, g.ctx.regs[12]);
            if ((g.ctx.pc & ~1u) == 0x08) {
                fim = "falhou no teste " + std::to_string(g.ctx.regs[12]);
                break;
            }
            const uint32_t i = g.inst(g.ctx.pc);
            if ((!(g.ctx.pc & 1) && i == 0xEAFFFFFEu) || ((g.ctx.pc & 1) && (i & 0xFFFF) == 0xE7FE)) {
                fim = g.ctx.regs[12] == 0 ? "passou" : "falhou no teste " + std::to_string(g.ctx.regs[12]);
                break;
            }
        }
        if (g.exec->diferenca()) {
            CONFERE(false, "gba-tests %s: diferença tradutor × interpretador\n%s", nome, g.exec->relatorio().c_str());
            continue;
        }
        std::printf("gba-tests %s: %s (%llu instruções comparadas, %llu blocos)\n", nome, fim.c_str(),
                    (unsigned long long)g.exec->estatistica().instrucoes_comparadas,
                    (unsigned long long)g.exec->estatistica().traduzidos);
        CONFERE(fim == "passou", "gba-tests %s: %s", nome, fim.c_str());
    }
}

// ------------------------------------------------------------------ 2. programas aleatórios
uint32_t arm_aleatoria(std::mt19937& rng, uint32_t idx, uint32_t total) {
    for (;;) {
        uint32_t i = rng();
        const uint32_t tipo = rng() % 100;
        if (tipo < 60) i = (i & 0xF1FFFFFFu);                    // dados / multiplicação / meia palavra / PSR
        else if (tipo < 75) i = (i & 0xF3FFFFFFu) | 0x04000000u;  // LDR/STR
        else if (tipo < 85) i = (i & 0xF1FFFFFFu) | 0x08000000u;  // LDM/STM
        else if (tipo < 92) {                                     // desvio para a frente
            const uint32_t resta = total - idx - 2;
            const uint32_t off = resta ? rng() % std::min<uint32_t>(resta, 12) : 0;
            i = (i & 0xF1000000u) | 0x0A000000u | off;            // alvo = pc + 8 + 4*off
        } else if (tipo < 95) i = (i & 0xF0FFFFFFu) | 0x0F000000u;  // SWI
        else if (tipo < 97) i = (i & 0xF0FFFFFFu) | 0x0C000000u;    // coprocessador (indefinida)
        if (rng() % 10 < 7) i = (i & 0x0FFFFFFFu) | 0xE0000000u;    // a maioria incondicional
        if ((i >> 28) == 15) i &= 0xEFFFFFFFu;
        const arm::ClasseArm cl = arm::classificar_arm(i);
        auto campo = [&](int bit) { return (i >> bit) & 15; };
        auto troca = [&](int bit) { i = (i & ~(15u << bit)) | ((rng() % 15) << bit); };
        switch (cl) {
            case arm::ClasseArm::Bx: continue;
            case arm::ClasseArm::Desvio: {
                const uint32_t resta = total - idx - 2;
                i = (i & 0xFF000000u) | (resta ? rng() % std::min<uint32_t>(resta, 12) : 0);
                break;
            }
            case arm::ClasseArm::Dados: if (campo(12) == 15) troca(12); break;
            case arm::ClasseArm::Mul: case arm::ClasseArm::MulLongo:
                if (campo(16) == 15) troca(16);
                if (campo(12) == 15) troca(12);
                if (campo(8) == 15) troca(8);
                if ((i & 15) == 15) troca(0);
                break;
            case arm::ClasseArm::Swp: case arm::ClasseArm::Meia: case arm::ClasseArm::Simples:
                if (campo(12) == 15) troca(12);
                if (campo(16) == 15) troca(16);
                if ((i & 15) == 15 && cl != arm::ClasseArm::Simples) troca(0);
                break;
            case arm::ClasseArm::Mrs: if (campo(12) == 15) troca(12); break;
            case arm::ClasseArm::Msr:
                if (rng() % 4) i = (i & ~0x000F0000u) | 0x00080000u;  // a maioria só nas flags
                break;
            case arm::ClasseArm::Bloco:
                i &= ~0x8000u;
                if ((i & 0xFFFF) == 0) i |= 1u << (rng() % 15);  // lista vazia carregaria o PC
                if (campo(16) == 15) troca(16);
                break;
            default: break;
        }
        return i;
    }
}

// `bl` = índices que são o sufixo de um BL (nenhum desvio pode cair neles: o LR seria outro).
uint32_t thumb_aleatoria(std::mt19937& rng, uint32_t idx, uint32_t total, const std::vector<bool>& bl) {
    for (;;) {
        uint32_t i = rng() & 0xFFFF;
        const arm::ClasseThumb cl = arm::classificar_thumb(i);
        const uint32_t resta = total - idx - 3;
        auto destino_ok = [&](uint32_t alvo) { return alvo < total && !bl[alvo]; };
        switch (cl) {
            case arm::ClasseThumb::Alto:
                if (((i >> 8) & 3) == 3) continue;  // BX
                if ((i & 0x80) && (i & 7) == 7 && ((i >> 8) & 3) != 1) continue;  // escreve no r15
                break;
            case arm::ClasseThumb::PushPop:
                if (i & 0x800) i &= ~0x100u;                 // POP sem o PC
                if ((i & 0x1FF) == 0) i |= 1u << (rng() % 8);  // lista vazia carregaria o PC
                break;
            case arm::ClasseThumb::Multiplo:
                if ((i & 0xFF) == 0) i |= 1u << (rng() % 8);
                break;
            case arm::ClasseThumb::DesvioCond: case arm::ClasseThumb::Desvio: {
                const uint32_t off = resta ? rng() % std::min<uint32_t>(resta, 20) : 0;  // alvo = idx + 2 + off
                if (!destino_ok(idx + 2 + off)) continue;
                i = cl == arm::ClasseThumb::Desvio ? (i & 0xF800) | off : (i & 0xFF00) | off;
                break;
            }
            case arm::ClasseThumb::BlPrefixo: case arm::ClasseThumb::BlSufixo: continue;  // só nos pares
            default: break;
        }
        return i;
    }
}

void programa_aleatorio(int rodadas) {
    std::mt19937 rng(777);
    uint64_t total = 0;
    int trocas_modo = 0;
    for (int k = 0; k < rodadas; k++) {
        const bool thumb = k & 1;
        const uint32_t n = 4000;
        std::vector<uint8_t> rom(0x10000);
        auto p32 = [&](uint32_t o, uint32_t v) { for (int j = 0; j < 4; j++) rom[o + j] = (uint8_t)(v >> (8 * j)); };
        auto p16 = [&](uint32_t o, uint32_t v) { rom[o] = (uint8_t)v; rom[o + 1] = (uint8_t)(v >> 8); };
        uint32_t fim;
        if (!thumb) {
            for (uint32_t j = 0; j < n; j++) p32(4 * j, arm_aleatoria(rng, j, n));
            fim = 4 * n;
            for (uint32_t j = 0; j < 64; j++) p32(fim + 4 * j, 0xEAFFFFFEu);
        } else {
            std::vector<bool> bl(n + 8, false), pre(n + 8, false);
            for (uint32_t j = 0; j + 12 < n; j++)
                if (rng() % 50 == 0) {
                    pre[j] = true;
                    bl[j + 1] = true;
                    j++;
                }
            for (uint32_t j = 0; j < n; j++) {
                if (pre[j]) {
                    uint32_t off;
                    do off = 1 + rng() % 8; while (bl[j + 2 + off]);  // alvo = j + 2 + off
                    p16(2 * j, 0xF000);               // prefixo: LR = pc + 4
                    p16(2 * j + 2, 0xF800 | off);     // sufixo: pula para a frente
                    j++;
                } else {
                    p16(2 * j, thumb_aleatoria(rng, j, n, bl));
                }
            }
            fim = 2 * n;
            for (uint32_t j = 0; j < 64; j++) p16(fim + 2 * j, 0xE7FE);
        }
        Gba g(rom, true);
        // vetores: indefinida e SWI voltam com MOVS PC, LR
        for (uint32_t v : {0x04u, 0x08u}) for (int j = 0; j < 4; j++) g.bios[v + j] = (uint8_t)(0xE1B0F00Eu >> (8 * j));
        arm::reiniciar(g.ctx, 0x08000000u | (thumb ? 1u : 0u), true);
        g.ctx.regs[arm::CTRL] = arm::M_SYS | (thumb ? arm::T_BIT : 0);
        for (int r = 0; r < 13; r++) g.ctx.regs[r] = (rng() & 1) ? 0x02000000u + (rng() & 0x3FFFC) : rng();
        g.ctx.regs[13] = 0x03007F00u;
        for (uint32_t a = 0; a < g.ewram.size(); a++) g.ewram[a] = (uint8_t)rng();
        const uint32_t alvo = 0x08000000u + fim;
        int f = 0;
        for (; f < 20000 && !g.exec->diferenca(); f++) {
            if ((g.ctx.pc & ~1u) >= alvo && (g.ctx.pc & ~1u) < alvo + 128) break;
            // um retorno de exceção pode ter caído no outro estado: a sequência ficou sem sentido, para
            if ((g.ctx.pc & ~1u) < 0x08000000u && (g.ctx.pc & ~1u) > 0x1C) break;
            g.exec->rodar(g.ctx.ciclos + 1 + rng() % 300);
        }
        if (g.exec->diferenca()) {
            CONFERE(false, "programa aleatório %d (%s): diferença\n%s", k, thumb ? "Thumb" : "ARM", g.exec->relatorio().c_str());
            return;
        }
        total += g.exec->estatistica().instrucoes_comparadas;
        if (std::getenv("ARM7_PCS"))
            std::printf("  programa %d: f=%d pc=%08X cpsr=%08X instr=%llu\n", k, f, g.ctx.pc, arm::ler_cpsr(g.ctx),
                        (unsigned long long)g.exec->estatistica().instrucoes_comparadas);
        trocas_modo += (g.ctx.regs[arm::CTRL] & 0x1F) != arm::M_SYS;
    }
    std::printf("Programas aleatórios ARM7TDMI: %d programas (ARM e Thumb), %llu instruções comparadas sem diferença "
                "(%d terminaram em outro modo)\n", rodadas, (unsigned long long)total, trocas_modo);
    CONFERE(total > 1000u * (uint64_t)rodadas, "os programas aleatórios rodaram pouco (%llu)", (unsigned long long)total);
}

}  // namespace

int main(int argc, char** argv) {
    const std::string pasta = argc > 1 ? argv[1] : "tests/externos";
    programa_aleatorio(argc > 2 ? std::atoi(argv[2]) : 20);
    gba_tests(pasta);
    if (falhas) {
        std::printf("%d falha(s)\n", falhas);
        return 1;
    }
    std::printf("teste_arm7: tudo certo\n");
    return 0;
}
