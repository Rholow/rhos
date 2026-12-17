// RH-Emu — referência do 65C816: a CPU do LakeSnes (third_party/lakesnes/cpu.c, MIT) ligada ao barramento
// do executor, instrução por instrução, contando os ciclos mestres de cada acesso (S4, D-73).
#pragma once
#include <string>

#include "../jit/referencia.hpp"
#include "w65816.hpp"

struct Cpu;

namespace rhemu::w65816 {

// Cópia dos registradores entre o Contexto e a CPU do LakeSnes (sem waiting/stopped nem interrupções).
void para_cpu(const jit::Contexto& c, ::Cpu* p);
void do_cpu(const ::Cpu* p, jit::Contexto& c);

class Interpretador final : public jit::Referencia {
public:
    Interpretador();
    ~Interpretador() override;
    Interpretador(const Interpretador&) = delete;
    Interpretador& operator=(const Interpretador&) = delete;
    void passo(jit::Contexto& ctx, jit::Barramento& b) override;
    bool iguais(const jit::Contexto& a, const jit::Contexto& b) const override;
    std::string registradores(const jit::Contexto& c) const override;
    std::string desmontar(uint32_t pc, jit::Barramento& b) const override;

    // Usados pela ponte (funções C do LakeSnes).
    jit::Barramento* bus_ = nullptr;
    jit::Contexto* ctx_ = nullptr;

private:
    ::Cpu* cpu_;
};

}  // namespace rhemu::w65816
