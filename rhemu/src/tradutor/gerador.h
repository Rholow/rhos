// RH-Emu — geradores de código (IR → código de máquina do aparelho).
//
// O código gerado é independente de posição: os saltos são relativos e as chamadas passam pelo
// Contexto (funções de memória e ajudas). Por isso ele pode ser gerado num vetor e copiado para a
// memória executável em qualquer endereço.
//
// Fase 1 (decisão D-5): cada valor da IR mora numa área da pilha; sem alocação de registradores.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "contexto.h"
#include "ir.h"

namespace rh::tr {

using FnBloco = uint32_t (*)(Contexto* ctx);

enum class Alvo : uint8_t { X64, Arm64 };

#if defined(__x86_64__) || defined(_M_X64)
constexpr bool kTemAlvoNativo = true;
constexpr Alvo kAlvoNativo = Alvo::X64;
#elif defined(__aarch64__) || defined(_M_ARM64)
constexpr bool kTemAlvoNativo = true;
constexpr Alvo kAlvoNativo = Alvo::Arm64;
#else
constexpr bool kTemAlvoNativo = false;
constexpr Alvo kAlvoNativo = Alvo::X64;
#endif

// Convenção de chamada do x86-64: System V (Linux) ou Microsoft (Windows).
enum class ConvencaoX64 : uint8_t { SysV, Win64 };
#if defined(_WIN32)
constexpr ConvencaoX64 kConvencaoNativa = ConvencaoX64::Win64;
#else
constexpr ConvencaoX64 kConvencaoNativa = ConvencaoX64::SysV;
#endif

// Maior bloco aceito pelos geradores (valores da IR). Blocos maiores ficam no interpretador.
constexpr uint32_t kMaxValoresGerador = 4000;

bool gerar_x64(const Bloco& b, std::vector<uint8_t>& codigo, ConvencaoX64 conv = kConvencaoNativa,
               std::string* erro = nullptr);
bool gerar_arm64(const Bloco& b, std::vector<uint8_t>& codigo, std::string* erro = nullptr);

inline bool gerar(Alvo alvo, const Bloco& b, std::vector<uint8_t>& codigo, std::string* erro = nullptr) {
    return alvo == Alvo::X64 ? gerar_x64(b, codigo, kConvencaoNativa, erro) : gerar_arm64(b, codigo, erro);
}

}  // namespace rh::tr
