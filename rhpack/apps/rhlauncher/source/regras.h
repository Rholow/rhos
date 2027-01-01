// RH Updater — o que o app nunca grava no microSD e o que só o RH pode gravar.
#pragma once
#include <stdbool.h>
#include <stddef.h>

// Comparação com curinga (* e ?), sem diferenciar maiúsculas. "*" também passa por "/",
// como o fnmatch do Python usado no build.py.
bool regras_casa(const char *padrao, const char *texto);

// Lista "nunca" (a mesma do rhpack/build.py): chaves, firmware, BIOS, jogos, Lockpick_RCM,
// temas .szs, sigpatches. rel = caminho relativo à raiz do microSD ("atmosphere/..."), ou só
// um nome de arquivo. Devolve a categoria ou NULL se pode.
const char *regras_proibido(const char *rel);

// Nome de repositório, padrão de arquivo ou destino do updater.ini que aponta para algo que o
// RH Updater nunca baixa (chaves, firmware, sigpatches, jogos). Devolve o motivo ou NULL.
const char *regras_item_proibido(const char *texto);

// Arquivos do RH Boot e do RH Launcher: só um componente do RH (rh=1) grava.
bool regras_protegido_rh(const char *rel);
// Arquivos do dono que o RH Updater nunca apaga, troca nem cria (D3-16): o switch/rhemu/nuvem.ini (o cliente do
// Google), as contas do RH-Emu (switch/rhemu/nuvem/, switch/rhemu/conquistas/) e as capas dos jogos
// (switch/rhemu/capas/, Prompt V), as trapaças e os patches de fã (switch/rhemu/cheats/ e patches/, Prompt 4).
// Vale até para as partes do RH.
bool regras_do_dono(const char *rel);

// payload.bin, bootloader/update.bin e atmosphere/reboot_payload.bin: precisam da marca RHBT.
bool regras_precisa_rhbt(const char *rel);

// Payload do RH Boot: "RHBT" no offset 0x118 (D1).
bool regras_tem_rhbt(const void *dados, size_t tam);

// Caminho relativo seguro: sem "..", sem "\", sem ":", sem começar com "/".
bool regras_caminho_seguro(const char *rel);
