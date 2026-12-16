// RH Transfer — tela. Só este módulo desenha; o resto do app só preenche TelaInfo (notas 4.2 e 4.7).
#pragma once
#include <stdbool.h>

#include "estado.h"

typedef struct {
    bool          servidor_ok;   // o servidor abriu a porta
    bool          tem_ip;        // há Wi-Fi com IP
    const char   *ip;            // "192.168.0.23"
    int           porta;         // 8478
    const char   *codigo;        // "4817"
    const Estado *est;           // cópia do estado compartilhado (arquivo chegando, resultados)
    double        agora;         // estado_relogio(), para o tempo dos avisos
    bool          aviso_sair;    // o primeiro + foi apertado durante um envio
    const char   *microsd;       // "FAT32", "exFAT", "não identificado" ou "" (conferindo); NULL = não mostra
} TelaInfo;

#define TELA_AVISO_SEGUNDOS 6.0  // quanto tempo o aviso "Concluído" (ou de falha) fica na tela

bool tela_iniciar(void);   // falso só se nem a tela reserva (console de texto) abrir
void tela_desenhar(const TelaInfo *t);
// Verdadeiro se o sistema pediu para fechar (SDL_QUIT).
bool tela_pediu_sair(void);
void tela_fechar(void);

#ifdef RHT_TESTE_PC
// Só no teste do PC: grava o último quadro desenhado num .bmp.
bool tela_salvar(const char *arquivo);
#endif
