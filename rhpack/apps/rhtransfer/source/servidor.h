// RH Transfer — servidor HTTP numa thread própria (notas 4.3 e 4.5).
// Só usa sockets POSIX e pthread, para poder ser testado também no PC.
#pragma once
#include <stdbool.h>
#include <stddef.h>

// Fonte de bytes aleatórios (no console: randomGet). Usada para o código e a sessão.
typedef void (*ServidorAleatorio)(void *saida, size_t tam);

// Sorteia o código de 4 dígitos, abre a porta (a padrão ou uma de reserva) e
// inicia a thread. Falso se não conseguiu.
bool servidor_iniciar(ServidorAleatorio aleatorio);
// Código atual ("0000"–"9999"); muda sozinho depois de 5 erros seguidos.
void servidor_codigo(char saida[8]);
// Porta em uso (0 se o servidor não está rodando).
int servidor_porta(void);
// Sistema de arquivos do microSD para a tela: "FAT32", "exFAT", "não identificado",
// ou "" enquanto confere (logo ao abrir).
const char *servidor_microsd(void);
// Para a thread, fecha todas as conexões e libera a porta.
void servidor_parar(void);
