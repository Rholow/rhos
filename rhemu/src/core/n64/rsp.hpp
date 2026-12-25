// RH-Emu — RSP do Nintendo 64 (Prompt 5, D-123), derivado do ares (ISC, origem.md): a CPU escalar de 32 bits sem as
// contas de dividir, a unidade vetorial de 8 × 16 bits com acumulador de 48, os 4 KB de DMEM, os 4 KB de IMEM e o DMA.
//  * Cada palavra da IMEM fica decodificada; escrever nela refaz só a palavra.
//  * Os vetores usam as extensões de vetor do compilador: SSE no PC, NEON no Switch, com o mesmo resultado.
//  * 1 ciclo por instrução. O console roda o RSP em fatias, junto com a CPU.
#pragma once
#include <cstdint>

namespace rhemu::n64 {

// A tabela da raiz inversa do RSP (VRSQ), posição i de 0 a 511 (D-235).
uint16_t raiz_rsp(uint32_t i);

// O que o RSP pede ao resto do console.
struct LigacaoRsp {
    void* dono = nullptr;
    uint32_t (*rdp_ler)(void* dono, uint32_t reg) = nullptr;            // DPC_*, 0-7
    void (*rdp_esc)(void* dono, uint32_t reg, uint32_t v) = nullptr;
    void (*irq)(void* dono, bool ligar) = nullptr;                      // interrupção SP
    void (*escreveu)(void* dono, uint32_t ini, uint32_t n) = nullptr;   // o DMA vai mexer na RDRAM
    void (*vai_ler)(void* dono, uint32_t ini, uint32_t n) = nullptr;
};

class Rsp {
public:
    typedef int32_t V8 __attribute__((vector_size(32)));
    typedef uint16_t R8 __attribute__((vector_size(16)));
    struct Dma {
        uint32_t sp, ram, tam, vezes, pulo;
        uint8_t le, escreve;
    };
    struct alignas(4096) Estado {   // a DMEM e a IMEM entram no mapa da CPU, em páginas
        uint8_t dmem[4096], imem[4096];  // na ordem do console (big-endian)
        R8 v[32];
        V8 acc_alto, acc_baixo;          // bits 47-16 (com sinal) e 15-0 do acumulador
        uint32_t r[32];
        uint32_t pc, npc;
        uint32_t status;                 // SP_STATUS, menos os bits do DMA
        uint32_t semaforo;
        uint8_t vcol, vcoh, vccl, vcch, vce, divdp;
        int16_t divin, divout;
        Dma atual, espera;
        uint32_t dma_falta;              // ciclos até a linha atual do DMA acabar
        uint64_t instrucoes;
    } e;

    explicit Rsp(uint8_t* ram, uint32_t tam_ram) : ram_(ram), tam_ram_(tam_ram) {}
    LigacaoRsp lig;

    void reiniciar();
    void estado_mudou();
    bool parado() const { return e.status & 1; }
    bool ocupado() const { return !(e.status & 1) || e.atual.le || e.atual.escreve; }
    // Roda até `ciclos`; para antes no BREAK ou se `sair` for ligado pelo console. Devolve os ciclos usados.
    uint32_t rodar(uint32_t ciclos);
    void parar_fatia() { sair_ = true; }

    uint32_t ler_reg(uint32_t k);        // SP_MEM_ADDR ... SP_SEMAPHORE
    void esc_reg(uint32_t k, uint32_t v);
    void escreveu_imem(uint32_t o);      // a palavra em `o` mudou por fora

private:
    struct Op { uint8_t f, s, t, d; int32_t imm; };
    void decodificar(uint32_t k);
    void iniciar_dma();
    void andar_dma(uint32_t ciclos);
    void linha_do_dma();
    void copiar_linha();
    void vetorial(const Op& o);
    void carregar(const Op& o);
    void guardar(const Op& o);
    void divisao(const Op& o, bool raiz, bool baixo);
    V8 com_elemento(uint32_t t, uint32_t el) const;

    uint8_t* ram_;
    uint32_t tam_ram_;
    bool sair_ = false;
    Op ops_[1024];
};

}  // namespace rhemu::n64
