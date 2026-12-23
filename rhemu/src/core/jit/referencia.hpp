// RH-Emu — interfaces do interpretador de referência (modo de comparação, D-50) e do barramento.
#pragma once
#include <cstdint>
#include <string>

#include "contexto.hpp"

namespace rhemu::jit {

// Memória vista por um interpretador (uma leitura/escrita de `larg` bits).
class Barramento {
public:
    virtual ~Barramento() = default;
    virtual uint32_t ler(uint32_t endereco, uint32_t larg) = 0;
    virtual void esc(uint32_t endereco, uint32_t valor, uint32_t larg) = 0;
    // Lê sem efeito colateral (desmontagem). Chip = 0.
    virtual uint32_t espiar(uint32_t endereco) = 0;
};

// Interpretador independente do tradutor, instrução por instrução, com o mesmo modelo de ciclos.
class Referencia {
public:
    virtual ~Referencia() = default;
    // Executa uma instrução a partir de ctx.pc; atualiza registradores, ctx.pc e ctx.ciclos.
    virtual void passo(Contexto& ctx, Barramento& b) = 0;
    // Compara só o estado visível (ex.: N e Z normalizados no 6502).
    virtual bool iguais(const Contexto& a, const Contexto& b) const = 0;
    virtual std::string registradores(const Contexto& c) const = 0;
    virtual std::string desmontar(uint32_t pc, Barramento& b) const = 0;
    // S4: true = a CPU está no meio de algo que só o interpretador sabe continuar (ex.: o delay slot de um
    // desvio do MIPS ou um load pendente); o executor continua pelo interpretador até sair disso.
    virtual bool ocupado(const Contexto&) const { return false; }
    // S5: fim da fatia. Tira do PC marcas que só valem dentro dela (VR4300: "o interpretador faz a próxima").
    virtual void arrumar(Contexto&) const {}
};

}  // namespace rhemu::jit
