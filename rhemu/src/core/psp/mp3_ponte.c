// RH-Emu — PSP: o minimp3 (CC0) é só um cabeçalho; aqui ele vira código. Compilado sem avisos, como todo código de terceiros.
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#ifdef __SWITCH__
// O edge264 pergunta quantos núcleos há só quando pedem várias threads, e o RH-Emu usa uma; o newlib não tem sysconf.
long rhemu_sysconf(int qual) { (void)qual; return 1; }
#endif
#include "minimp3.h"
