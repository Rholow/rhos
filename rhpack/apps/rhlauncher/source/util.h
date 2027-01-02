// RH Updater — utilidades de arquivo, texto, versões e SHA-256 (iguais no console e no PC).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Caminho completo no microSD: rhl_sd() + rel ("/switch/..." ou "switch/...").
void util_sd(char *out, size_t tam, const char *rel);

// Ajustes → Nuvem do RH-Emu (D43-5): o caminho do rhemu.nro e o argv com --nuvem. false = o RH-Emu não está no cartão.
bool util_nuvem_rhemu(char *nro, size_t tam_nro, char *argv, size_t tam_argv);
// Ajustes → Conquistas do RH-Emu (D44-2): o mesmo, com --conquistas.
bool util_conquistas_rhemu(char *nro, size_t tam_nro, char *argv, size_t tam_argv);

// Cria as pastas do caminho de um arquivo (não a última parte).
bool util_criar_pastas_de(const char *arquivo);
bool util_criar_pasta(const char *pasta);       // e as de cima
bool util_existe(const char *caminho);
long long util_tamanho(const char *caminho);    // -1 se não existe
bool util_apagar_tudo(const char *caminho);     // arquivo ou pasta inteira
// Lê o arquivo inteiro (com '\0' no fim). free(). NULL se falhar ou passar de max.
char *util_ler(const char *caminho, size_t *tam, size_t max);
bool util_gravar(const char *caminho, const void *dados, size_t tam);   // via .tmp + rename

// Linha "chave=valor" de um .ini simples. Devolve false para comentário/vazia/seção.
// secao recebe o nome quando a linha é "[nome]".
bool util_ini_linha(char *linha, char **chave, char **valor, char *secao, size_t tam_secao);
void util_aparar(char *s);

// Versão "v1.12.3", "1.12.3-master", "nxt-3.0.2", "2.6.0-rel"... -> números para comparar.
// Devolve <0, 0, >0. Partes não numéricas são ignoradas; empate = comparação do texto.
int util_versao_cmp(const char *a, const char *b);
// Firmware "20.1.0" -> maior<<26 | menor<<20 | patch<<16 (o formato do RH Boot). 0 se inválido.
uint32_t util_fw_num(const char *txt);
void util_fw_txt(uint32_t num, char *out, size_t tam);

// Tamanho legível: "13,1 MB".
void util_mb(uint64_t bytes, char *out, size_t tam);

typedef struct {
    uint32_t h[8];
    uint64_t n;
    uint8_t  buf[64];
    size_t   usados;
} Sha256;
void sha256_iniciar(Sha256 *s);
void sha256_somar(Sha256 *s, const void *dados, size_t tam);
void sha256_fim(Sha256 *s, uint8_t out[32]);
void sha256_hex(const uint8_t h[32], char out[65]);
