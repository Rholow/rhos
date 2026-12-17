#include "fila_traducao.hpp"

#include <chrono>
#include <cstdio>

#include "otimizador.hpp"

#if defined(__SWITCH__)
#include <switch.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__linux__)
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace rhemu::jit {

bool FilaTraducao::Ordem::operator()(const Trabalho* a, const Trabalho* b) const {
    // priority_queue tira o "maior": mais prioridade primeiro; empate = quem chegou antes.
    if (a->prioridade != b->prioridade) return a->prioridade < b->prioridade;
    return a->chegada > b->chegada;
}

FilaTraducao::FilaTraducao(int nucleo, bool pausada) : nucleo_(nucleo), pausada_(pausada) {
    t_ = std::thread([this] { laco(); });
}

FilaTraducao::~FilaTraducao() {
    {
        std::lock_guard<std::mutex> l(mu_);
        parar_ = true;
        pausada_ = false;
    }
    cv_.notify_all();
    if (t_.joinable()) t_.join();
    while (!fila_.empty()) {
        delete fila_.top();
        fila_.pop();
    }
}

std::string configurar_thread_baixa(int nucleo_, const char* nome) {
    char t[160];
#if defined(__SWITCH__)
    // Prioridade: 0x2C é a da thread principal; número maior = prioridade menor (0x3F é a mais baixa).
    constexpr int kPrioridade = 0x3B;
    const Result r1 = nucleo_ >= 0 ? svcSetThreadCoreMask(CUR_THREAD_HANDLE, nucleo_, 1u << nucleo_) : 0;
    const Result r2 = svcSetThreadPriority(CUR_THREAD_HANDLE, kPrioridade);
    s32 nucleo_atual = svcGetCurrentProcessorNumber();
    std::snprintf(t, sizeof t, "núcleo %d%s (agora no %d), prioridade baixa (0x%X)%s", nucleo_,
                  R_SUCCEEDED(r1) ? "" : " RECUSADO", (int)nucleo_atual, kPrioridade, R_SUCCEEDED(r2) ? "" : " RECUSADA");
#elif defined(_WIN32)
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    bool afin = false;
    if (nucleo_ >= 0 && (int)si.dwNumberOfProcessors > nucleo_)
        afin = SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR(1) << nucleo_) != 0;
    const bool pri = SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL) != 0;
    std::snprintf(t, sizeof t, "núcleo %d%s, prioridade abaixo do normal%s", nucleo_,
                  afin ? "" : " (não fixado)", pri ? "" : " (recusada)");
#elif defined(__linux__)
    bool afin = false;
    const long cpus = sysconf(_SC_NPROCESSORS_ONLN);
    if (nucleo_ >= 0 && cpus > nucleo_) {
        cpu_set_t c;
        CPU_ZERO(&c);
        CPU_SET(nucleo_, &c);
        afin = pthread_setaffinity_np(pthread_self(), sizeof c, &c) == 0;
    }
    // nice 10 só nesta thread (no Linux a prioridade "nice" é por thread).
    const bool pri = setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10) == 0;
    pthread_setname_np(pthread_self(), nome);
    std::snprintf(t, sizeof t, "núcleo %d%s, prioridade baixa (nice 10)%s", nucleo_,
                  afin ? "" : " (não fixado: poucos núcleos)", pri ? "" : " (recusada)");
#else
    std::snprintf(t, sizeof t, "núcleo e prioridade do sistema");
#endif
    (void)nome;
    return t;
}

void FilaTraducao::configurar_thread() {
    const std::string t = configurar_thread_baixa(nucleo_, "rhemu-traducao");
    std::lock_guard<std::mutex> l(mu_);
    config_ = t;
}

std::string FilaTraducao::descrever() const {
    std::lock_guard<std::mutex> l(mu_);
    return config_.empty() ? std::string("thread ainda começando") : config_;
}

void FilaTraducao::pedir(Trabalho t) {
    auto* p = new Trabalho(std::move(t));
    {
        std::lock_guard<std::mutex> l(mu_);
        p->chegada = chegada_++;
        fila_.push(p);
        pendentes_++;
    }
    cv_.notify_one();
}

void FilaTraducao::laco() {
    configurar_thread();
    for (;;) {
        Trabalho* t = nullptr;
        {
            std::unique_lock<std::mutex> l(mu_);
            cv_.wait(l, [&] { return parar_ || (!pausada_ && !fila_.empty()); });
            if (parar_) return;
            t = fila_.top();
            fila_.pop();
            ocupada_ = true;
        }
        const auto t0 = std::chrono::steady_clock::now();
        Resultado r;
        r.pc = t->pc;
        r.hash = t->hash;
        r.ir = std::move(t->ir);
        if (t->otimizar) otimizar(r.ir);
        r.ok = validar(r.ir, &r.erro);
        if (r.ok && t->gerar) r.tem_codigo = gerar_arm64(r.ir, t->cfg, r.cg, &r.erro);
        r.us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
        delete t;
        {
            std::lock_guard<std::mutex> l(mu_);
            resultados_.push_back(std::move(r));
            prontos_.store(resultados_.size(), std::memory_order_release);
            pendentes_--;
            ocupada_ = false;
        }
        feitos_++;
        cv_vazia_.notify_all();
    }
}

bool FilaTraducao::pegar(std::vector<Resultado>& saida) {
    if (!tem_resultado()) return false;
    std::lock_guard<std::mutex> l(mu_);
    for (Resultado& r : resultados_) saida.push_back(std::move(r));
    resultados_.clear();
    prontos_.store(0, std::memory_order_release);
    return !saida.empty();
}

void FilaTraducao::cancelar() {
    std::lock_guard<std::mutex> l(mu_);
    while (!fila_.empty()) {
        delete fila_.top();
        fila_.pop();
        pendentes_--;
    }
    resultados_.clear();
    prontos_.store(0, std::memory_order_release);
    cv_vazia_.notify_all();
}

void FilaTraducao::liberar() {
    {
        std::lock_guard<std::mutex> l(mu_);
        pausada_ = false;
    }
    cv_.notify_all();
}

bool FilaTraducao::esperar(double segundos) {
    std::unique_lock<std::mutex> l(mu_);
    return cv_vazia_.wait_for(l, std::chrono::duration<double>(segundos),
                              [&] { return parar_ || (fila_.empty() && !ocupada_); });
}

}  // namespace rhemu::jit
