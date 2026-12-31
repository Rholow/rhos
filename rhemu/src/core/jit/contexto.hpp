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

constexpr int kMaxRegs = 512;   // S6: 512 (EE com os de 128 bits e a VU0); S4: 32 → 64; S5: 256 (Allegrex com os 128 do VFPU, VR4300 de 64 bits em pares, SH-4 com XF)
constexpr int kRegsEstado = 64;  // S5: quantos vão para o estado salvo dos consoles da S4b (formato da v0.1)
constexpr int kLinhasEspera = 12;
constexpr int kMaxAjudas = 64;  // S4: 16 → 32; S5: 64
// S4: registrador reservado: o executor põe 1 quando uma escrita (da CPU ou de fora, como a DMA) cai numa página
// que tem código traduzido, e zera antes de entrar num bloco. O tradutor que quiser código que se modifica dentro
// do mesmo bloco lê ele depois de cada instrução que escreve na memória e sai do bloco se for 1 (o otimizador
// nunca reaproveita uma leitura dele).
constexpr int kRegCodigoEscrito = kMaxRegs - 1;

struct alignas(16) Contexto {
    uint32_t regs[kMaxRegs] = {};   // registradores do console (cada tradutor define os seus)
    uint32_t pc = 0;                // próximo PC (o executor mantém)
    uint32_t ciclos = 0;            // ciclos do console desde o começo (dá a volta em 2^32)
    uint32_t limite = 0;            // a ligação de blocos só pula se ciclos < limite (com sinal)
    uint32_t bits_pagina = 8;       // páginas do mapa de memória
    uint32_t mascara_end = 0xFFFF;  // endereços válidos do console
    uint32_t grande_endian = 0;     // S4: 1 = 16/32 bits na ordem big-endian (68000)
    uint8_t* const* ler_pag = nullptr;  // [página] = ponteiro do começo da página, nulo = chip
    uint8_t* const* esc_pag = nullptr;  // idem para escrita (nulo também em página com código)
    // Despacho rápido em dois níveis (S4): despacho[pc >> 16] = folha (ou nulo); folha[(pc & 0xFFFF) >> desloc]
    // = código do bloco ativo, ou nulo. `desloc` é o alinhamento das instruções da CPU (Tradutor::desloc_pc).
    void* const* const* despacho = nullptr;
    void* saida = nullptr;              // código de saída (trampolim), w0 = próximo PC
    FnLerLento ler_lento = nullptr;     // chamado quando a página é nula (ou leitura de 16/32 bits)
    FnEscLento esc_lento = nullptr;
    void* executor = nullptr;
    void* usuario = nullptr;            // o console
    FnAjuda ajudas[kMaxAjudas] = {};
    // S4: estado da CPU que não cabe nos registradores (ex.: os 64 registradores do GTE do PS1), lido e
    // escrito só pelas ajudas. O modo de comparação guarda, repõe e confere esses bytes junto com regs[].
    uint8_t* extra = nullptr;
    uint32_t extra_bytes = 0;
    // S4b: ciclos a mais por região do endereço (bits 24-27), somados por Op::CiclosTab. O console preenche; pode ser
    // negativo. Só mudar entre fatias do executor (o modo de comparação refaz a fatia com a tabela de agora).
    int8_t espera[kLinhasEspera][16] = {};
    // S5: modo da conta em ponto flutuante do console (fp_host.hpp): bits 0-1 = arredondamento (0 perto, 1 zero,
    // 2 +inf, 3 -inf), bit 2 = denormal vira zero. Só vale quando Tradutor::usa_fp(); muda por Op::FModo.
    uint32_t fp_modo = 0;
    // S6. RAM principal num bloco só ("fastmem"): o código gerado lê direto dela, sem a tabela de páginas, quando
    // (endereço & Mapa::fora_da_ram) == 0. O caminho lento dos vetores passa o valor por `vet`.
    uint8_t* ram = nullptr;
    void (*vler_lento)(Contexto* ctx, uint32_t endereco, uint32_t larg) = nullptr;
    void (*vesc_lento)(Contexto* ctx, uint32_t endereco, uint32_t larg) = nullptr;
    alignas(16) uint32_t vet[4] = {};
    // Laço de espera (D-245). `espera_viva`: a volta de agora só leu memória e chips parados (1), idem com um valor que muda
    // sozinho em `espera_ate` (2), ou leu algo com efeito (0). `espera_liga` = o que EsperaIni põe em `espera_viva`.
    uint32_t espera_liga = 0, espera_viva = 0, espera_ini = 0, espera_ate = 0;
    void (*pular)(Contexto* ctx) = nullptr;
    uint64_t espera_pulados = 0;  // ciclos pulados desde o começo
    // D-416. Memória local: o tamanho menos 1 e se a escrita vai direto (0 no modo de comparação, que anota cada uma).
    uint32_t local_masc = 0, local_livre = 0;
    // Constantes que o gerador carrega: os números de 0 a 15 em bytes e o peso de cada elemento de 16 bits.
    alignas(16) uint8_t iota[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    alignas(16) uint16_t pesos[8] = {1, 2, 4, 8, 16, 32, 64, 128};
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
constexpr uint32_t kOffEspera = offsetof(Contexto, espera);
static_assert(kOffEspera + kLinhasEspera * 16 < 4096, "cabe no imediato do ldrsb");
constexpr uint32_t kOffFpModo = offsetof(Contexto, fp_modo);
static_assert(kOffFpModo < 16384, "cabe no imediato do ldr");
constexpr uint32_t kOffRam = offsetof(Contexto, ram), kOffVlerLento = offsetof(Contexto, vler_lento);
constexpr uint32_t kOffVescLento = offsetof(Contexto, vesc_lento), kOffVet = offsetof(Contexto, vet);
constexpr uint32_t kOffEsperaLiga = offsetof(Contexto, espera_liga), kOffEsperaViva = offsetof(Contexto, espera_viva);
constexpr uint32_t kOffEsperaIni = offsetof(Contexto, espera_ini), kOffPular = offsetof(Contexto, pular);
constexpr uint32_t kOffIota = offsetof(Contexto, iota), kOffPesos = offsetof(Contexto, pesos);
static_assert(kOffIota % 16 == 0 && kOffPesos % 16 == 0 && kOffPesos < 65536, "cabe no imediato do ldr q");
constexpr uint32_t kLargLocal = 0x100;   // marca na largura do caminho lento dos vetores: memória local
static_assert(kOffPular < 16384 && kOffPular % 8 == 0, "cabe no imediato do ldr");
static_assert(kOffPc == 4 * kMaxRegs && kOffCiclos == kOffPc + 4 && kOffLimite == kOffPc + 8, "layout do Contexto");
static_assert(kOffLerPag % 8 == 0 && kOffAjudas % 8 == 0, "ponteiros alinhados");

// Memória direta de 1, 2 ou 4 bytes na ordem do console (S4).
inline uint32_t ler_direto(const uint8_t* p, uint32_t nb, uint32_t grande) {
    uint32_t v = 0;
    if (grande) for (uint32_t k = 0; k < nb; k++) v = (v << 8) | p[k];
    else for (uint32_t k = 0; k < nb; k++) v |= (uint32_t)p[k] << (8 * k);
    return v;
}
inline void esc_direto(uint8_t* p, uint32_t nb, uint32_t v, uint32_t grande) {
    for (uint32_t k = 0; k < nb; k++) p[grande ? nb - 1 - k : k] = (uint8_t)(v >> (8 * k));
}

// Ciclos com volta: verdadeiro se a já passou de b.
inline bool passou(uint32_t a, uint32_t b) { return (int32_t)(a - b) >= 0; }

}  // namespace rhemu::jit
