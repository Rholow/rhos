// RH Setup — as telas do assistente (estado, escolhas e o que mostrar). Sem SDL nem pad:
// main.c lê os botões e desenha; testes/ chama as mesmas funções no PC.
#pragma once
#include <stdbool.h>

#include "tela.h"

typedef struct {
    bool a, b, x, mais, cima, baixo, esq, dir;
} Teclas;

typedef enum {
    AS_CONTINUA = 0,   // segue na tela
    AS_SAIR,           // fecha o RH Setup (o hbloader volta para o RH Launcher)
    AS_ABRIR,          // fecha o RH Setup e o hbloader abre outro .nro (NXThemes)
} AsResultado;

void assist_iniciar(void);
void assist_iniciar_nuvem(void);       // --nuvem (RH Launcher → Ajustes): só a tela da nuvem, sem mexer no estado
void assist_fim(void);                // ao sair sem travar (apaga switch/rhsetup/abrindo)
AsResultado assist_entrada(const Teclas *k);
// Monta a vista da tela atual. `aviso` é o texto do rodapé (NULL = nenhum).
void assist_vista(Vista *v);
int assist_tela(void);                 // 1..5 (4 = Nuvem do RH-Emu, 5 = Fim)
void assist_ir(int tela);              // para os testes: vai direto para uma tela
