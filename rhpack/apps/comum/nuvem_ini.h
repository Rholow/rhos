// RH Pack — o nuvem.ini do RH-Emu (sdmc:/switch/rhemu/nuvem.ini, D-115 do RH-Emu), lido e gravado pelo
// RH Transfer (destino "Nuvem do RH-Emu") e pelo RH Setup (tela "Nuvem do RH-Emu", colar pelo celular).
// Os mesmos formatos que o RH-Emu lê (rhemu/src/nuvem/arquivos.cpp): linhas identificador= e segredo=
// (ou client_id= e client_secret=) ou o .json que o Google oferece para baixar.
//
// Regra: o ID e a chave nunca vão para log, relatório nem tela; só os 6 últimos caracteres do ID
// (nuvem_final6). Só C padrão, para ser testado também no PC.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#define NUVEM_FIM_ID   ".apps.googleusercontent.com"
#define NUVEM_INICIO   "GOCSPX-"
#define NUVEM_ID_MAX   160
#define NUVEM_SEG_MAX  120
#define NUVEM_TEXTO_MAX (16 * 1024)   // maior texto aceito (o .json do Google tem ~400 bytes)
#define NUVEM_CAMINHO_REL "switch/rhemu/nuvem.ini"

typedef struct {
    char id[NUVEM_ID_MAX + 1];
    char segredo[NUVEM_SEG_MAX + 1];
} NuvemCliente;

typedef enum {
    NUVEM_NAO_EXISTE = 0,   // não há nuvem.ini
    NUVEM_INCOMPLETO,       // existe, mas vazio (o modelo do RH-Emu) ou com erro
    NUVEM_VALIDO,           // as duas linhas, no formato certo
} NuvemEstado;

// Lê o texto (ini ou .json do Google) e confere o formato. true = válido; senão `motivo`
// diz o que falta (sem nada do conteúdo). `c` fica zerado se não for válido.
bool nuvem_ler(const char *texto, size_t n, NuvemCliente *c, char *motivo, size_t tam);
// Confere só os dois valores (já sem espaços nas bordas).
bool nuvem_conferir(const char *id, const char *segredo, char *motivo, size_t tam);
// Os 6 últimos caracteres do ID antes de ".apps.googleusercontent.com" ("" se não der).
void nuvem_final6(const NuvemCliente *c, char saida[8]);
// O texto que vai no arquivo (comentário + as duas linhas). Devolve o tamanho, 0 se não coube.
size_t nuvem_texto(const NuvemCliente *c, char *saida, size_t tam);
// Estado do arquivo no caminho (stdio). Com `c`, devolve o cliente lido (só se válido).
NuvemEstado nuvem_estado(const char *caminho, NuvemCliente *c);
// Grava com segurança: escreve <caminho>.novo, confere relendo e só então troca o antigo.
// false = nada mudou no arquivo antigo.
bool nuvem_gravar(const char *caminho, const NuvemCliente *c);
// Apaga o cliente da memória (antes de sair da função que o usou).
void nuvem_limpar(NuvemCliente *c);
