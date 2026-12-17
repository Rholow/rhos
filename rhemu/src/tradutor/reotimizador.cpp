#include "reotimizador.h"

#if defined(__SWITCH__)
#include <switch.h>
#elif defined(_WIN32)
#include <windows.h>
#else
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace rh::tr {

void prioridade_baixa_nesta_thread() {
#if defined(__SWITCH__)
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x3F);  // a menor prioridade de usuário
#elif defined(_WIN32)
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#elif defined(__linux__)
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
#endif
}

Reotimizador::Reotimizador(CacheTraducao* cache, OpcoesOtimizador opcoes) : cache_(cache), opcoes_(opcoes) {
    opcoes_.nivel = Nivel::Otimizado;
    t_ = std::thread([this] { laco(); });
}

Reotimizador::~Reotimizador() {
    {
        std::lock_guard<std::mutex> l(mu_);
        parar_ = true;
    }
    cv_.notify_all();
    t_.join();
}

void Reotimizador::enfileirar(const Bloco& b) {
    {
        std::lock_guard<std::mutex> l(mu_);
        fila_.push_back(b);
    }
    cv_.notify_one();
}

bool Reotimizador::pegar_pronto(Bloco& b) {
    std::lock_guard<std::mutex> l(mu_);
    if (prontos_.empty()) return false;
    b = std::move(prontos_.front());
    prontos_.pop_front();
    return true;
}

void Reotimizador::esperar_fila_vazia() {
    std::unique_lock<std::mutex> l(mu_);
    cv_vazia_.wait(l, [this] { return fila_.empty() && trabalhando_ == 0; });
}

size_t Reotimizador::feitos() const {
    std::lock_guard<std::mutex> l(mu_);
    return feitos_;
}

void Reotimizador::laco() {
    prioridade_baixa_nesta_thread();
    for (;;) {
        Bloco b;
        {
            std::unique_lock<std::mutex> l(mu_);
            cv_.wait(l, [this] { return parar_ || !fila_.empty(); });
            if (parar_) return;
            b = std::move(fila_.front());
            fila_.pop_front();
            trabalhando_++;
        }
        otimizar(b, opcoes_);
        if (cache_) cache_->gravar(b);
        {
            std::lock_guard<std::mutex> l(mu_);
            prontos_.push_back(std::move(b));
            trabalhando_--;
            feitos_++;
            if (fila_.empty() && trabalhando_ == 0) cv_vazia_.notify_all();
        }
    }
}

}  // namespace rh::tr
