// RH-Emu — reotimização em segundo plano (decisão D-8).
//
// O bloco traduzido às pressas (nível Rápido) roda na hora; uma thread de prioridade baixa refaz ele
// no nível Otimizado, grava no cache e deixa pronto para o despachante trocar entre dois blocos.
// O modo "Otimizar jogos" (S3b) usa a mesma fila sobre todos os blocos rápidos de um cache.
#pragma once
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#include "cache.h"
#include "otimizador.h"

namespace rh::tr {

class Reotimizador {
public:
    Reotimizador(CacheTraducao* cache, OpcoesOtimizador opcoes);
    ~Reotimizador();

    void enfileirar(const Bloco& b);
    bool pegar_pronto(Bloco& b);   // não bloqueia
    void esperar_fila_vazia();     // para testes e para "Otimizar jogos"
    size_t feitos() const;

private:
    void laco();

    CacheTraducao* cache_;
    OpcoesOtimizador opcoes_;
    mutable std::mutex mu_;
    std::condition_variable cv_, cv_vazia_;
    std::deque<Bloco> fila_, prontos_;
    bool parar_ = false;
    int trabalhando_ = 0;
    size_t feitos_ = 0;
    std::thread t_;
};

// Baixa a prioridade da thread atual (nice 10 no Linux, abaixo do normal no Windows e no Switch).
void prioridade_baixa_nesta_thread();

}  // namespace rh::tr
