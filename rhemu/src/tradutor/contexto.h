// RH-Emu — estado de uma CPU do console, como o código traduzido enxerga.
// O layout é fixo: os geradores ARM64 e x86-64 acessam os campos por deslocamento.
#pragma once
#include <cstddef>
#include <cstdint>

namespace rh::tr {

struct Contexto;
using FnLer = uint32_t (*)(void* usuario, uint32_t endereco);
using FnEsc = void (*)(void* usuario, uint32_t endereco, uint32_t valor);
using FnAjuda = uint32_t (*)(Contexto* ctx, uint32_t a, uint32_t b);

constexpr int kMaxRegs = 64;
constexpr int kMaxAjudas = 32;

struct Contexto {
    uint32_t regs[kMaxRegs] = {};
    void* usuario = nullptr;      // o console (passado às funções de memória)
    FnLer ler8 = nullptr, ler16 = nullptr, ler32 = nullptr;
    FnEsc esc8 = nullptr, esc16 = nullptr, esc32 = nullptr;
    FnAjuda ajudas[kMaxAjudas] = {};
};

// Deslocamentos usados pelos geradores.
constexpr size_t kOffUsuario = offsetof(Contexto, usuario);
constexpr size_t kOffLer8 = offsetof(Contexto, ler8);
constexpr size_t kOffLer16 = offsetof(Contexto, ler16);
constexpr size_t kOffLer32 = offsetof(Contexto, ler32);
constexpr size_t kOffEsc8 = offsetof(Contexto, esc8);
constexpr size_t kOffEsc16 = offsetof(Contexto, esc16);
constexpr size_t kOffEsc32 = offsetof(Contexto, esc32);
constexpr size_t kOffAjudas = offsetof(Contexto, ajudas);

}  // namespace rh::tr
