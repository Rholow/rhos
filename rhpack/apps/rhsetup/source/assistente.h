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
    AS_ABRIR,          // fecha o RH Setup e o hbloader abre outro .nro (NXThemes, ou o RH-Emu na tela da nuvem)
} AsResultado;

void assist_iniciar(void);
void assist_voltou_da_nuvem(void);     // --voltou-da-nuvem (o RH-Emu voltou, D43-2): o passo da nuvem ou o das conquistas
void assist_voltou_das_conquistas(void);   // --voltou-das-conquistas (D44-1): o passo das conquistas ou o fim
AsResultado assist_so_nuvem(void);     // --nuvem (RH Launcher antigo, D43-4): AS_ABRIR = foi direto para o RH-Emu
void assist_fim(void);                // ao sair sem travar (apaga switch/rhsetup/abrindo)
AsResultado assist_entrada(const Teclas *k);
// Monta a vista da tela atual. `aviso` é o texto do rodapé (NULL = nenhum).
void assist_vista(Vista *v);
int assist_tela(void);                 // 1..6 (4 = Nuvem do RH-Emu, 5 = Conquistas, 6 = Fim)
void assist_ir(int tela);              // para os testes: vai direto para uma tela
