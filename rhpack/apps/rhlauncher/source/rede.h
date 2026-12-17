// RH Updater — HTTPS com a libcurl (no console, pelo serviço SSL do próprio Switch).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool rede_iniciar(void);
void rede_fechar(void);

// GET para a memória (máx. 8 MB). Devolve o corpo (free, com '\0' no fim) ou NULL.
// http recebe o código HTTP (0 sem resposta). erro recebe a mensagem.
char *rede_get(const char *url, bool api, size_t *tam, long *http, char *erro, size_t tam_erro);

// Progresso do download. Devolve true para cancelar.
typedef bool (*RedeProgresso)(void *ctx, uint64_t feito, uint64_t total);

// Baixa para arquivo (grava em <arquivo>.parcial e renomeia no fim).
bool rede_baixar(const char *url, const char *arquivo, RedeProgresso cb, void *ctx, char *erro, size_t tam_erro);
