/*
 * RH Boot - Avançado > Atualizar firmware da emuNAND (etapa 2.6).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 */

#ifndef _RHBOOT_FW_H_
#define _RHBOOT_FW_H_

#include <utils/types.h>

// Etapa 5 (RH Updater): tudo na pasta do RH Launcher (antes em rhpack/, D5 -> E5-8).
#define RH_FW_DIR      "switch/rh-launcher"
#define RH_FW_PASTA    "switch/rh-launcher/firmware"            // o RH Launcher instala daqui
#define RH_FW_TMP      "switch/rh-launcher/firmware.tmp"        // durante a cópia
#define RH_FW_INFO     "switch/rh-launcher/firmware.ini"        // versão copiada (fora da pasta dos NCAs)
#define RH_FW_PEDIDO   "switch/rh-launcher/pedido-firmware.ini" // modo automático (RH Updater)
#define RH_FW_SYSNAND  "switch/rh-launcher/sysnand_fw.txt"      // versão da NAND original (E5-9)
#define RH_FW_SINAL    "switch/rh-launcher/ler-sysnand.flag"    // gravado pelo bootloader ao ligar a NAND original

// Último package1 que o RH Boot conhece (última linha da tabela de pkg1.c do Nyx e do
// bootloader). O build.py confere este valor contra as duas tabelas.
#define RH_FW_PKG1_MAX "20260930"

typedef struct _rh_fw_info_t
{
	u32 versao_nand;   // versão do título 0100000000000809 (maior<<26 | menor<<20 | patch<<16)
	u32 versao_emu;
	u32 arquivos;      // NCAs copiados
	u32 metas;         // deles, .cnmt.nca
	u64 bytes;
	char pkg1[16];     // data do package1 da NAND original
} rh_fw_info_t;

// Progresso: etapa 0 = copiando, 1 = conferindo. Devolve true para cancelar.
typedef bool (*rh_fw_progresso_t)(int etapa, u64 feito, u64 total);

// Texto "20.1.0" da versão.
void rh_fw_versao_txt(char *out, u32 versao);

// Faz tudo (SD montado): chaves na RAM, versões, cópia, conferência e limpeza das chaves.
// 0 = copiado; senão erro tem a mensagem para a tela e nada fica em RH_FW_PASTA.
int rh_fw_copiar(rh_fw_info_t *info, rh_fw_progresso_t progresso, char *erro);

// Só lê a versão da NAND original (package1, chaves na RAM, SYSTEM só leitura) e grava
// RH_FW_SYSNAND; apaga RH_FW_SINAL. SD montado. Firmware desconhecido também é gravado
// (rhboot_suporta=0). 0 = .txt gravado; 1 = nem o .txt foi gravado (motivo em erro).
int rh_fw_ler_nand(rh_fw_info_t *info, char *erro);

// Pedido do modo automático (SD montado). 1 = existe e é válido, 0 = não existe,
// -1 = existe mas não é um pedido de cópia (o motivo vai em erro).
int rh_fw_ler_pedido(char *erro);

#endif
