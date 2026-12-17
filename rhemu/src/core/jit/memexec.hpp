// RH-Emu — memória executável do tradutor da S2 (D-49).
//   Switch: jitCreate da libnx. No tipo CodeMemory (firmware 4.0+) escreve no apelido RW e limpa o cache
//           só do trecho escrito; no tipo antigo usa as transições da libnx.
//   Linux/macOS: mmap RWX. Windows: VirtualAlloc RWX.
#pragma once
#include <cstddef>
#include <cstdint>

namespace rhemu::jit {

class MemoriaExec {
public:
    explicit MemoriaExec(size_t tamanho);
    ~MemoriaExec();
    MemoriaExec(const MemoriaExec&) = delete;
    MemoriaExec& operator=(const MemoriaExec&) = delete;

    bool ok() const { return rx_ != nullptr; }
    // Copia `n` bytes para a próxima área livre (alinhada em 16) e devolve o endereço executável.
    uint8_t* colocar(const void* dados, size_t n);
    // Reescreve bytes já colocados (remendo de ligação).
    void escrever(uint8_t* destino_rx, const void* dados, size_t n);
    void limpar() { usado_ = reservado_; }
    // A área do começo (trampolim) não é apagada por limpar().
    void fixar_inicio() { reservado_ = usado_; }
    size_t usado() const { return usado_; }
    size_t tamanho() const { return tamanho_; }
    const char* tipo() const { return tipo_; }

private:
    uint8_t* rx_ = nullptr;
    uint8_t* rw_ = nullptr;
    size_t tamanho_ = 0, usado_ = 0, reservado_ = 0;
    void* jit_ = nullptr;
    bool codigo_memoria_ = false;
    const char* tipo_ = "nenhuma";
};

}  // namespace rhemu::jit
