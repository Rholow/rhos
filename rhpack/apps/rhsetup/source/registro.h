// RH Setup — log curto no SD (switch/rhsetup/log.txt). Cada linha: "AAAA-MM-DD HH:MM:SS  texto".
#pragma once
#include <stdint.h>

void registro_iniciar(void);
void registro(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void registro_erro(const char *onde, uint32_t rc);
