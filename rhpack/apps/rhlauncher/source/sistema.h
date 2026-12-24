// RH Updater — serviços do console (no PC, valores de teste por variáveis de ambiente).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void sistema_iniciar(void);
void sistema_fechar(void);

// Bateria em % (-1 = não sei); carregando = carregador ligado.
int sistema_bateria(bool *carregando);
// Internet: true = conectado. motivo recebe o texto quando não está.
bool sistema_internet(char *motivo, size_t tam);
// Bytes livres no microSD (0 = não sei).
uint64_t sistema_livre(void);
// Firmware em uso (na emuNAND, o da emuNAND): "20.1.0" e no formato do RH Boot.
bool sistema_firmware(char *txt, size_t tam, uint32_t *num);
// Versão do Atmosphère em uso ("1.12.3", item 65000 do exosphère). false = não sei.
bool sistema_atmosphere(char *txt, size_t tam);
// 1 = rodando na emuNAND, 0 = NAND original, -1 = não sei.
int sistema_emunand(void);

// Confere que o payload.bin é o RH Boot (marca RHBT), passa o payload para o Atmosphère
// (bpc:ams SetRebootPayload; no OLED/Lite o Atmosphère ignora e o modchip carrega o
// payload.bin) e reinicia. Só volta se der erro (motivo em erro).
bool sistema_reiniciar_rhboot(char *erro, size_t tam);
