// RH Updater — zips das releases (minizip dos portlibs do devkitPro).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Chamado para cada entrada do zip. Devolve false para parar com erro.
typedef bool (*ZipCada)(void *ctx, const char *nome, uint64_t tam, bool pasta);
// Percorre o índice do zip (sem extrair). Devolve false se o zip estiver ruim ou cb parar.
bool zipx_listar(const char *zip, ZipCada cb, void *ctx, char *erro, size_t tam_erro);

// Destino de cada entrada (caminho completo). Devolve false para pular a entrada.
typedef bool (*ZipDestino)(void *ctx, const char *nome, char *destino, size_t tam);
typedef void (*ZipProgresso)(void *ctx, uint64_t feito, uint64_t total);
// Extrai as entradas escolhidas, conferindo o CRC de cada uma.
bool zipx_extrair(const char *zip, ZipDestino destino, ZipProgresso prog, void *ctx, uint64_t total,
                  char *erro, size_t tam_erro);
