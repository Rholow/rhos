// RH Transfer — "Pegar do console" (Prompt 2 da v0.3, D3-14): a página baixa só arquivos de uma lista fixa
// (logs do RH-Emu e do RH Boot, relatórios de erro do Atmosphère e o Relatório do teste do RH Launcher), sem
// navegar no microSD. Nunca o switch/rhemu/nuvem.ini nem os arquivos de conta. Só C padrão (stdio e dirent).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PEGAR_MAX_ARQUIVO (8u * 1024 * 1024)   // maior arquivo que a página baixa
#define PEGAR_MAX_POR_PASTA 60

// O caminho (a partir da raiz do microSD, sem a "/" do começo) pode ser baixado? Confere a lista fixa,
// o tamanho e a lista de nunca (nuvem.ini, contas).
bool pegar_permitido(const char *rel);
// Nunca baixa (vale para qualquer outro caminho também): nuvem.ini, nuvem/, conquistas/, conta.txt...
bool pegar_proibido(const char *rel);
// Nome do arquivo no download: "rhemu-log.txt", "rhboot-emunand.txt", "relatorio-...txt".
void pegar_nome_download(const char *rel, char *saida, size_t tam);
// A lista em JSON: {"ok":true,"arquivos":[{"grupo":"RH-Emu","a":"switch/rhemu/log.txt","nome":"log.txt",
// "bytes":123},...]}. Devolve o tamanho escrito (0 = não coube).
size_t pegar_listar(char *json, size_t tam);
