#include "arm7.hpp"

#include "novas.hpp"

namespace rhemu::arm {
using jit::Contexto;

namespace {

// Onde ficam r13/r14 de cada modo; -1 = modo sem banco (inválido: usa o do usuário).
int banco_r13(uint32_t modo) {
    switch (modo & 0x1F) {
        case M_FIQ: return B_FIQ + 5;
        case M_SVC: return B_SVC;
        case M_ABT: return B_ABT;
        case M_IRQ: return B_IRQ;
        case M_UND: return B_UND;
        default: return B_USR + 5;
    }
}
int indice_spsr(uint32_t modo) {
    switch (modo & 0x1F) {
        case M_FIQ: return SPSR_FIQ;
        case M_SVC: return SPSR_SVC;
        case M_ABT: return SPSR_ABT;
        case M_IRQ: return SPSR_IRQ;
        case M_UND: return SPSR_UND;
        default: return -1;
    }
}
bool fiq(uint32_t modo) { return (modo & 0x1F) == M_FIQ; }

// Guarda r8–r14 do modo `de` no banco e traz os do modo `para`.
void trocar_banco(Contexto& c, uint32_t de, uint32_t para) {
    if ((de & 0x1F) == (para & 0x1F)) return;
    const int b8de = fiq(de) ? B_FIQ : B_USR, b8para = fiq(para) ? B_FIQ : B_USR;
    for (int i = 0; i < 5; i++) c.regs[b8de + i] = c.regs[8 + i];
    const int b13de = banco_r13(de);
    c.regs[b13de] = c.regs[13];
    c.regs[b13de + 1] = c.regs[14];
    for (int i = 0; i < 5; i++) c.regs[8 + i] = c.regs[b8para + i];
    const int b13para = banco_r13(para);
    c.regs[13] = c.regs[b13para];
    c.regs[14] = c.regs[b13para + 1];
}

uint32_t aj_excecao(Contexto* c, uint32_t tipo, uint32_t volta) { return excecao(*c, tipo, volta); }
uint32_t aj_ler_cpsr(Contexto* c, uint32_t, uint32_t) { return ler_cpsr(*c); }
uint32_t aj_esc_cpsr(Contexto* c, uint32_t v, uint32_t m) {
    esc_cpsr(*c, v, m);
    return 0;
}
uint32_t aj_ler_spsr(Contexto* c, uint32_t, uint32_t) { return ler_spsr(*c); }
uint32_t aj_esc_spsr(Contexto* c, uint32_t v, uint32_t m) {
    esc_spsr(*c, v, m);
    return 0;
}
uint32_t aj_restaurar(Contexto* c, uint32_t, uint32_t) { return restaurar(*c); }
uint32_t aj_ler_usr(Contexto* c, uint32_t r, uint32_t) { return ler_usr(*c, r); }
uint32_t aj_esc_usr(Contexto* c, uint32_t r, uint32_t v) {
    esc_usr(*c, r, v);
    return 0;
}

}  // namespace

void instalar_ajudas(Contexto& ctx) {
    ctx.ajudas[AjExcecao] = aj_excecao;
    ctx.ajudas[AjLerCpsr] = aj_ler_cpsr;
    ctx.ajudas[AjEscCpsr] = aj_esc_cpsr;
    ctx.ajudas[AjLerSpsr] = aj_ler_spsr;
    ctx.ajudas[AjEscSpsr] = aj_esc_spsr;
    ctx.ajudas[AjRestaurar] = aj_restaurar;
    ctx.ajudas[AjLerUsr] = aj_ler_usr;
    ctx.ajudas[AjEscUsr] = aj_esc_usr;
}

uint32_t ler_cpsr(const Contexto& c) {
    return (c.regs[FN] & 1) << 31 | (c.regs[FZ] & 1) << 30 | (c.regs[FC] & 1) << 29 | (c.regs[FV] & 1) << 28 |
           (c.regs[CTRL] & 0x0FFFFFFFu);
}

// Muda o CPSR inteiro (com troca de banco), sem as restrições do MSR.
static void por_cpsr(Contexto& c, uint32_t v) {
    trocar_banco(c, c.regs[CTRL], v);
    c.regs[FN] = v >> 31;
    c.regs[FZ] = (v >> 30) & 1;
    c.regs[FC] = (v >> 29) & 1;
    c.regs[FV] = (v >> 28) & 1;
    c.regs[CTRL] = v & (0xFFu | c.regs[CPSR_MAIS]);  // no ARM7TDMI os bits reservados (8–27) leem 0
}

void esc_cpsr(Contexto& c, uint32_t v, uint32_t mascara) {
    if ((c.regs[CTRL] & 0x1F) == M_USR) mascara &= 0xFF000000u | (c.regs[CPSR_MAIS] & 0xF0000);  // no modo usuário só as flags
    mascara &= ~(uint32_t)T_BIT;                                  // o MSR não muda o estado (D-72)
    const uint32_t novo = (ler_cpsr(c) & ~mascara) | (v & mascara);
    por_cpsr(c, novo | 0x10u);  // o bit 4 do modo é sempre 1 no ARM7TDMI
}

uint32_t ler_spsr(const Contexto& c) {
    const int i = indice_spsr(c.regs[CTRL]);
    return i < 0 ? ler_cpsr(c) : c.regs[i];
}

void esc_spsr(Contexto& c, uint32_t v, uint32_t mascara) {
    const int i = indice_spsr(c.regs[CTRL]);
    if (i >= 0) c.regs[i] = (c.regs[i] & ~mascara) | (v & mascara);
}

uint32_t restaurar(Contexto& c) {
    const int i = indice_spsr(c.regs[CTRL]);
    if (i >= 0) por_cpsr(c, c.regs[i] | 0x10u);
    return (c.regs[CTRL] & T_BIT) ? 1 : 0;
}

uint32_t ler_usr(const Contexto& c, uint32_t r) {
    const uint32_t modo = c.regs[CTRL] & 0x1F;
    if (r < 8 || r > 14) return c.regs[r & 15];
    if (r <= 12) return fiq(modo) ? c.regs[B_USR + (r - 8)] : c.regs[r];
    return banco_r13(modo) == B_USR + 5 ? c.regs[r] : c.regs[B_USR + (r - 8)];
}

void esc_usr(Contexto& c, uint32_t r, uint32_t v) {
    const uint32_t modo = c.regs[CTRL] & 0x1F;
    if (r < 8 || r > 14) {
        c.regs[r & 15] = v;
        return;
    }
    if (r <= 12) (fiq(modo) ? c.regs[B_USR + (r - 8)] : c.regs[r]) = v;
    else (banco_r13(modo) == B_USR + 5 ? c.regs[r] : c.regs[B_USR + (r - 8)]) = v;
}

uint32_t excecao(Contexto& c, uint32_t tipo, uint32_t volta) {
    static const uint32_t modo_de[] = {M_SVC, M_UND, M_IRQ, M_FIQ};
    static const uint32_t vetor_de[] = {0x08, 0x04, 0x18, 0x1C};
    const uint32_t antigo = ler_cpsr(c), modo = modo_de[tipo & 3];
    uint32_t novo = (antigo & ~(0x1Fu | T_BIT)) | modo | I_BIT;
    if (tipo == ExcFiq) novo |= F_BIT;
    por_cpsr(c, novo);
    c.regs[14] = volta;
    c.regs[indice_spsr(modo)] = antigo;
    c.regs[EM_BIOS] = c.regs[CPSR_MAIS] == 0;  // só no GBA
    return c.regs[VETOR] + vetor_de[tipo & 3];
}

bool interromper(Contexto& c) {
    if (c.regs[CTRL] & I_BIT) return false;
    const uint32_t end = c.pc & ~1u;
    c.pc = excecao(c, ExcIrq, end + 4);
    return true;
}

void reiniciar(Contexto& c, uint32_t pc, bool gba_sem_bios) {
    for (int i = 0; i < kRegsNovos; i++) c.regs[i] = 0;
    c.regs[CTRL] = M_SVC | I_BIT | F_BIT;
    c.pc = pc;
    c.regs[EM_BIOS] = pc < kFimBios;
    c.regs[BIOS_ABERTA] = 0xE129F000u;  // o que a BIOS buscou por último ao pular para o cartucho
    if (gba_sem_bios) {  // o que a BIOS do GBA deixa ao pular para o cartucho
        c.regs[B_SVC] = 0x03007FE0u;
        c.regs[B_IRQ] = 0x03007FA0u;
        c.regs[CTRL] = M_SYS;
        c.regs[13] = 0x03007F00u;
        c.regs[B_USR + 5] = 0x03007F00u;
    } else {
        c.regs[13] = c.regs[B_SVC];
    }
}

bool condicao(const Contexto& c, uint32_t cond) {
    const bool n = c.regs[FN] & 1, z = c.regs[FZ] & 1, cc = c.regs[FC] & 1, v = c.regs[FV] & 1;
    switch (cond & 15) {
        case 0: return z;
        case 1: return !z;
        case 2: return cc;
        case 3: return !cc;
        case 4: return n;
        case 5: return !n;
        case 6: return v;
        case 7: return !v;
        case 8: return cc && !z;
        case 9: return !cc || z;
        case 10: return n == v;
        case 11: return n != v;
        case 12: return !z && n == v;
        case 13: return z || n != v;
        case 14: return true;
        default: return false;  // NV: nunca no ARMv4
    }
}

ClasseArm classificar_arm(uint32_t i) {
    if ((i & 0x0FFFFFF0u) == 0x012FFF10u) return ClasseArm::Bx;
    if ((i & 0x0FC000F0u) == 0x00000090u) return ClasseArm::Mul;
    if ((i & 0x0F8000F0u) == 0x00800090u) return ClasseArm::MulLongo;
    if ((i & 0x0FB00FF0u) == 0x01000090u) return ClasseArm::Swp;
    if ((i & 0x0E000090u) == 0x00000090u && (i & 0x60u)) return ClasseArm::Meia;
    if ((i & 0x0E000090u) == 0x00000090u) return ClasseArm::Indefinida;  // o resto do espaço de multiplicação
    if ((i & 0x0D900000u) == 0x01000000u) return (i & 0x00200000u) ? ClasseArm::Msr : ClasseArm::Mrs;  // TST..CMN sem S
    if ((i & 0x0C000000u) == 0) return ClasseArm::Dados;
    if ((i & 0x0E000010u) == 0x06000010u) return ClasseArm::Indefinida;
    if ((i & 0x0C000000u) == 0x04000000u) return ClasseArm::Simples;
    if ((i & 0x0E000000u) == 0x08000000u) return ClasseArm::Bloco;
    if ((i & 0x0E000000u) == 0x0A000000u) return ClasseArm::Desvio;
    if ((i & 0x0F000000u) == 0x0F000000u) return ClasseArm::Swi;
    return ClasseArm::Indefinida;  // coprocessador (o GBA não tem)
}

ClasseThumb classificar_thumb(uint32_t i) {
    i &= 0xFFFF;
    if ((i & 0xF800) == 0x1800) return ClasseThumb::SomaSub;
    if ((i & 0xE000) == 0x0000) return ClasseThumb::Desloc;
    if ((i & 0xE000) == 0x2000) return ClasseThumb::Imediato;
    if ((i & 0xFC00) == 0x4000) return ClasseThumb::Alu;
    if ((i & 0xFC00) == 0x4400) return ClasseThumb::Alto;
    if ((i & 0xF800) == 0x4800) return ClasseThumb::LerPc;
    if ((i & 0xF200) == 0x5000) return ClasseThumb::RegOff;
    if ((i & 0xF200) == 0x5200) return ClasseThumb::RegOffMeia;
    if ((i & 0xE000) == 0x6000) return ClasseThumb::ImmOff;
    if ((i & 0xF000) == 0x8000) return ClasseThumb::ImmOffMeia;
    if ((i & 0xF000) == 0x9000) return ClasseThumb::Sp;
    if ((i & 0xF000) == 0xA000) return ClasseThumb::Endereco;
    if ((i & 0xFF00) == 0xB000) return ClasseThumb::SomaSp;
    if ((i & 0xF600) == 0xB400) return ClasseThumb::PushPop;
    if ((i & 0xF000) == 0xC000) return ClasseThumb::Multiplo;
    if ((i & 0xFF00) == 0xDF00) return ClasseThumb::Swi;
    if ((i & 0xFF00) == 0xDE00) return ClasseThumb::Indefinida;
    if ((i & 0xF000) == 0xD000) return ClasseThumb::DesvioCond;
    if ((i & 0xF800) == 0xE000) return ClasseThumb::Desvio;
    if ((i & 0xF800) == 0xF000) return ClasseThumb::BlPrefixo;
    if ((i & 0xF800) == 0xF800) return ClasseThumb::BlSufixo;
    return ClasseThumb::Indefinida;  // 0xB1xx etc. e 0xE8xx (BLX do ARMv5)
}

}  // namespace rhemu::arm
