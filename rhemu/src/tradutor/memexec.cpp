#include "memexec.h"

#include <cstring>

#if defined(__SWITCH__)
#include <switch.h>
#include <new>
#elif defined(_WIN32)
#include <windows.h>
#else
#include <sys/mman.h>
#endif

namespace rh::tr {

MemoriaExec::MemoriaExec(size_t tamanho) : tamanho_(tamanho) {
#if defined(__SWITCH__)
    // Não testado ainda: entra na S1, com o .nro.
    Jit* j = new (std::nothrow) Jit;
    if (j && R_SUCCEEDED(jitCreate(j, tamanho))) {
        jit_ = j;
        base_rw_ = (uint8_t*)jitGetRwAddr(j);
        base_rx_ = (uint8_t*)jitGetRxAddr(j);
    } else {
        delete j;
    }
#elif defined(_WIN32)
    void* p = VirtualAlloc(nullptr, tamanho, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    base_rx_ = base_rw_ = (uint8_t*)p;
#else
    void* p = mmap(nullptr, tamanho, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p != MAP_FAILED) base_rx_ = base_rw_ = (uint8_t*)p;
#endif
}

MemoriaExec::~MemoriaExec() {
    if (!base_rx_) return;
#if defined(__SWITCH__)
    jitClose((Jit*)jit_);
    delete (Jit*)jit_;
#elif defined(_WIN32)
    VirtualFree(base_rx_, 0, MEM_RELEASE);
#else
    munmap(base_rx_, tamanho_);
#endif
}

void* MemoriaExec::colocar(const std::vector<uint8_t>& codigo) {
    const size_t n = (codigo.size() + 15) & ~size_t(15);
    if (!base_rx_ || usado_ + n > tamanho_) return nullptr;
    uint8_t* rx = base_rx_ + usado_;
#if defined(__SWITCH__)
    jitTransitionToWritable((Jit*)jit_);
    std::memcpy(base_rw_ + usado_, codigo.data(), codigo.size());
    jitTransitionToExecutable((Jit*)jit_);
#else
    std::memcpy(base_rw_ + usado_, codigo.data(), codigo.size());
#if defined(_WIN32)
    FlushInstructionCache(GetCurrentProcess(), rx, codigo.size());
#else
    __builtin___clear_cache((char*)rx, (char*)rx + codigo.size());
#endif
#endif
    usado_ += n;
    return rx;
}

}  // namespace rh::tr
