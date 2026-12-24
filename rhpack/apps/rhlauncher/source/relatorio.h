// RH Launcher — "Relatório do teste" (Prompt 2 da v0.3, D3-15): um arquivo de texto em
// sdmc:/rhpack/relatorio/relatorio-<data>.txt com o que o teste no console precisa, para baixar pelo
// RH Transfer ("Pegar do console"). Nada de número de série, chave, conta, rede Wi-Fi nem conteúdo do
// nuvem.ini (só "sim" ou "não"); dos logs, só o fim, como o RH-Emu e o RH Boot escreveram.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#include "apps.h"

#define RHL_RELATORIO_PASTA "/rhpack/relatorio"
#define RHL_RELATORIO_LINHAS 40     // linhas do fim de cada log

// Gera o relatório. `rel` recebe o caminho a partir da raiz ("rhpack/relatorio/relatorio-....txt").
bool relatorio_gerar(const Biblioteca *b, time_t agora, char *rel, size_t tam, char *erro, size_t tam_erro);
// Linha que nunca vai para o relatório (o mesmo filtro vale para os logs copiados). Exposta para o teste.
bool relatorio_linha_proibida(const char *linha);
// Quantas conquistas do RH-Emu estão em switch/rhemu/conquistas/fila.json (linhas que começam com
// {"usuario"); 0 se o arquivo não existe. Só conta: nunca copia a linha. Exposta para o teste.
int relatorio_conquistas_na_fila(const char *caminho);
