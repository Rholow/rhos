// RH-Emu — o deko3d sem fechar o app (D-371). A libdeko3d de release termina o processo em qualquer erro (falta de memória,
// fila que a placa recusou, falha de memória da GPU): o cbDebug só existe na libdeko3dd, e o fim não passa pelo tratador de
// exceção, por isso o log parava sem dizer nada. O ligador troca o RaiseError dela pelo nosso (--wrap, no CMake do alvo
// switch), que volta para o com_guarda desta thread; quem chama larga a placa e segue pelo processador.
#pragma once
#ifdef __SWITCH__
#include <csetjmp>
#include <string>

namespace rhemu::g3d {
struct GuardaPlaca { std::jmp_buf volta; GuardaPlaca* antes; };
extern thread_local GuardaPlaca* guarda_placa;
void anotar_erro_placa(const char* onde);   // no log, já no cartão, com o que a placa contou
std::string erro_da_placa();                // o último, para a tela

// Roda f() e devolve true; se o deko3d deu erro no meio, anota e devolve false. Dentro de f() não pode haver objeto com
// destruidor (o longjmp não passa por eles): só chamadas do deko3d.
template <class F>
bool com_guarda(const char* onde, F&& f) {
    GuardaPlaca g;
    g.antes = guarda_placa;
    if (setjmp(g.volta)) return guarda_placa = g.antes, anotar_erro_placa(onde), false;
    guarda_placa = &g;
    f();
    guarda_placa = g.antes;
    return true;
}
}  // namespace rhemu::g3d
#endif
