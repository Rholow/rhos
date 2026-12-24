// RH-Emu — PSP: sceUtility (dados salvos, mensagens, teclado), módulos opcionais (S5).
#pragma once
#include <string>
#include <vector>

#include "psp.hpp"

namespace rhemu::psp {

enum TipoDialogo : uint8_t { DlgNada, DlgDados, DlgMensagem, DlgTeclado, DlgRede, DlgOutro };
struct Utilidade {
    uint8_t tipo = DlgNada, estado = 0, abortou = 0, precisa_botao = 0, sim_nao = 0, resposta = 0;
    uint32_t param = 0, quadros = 0, ant = 0;
    uint64_t t_estado = 0;
    std::string texto;          // o que mostrar por cima da tela enquanto o diálogo está aberto
    std::vector<uint32_t> modulos;
    int32_t sis[16] = {};
    std::string apelido = "RHEmu";
    Utilidade() { reiniciar(); }
    void reiniciar();
    void arq(Arq& a);
    bool aberto() const { return estado == 2 && !texto.empty(); }
};

}  // namespace rhemu::psp
