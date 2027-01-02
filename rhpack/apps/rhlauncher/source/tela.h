// RH Launcher — tela (SDL2 + fonte do sistema, como o RH Transfer; reserva em texto).
#pragma once
#include <stdbool.h>

#include "apps.h"
#include "updater.h"

#define TELA_LINHAS 6   // apps visíveis de uma vez na lista
#define TELA_AJUSTES 3  // itens da aba Ajustes

typedef struct {
    const Biblioteca *b;
    Aba         aba;
    const int  *ind;          // apps da aba (índices em b->apps)
    int         n;
    int         sel;          // posição selecionada na aba
    int         topo;         // primeira posição visível
    bool        modo_applet;  // aberto pelo Álbum (memória limitada)
    const char *aviso;        // mensagem curta no rodapé (NULL = nenhuma)
    bool        aviso_erro;
    bool        dialogo;      // caixa "App pesado" aberta
    int         dialogo_sel;  // 0 = "Abrir mesmo assim", 1 = "Voltar"
    int         dialogo_app;  // índice em b->apps
    const UpdVista *upd;      // aba RH Updater (NULL nas outras)
    int         ajuste_sel;   // aba Ajustes: 0 = Relatório do teste, 1 = Nuvem do RH-Emu, 2 = Conquistas do RH-Emu
    const char *relatorio;    // último relatório gravado nesta abertura ("" = nenhum)
} TelaInfo;

bool tela_iniciar(void);
bool tela_grafica(void);     // false = reserva em texto
void tela_desenhar(const TelaInfo *t);
bool tela_pediu_sair(void);
void tela_fechar(void);

#ifdef RHL_TESTE_PC
bool tela_salvar(const char *arquivo);
#endif
