// Motorista do RH Updater no PC (testes/updater-pc.sh): usa a mesma API da tela (updater.h),
// apertando botões de mentira. Cada argumento é um comando:
//   procurar | tudo | item:<nome> | fw | sim | nao | ok | estado | carregador=0/1 | bateria=N
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "registro.h"
#include "updater.h"

static const char *LIN[] = { "ESPERA", "PROCURANDO", "EM_DIA", "NOVA", "AVISO_FW", "TRAVADO",
                             "RECUSADO", "ERRO", "MAIS_NOVA", "INSTALADO", "PELO_ZIP" };
static const char *FW[] = { "NADA", "SEM_EMUNAND", "SEM_LEITURA", "IGUAL", "ESPERAR", "PREPARAR",
                            "COPIAR", "INSTALAR", "EMU_MAIS_NOVA", "ERRO" };
static const char *DLG[] = { "NENHUM", "PROGRESSO", "CARREGADOR", "PERGUNTA", "AVISO", "REINICIAR",
                             "FW_INSTALAR" };

static UpdVista v;

static void apertar(UpdTeclas t)
{
    if (updater_entrada(&t) == UPD_REABRIR_LAUNCHER)
        printf("reabrir-launcher\n");
}

static void esperar(void)
{
    for (int i = 0; i < 3000; i++) {   // até 60 s
        updater_vista(&v);
        if (v.dlg == DLG_REINICIAR) {
            printf("reiniciar|%s\n", v.dlg_titulo);
            apertar((UpdTeclas){ .a = true });
        }
        if (v.dlg == DLG_CARREGADOR) {
            printf("carregador|%s\n", v.dlg_titulo);
            return;
        }
        if (!v.ocupado)
            return;
        usleep(20000);
    }
    printf("ERRO: demorou demais\n");
}

static void ir(int pos)
{
    for (int i = 0; i < 64; i++) {
        updater_vista(&v);
        if (v.sel == pos)
            return;
        apertar((UpdTeclas){ .cima = v.sel > pos, .baixo = v.sel < pos });
    }
}

static void estado(void)
{
    updater_vista(&v);
    for (int i = 0; i < v.n; i++)
        printf("linha|%s|%s|%s|%s|%s\n", v.lin[i].nome, LIN[v.lin[i].estado], v.lin[i].instalada, v.lin[i].nova,
               v.lin[i].nota);
    printf("novas|%d\n", v.n_novas);
    printf("resumo|%s\n", v.resumo);
    printf("fw|%s|%s|%s\n", FW[v.fw], v.fw_titulo, v.fw_nota);
    char texto[700];
    snprintf(texto, sizeof texto, "%s", v.dlg_texto);
    for (char *p = texto; *p; p++)
        if (*p == '\n')
            *p = ' ';
    printf("dlg|%s|%s|%s|%s|%d\n", DLG[v.dlg], v.dlg_titulo, texto, v.dlg_ok, v.dlg_sel);
}

int main(int argc, char **argv)
{
    registro_iniciar();
    bool fw = updater_iniciar(false);
    printf("iniciar|%d\n", fw);
    for (int i = 1; i < argc; i++) {
        const char *c = argv[i];
        printf("> %s\n", c);
        if (!strcmp(c, "procurar")) {
            apertar((UpdTeclas){ .x = true });
            esperar();
        } else if (!strcmp(c, "aba")) {
            updater_entrou_na_aba();
            esperar();
        } else if (!strcmp(c, "tudo")) {
            ir(0);
            apertar((UpdTeclas){ .a = true });
        } else if (!strncmp(c, "item:", 5)) {
            updater_vista(&v);
            int k = -1;
            for (int j = 0; j < v.n; j++)
                if (!strcmp(v.lin[j].nome, c + 5))
                    k = j;
            if (k < 0) {
                printf("ERRO: sem o item %s\n", c + 5);
                continue;
            }
            ir(k + 2);
            apertar((UpdTeclas){ .a = true });
            esperar();
        } else if (!strcmp(c, "fw")) {
            ir(1);
            apertar((UpdTeclas){ .a = true });
            esperar();
        } else if (!strcmp(c, "sim")) {
            updater_vista(&v);
            if ((v.dlg == DLG_PERGUNTA || v.dlg == DLG_FW_INSTALAR) && v.dlg_sel != 0)
                apertar((UpdTeclas){ .esq = true });
            apertar((UpdTeclas){ .a = true });
            usleep(50000);
            esperar();
        } else if (!strcmp(c, "nao")) {
            apertar((UpdTeclas){ .b = true });
        } else if (!strcmp(c, "ok")) {
            apertar((UpdTeclas){ .a = true });
        } else if (!strcmp(c, "esperar")) {
            usleep(700000);   // a thread confere o carregador a cada 0,5 s
            esperar();
        } else if (!strncmp(c, "carregador=", 11)) {
            setenv("RHL_CARREGADOR", c + 11, 1);
        } else if (!strncmp(c, "bateria=", 8)) {
            setenv("RHL_BATERIA", c + 8, 1);
        } else if (!strcmp(c, "estado")) {
            estado();
        } else {
            printf("ERRO: comando %s\n", c);
        }
    }
    updater_fechar();
    return 0;
}
