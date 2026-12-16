// RH Transfer — log em sdmc:/switch/rh-transfer/log.txt
#pragma once
#include <switch.h>

void registro_iniciar(void);
void registro(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void registro_erro(const char *onde, Result rc);
void registro_fechar(void);
