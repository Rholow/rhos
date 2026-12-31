// RH-Emu — RSP do Nintendo 64 no tradutor universal (Prompt 6, D-416): a parte escalar e a vetorial saem na IR, com as
// operações de 128 bits; o interpretador de referência faz uma instrução por vez com as contas do rsp_conta.hpp.
//  * PC = 0x2000 | endereço na IMEM. O mapa: 0x0000 = DMEM, 0x2000 = IMEM (páginas de 256 bytes), 0x3000 + 4k = os registradores do
//    COP0 (k de 0 a 15) e 0x3040 = o BREAK. A DMEM também é a memória local da IR.
//  * O microcódigo é guardado por conteúdo (rsp.cpp): cada página da IMEM aponta para uma cópia que não muda, e trocar o
//    microcódigo é trocar os ponteiros; os blocos das páginas que voltam já estão prontos.
//  * 1 ciclo por instrução, como no interpretador. Um bloco só confere o fim da fatia na saída.
#pragma once
#include <cstdint>

#include "../jit/executor.hpp"
#include "rsp.hpp"

namespace rhemu::n64::rsp_jit {

// Contexto::regs. Os vetores e os meios acumuladores ocupam 4 palavras; as flags são máscaras de 16 bits (0 ou FFFF).
enum Reg : uint16_t {
    VET = 64,                      // v[k] em VET + 4k
    ALTO = 192, BAIXO = 200,       // acumulador: bits 47-16 (8 inteiros de 32) e 15-0 (8 de 16)
    VCOL = 204, VCOH = 208, VCCL = 212, VCCH = 216, VCE = 220,
    ATRASO = 224,                  // 0, ou 0x2000 | destino: a próxima instrução é o delay slot de um desvio
    DIVDP, DIVIN, DIVOUT,
};
constexpr uint32_t kCodigo = 0x2000, kRegs = 0x3000, kParar = 0x3040;

void de_estado(jit::Contexto& c, const Rsp::Estado& e);   // registradores, sem a memória
void para_estado(const jit::Contexto& c, Rsp::Estado& e);

class Tradutor final : public jit::Tradutor {
public:
    const char* nome() const override { return "rsp"; }
    bool traduzir(uint32_t pc, const jit::Mapa& mapa, jit::Bloco& b) override;
    void instalar_ajudas(jit::Contexto& c) override;
    uint32_t desloc_pc() const override { return 2; }
    bool usa_fp() const override { return true; }   // os vetores do gerador
    uint32_t versao() const override { return 1; }
};

class Interpretador final : public jit::Referencia {
public:
    void passo(jit::Contexto& c, jit::Barramento& b) override;
    bool iguais(const jit::Contexto& a, const jit::Contexto& b) const override;
    std::string registradores(const jit::Contexto& c) const override;
    std::string desmontar(uint32_t pc, jit::Barramento& b) const override;
    bool ocupado(const jit::Contexto& c) const override { return c.regs[ATRASO] != 0; }

private:
    Rsp::Estado t_{};   // só os registradores, para as contas
};

}  // namespace rhemu::n64::rsp_jit
