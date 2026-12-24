// RH Transfer — gravação no microSD (notas 4.6; etapa 3.6: FAT32 e arquivos acima de 4 GB).
// No console usa o sistema de arquivos do Horizon direto; no teste do PC (RHT_TESTE_PC) usa
// arquivos comuns dentro da pasta $RHT_SD.
//
// Arquivo dividido (para .nsp/.xci acima de 4 GB num microSD em FAT32): uma pasta com o nome do
// arquivo, partes "00", "01", ... de no máximo 0xFFFF0000 bytes e o atributo de concatenação
// (fsdevSetConcatenationFileAttribute). O Horizon, o Atmosphère e o DBI leem como um arquivo só.
// Caminhos sempre a partir da raiz do SD: "/switch/app.nro".
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GRAVAR_PARCIAL ".rht-parcial"   // sufixo do arquivo enquanto chega

typedef struct Gravacao Gravacao;

typedef enum {
    GRAVAR_FS_DESCONHECIDO = 0,
    GRAVAR_FS_FAT32,
    GRAVAR_FS_EXFAT,
} GravarFs;

#define GRAVAR_LIMITE_FAT32 0xFFFFFFFFULL   // maior arquivo que o FAT32 aceita (4 GiB − 1 byte)
#define GRAVAR_PARTE        0xFFFF0000ULL   // tamanho máximo de cada parte do arquivo dividido

// Descobre se o microSD é FAT32 ou exFAT: cria um arquivo de teste vazio e pede 4 GiB para ele
// (o FAT32 recusa, o exFAT aceita), depois apaga. Sem espaço para o teste → desconhecido.
// `detalhe` explica o resultado, para o log.
GravarFs gravar_descobrir_fs(char *detalhe, size_t tam);
// Limites em uso (no teste do PC podem ser trocados por RHT_LIMITE e RHT_PARTE).
uint64_t gravar_limite_fat32(void);
uint64_t gravar_tamanho_parte(void);
// Quantas partes um arquivo dividido de `tamanho` bytes terá.
unsigned gravar_n_partes(uint64_t tamanho);

// 1 = arquivo, 2 = pasta, 0 = não existe, -1 = erro.
int  gravar_tipo(const char *caminho);
// Cria a pasta (e as de cima) se não existir.
bool gravar_criar_pasta(const char *pasta);
// Espaço livre no SD, em bytes.
bool gravar_livre(uint64_t *livre);

// Cria o arquivo já com o tamanho final e abre para escrita. NULL se falhou.
// Com `dividir`, cria a pasta e grava em partes (cada parte é criada quando a escrita chega nela).
Gravacao *gravar_abrir(const char *caminho, uint64_t tamanho, bool dividir);
// Escreve no deslocamento `pos`.
bool gravar_escrever(Gravacao *g, uint64_t pos, const void *dados, size_t n);
// Fecha. Com `confirmar`, garante que tudo foi para o SD (flush) antes e, no arquivo dividido,
// confere as partes e marca a pasta com o atributo de concatenação.
bool gravar_fechar(Gravacao *g, bool confirmar);

// Apaga um arquivo (também um arquivo dividido já marcado, que o Horizon vê como arquivo).
bool gravar_apagar(const char *caminho);
// Apaga um *.rht-parcial: arquivo, ou pasta de partes ainda sem o atributo (com o que tem dentro).
// Recusa qualquer caminho que não termine em GRAVAR_PARCIAL.
bool gravar_apagar_parcial(const char *caminho);
// Renomeia arquivo (ou arquivo dividido).
bool gravar_renomear(const char *de, const char *para);

// Apaga os *.rht-parcial (arquivos e pastas de partes) que sobraram na pasta (app fechado no meio de um envio). Devolve quantos.
int  gravar_limpar_parciais(const char *pasta);

// Caminho para fopen/opendir (stdio): "sdmc:/switch/..." no console, "$RHT_SD/switch/..." no PC.
void gravar_stdio(const char *caminho, char *saida, size_t tam);

// Último erro, para o log ("rc 0x...", "errno N").
const char *gravar_erro(void);
