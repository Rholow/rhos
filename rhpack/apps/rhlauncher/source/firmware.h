// RH Updater — Parte B: firmware da emuNAND sem refazer a emuNAND.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// switch/rh-launcher/sysnand_fw.txt (gravado pelo RH Boot, E5-9).
typedef struct {
    bool     existe;
    char     versao[16];        // "" se o RH Boot não conseguiu ler
    uint32_t num;
    char     pkg1[16];          // data do package1 da NAND original
    bool     rhboot_suporta;    // o RH Boot instalado conhece esse package1
    char     pkg1_max[16];      // último package1 que o RH Boot instalado conhece
    char     erro[200];
} SysNand;
void fw_ler_sysnand(SysNand *s);

// switch/rh-launcher/firmware.ini + pasta firmware/ (cópia feita pelo RH Boot).
typedef struct {
    bool     existe;            // .ini lido
    bool     pasta_ok;          // pasta com pelo menos um .cnmt.nca
    char     versao[16];
    uint32_t num;
    char     emunand_antes[16];
    uint64_t bytes;
    int      arquivos;
} FwCopiado;
void fw_ler_copiado(FwCopiado *f);

// Grava o pedido para o RH Boot copiar o firmware no próximo boot (E2.6-6).
bool fw_gravar_pedido(void);
// Apaga a pasta firmware/ e o firmware.ini.
bool fw_apagar_copiado(void);

// Progresso da instalação (passo em texto). Sem cancelamento: a instalação não para no meio.
typedef void (*FwProgresso)(void *ctx, const char *passo, uint64_t feito, uint64_t total);

// Instala o firmware copiado na emuNAND como o Daybreak com "Preserve settings" (ams:su do
// Atmosphère; dados, jogos e configurações ficam). Não reinicia. Devolve false com o motivo.
bool fw_instalar(const FwCopiado *f, FwProgresso cb, void *ctx, char *erro, size_t tam_erro);
