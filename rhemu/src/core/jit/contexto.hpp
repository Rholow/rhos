// RH-Emu — estado de uma CPU do console como o código traduzido enxerga (S2).
// Layout fixo: o gerador ARM64 acessa os campos por deslocamento (static_assert abaixo).
#pragma once
#include <cstddef>
#include <cstdint>

namespace rhemu::jit {

struct Contexto;
using FnAjuda = uint32_t (*)(Contexto* ctx, uint32_t a, uint32_t b);
using FnLerLento = uint32_t (*)(Contexto* ctx, uint32_t endereco, uint32_t larg);
using FnEscLento = void (*)(Contexto* ctx, uint32_t endereco, uint32_t valor, uint32_t larg);

constexpr int kMaxRegs = 32;
constexpr int kMaxAjudas = 16;

struct Contexto {
    uint32_t regs[kMaxRegs] = {};   // registradores do console (cada tradutor define os seus)
    uint32_t pc = 0;                // próximo PC (o executor mantém)
    uint32_t ciclos = 0;            // ciclos do console desde o começo (dá a volta em 2^32)
    uint32_t limite = 0;            // a ligação de blocos só pula se ciclos < limite (com sinal)
    uint32_t bits_pagina = 8;       // páginas do mapa de memória
    uint32_t mascara_end = 0xFFFF;  // endereços válidos do console
    uint32_t reservado = 0;
    uint8_t* const* ler_pag = nullptr;  // [página] = ponteiro do começo da página, nulo = chip
    uint8_t* const* esc_pag = nullptr;  // idem para escrita (nulo também em página com código)
    void* const* despacho = nullptr;    // [pc & mascara_end] = código do bloco ativo, ou nulo
    void* saida = nullptr;              // código de saída (trampolim), w0 = próximo PC
    FnLerLento ler_lento = nullptr;     // chamado quando a página é nula (ou leitura de 16/32 bits)
    FnEscLento esc_lento = nullptr;
    void* executor = nullptr;
    void* usuario = nullptr;            // o console
    FnAjuda ajudas[kMaxAjudas] = {};
};

// Deslocamentos usados pelo gerador.
constexpr uint32_t kOffPc = offsetof(Contexto, pc);
constexpr uint32_t kOffCiclos = offsetof(Contexto, ciclos);
constexpr uint32_t kOffLimite = offsetof(Contexto, limite);
constexpr uint32_t kOffLerPag = offsetof(Contexto, ler_pag);
constexpr uint32_t kOffEscPag = offsetof(Contexto, esc_pag);
constexpr uint32_t kOffDespacho = offsetof(Contexto, despacho);
constexpr uint32_t kOffSaida = offsetof(Contexto, saida);
constexpr uint32_t kOffLerLento = offsetof(Contexto, ler_lento);
constexpr uint32_t kOffEscLento = offsetof(Contexto, esc_lento);
constexpr uint32_t kOffAjudas = offsetof(Contexto, ajudas);
static_assert(kOffPc == 128 && kOffCiclos == 132 && kOffLimite == 136, "layout do Contexto");
static_assert(kOffLerPag % 8 == 0 && kOffAjudas % 8 == 0, "ponteiros alinhados");

// Ciclos com volta: verdadeiro se a já passou de b.
inline bool passou(uint32_t a, uint32_t b) { return (int32_t)(a - b) >= 0; }

}  // namespace rhemu::jit
