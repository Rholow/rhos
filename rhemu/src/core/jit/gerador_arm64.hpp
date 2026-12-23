// RH-Emu — gerador ARM64 da IR da S2 (Switch e PCs ARM). D-48 e D-49.
//
// Convenção dentro do código gerado (montada pelo trampolim de entrada):
//   x19 = Contexto*, x20 = ctx.ler_pag, x22 = ctx.esc_pag, w21 = ctx.ciclos (sem os ciclos ainda
//   pendentes do bloco), sp = área de 16 KB para valores que não couberam em registrador.
//   Valores da IR ("registradores virtuais") moram em x9–x15 e x23–x28; w0–w8, x16 e x17 são rascunho.
// Os blocos não têm prólogo: o trampolim entra no primeiro, e os blocos pulam uns para os outros pelos
// pontos de ligação ou pelo despacho rápido. A saída volta ao trampolim com w0 = próximo PC.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "ir.hpp"

namespace rhemu::jit {

constexpr uint32_t kMaxValoresArm64 = 4000;  // valores por bloco (área de 16 KB na pilha)

struct ConfigGerador {
    uint32_t bits_pagina = 8;
    uint32_t mascara_end = 0xFFFF;
    bool despacho_rapido = true;
    // S4: espaço de PCs (pode ser maior que o de memória, ex. PS1), alinhamento das instruções no
    // despacho em dois níveis, e a ordem dos bytes nas leituras/escritas de 16/32 bits.
    uint32_t mascara_pc = 0xFFFF;
    uint32_t desloc_pc = 0;
    bool grande_endian = false;
    bool fp = false;  // S5: o tradutor usa ponto flutuante (s8–s31, e o FPCR do console durante a fatia)
};

struct SiteGerado {
    uint32_t alvo;          // PC do console
    uint32_t deslocamento;  // bytes desde o começo do bloco até a instrução "b" remendável
};

struct CodigoGerado {
    std::vector<uint8_t> codigo;
    std::vector<SiteGerado> sites;
};

bool gerar_arm64(const Bloco& b, const ConfigGerador& cfg, CodigoGerado& saida, std::string* erro = nullptr);

// Trampolim: void entrar(Contexto* ctx, const void* codigo). `off_saida` = onde fica a saída.
void gerar_trampolim_arm64(std::vector<uint8_t>& codigo, uint32_t& off_saida, bool fp = false);

// Instrução "b" de `de` para `para` (endereços executáveis; distância < 128 MB).
uint32_t instrucao_b(uintptr_t de, uintptr_t para);

// Codificação de imediato lógico de 32 bits (exposta para os testes). false = não codificável.
bool imediato_logico32(uint32_t valor, uint32_t& campos);

}  // namespace rhemu::jit
