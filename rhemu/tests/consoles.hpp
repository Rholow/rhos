// RH-Emu — o que os testes dos núcleos da S4b têm em comum (GB, MD/SMS/GG, GBA, PS1): abrir uma ROM livre com as
// opções de CPU, rodar quadros com um roteiro de botões e comparar os quadros, o som, o estado e a SRAM.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "rhemu/core.hpp"
#include "rhemu/util.hpp"

namespace consoles {

inline int falhas = 0;
#define CONFERE(c, ...)                                        \
    do {                                                       \
        if (!(c)) {                                            \
            std::printf("FALHOU %s:%d: ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__);                          \
            std::printf("\n");                                 \
            consoles::falhas++;                                \
        }                                                      \
    } while (0)

using Opcoes = std::vector<std::pair<std::string, std::string>>;

struct Captura final : rhemu::Saida {
    std::vector<uint32_t> tela;
    unsigned l = 0, a = 0;
    uint64_t amostras = 0;
    double energia = 0;
    uint64_t hash_som = 0;
    void video(const rhemu::Quadro& q) override {
        if (!q.pixels) return;
        l = q.largura, a = q.altura;
        tela.resize(size_t(l) * a);
        for (unsigned y = 0; y < a; y++) {
            const auto* p = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(q.pixels) + y * q.passo);
            for (unsigned x = 0; x < l; x++) tela[size_t(y) * l + x] = p[x] & 0xFFFFFF;
        }
    }
    void audio(const int16_t* s, size_t n) override {
        amostras += n;
        for (size_t k = 0; k < 2 * n; k++) energia += double(s[k]) * s[k];
        hash_som = hash_som * 31 + rhemu::xxh3(s, n * 4);
    }
    // xxh3 dos pixels 0x00RRGGBB (little-endian), linha a linha: o mesmo cálculo serve para a imagem de referência
    uint64_t hash() const { return rhemu::xxh3(tela.data(), tela.size() * 4); }
    double rms() const { return amostras ? std::sqrt(energia / (2.0 * double(amostras))) : 0; }
};

struct Jogo {
    std::unique_ptr<rhemu::Core> n;
    Captura c;
    std::vector<uint64_t> quadros;

    bool abrir(const std::string& nucleo, const std::string& rom, const Opcoes& ops, const rhemu::Pastas& pastas = {}) {
        std::string erro;
        n = rhemu::abrir_nucleo(nucleo, pastas, erro);
        if (!n) {
            CONFERE(false, "núcleo %s: %s", nucleo.c_str(), erro.c_str());
            return false;
        }
        for (const auto& [k, v] : ops) n->definir_opcao(k, v);
        if (!n->carregar_jogo(rom, erro)) {
            CONFERE(false, "%s: %s", rom.c_str(), erro.c_str());
            n.reset();
            return false;
        }
        return true;
    }
    // `botoes(quadro)` = máscara do jogador 1
    bool rodar(int q, const std::function<uint32_t(int)>& botoes = {}) {
        for (int k = 0; k < q; k++) {
            rhemu::Entrada e;
            if (botoes) e.jogador[0].botoes = botoes((int)quadros.size());
            n->definir_entrada(e);
            n->rodar_quadro(c);
            quadros.push_back(c.hash());
            if (const std::string p = n->parada(); !p.empty()) {
                CONFERE(false, "o núcleo parou no quadro %zu:\n%s", quadros.size(), p.c_str());
                return false;
            }
        }
        return true;
    }
};

// Quantos quadros da segunda lista não aparecem na primeira perto da mesma hora (até `folga` quadros antes ou
// depois): uma interrupção atendida alguns ciclos depois pode adiantar ou atrasar um quadro sem mudar a imagem.
inline int fora_do_lugar(const std::vector<uint64_t>& a, const std::vector<uint64_t>& b, int folga) {
    int r = 0;
    for (int k = 0; k < (int)b.size(); k++) {
        bool achou = false;
        for (int d = -folga; d <= folga && !achou; d++)
            achou = k + d >= 0 && k + d < (int)a.size() && a[(size_t)(k + d)] == b[(size_t)k];
        r += !achou;
    }
    return r;
}

inline bool tem(const std::string& arq) {
    if (rhemu::existe(arq)) return true;
    std::printf("%s não encontrado (rode tests/baixar-externos.sh)\n", arq.c_str());
    return false;
}

// Grava a tela em .ppm quando VER_TELAS aponta para uma pasta (para olhar uma falha).
inline void ver(const Captura& c, const std::string& nome) {
    const char* p = std::getenv("VER_TELAS");
    if (!p) return;
    if (FILE* f = std::fopen((std::string(p) + "/" + nome + ".ppm").c_str(), "wb")) {
        std::fprintf(f, "P6 %u %u 255\n", c.l, c.a);
        for (uint32_t v : c.tela) {
            const uint8_t t[3] = {uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)};
            std::fwrite(t, 1, 3, f);
        }
        std::fclose(f);
    }
}

// Estado: salvar, rodar, voltar e rodar de novo dá os mesmos quadros.
inline void conferir_estado(Jogo& j, int q, const std::function<uint32_t(int)>& botoes = {}) {
    std::vector<uint8_t> e;
    CONFERE(j.n->salvar_estado(e) && !e.empty(), "salvar_estado");
    const size_t ini = j.quadros.size();
    if (!j.rodar(q, botoes)) return;
    std::vector<uint64_t> a(j.quadros.begin() + (long)ini, j.quadros.end());
    j.quadros.resize(ini);
    CONFERE(j.n->carregar_estado(e), "carregar_estado");
    if (!j.rodar(q, botoes)) return;
    std::vector<uint64_t> b(j.quadros.begin() + (long)ini, j.quadros.end());
    CONFERE(a == b, "os quadros depois de carregar o estado são diferentes");
}

inline int fim(const char* nome) {
    if (falhas) {
        std::printf("%s: %d falha(s)\n", nome, falhas);
        return 1;
    }
    std::printf("%s: tudo certo\n", nome);
    return 0;
}

}  // namespace consoles
