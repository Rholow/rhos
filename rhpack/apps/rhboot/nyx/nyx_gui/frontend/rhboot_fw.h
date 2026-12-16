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

#define RH_FW_PASTA   "rhpack/firmware-emunand"      // D5: o RH Launcher instala daqui
#define RH_FW_TMP     "rhpack/firmware-emunand.tmp"  // durante a cópia
#define RH_FW_INFO    "rhpack/firmware-emunand.ini"  // versão copiada (fora da pasta dos NCAs)
#define RH_FW_PEDIDO  "rhpack/pedido-firmware.ini"   // modo automático (RH Updater)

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

// Pedido do modo automático (SD montado). 1 = existe e é válido, 0 = não existe,
// -1 = existe mas não é um pedido de cópia (o motivo vai em erro).
int rh_fw_ler_pedido(char *erro);

#endif
