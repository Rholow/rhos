// RH Transfer — rede: sockets, nifm e IP do console.
#pragma once
#include <stdbool.h>
#include <stddef.h>

bool rede_iniciar(void);          // socket + nifm; falso se algum falhar (registra no log)
void rede_fechar(void);
// Escreve o IP em texto (ex.: "192.168.0.10") e devolve verdadeiro; falso se não houver IP.
bool rede_ip(char *saida, size_t tam);
