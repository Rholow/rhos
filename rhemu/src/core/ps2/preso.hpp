// RH-Emu — PS2: o diagnóstico de um jogo preso antes da primeira imagem (Prompt P1, D-627 a D-630). Aqui só há dados; quem os enche é o
// Ps2 (preso.cpp) e quem decide quando olhar é o núcleo (nucleo_ps2.cpp).
#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../mips/ee.hpp"

namespace rhemu::ps2 {

// A fila das últimas chamadas do sistema. A que se repete só aumenta a conta: um laço não apaga o que veio antes dele.
struct ChamadaSys { int32_t n = 0; uint32_t a[4] = {}, ret = 0, pc = 0, ra = 0, vezes = 0, quadro = 0, ultimo = 0; bool do_jogo = false; };
constexpr uint32_t kFilaSys = 256;

// Um laço visto instrução por instrução, com o console parado.
struct Laco {
    bool fechado = false;              // voltou ao mesmo PC, com os mesmos registradores e a mesma RAM, e nada de fora pode mudar isso
    std::string motivo;                // se não: por quê
    uint32_t pc = 0, passos = 0;       // instruções de uma volta
    uint32_t ini = 0, fim = 0;         // o corpo, na função de mais baixo nível
    std::set<uint32_t> corpo, funcoes; // endereços do corpo; funções chamadas em qualquer nível
    struct Chamada { uint32_t de, f, a[4], v0, vezes; bool varia; };
    std::vector<Chamada> chamadas;     // as do corpo; `varia`: o retorno muda
    uint32_t desvio = 0;               // o beq/bne do corpo que sai do laço se os dois registradores forem iguais
    const Chamada* busca() const {     // a chamada que procura na memória do kernel e nunca acha
        for (const Chamada& c : chamadas) if (c.a[1] > 0x80000000u && c.a[1] <= 0x80080000u && !c.v0 && !c.varia) return &c;
        return nullptr;
    }
};

struct Lido { uint32_t pc, e, v, vezes = 1; };
// O que se vê de um tratador (ou função do jogo) que não volta (D-684).
struct Giro {
    bool voltou = false;               // acabou enquanto se olhava
    std::map<uint32_t, uint32_t> vezes;
    std::vector<Lido> lidos;           // as últimas leituras diferentes; num laço fechado, só as dele
    uint32_t onde() const {            // o PC por onde mais passou
        uint32_t pc = 0, n = 0;
        for (const auto& [p, v] : vezes) if (v > n) pc = p, n = v;
        return pc;
    }
};

// As primeiras leituras que o programa faz fora da RAM dele. Uma varredura é uma linha só.
struct Leituras {
    struct Faixa { uint32_t pc, de, ate, valor, vezes; };
    std::vector<Faixa> kernel, rom, chip, cop0;
    static void por(std::vector<Faixa>& l, uint32_t pc, uint32_t e, uint32_t valor);
    std::string texto() const;
};

// O interpretador do EE que também anota essas leituras: serve ao console à parte que refaz a partida do jogo.
class Olheiro final : public jit::Referencia {
public:
    Leituras lidas;
    uint64_t passos = 0;
    uint32_t alvo = ~0u;               // o laço do jogo: chegou nele, acabou
    bool chegou = false;
    void passo(jit::Contexto& c, jit::Barramento& b) override;
    bool iguais(const jit::Contexto& a, const jit::Contexto& b) const override { return ref_.iguais(a, b); }
    std::string registradores(const jit::Contexto& c) const override { return ref_.registradores(c); }
    std::string desmontar(uint32_t pc, jit::Barramento& b) const override { return ref_.desmontar(pc, b); }
    bool ocupado(const jit::Contexto& c) const override { return ref_.ocupado(c); }

private:
    ee::Interpretador ref_;
};

constexpr size_t kMaxPreso = 64u << 10, kMaxLeituras = 15u << 10;   // o arquivo inteiro; a parte das leituras
constexpr size_t kMaxTexto = kMaxPreso - kMaxLeituras - 6000;       // o resto é das leituras e da página reservada
std::string descrever_elf(const std::vector<uint8_t>& d);   // ponto de entrada, segmentos e seções
}  // namespace rhemu::ps2
