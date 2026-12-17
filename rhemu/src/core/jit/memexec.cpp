#include "memexec.hpp"

#include <cstring>

#if defined(__SWITCH__)
#include <switch.h>
#include <new>
#elif defined(_WIN32)
#include <windows.h>
#else
#include <sys/mman.h>
#endif

namespace rhemu::jit {

MemoriaExec::MemoriaExec(size_t tamanho) : tamanho_(tamanho) {
#if defined(__SWITCH__)
    Jit* j = new (std::nothrow) Jit;
    if (j && R_SUCCEEDED(jitCreate(j, tamanho))) {
        jit_ = j;
        rw_ = (uint8_t*)jitGetRwAddr(j);
        rx_ = (uint8_t*)jitGetRxAddr(j);
        codigo_memoria_ = j->type == JitType_CodeMemory;
        tipo_ = codigo_memoria_ ? "jitCreate (CodeMemory)" : "jitCreate (SetProcessMemoryPermission)";
        if (!codigo_memoria_) jitTransitionToExecutable(j);
    } else {
        delete j;
    }
#elif defined(_WIN32)
    void* p = VirtualAlloc(nullptr, tamanho, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    rx_ = rw_ = (uint8_t*)p;
    tipo_ = "VirtualAlloc";
#else
    void* p = mmap(nullptr, tamanho, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p != MAP_FAILED) rx_ = rw_ = (uint8_t*)p;
    tipo_ = "mmap";
#endif
}

MemoriaExec::~MemoriaExec() {
    if (!rx_) return;
#if defined(__SWITCH__)
    jitClose((Jit*)jit_);
    delete (Jit*)jit_;
#elif defined(_WIN32)
    VirtualFree(rx_, 0, MEM_RELEASE);
#else
    munmap(rx_, tamanho_);
#endif
}

void MemoriaExec::escrever(uint8_t* destino_rx, const void* dados, size_t n) {
    const size_t off = (size_t)(destino_rx - rx_);
#if defined(__SWITCH__)
    if (codigo_memoria_) {
        std::memcpy(rw_ + off, dados, n);
        armDCacheFlush(rw_ + off, n);
        armICacheInvalidate(rx_ + off, n);
    } else {
        jitTransitionToWritable((Jit*)jit_);
        std::memcpy(rw_ + off, dados, n);
        jitTransitionToExecutable((Jit*)jit_);
    }
#else
    std::memcpy(rw_ + off, dados, n);
#if defined(_WIN32)
    FlushInstructionCache(GetCurrentProcess(), destino_rx, n);
#else
    __builtin___clear_cache((char*)destino_rx, (char*)destino_rx + n);
#endif
#endif
}

uint8_t* MemoriaExec::colocar(const void* dados, size_t n) {
    const size_t q = (n + 15) & ~size_t(15);
    if (!rx_ || usado_ + q > tamanho_) return nullptr;
    uint8_t* rx = rx_ + usado_;
    escrever(rx, dados, n);
    usado_ += q;
    return rx;
}

}  // namespace rhemu::jit
