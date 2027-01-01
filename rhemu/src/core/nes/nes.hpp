// RH-Emu — console NES (S2): 2A03 pelo tradutor universal (ou pelo interpretador), PPU por linha, APU,
// cartucho e controles. A agenda é por linha de vídeo (D-51).
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../cpu6502/interpretador.hpp"
#include "../cpu6502/tradutor.hpp"
#include "../jit/cache_disco.hpp"
#include "../jit/executor.hpp"
#include "apu.hpp"
#include "cartucho.hpp"
#include "ppu.hpp"

namespace rhemu::nes {

enum class ModoCpu : uint8_t {
    Tradutor,       // gerador ARM64 no Switch; no PC, a IR interpretada (até a P2)
    IR,             // a IR interpretada em qualquer aparelho
    Interpretador,  // só o interpretador de referência
};
const char* nome_modo(ModoCpu m);
bool modo_de_texto(const std::string& s, ModoCpu& m);

// Botões do NES na ordem do registrador de deslocamento.
enum BotaoNes : uint8_t { NesA = 1, NesB = 2, NesSelect = 4, NesStart = 8, NesCima = 16, NesBaixo = 32,
                          NesEsquerda = 64, NesDireita = 128 };

class Console {
public:
    Console();
    ~Console();

    // S3: cache em disco por jogo em <pasta>/<nes-xxh3 da ROM>/2a03.rhc ("" = sem cache) e a thread de
    // tradução. Valem para o próximo carregar().
    void definir_cache(const std::string& pasta, uint64_t limite_bytes);
    void definir_thread(bool ligada) { thread_ = ligada; }
    // Lê o cache (antes da primeira tela) e instala os blocos dele. Ao trocar de jogo e no destrutor,
    // o cache do jogo anterior é gravado.
    bool carregar(const std::vector<uint8_t>& rom, std::string& erro);
    // Grava o cache agora (o destrutor também grava). false = erro (texto em `erro`).
    bool salvar_cache(std::string& erro);
    // Testes: espera a thread de tradução terminar a fila.
    bool esperar_traducao(double segundos) { return exec_ ? exec_->esperar_fila(segundos) : true; }
    const jit::CacheDisco* cache() const { return cache_.get(); }
    const std::string& aviso_cache() const { return aviso_cache_; }
    const jit::EstatisticaExecutor* estatistica() const { return exec_ ? &exec_->estatistica() : nullptr; }
    // S3b: o arquivo de cache de um jogo (<pasta>/nes-<xxh3 da ROM sem o cabeçalho>/2a03.rhc) e a assinatura
    // que o console usa; o Pré-converter e o Otimizar gravam no mesmo arquivo.
    static std::string arquivo_cache(const std::string& pasta, const std::vector<uint8_t>& rom);
    static jit::Assinatura assinatura_cache();
    // Troca a CPU (recria o executor; o estado da CPU fica).
    void configurar(ModoCpu modo, bool comparar);
    ModoCpu modo() const { return modo_; }
    bool comparando() const { return comparar_; }
    void reiniciar();
    void quadro();

    // Diferença achada pelo modo de comparação: a CPU para e o relatório fica aqui.
    bool parado() const { return exec_ && exec_->diferenca(); }
    std::string relatorio() const { return exec_ ? exec_->relatorio() : std::string(); }
    std::string status() const;

    uint8_t controle[2] = {};  // BotaoNes do quadro
    const uint32_t* imagem() const { return ppu_.imagem(); }
    void sem_imagem(bool sim) { ppu_.sem_imagem = sim; }   // D-476: o próximo quadro() não é pintado
    std::vector<int16_t>& amostras() { return apu_.amostras; }
    std::vector<uint8_t>* sram() { return cart_.bateria ? &cart_.prg_ram : nullptr; }
    uint64_t quadros() const { return quadros_; }
    const jit::Contexto& contexto() const { return ctx_; }
    uint8_t ler_ram(uint32_t end) const { return ram_[end & 0x7FF]; }
    const uint8_t* ram() const { return ram_; }
    const std::vector<uint8_t>& prg_ram() const { return cart_.prg_ram; }
    uint8_t ler_rom(uint32_t end) const {   // o banco que está ligado agora
        const uint8_t* p = mapa_.ler[end >> mapa_.bits_pagina];
        return p ? p[end & (mapa_.tamanho_pagina() - 1)] : 0;
    }
    uint8_t espiar(uint32_t end);  // sem efeito colateral (testes)
    // Prompt 4 (D-506): a PRG para o Game Genie. prg_de: onde na PRG o endereço está agora (-1 = não é PRG).
    std::vector<uint8_t>& prg() { return cart_.prg; }
    int64_t prg_de(uint32_t end) const {
        const uint8_t* p = mapa_.ler[end >> mapa_.bits_pagina];
        if (!p || cart_.prg.empty() || p < cart_.prg.data() || p >= cart_.prg.data() + cart_.prg.size()) return -1;
        return (p - cart_.prg.data()) + (int64_t)(end & (mapa_.tamanho_pagina() - 1));
    }
    void codigo_mudou() { if (exec_) exec_->esquecer_tudo(); }

    bool salvar_estado(std::vector<uint8_t>& d);
    bool carregar_estado(const uint8_t* d, size_t n);

private:
    static uint32_t chip_ler_c(void* c, uint32_t end);
    static void chip_esc_c(void* c, uint32_t end, uint32_t v);
    static uint8_t ler_dmc_c(void* c, uint32_t end);
    uint32_t chip_ler(uint32_t end);
    void chip_esc(uint32_t end, uint8_t v);
    void aplicar_bancos();
    void janela(uint32_t end, uint32_t tam, uint8_t* p, bool escreve);
    void ligar_de_novo();
    void cpu_ate(uint32_t fim);
    uint32_t fim_linha(int y, int ponto) const;

    Cartucho cart_;
    Ppu ppu_;
    Apu apu_;
    uint8_t ram_[0x800] = {};
    jit::Contexto ctx_;
    jit::Mapa mapa_;
    cpu6502::Interpretador ref_{false};
    cpu6502::Tradutor trad_{false};
    std::unique_ptr<jit::CacheDisco> cache_;  // antes do executor: ele usa o cache até o fim
    std::unique_ptr<jit::Executor> exec_;
    std::string pasta_cache_, aviso_cache_;
    uint64_t limite_cache_ = 128ull << 20;
    bool thread_ = true;
    bool carregando_ = false;
    ModoCpu modo_ = ModoCpu::Tradutor;
    bool comparar_ = false;
    bool carregado_ = false;

    uint32_t base_ = 0;    // ciclo da CPU em que o quadro começou
    uint32_t resto_ = 0;   // terços de ciclo acumulados (341 pontos por linha = 113⅔ ciclos)
    uint8_t deslocador_[2] = {}, aberto_ = 0;
    bool strobe_ = false;
    uint64_t quadros_ = 0;
};

}  // namespace rhemu::nes
