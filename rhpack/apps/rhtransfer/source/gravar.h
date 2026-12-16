// RH Transfer — gravação no microSD (notas 4.6).
// No console usa o sistema de arquivos do Horizon direto (arquivo grande com FsCreateOption_BigFile);
// no teste do PC (RHT_TESTE_PC) usa arquivos comuns dentro da pasta $RHT_SD.
// Caminhos sempre a partir da raiz do SD: "/switch/app.nro".
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GRAVAR_PARCIAL ".rht-parcial"   // sufixo do arquivo enquanto chega

typedef struct Gravacao Gravacao;

// 1 = arquivo, 2 = pasta, 0 = não existe, -1 = erro.
int  gravar_tipo(const char *caminho);
// Cria a pasta (e as de cima) se não existir.
bool gravar_criar_pasta(const char *pasta);
// Espaço livre no SD, em bytes.
bool gravar_livre(uint64_t *livre);

// Cria o arquivo já com o tamanho final e abre para escrita. NULL se falhou.
Gravacao *gravar_abrir(const char *caminho, uint64_t tamanho);
// Escreve no deslocamento `pos`.
bool gravar_escrever(Gravacao *g, uint64_t pos, const void *dados, size_t n);
// Fecha. Com `confirmar`, garante que tudo foi para o SD (flush) antes.
bool gravar_fechar(Gravacao *g, bool confirmar);

bool gravar_apagar(const char *caminho);
bool gravar_renomear(const char *de, const char *para);

// Apaga os *.rht-parcial que sobraram na pasta (app fechado no meio de um envio). Devolve quantos.
int  gravar_limpar_parciais(const char *pasta);

// Último erro, para o log ("rc 0x...", "errno N").
const char *gravar_erro(void);
