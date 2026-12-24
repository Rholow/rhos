// RH Transfer — constantes gerais.
#pragma once

#ifndef APP_VERSION
#define APP_VERSION "0.2.0"
#endif

#define RHT_NOME        "RH Transfer"
#define RHT_PORTA       8478                              // notas 4.4
#define RHT_PORTAS_RESERVA 3                              // se 8478 estiver ocupada: 8479–8481
#define RHT_PASTA       "sdmc:/switch/rh-transfer"        // pasta do app no SD
#define RHT_LOG         RHT_PASTA "/log.txt"
#define RHT_LOG_ANTIGO  RHT_PASTA "/log.1.txt"
#define RHT_LOG_MAX     (64 * 1024)                       // passa disso → vira log.1.txt
