// RH-Emu — descoberta estática (S3b, D-67): a partir dos pontos de entrada do jogo, segue os saltos, os
// desvios e as chamadas (e a volta de cada chamada) e traduz cada bloco alcançado para o cache da S3,
// antes de jogar. O que não for alcançado (saltos calculados, código copiado para a RAM, bancos que a
// varredura não adivinhou) continua sendo traduzido ao vivo, como antes.
//
// Bancos: o console passa as "variantes" do mapa (o mapa de quando liga, e cada banco possível em cada
// janela trocável). O estado da varredura é (PC, variante): o código continua no mesmo banco por onde
// entrou; um bloco que escreve na faixa dos registradores do mapper (troca de banco) faz o que vem
// depois valer "banco desconhecido", e um salto para uma janela trocável nesse estado é tentado em todos
// os bancos daquela janela. Como o cache é endereçado pelo conteúdo (PC + xxh3 do código), um bloco
// traduzido de um banco errado nunca é usado no lugar errado: no pior caso ocupa espaço.
//
// Duas fases, as duas em fatias de tempo (pausa e retomada):
//   1. percorrer(): só traduz para a IR (barato) e monta a lista dos blocos alcançados;
//   2. traduzir(): otimiza e gera o código de cada um que ainda não está otimizado no cache.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include "cache_disco.hpp"
#include "executor.hpp"

namespace rhemu::jit {

struct TrocaPagina {
    uint32_t pagina = 0;
    uint8_t* ponteiro = nullptr;
};

struct OpcoesDescoberta {
    bool so_rom = true;                   // só segue para páginas sem escrita (ROM); a RAM está vazia antes do jogo
    std::vector<std::pair<uint32_t, uint32_t>> faixas;  // S7: só segue PCs em [ini, fim) destas faixas (vazio = todos)
    bool longe = false;                   // S7: segue Bloco::longe (a variante do banco N é a N-1)
    uint32_t banco_ini = 0, banco_fim = 0;  // escrita em [ini, fim) troca de banco (NES: $8000–$FFFF)
    // Variantes do mapa: cada uma é o mapa base com estas páginas trocadas (a variante 0, o mapa base,
    // não entra na lista).
    std::vector<std::vector<TrocaPagina>> variantes;
    size_t max_blocos = 400000;           // proteção (blocos distintos)
    size_t max_visitas = 4000000;         // proteção ((PC, variante) visitados)
};

// S7 (D-114): uma CPU do console montado, pronta para a descoberta.
struct ParteCodigo {
    const char* nome = "";
    Tradutor* trad = nullptr;
    const Mapa* mapa = nullptr;
    std::string arquivo;                 // o .rhc do jogo
    Assinatura assinatura;
    OpcoesDescoberta opcoes;
    std::vector<uint32_t> entradas;      // início, interrupções e as funções achadas por achar_funcoes
};

// Muito código só é chamado por ponteiro (tabelas, callbacks), e a varredura não vê esses saltos. Estas são as marcas que os
// compiladores deixam no começo das funções:
//   Mips  : addiu/daddiu sp, sp, -N
//   Arm   : uma palavra da ROM que aponta para um "push {..., lr}" (Thumb, ponteiro ímpar) ou "stmfd sp!, {..., lr}"
//   M68k  : uma palavra longa que aponta para "movem.l ..., -(sp)" ou "link"
// Uma marca errada só gasta espaço: o bloco é guardado pelo conteúdo.
enum class Cara : uint8_t { Mips, Arm, M68k };
void achar_funcoes(Cara c, const uint8_t* d, size_t n, uint32_t base, std::vector<uint32_t>& pcs);

struct EstatisticaDescoberta {
    size_t visitas = 0;        // (PC, estado) percorridos
    size_t fora = 0;           // alvos fora da ROM, em chip ou sem tradução
    size_t trocas_banco = 0;   // blocos que escrevem no mapper
    size_t ja_prontos = 0;     // fase 2: já estavam otimizados no cache
    size_t traduzidos = 0;     // fase 2: otimizados agora
    size_t erros = 0;
    double ms_percorrer = 0, ms_traduzir = 0;
    bool limite = false;       // parou por max_blocos/max_visitas
};

class Descoberta {
public:
    Descoberta(Tradutor& t, const Mapa& base, OpcoesDescoberta o = {});

    // Ponto de entrada. variante = -1: em todas as variantes (vetores lidos de cada uma pelo chamador).
    void semear(uint32_t pc, int variante = 0);
    size_t variantes() const { return mapas_.size(); }
    const Mapa& mapa(size_t variante) const { return mapas_[variante]; }

    // Fase 1. Faz no máximo `max_ms` de trabalho (0 = até o fim). true = terminou.
    bool percorrer(double max_ms = 0);
    bool percorrido() const { return fila_.empty(); }

    // Fase 2: até `max_ms`. `cfg` = gerar o código ARM64 com esta configuração (nulo = só a IR).
    // true = terminou. Os blocos novos entram no cache com a sessão 1 (os primeiros a sair no limite
    // enquanto não forem usados).
    bool traduzir(CacheDisco& cache, const ConfigGerador* cfg, double max_ms = 0);

    size_t total() const { return lista_.size(); }   // blocos distintos alcançados
    size_t feitos() const { return cursor_; }        // da fase 2
    const EstatisticaDescoberta& estatistica() const { return est_; }
    std::string descrever() const;
    // PCs alcançados (testes: cobertura).
    std::vector<uint32_t> pcs() const;

private:
    struct Item { uint32_t pc; uint64_t hash; uint16_t variante; };
    bool escreve_banco(const Bloco& b) const;

    Tradutor& t_;
    OpcoesDescoberta o_;
    std::vector<Mapa> mapas_;              // variante -> mapa
    std::vector<std::vector<uint16_t>> por_pagina_;  // página -> variantes que a trocam
    uint32_t desconhecido_ = 0;            // estado "banco desconhecido" = número de variantes
    uint32_t mascara_ = 0xFFFF, mascara_end_ = 0xFFFF;   // dos PCs e dos endereços
    bool na_faixa(uint32_t pc) const;
    std::vector<std::pair<uint32_t, uint32_t>> fila_;  // (pc, estado)
    std::unordered_set<uint64_t> vistos_;  // (pc, estado)
    std::unordered_set<uint64_t> blocos_;  // (pc, hash)
    std::vector<Item> lista_;
    size_t cursor_ = 0;
    EstatisticaDescoberta est_;
};

}  // namespace rhemu::jit
