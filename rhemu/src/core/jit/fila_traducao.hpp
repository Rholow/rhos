// RH-Emu — thread de tradução do tradutor universal (S3, D-62).
//
// O bloco novo roda na hora pela IR ainda sem otimizar (interpretada); esta thread faz o trabalho caro
// — o otimizador completo e o gerador ARM64 — e devolve o resultado para a thread do console, que
// troca o bloco e guarda no cache. A thread fica no 3º núcleo do processador (núcleo 2; no Switch os
// jogos usam os núcleos 0 a 2 e o 3 é do sistema), com prioridade baixa.
//
// A fila é por prioridade: os blocos mais usados (pelo registro de uso do cache, das sessões
// anteriores) vão primeiro. Ela só trabalha em cópias: nada aqui toca a memória do console, o mapa ou
// a memória executável.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>

#include "gerador_arm64.hpp"
#include "ir.hpp"

namespace rhemu::jit {

struct Trabalho {
    uint32_t pc = 0;
    uint64_t hash = 0;
    uint32_t prioridade = 0;  // maior primeiro (usos)
    uint64_t chegada = 0;     // preenchido pela fila (desempate: quem chegou antes)
    bool otimizar = true;     // o bloco ainda está no nível rápido
    bool gerar = false;       // gerar código ARM64
    ConfigGerador cfg;
    Bloco ir;
};

struct Resultado {
    uint32_t pc = 0;
    uint64_t hash = 0;
    bool ok = false;
    bool tem_codigo = false;
    Bloco ir;                 // otimizada
    CodigoGerado cg;
    std::string erro;
    double us = 0;            // tempo do trabalho
};

// Fixa a thread que chama no núcleo `nucleo` (-1 = não fixa) com prioridade baixa e devolve o texto para o
// log (Switch: "núcleo 2 (agora no 2), prioridade baixa (0x3B)"). Usada também pelo Pré-converter (S3b).
std::string configurar_thread_baixa(int nucleo, const char* nome);

class FilaTraducao {
public:
    // nucleo: núcleo preferido (-1 = qualquer). pausada: só começa em liberar() (testes).
    explicit FilaTraducao(int nucleo = 2, bool pausada = false);
    ~FilaTraducao();
    FilaTraducao(const FilaTraducao&) = delete;
    FilaTraducao& operator=(const FilaTraducao&) = delete;

    void pedir(Trabalho t);
    // Resultados prontos (não espera). Barato quando não há nada: um atômico.
    bool pegar(std::vector<Resultado>& saida);
    bool tem_resultado() const { return prontos_.load(std::memory_order_acquire) != 0; }
    // Descarta tudo o que ainda não começou.
    void cancelar();
    void liberar();
    // Espera a fila esvaziar (testes, e o fim do jogo quando pedido). false = passou do tempo.
    bool esperar(double segundos);
    size_t pendentes() const { return pendentes_.load(); }
    uint64_t feitos() const { return feitos_.load(); }
    // Como a thread ficou: "núcleo 2, prioridade baixa (0x3B)" ou o erro do sistema.
    std::string descrever() const;

private:
    struct Ordem {
        bool operator()(const Trabalho* a, const Trabalho* b) const;
    };
    void laco();
    void configurar_thread();

    int nucleo_;
    mutable std::mutex mu_;
    std::condition_variable cv_, cv_vazia_;
    std::priority_queue<Trabalho*, std::vector<Trabalho*>, Ordem> fila_;
    std::vector<Resultado> resultados_;
    std::atomic<size_t> prontos_{0}, pendentes_{0};
    std::atomic<uint64_t> feitos_{0};
    uint64_t chegada_ = 0;
    bool parar_ = false, pausada_ = false, ocupada_ = false;
    std::string config_;
    std::thread t_;
};

}  // namespace rhemu::jit
