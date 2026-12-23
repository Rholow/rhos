// RH-Emu — Emotion Engine (R5900, CPU do PS2) no tradutor universal (S6, D-101): MIPS III com registradores de 128 bits,
// as instruções multimídia (MMI) nas operações vetoriais da IR e a FPU sem infinito nem NaN.
//  * Cada registrador são 4 palavras do Contexto. A metade de cima só é usada pela MMI, LQ/SQ e o COP2.
//  * FPU no modo rápido: entradas com expoente 255 viram o maior finito (Op::FPrende) e as contas cortam para o zero;
//    DIV, SQRT e RSQRT arredondam para o mais perto, como no chip. O estouro não marca O/U no FCR31.
//  * SYSCALL só anota e para a fatia: quem atende é o kernel em HLE do console, entre fatias. ADD/SUB não viram exceção.
//  * Endereços de 31 bits: 0x80000000 e 0xA0000000 caem em 0 e 0x20000000 (é o mesmo que o chip vê).
//  * 1 ciclo por instrução, mais o custo fixo das contas longas.
//  * COP2 (VU0 em modo macro): as instruções vêm de ../ps2/vu.hpp; o estado da VU0 mora em regs[] a partir de 256.
#pragma once
#include <cstdint>

#include "../jit/contexto.hpp"
#include "../jit/executor.hpp"
#include "../jit/referencia.hpp"
#include "r3000.hpp"

namespace rhemu::ee {
using mips::fn_de;
using mips::imm_s;
using mips::op_de;
using mips::rd_de;
using mips::rs_de;
using mips::rt_de;
using mips::sa_de;

enum Reg : uint16_t {
    // 0..127: 32 registradores de 4 palavras
    HI = 128, LO = 132,           // 128 bits: a metade de cima é o HI1/LO1
    C0 = 136,                     // COP0, 32 palavras
    FPR = 168, ACC = 200, FCR31 = 201,
    SA = 202,                     // deslocamento do QFSRV, em bytes
    ATRASO = 203, ATRASO_ALVO = 204,
    PCCR = 205, PCR0 = 206, PCR1 = 207,
    CONTA_BASE = 208,
    kRegsUsados = 209,            // e os da VU0, de 256 em diante
    TMP = 212,                    // LDL/LDR/SDL/SDR: a palavra de 8 bytes da memória (não é estado)
};
constexpr uint32_t C0Count = 9, C0Compare = 11, C0Status = 12, C0Cause = 13, C0EPC = 14, C0PRId = 15, C0Config = 16, C0Perf = 25;
constexpr uint32_t kStIE = 1, kStEXL = 2, kStERL = 4, kStEIE = 1u << 16;
constexpr uint32_t kFcrC = 1u << 23, kFcrI = 1u << 17, kFcrD = 1u << 16, kFcrSI = 1u << 6, kFcrSD = 1u << 5;
constexpr uint32_t kFMax = 0x7F7FFFFFu, kSinal = 0x80000000u;
constexpr uint32_t kModoFp = 1 | 4;      // corta para o zero, denormal = zero (fp_host.hpp)
constexpr uint32_t kModoFpPerto = 0 | 4; // DIV, SQRT, RSQRT

enum Ajudas : uint16_t {
    AjSyscall = 0,  // (código)
    AjParada,       // (instrução, pc): BREAK, traps e instruções que não existem
    AjMfc0, AjMtc0,
    AjMulDiv,       // (instrução): MULT/DIV/MADD e as da MMI
    AjMmi,          // (instrução): as raras da MMI (QFSRV, PLZCW, PMFHL...)
    AjDesal,        // (instrução, endereço): LDL/LDR/SDL/SDR sobre TMP
    AjEret,         // () -> destino
    AjVu = 16,      // daqui em diante, as da VU0 (../ps2/vu.hpp)
};
struct Ganchos {
    void* dono = nullptr;
    void (*syscall)(void* dono, uint32_t codigo) = nullptr;
    void (*parada)(void* dono, uint32_t inst, uint32_t pc) = nullptr;
    void (*status)(void* dono) = nullptr;                       // Status mudou: pode haver interrupção esperando
    void (*vu0)(void* dono, uint32_t inst, uint32_t valor) = nullptr;  // VCALLMS/VCALLMSR, CTC2 em FBRST e CMSAR1
};
void instalar_ajudas(jit::Contexto& c);
void reiniciar(jit::Contexto& c, uint32_t pc);
uint32_t contador(jit::Contexto& c);
inline Ganchos* ganchos(jit::Contexto* c) { return static_cast<Ganchos*>(c->usuario); }

inline bool eh_desvio(uint32_t i) {
    const uint32_t op = op_de(i);
    if (op == 0) return fn_de(i) == 8 || fn_de(i) == 9;
    return (op == 1 && (rt_de(i) & 0x0C) == 0) || (op >= 2 && op <= 7) || (op >= 0x14 && op <= 0x17) ||
           ((op == 0x11 || op == 0x12 || op == 0x10) && rs_de(i) == 8);
}
inline uint32_t ciclos_de(uint32_t i) {
    const uint32_t f = fn_de(i);
    switch (op_de(i)) {
        case 0: return f == 0x18 || f == 0x19 ? 4 : f == 0x1A || f == 0x1B ? 37 : 1;
        case 0x1C:
            if (f <= 1 || f == 0x18 || f == 0x19 || f == 0x20 || f == 0x21) return 4;
            if (f == 0x1A || f == 0x1B) return 37;
            if (f == 9 || f == 0x29) { const uint32_t s = sa_de(i); return s == 0x0D || s == 0x1D ? 37 : s == 0 || s == 4 || s == 0xC || (s >= 0x10 && s <= 0x15 && s != 0x12 && s != 0x13) || s == 0x1C ? 4 : 1; }
            return 1;
        case 0x11: if (rs_de(i) == 16) return f == 3 || f == 4 ? 8 : f == 0x16 ? 14 : 1; return 1;
        default: return 1;
    }
}

class Interpretador final : public jit::Referencia {
public:
    void passo(jit::Contexto& ctx, jit::Barramento& b) override;
    bool iguais(const jit::Contexto& a, const jit::Contexto& b) const override;
    std::string registradores(const jit::Contexto& c) const override;
    std::string desmontar(uint32_t pc, jit::Barramento& b) const override;
    bool ocupado(const jit::Contexto& c) const override { return c.regs[ATRASO]; }
};

class Tradutor final : public jit::Tradutor {
public:
    const char* nome() const override { return "EE"; }
    bool traduzir(uint32_t pc, const jit::Mapa& mapa, jit::Bloco& b) override;
    void instalar_ajudas(jit::Contexto& c) override { ee::instalar_ajudas(c); }
    uint32_t desloc_pc() const override { return 2; }
    bool usa_fp() const override { return true; }
    uint32_t versao() const override { return 1; }
    uint32_t max_instrucoes = 48;
};
}  // namespace rhemu::ee
