// RH Transfer — tela. Só este módulo muda quando a tela passar de texto para gráfica (notas 4.2).
#pragma once
#include <stdbool.h>

#define TELA_MAX_LINHAS 14

bool tela_iniciar(void);   // falso só se nem a tela reserva (console) abrir
// Desenha as linhas (UTF-8); NULL ou "" deixa a linha em branco.
// Linhas que começam com "OK:" saem em verde; com "Falhou:" ou "Recusado:", em vermelho.
void tela_desenhar(const char *linhas[], int n);
// Verdadeiro se o sistema pediu para fechar (SDL_QUIT).
bool tela_pediu_sair(void);
void tela_fechar(void);
