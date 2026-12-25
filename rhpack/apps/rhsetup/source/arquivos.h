// RH Setup — arquivos e .ini (iguais no console e no PC, testados em testes/logica-pc.sh).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Caminho completo no microSD: rhs_sd() + rel ("/switch/...").
void arq_sd(char *out, size_t tam, const char *rel);
bool arq_existe(const char *caminho);
// Lê o arquivo inteiro (com '\0' no fim). free(). NULL se não existe ou passa de 1 MiB.
char *arq_ler(const char *caminho, size_t *tam);
// Grava por .tmp -> apaga o antigo -> renomeia (o FAT não sobrescreve no rename). Cria as pastas.
bool arq_gravar(const char *caminho, const char *dados, size_t tam);

typedef struct {
    char chave[64];
    char valor[256];
} IniPar;

// Lê os pares "chave=valor" da seção (sem diferenciar maiúsculas no nome da seção; espaços em
// volta de chave e valor são tirados). Devolve quantos; -1 se o arquivo não existe.
int ini_ler_secao(const char *caminho, const char *secao, IniPar *pares, int max);
// Valor de uma chave (sem diferenciar maiúsculas) nos pares lidos; NULL se não tem.
const char *ini_valor(const IniPar *pares, int n, const char *chave);

// Troca a seção inteira pelos pares dados (no mesmo lugar do arquivo; se não existia, no fim).
// n = 0 e comentario = NULL: apaga a seção. `comentario` (linhas já com "; ") vai logo depois
// do cabeçalho. O resto do arquivo fica como está. Cria o arquivo se não existe (menos ao apagar).
bool ini_trocar_secao(const char *caminho, const char *secao, const char *comentario,
                      const IniPar *pares, int n);

// ---------------------------------------------------------------- Horizon OC (tela 2)

typedef enum { PERFIL_PERSONALIZADO = -1, PERFIL_ORIGINAL = 0, PERFIL_SEGURO, PERFIL_DESEMPENHO, PERFIL_N } Perfil;
extern const char *const PERFIL_NOME[PERFIL_N];      // "Original", "Seguro", "Desempenho"

// Pares [values] de config/horizon-oc/rhpack/<perfil>-<modelo>.ini. Devolve quantos (-1 se falta).
int hoc_ler_perfil(Perfil p, const char *modelo, IniPar *pares, int max);
// Grava o perfil na seção A111111111111111 do config.ini (Original apaga a seção).
bool hoc_aplicar(Perfil p, const char *modelo);
// Perfil que está no config.ini agora (PERSONALIZADO se não bate com nenhum arquivo do RH).
Perfil hoc_atual(const char *modelo);

// ---------------------------------------------------------------- app fixo (tela 3)

// Grava [hbl_config]: app_id != 0 -> program_id_0=app (override_key_0=!R) e o Álbum em
// program_id_1 (override_key_1=!R); app_id = 0 -> program_id_0 = Álbum, sem program_id_1.
// override_any_app e override_any_app_key ficam como estão (se faltarem: true e R); outro slot
// (2 a 7) que já aponte para o Álbum sai, para o Álbum não ficar duplicado. Outras chaves e seções ficam.
bool override_gravar(uint64_t app_id);
// ID do app fixo agora (0 = nenhum: program_id_0 vazio, ausente ou o Álbum).
uint64_t override_atual(void);

// ---------------------------------------------------------------- estado (switch/rhsetup/estado.ini)

typedef struct {
    int      tela;           // 1..4 (onde continuar)
    bool     concluido;      // true: o RH Launcher não abre mais o RH Setup sozinho
    char     tema[256];      // nome do tema mandado ao NXThemes ("" = nenhum)
    int      perfil;         // -2 = não mexeu; senão Perfil
    uint64_t app_id;         // 0 = não mexeu ou nenhum
    bool     app_mudou;      // mexeu no app fixo nesta rodada
    char     app_nome[256];
    // "Instalar todos os temas" (D3-84): quantos foram mandados ao NXThemes, a firma de cada destino antes
    // (vazio = já contado), quantos entraram e os que não entraram.
    int      todos_n;
    char     todos_antes[256];
    int      todos_ok;
    char     todos_falhou[200];
} Estado;

// Firma de um arquivo do microSD (rel a partir da raiz): "<tamanho>.<data>.<crc32>" em hexa; "-" se não existe.
void arq_firma(const char *rel, char *sai, size_t tam);

void estado_ler(Estado *e);          // padrão se não existe: tela 1, concluido 0
bool estado_gravar(const Estado *e);
