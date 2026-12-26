// RH-Emu — família SuperH da Hitachi no tradutor universal (S5, D-91): SH-4 (Dreamcast) e SH-2 (Saturn). Registradores
// no Contexto e as ajudas comuns ao tradutor e à referência.
//  * O bit T, e o M e o Q da divisão, moram em registradores separados; o SR é montado quando alguém lê.
//  * Os bits PR (conta em 64 bits) e SZ (FMOV de pares) do FPSCR mudam o que a instrução quer dizer: vão no PC, nos
//    bits 30 e 28 (o espaço do SH-4 repete a memória ali). O mapa de código do console repete as páginas nesses endereços.
//  * O delay slot roda dentro do bloco. Trocar o SR, o FPSCR ou dormir fecha o bloco.
//  * PREF na fila de escrita (0xE0000000) vira uma escrita em 0xE4000000 + endereço: quem despacha a fila é o console.
//  * 1 ciclo por instrução, com custo fixo nas contas longas e nos desvios.
#pragma once
#include <cstdint>

#include "../jit/contexto.hpp"

namespace rhemu::sh {

enum class Modelo : uint8_t { Sh2, Sh4 };

enum Reg : uint16_t {
    // 0–15: R0–R15 do banco em uso
    RB = 16,   // 16–23: R0–R7 do outro banco
    T = 24, SR = 25,  // SR sem T, M e Q
    M = 26, Q = 27,
    GBR = 28, VBR = 29, SSR = 30, SPC = 31, SGR = 32, DBR = 33, PR = 34, MACH = 35, MACL = 36,
    FPUL = 37, FPSCR = 38,
    ATRASO = 39, ATRASO_ALVO = 40,  // só a referência usa
    DORME = 41,                     // SLEEP: o console acorda na interrupção
    FR = 48,   // 48–63
    XF = 64,   // 64–79
    kRegsUsados = 80,
    PCX = 80,  // MMU ligada: o PC que não cabe em Contexto::pc (com os bits do modo, ímpar ou de P3 e P4); vale com pc == kPcEspecial
};
constexpr uint32_t kSrMD = 1u << 30, kSrRB = 1u << 29, kSrBL = 1u << 28, kSrFD = 1u << 15, kSrS = 2;
constexpr uint32_t kFpFR = 1u << 21, kFpSZ = 1u << 20, kFpPR = 1u << 19, kFpDN = 1u << 18;
constexpr uint32_t kPcPR = 1u << 30, kPcSZ = 1u << 28, kPcModo = kPcPR | kPcSZ;
constexpr uint32_t kPrefFila = 0xE4000000u, kPrefNada = 0xE8000000u;
constexpr uint32_t kLdtlb = 0xEC000000u;   // LDTLB também: uma escrita aqui, que o console atende
// MMU do SH-4 (D-383). O endereço que não tem página na TLB cai no console, que marca o bit kFaltou de kRegCodigoEscrito e
// termina a fatia: a instrução não faz nada, o PC volta para ela (ou para o desvio, no delay slot) e o console entra na exceção.
// Os endereços do usuário usam os bits 30 e 28, que são os do modo: esse PC, e o que não é de código, vai em PCX, e quem anda
// ali é o interpretador (kPcEspecial fica num buraco de P1, sem memória).
constexpr uint32_t kFaltou = 2, kPcEspecial = 0x83F00000u, kPcNaoCabe = kPcModo | 1;

enum Ajudas : uint16_t {
    AjSr = 0,    // (valor): troca o SR (e o banco dos registradores)
    AjFpscr,     // (valor): troca o FPSCR (e o banco dos floats)
    AjFrchg,
    AjMacL, AjMacW,  // (leitura de Rn, leitura de Rm)
    AjDobro,     // (instrução): conta com PR = 1
    AjFsca,      // (n)
    AjTrapa,     // (código, pc) -> destino
    AjIlegal,    // (instrução, pc)
    AjDormir,
    AjPcErrado,  // (pc): busca de instrução em endereço ímpar ou proibido, com a MMU
};

struct Ganchos {
    void* dono = nullptr;
    void (*trapa)(void* dono, uint32_t codigo) = nullptr;                // SH-4: guarda TRA e EXPEVT
    void (*mudou_sr)(void* dono) = nullptr;                              // uma interrupção presa pode entrar agora
    void (*parada)(void* dono, uint32_t instrucao, uint32_t pc) = nullptr;  // instrução que não existe
    void (*pc_errado)(void* dono, uint32_t pc) = nullptr;                // MMU: exceção de endereço na busca
    void (*dormiu)(void* dono) = nullptr;                                // SLEEP: o console termina a fatia no fim do bloco
};

// SH-2: a espera de cada acesso (Contexto::espera, que o console preenche; zero = nenhuma), por região e por ir ou não pelo cache.
enum EsperaSh : uint16_t { EspLe16, EspLe32, EspEsc16, EspEsc32 };   // as de 16 bits valem também para as de 8
// Onde o endereço cai na tabela: os bits 24 a 26 (a região) misturados com o 29 (sem cache) e o 31 (memória do cache).
constexpr uint32_t onde_espera(uint32_t e) { return (e ^ e >> 7 ^ e >> 2) >> 24 & 15; }

inline uint32_t sr_de(const uint32_t* r) { return r[SR] | r[T] | r[Q] << 8 | r[M] << 9; }
inline uint32_t modo_pc(uint32_t fpscr) { return (fpscr >> 19 & 1) << 30 | (fpscr >> 20 & 1) << 28; }
inline uint32_t modo_fp(uint32_t fpscr) { return (fpscr & 3) | (fpscr >> 18 & 1) << 2; }

inline uint32_t pc_real(const jit::Contexto& c) { const uint32_t p = c.pc & ~kPcModo; return p == kPcEspecial ? c.regs[PCX] : p; }
inline void por_pc(jit::Contexto& c, uint32_t pc) {   // com a MMU
    const bool nao = pc & kPcNaoCabe;
    if (nao) c.regs[PCX] = pc;
    c.pc = (nao ? kPcEspecial : pc) | modo_pc(c.regs[FPSCR]);
}

template <Modelo K> void instalar_ajudas(jit::Contexto& ctx);
void reiniciar(jit::Contexto& c, uint32_t pc, Modelo k);
void por_sr(jit::Contexto& c, uint32_t v, Modelo k);
void por_fpscr(jit::Contexto& c, uint32_t v);
// Exceção ou interrupção do SH-4, entre fatias: guarda o estado e vai para o tratador (VBR + desloc).
void excecao_sh4(jit::Contexto& c, uint32_t desloc);

inline bool eh_desvio(uint32_t i) {  // tem delay slot
    switch (i >> 12) {
        case 0x0: return (i & 0xFF) == 0x03 || (i & 0xFF) == 0x23 || i == 0x000B || i == 0x002B;
        case 0x4: return (i & 0xFF) == 0x0B || (i & 0xFF) == 0x2B;
        case 0x8: return (i >> 8) == 0x8D || (i >> 8) == 0x8F;
        case 0xA: case 0xB: return true;
        default: return false;
    }
}
inline uint32_t ciclos_de(uint32_t i, Modelo k) {
    const uint32_t f = i & 15;
    if (k == Modelo::Sh4) {
        switch (i >> 12) {
            case 0x0: return f == 15 || f == 7 ? 2 : 1;
            case 0x3: return f == 5 || f == 13 ? 2 : 1;
            case 0x4: return f == 15 ? 2 : 1;
            case 0xF: return f == 3 ? 10 : (i & 0xFF) == 0x6D ? 9 : (i & 0x3FF) == 0x1FD ? 4 : 1;
            default: return 1;
        }
    }
    switch (i >> 12) {
        case 0x0: return f == 15 ? 3 : f == 7 ? 2 : (i & 0xFF) == 0x2B ? 4 : eh_desvio(i) ? 2 : 1;
        case 0x2: return f >= 14 ? 2 : 1;
        case 0x3: return f == 5 || f == 13 ? 2 : 1;
        case 0x4: return f == 15 ? 3 : (i & 0xFF) == 0x1B ? 4 : eh_desvio(i) ? 2 : 1;
        case 0x8: return (i >> 8) >= 0x89 ? 2 : 1;
        case 0xA: case 0xB: return 2;
        case 0xC: return (i >> 8) == 0xC3 ? 8 : (i >> 8) >= 0xCC ? 3 : 1;
        default: return 1;
    }
}

}  // namespace rhemu::sh
