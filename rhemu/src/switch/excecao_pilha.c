// RH-Emu (D-182): pilha do tratador de exceção do Switch (src/switch/main.cpp, __libnx_exception_handler).
// A da libnx tem 1 KB, pouco para escrever no log. Fica num arquivo C sem LTO: com LTO, o ligador reclama que o
// tamanho do símbolo fraco da libnx (1 KB) mudou, embora o resultado esteja certo.
#include <stdint.h>

_Alignas(16) uint8_t __nx_exception_stack[0x10000];
uint64_t __nx_exception_stack_size = sizeof(__nx_exception_stack);
