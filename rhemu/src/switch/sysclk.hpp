// RH-Emu — overclock pelo Horizon OC ou pelo sys-clk (D-106, D-117): o lado da libnx. As contas ficam em src/app/clocks.
#pragma once
#include <switch.h>

#include "../app/clocks.hpp"

namespace rhemu {

class ServicoClkLibnx final : public ServicoClk {
public:
    bool existe(const char* nome) override;
    bool abrir(const char* nome) override;
    void fechar() override;
    bool pedir(uint32_t comando, const void* entra, size_t te, void* sai, size_t ts) override;
    bool pedir_buffer(uint32_t comando, void* sai, size_t ts) override;

private:
    Service srv_ = {};
};

}  // namespace rhemu
