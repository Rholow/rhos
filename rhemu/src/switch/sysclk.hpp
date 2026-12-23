// RH-Emu — overclock opcional pelo sys-clk do dono (S6, D-106). Só pede; quem muda os clocks e guarda os limites é ele.
#pragma once
#include <cstdint>
#include <map>
#include <string>

namespace rhemu {

class SysClk {
public:
    ~SysClk() { fechar(); }
    // Pede os clocks em MHz ("cpu", "gpu", "mem"); vazio = devolve. O texto vai para o log.
    std::string pedir(const std::map<std::string, uint32_t>& mhz);
    void fechar();

private:
    bool abrir(std::string& porque);
    bool aberto_ = false, nosso_[3] = {};
};

}  // namespace rhemu
