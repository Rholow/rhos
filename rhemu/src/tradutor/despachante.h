// RH-Emu — despachante: acha (ou traduz) o bloco do PC atual e executa.
//
// Ordem da busca: blocos já na memória → cache em disco (confere o xxh3 do código atual) →
// tradução nova (nível rápido, vai para o cache e para o reotimizador). Escrita do console numa
// página com código invalida os blocos dela antes do próximo bloco.
#pragma once
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

#include "cache.h"
#include "contexto.h"
#include "gerador.h"
#include "ir.h"
#include "memexec.h"
#include "otimizador.h"
#include "reotimizador.h"

namespace rh::tr {

// Um tradutor de entrada por tipo de CPU (6502, 65816, 68000, Z80, ARM, MIPS, SH, VU).
class TradutorEntrada {
public:
    virtual ~TradutorEntrada() = default;
    virtual const char* nome() const = 0;      // vai no nome do arquivo do cache
    virtual uint32_t versao() const = 0;       // muda quando a tradução muda: invalida o cache
    virtual uint32_t bits_endereco() const = 0;
    // Traduz o bloco que começa em `pc` (preenche pc, bytes e insts; não otimiza).
    virtual bool traduzir(uint32_t pc, Bloco& b) = 0;
    // Lê bytes de código sem efeito colateral (para o hash).
    virtual void ler_codigo(uint32_t endereco, uint32_t n, uint8_t* destino) = 0;
    virtual uint64_t regs_vistos_pela_memoria() const { return 0; }
    virtual void instalar_ajudas(Contexto&) {}
};

enum class Execucao : uint8_t { Interpretador, Gerador };

struct OpcoesDespachante {
    Execucao execucao = kTemAlvoNativo ? Execucao::Gerador : Execucao::Interpretador;
    CacheTraducao* cache = nullptr;          // opcional
    Reotimizador* reotimizador = nullptr;    // opcional
    size_t memoria_exec = 16u << 20;
};

struct EstatisticaDespachante {
    uint64_t blocos_executados = 0;
    uint32_t traduzidos = 0, do_cache = 0, reotimizados_trocados = 0, invalidados = 0, limpezas = 0;
    uint32_t no_interpretador = 0;  // blocos que o gerador recusou
};

class Despachante {
public:
    Despachante(TradutorEntrada& t, Contexto& ctx, OpcoesDespachante o = {});

    // Executa um bloco a partir de `pc` e devolve o próximo PC.
    uint32_t executar(uint32_t pc);
    // Chamado pelo console a cada escrita na memória (barato quando a página não tem código).
    inline void avisar_escrita(uint32_t endereco) {
        endereco &= mascara_;
        if (pagina_tem_codigo_[endereco >> bits_pagina_]) sujas_.push_back(endereco);
    }
    void esquecer_tudo();
    const EstatisticaDespachante& estatistica() const { return est_; }

private:
    struct Entrada {
        Bloco ir;
        FnBloco fn = nullptr;
    };
    Entrada* achar(uint32_t pc);
    bool preparar(Entrada& e);
    void registrar_paginas(const Bloco& b);
    void processar_sujas();
    void trocar_reotimizados();
    uint64_t hash_codigo(uint32_t pc, uint32_t bytes);

    TradutorEntrada& t_;
    Contexto& ctx_;
    OpcoesDespachante o_;
    OpcoesOtimizador otim_;
    std::unique_ptr<MemoriaExec> mem_;
    std::unordered_map<uint32_t, Entrada> mapa_;
    uint32_t mascara_, bits_pagina_;
    std::vector<uint8_t> pagina_tem_codigo_;
    std::unordered_map<uint32_t, std::vector<uint32_t>> pcs_da_pagina_;
    std::vector<uint32_t> sujas_;  // endereços escritos em páginas com código
    std::vector<uint32_t> rascunho_;
    std::vector<uint8_t> bytes_, codigo_;
    EstatisticaDespachante est_;
};

}  // namespace rh::tr
