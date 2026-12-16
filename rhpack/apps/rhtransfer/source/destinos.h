// RH Transfer — os três destinos e a conferência do nome do arquivo (notas 4.6).
// Só C padrão, para ser testado também no PC.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#define DESTINO_NOME_MAX 200   // bytes em UTF-8, sem contar o '\0'

typedef struct {
    const char *chave;    // "jogos", "homebrew", "temas" (o que a página manda)
    const char *rotulo;   // "Jogos para instalar"
    const char *pasta;    // "/rhpack/instalar/" (com a barra no fim)
    const char *aceita;   // ".nsp .nsz .xci .xcz" (para a mensagem de erro)
} Destino;

// Destino pela chave, ou NULL.
const Destino *destino_por_chave(const char *chave);
// Destino número i (0..2), ou NULL; para varrer todos.
const Destino *destino_numero(int i);

// Decodifica %XX de um valor da URL. Falso se o resultado não cabe ou tem %XX inválido.
bool destino_decodificar(const char *ent, char *sai, size_t tam);

// Confere o nome (sem pasta, sem caracteres proibidos, UTF-8 válido, até 200 bytes) e a
// extensão do destino. Se recusar, escreve o motivo em português em `motivo`.
// Devolve 0 se aceito, 400 se o nome é inválido, 415 se a extensão não é aceita.
int destino_conferir_nome(const Destino *d, const char *nome, char *motivo, size_t tam);
