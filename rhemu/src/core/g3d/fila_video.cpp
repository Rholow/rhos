// RH-Emu — a segunda thread de vídeo dos consoles 3D. Ver fila_video.hpp.
#include "fila_video.hpp"

#include <chrono>
#include <system_error>

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace rhemu::g3d {
namespace {
#ifdef __SWITCH__
constexpr std::chrono::microseconds kAcordada{1000};
#else
constexpr std::chrono::microseconds kAcordada{50};   // o PC divide os núcleos com outros programas
#endif
}  // namespace

void FilaVideo::ligar(bool sim) {
    if (sim == ligada()) return;
    if (sim) {
        sair_.store(false), dormindo_.store(false);
        pedido_.store(pedidas_), feitas_.store(pedidas_);
        try {
            t_ = std::thread([this] { laco(); });
        } catch (const std::system_error&) {}   // sem thread: as tarefas rodam na hora
        return;
    }
    esperar();
    sair_.store(true);
    pedido_.fetch_add(1);   // só para o wait() ver que mudou
    pedido_.notify_one();
    t_.join();
}

void FilaVideo::publicar(uint32_t n) {
    // D-393: a barreira impede que a leitura de dormindo_ passe na frente da escrita do pedido; sem ela, a thread poderia
    // dormir com a tarefa pedida, sem ninguém para acordá-la.
    pedido_.store(n, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (dormindo_.load()) pedido_.notify_one();
}

void FilaVideo::esperar_(uint32_t senha) {
    const auto t0 = std::chrono::steady_clock::now();
    esperas_++;
    for (int i = 0; !pronta(senha); i++)
        if (junto_) {
            std::this_thread::sleep_for(std::chrono::microseconds(20));   // ceder a vez não basta: a outra tem prioridade menor
        } else if (i > 20000) {
#ifdef __SWITCH__
            std::this_thread::yield();
#else
            // No PC com todos os núcleos ocupados, ceder a vez custa uma fatia inteira do sistema.
            std::this_thread::sleep_for(std::chrono::microseconds(20));
#endif
        }
    ns_ += (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
}

void FilaVideo::laco() {
    na_fila_ = true;
#ifdef __SWITCH__
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, nucleo_, 1u << nucleo_);
    svcSetThreadPriority(CUR_THREAD_HANDLE, nucleo_ == 2 ? 0x3B : junto_ ? 0x2D : 0x2C);
#endif
    uint32_t feita = feitas_.load(std::memory_order_relaxed);
    while (true) {
        uint32_t p = pedido_.load(std::memory_order_acquire);
        if (p == feita) {   // acordada por um tempo (dormir e acordar custa mais que uma tarefa pequena); depois, dorme
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 1; (p = pedido_.load(std::memory_order_acquire)) == feita; i++)
                if (!(i & 1023) && std::chrono::steady_clock::now() - t0 > kAcordada) break;
        }
        if (p == feita) {
            dormindo_.store(true);
            std::atomic_thread_fence(std::memory_order_seq_cst);
            while ((p = pedido_.load(std::memory_order_acquire)) == feita) pedido_.wait(feita);
            dormindo_.store(false);
        }
        if (sair_.load()) return;
        const Tarefa& t = v_[(feita + 1) % kVagas];
        jit::fp_repor(t.fp);
        t.roda(t.dados);
        feitas_.store(++feita, std::memory_order_release);
    }
}

std::string FilaVideo::texto() const {
    if (!ligada()) return "vídeo na mesma thread da CPU";
    return "vídeo em outra thread (núcleo 1 no Switch); " + std::to_string(pedidas_) + " tarefas, " + std::to_string(esperas_) + " esperas da CPU (" + std::to_string(ns_ / 1000000) + " ms)";
}

}  // namespace rhemu::g3d
