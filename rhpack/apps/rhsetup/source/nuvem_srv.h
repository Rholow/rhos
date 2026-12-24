// RH Setup — servidor da tela "Nuvem do RH-Emu" (D3-17): o celular abre o endereço (ou o QR Code), digita o
// código de 4 números da tela, como no RH Transfer, e cola o ID do cliente e a chave secreta (ou o .json do
// Google). O console confere o formato (comum/nuvem_ini.c) e grava o switch/rhemu/nuvem.ini.
// Com um nuvem.ini válido já lá, o novo fica só na memória até o dono confirmar a troca no console.
// O conteúdo nunca vai para log, relatório nem tela: só os 6 últimos caracteres do ID.
// Só sockets POSIX e pthread, para ser testado também no PC (testes/nuvem-pc.sh).
#pragma once
#include <stdbool.h>
#include <stddef.h>

#define NSRV_PORTA 8478   // a mesma do RH Transfer (os dois nunca rodam juntos)

typedef void (*NsrvAleatorio)(void *saida, size_t tam);

typedef enum {
    NSRV_ESPERANDO = 0,   // nada recebido ainda (ou a troca foi recusada no console)
    NSRV_PERGUNTA,        // chegou um cliente novo e já há um válido: o console pergunta
    NSRV_GRAVADO,         // gravado (o primeiro ou trocado no console)
    NSRV_ERRO_GRAVAR,     // o cartão não deixou gravar (o antigo continua)
} NsrvFase;

typedef struct {
    NsrvFase fase;
    char final_novo[8];     // 6 últimos do ID recebido (PERGUNTA e GRAVADO)
    char final_antigo[8];   // 6 últimos do que já está no microSD ("" = nenhum válido)
    bool entrou;            // alguém já digitou o código certo
    int  evento;            // conta cada mudança (a tela avisa quando muda)
} NsrvVista;

// Sorteia o código, abre a porta (NSRV_PORTA ou as 4 seguintes) e inicia a thread.
// `ini` = caminho completo do nuvem.ini ("sdmc:/switch/rhemu/nuvem.ini" no console).
bool nsrv_iniciar(NsrvAleatorio aleatorio, const char *ini);
void nsrv_codigo(char saida[8]);
int  nsrv_porta(void);
void nsrv_vista(NsrvVista *v);
// Resposta do console à pergunta: true grava o novo (o antigo sai), false descarta o novo.
void nsrv_responder(bool trocar);
// Para a thread, fecha a porta e apaga da memória o que estava pendente.
void nsrv_parar(void);
