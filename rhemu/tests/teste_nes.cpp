// RH-Emu — testes do núcleo de NES da S2 (console + tradutor universal).
//
//  1. instr_test-v5 (blargg): official_only e all_instrs pelo interpretador, pela IR e pelo tradutor
//     com o modo de comparação ligado. O resultado sai em $6000 (0 = passou) com a assinatura
//     DE B0 61 em $6001 e o texto em $6004.
//  2. Mesmo quadro (hash da imagem e da RAM) entre a IR interpretada e o tradutor (no ARM64: gerador
//     com ligação de blocos). O interpretador de referência para instrução a instrução e o tradutor só no
//     fim do bloco, então o NMI pode cair em outra instrução: ali o hash não precisa bater (D-53).
//  3. Estado: salvar, rodar, carregar e rodar de novo dá o mesmo hash.
// Uso: teste_nes <pasta tests/externos>   (77 = ROMs ausentes; rode tests/baixar-externos.sh)
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "../src/core/nes/nes.hpp"

using namespace rhemu;

static int falhas = 0;
#define CONFERE(c, ...)                   \
    do {                                  \
        if (!(c)) {                       \
            std::printf("FALHOU: ");      \
            std::printf(__VA_ARGS__);     \
            std::printf("\n");            \
            falhas++;                     \
        }                                 \
    } while (0)

static bool ler(const std::string& c, std::vector<uint8_t>& d) {
    std::ifstream f(c, std::ios::binary);
    if (!f) return false;
    d.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}

static uint64_t hash(const nes::Console& n) {
    uint64_t h = 1469598103934665603ull;
    auto mistura = [&](const void* p, size_t k) {
        const uint8_t* b = static_cast<const uint8_t*>(p);
        for (size_t i = 0; i < k; i++) h = (h ^ b[i]) * 1099511628211ull;
    };
    mistura(n.imagem(), 256 * 240 * 4);
    for (uint32_t e = 0; e < 0x800; e++) {
        const uint8_t v = n.ler_ram(e);
        mistura(&v, 1);
    }
    mistura(&n.contexto().pc, 4);
    mistura(n.contexto().regs, 4 * 10);
    return h;
}

static std::string texto_6004(nes::Console& n) {
    std::string s;
    for (uint32_t e = 0x6004; e < 0x7000; e++) {
        const uint8_t c = n.espiar(e);
        if (!c) break;
        s += (char)c;
    }
    return s;
}

// Roda um instr_test até ele terminar ($6000 < $80 com a assinatura). Devolve o código.
static int rodar_instr(const std::vector<uint8_t>& rom, nes::ModoCpu modo, bool comparar, const char* nome) {
    nes::Console n;
    std::string erro;
    n.configurar(modo, comparar);
    if (!n.carregar(rom, erro)) {
        CONFERE(false, "%s: %s", nome, erro.c_str());
        return -1;
    }
    int r = -1;
    for (int q = 0; q < 60 * 120; q++) {
        n.quadro();
        if (n.parado()) {
            std::printf("%s\n", n.relatorio().c_str());
            CONFERE(false, "%s (%s%s): o modo de comparação achou diferença no quadro %d", nome,
                    nes::nome_modo(modo), comparar ? "+comparação" : "", q);
            return -1;
        }
        const bool assinado = n.espiar(0x6001) == 0xDE && n.espiar(0x6002) == 0xB0 && n.espiar(0x6003) == 0x61;
        const uint8_t st = n.espiar(0x6000);
        if (assinado && st < 0x80) {
            r = st;
            std::printf("  %s (%s%s): código %d em %d quadros\n", nome, nes::nome_modo(modo),
                        comparar ? "+comparação" : "", st, q + 1);
            break;
        }
        if (assinado && st == 0x81 && q > 10) n.reiniciar();  // pede reset (não usado nos instr_test)
    }
    const std::string t = texto_6004(n);
    if (r != 0) std::printf("%s\n", t.c_str());
    CONFERE(r == 0, "%s (%s%s): resultado %d", nome, nes::nome_modo(modo), comparar ? "+comparação" : "", r);
    std::printf("  %s", n.status().c_str());
    return r;
}

int main(int argc, char** argv) {
    const std::string pasta = argc > 1 ? argv[1] : "tests/externos";
    // Terceira parte opcional: "cpus", "comparar" ou "quadros" roda só aquele bloco (no ctest, um teste cada um: no
    // ARM64 pelo qemu os três em sequência passavam dos 25 min numa máquina lenta do Actions).
    const std::string parte = argc > 2 ? argv[2] : "";
    auto roda = [&](const char* p) { return parte.empty() || parte == p; };
    std::vector<uint8_t> oficial, todas;
    if (!ler(pasta + "/instr_official_only.nes", oficial) || !ler(pasta + "/instr_all_instrs.nes", todas)) {
        std::printf("instr_test ausente em %s: rode tests/baixar-externos.sh (pulado)\n", pasta.c_str());
        return 77;
    }

    std::printf("1. instr_test-v5\n");
    if (roda("cpus")) for (auto modo : {nes::ModoCpu::Interpretador, nes::ModoCpu::IR, nes::ModoCpu::Tradutor}) {
        rodar_instr(oficial, modo, false, "official_only");
    }
    if (roda("cpus")) rodar_instr(oficial, nes::ModoCpu::Tradutor, true, "official_only");
    if (roda("comparar")) rodar_instr(todas, nes::ModoCpu::Tradutor, true, "all_instrs");

    std::printf("2. mesmo quadro: IR x tradutor\n");
    if (roda("quadros")) {
        nes::Console a, b;
        std::string erro;
        a.configurar(nes::ModoCpu::IR, false);
        b.configurar(nes::ModoCpu::Tradutor, false);
        a.carregar(oficial, erro);
        b.carregar(oficial, erro);
        bool iguais = true;
        int q = 0;
        for (; q < 1854 && iguais; q++) {
            a.quadro();
            b.quadro();
            iguais = hash(a) == hash(b);
        }
        CONFERE(iguais, "hash diferente no quadro %d", q);
        std::printf("  %d quadros iguais\n", q);
    }

    std::printf("3. estado\n");
    if (roda("quadros")) {
        nes::Console n;
        std::string erro;
        n.carregar(oficial, erro);
        for (int q = 0; q < 100; q++) n.quadro();
        std::vector<uint8_t> e;
        CONFERE(n.salvar_estado(e), "salvar estado");
        for (int q = 0; q < 100; q++) n.quadro();
        const uint64_t h1 = hash(n);
        CONFERE(n.carregar_estado(e.data(), e.size()), "carregar estado");
        for (int q = 0; q < 100; q++) n.quadro();
        CONFERE(hash(n) == h1, "o estado não volta igual");
        std::printf("  estado de %zu bytes\n", e.size());
    }

    std::printf(falhas ? "%d falha(s)\n" : "tudo certo\n", falhas);
    return falhas ? 1 : 0;
}
