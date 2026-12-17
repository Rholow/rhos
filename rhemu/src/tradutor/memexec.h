// RH-Emu — memória executável para o código traduzido (decisão D-9).
//   Linux/macOS: mmap; Windows: VirtualAlloc; Switch: jitCreate da libnx (mapa duplo RW/RX).
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace rh::tr {

class MemoriaExec {
public:
    explicit MemoriaExec(size_t tamanho = 32u << 20);
    ~MemoriaExec();
    MemoriaExec(const MemoriaExec&) = delete;
    MemoriaExec& operator=(const MemoriaExec&) = delete;

    bool ok() const { return base_rx_ != nullptr; }
    // Copia o código e devolve o endereço executável, ou nullptr se acabou o espaço.
    void* colocar(const std::vector<uint8_t>& codigo);
    void limpar() { usado_ = 0; }   // descarta tudo (o chamador esquece os blocos antes)
    size_t usado() const { return usado_; }
    size_t tamanho() const { return tamanho_; }

private:
    uint8_t* base_rx_ = nullptr;  // onde executa
    uint8_t* base_rw_ = nullptr;  // onde escreve (igual ao rx fora do Switch)
    size_t tamanho_ = 0, usado_ = 0;
    void* jit_ = nullptr;         // Jit* da libnx
};

}  // namespace rh::tr
