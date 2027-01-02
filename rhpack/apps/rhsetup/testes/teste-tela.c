// RH Setup — desenha as telas no PC (uma imagem por situação). Rodado por tela-pc.sh.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "assistente.h"
#include "registro.h"
#include "tela.h"

static void tecla(char t)
{
    Teclas k = { 0 };
    if (t == 'A') k.a = true;
    if (t == 'v') k.baixo = true;
    if (t == '+') k.mais = true;
    if (t == 'X') k.x = true;
    assist_entrada(&k);
}

static int quadro(const char *pasta, const char *nome)
{
    Vista v;
    assist_vista(&v);
    tela_desenhar(&v);
    char arq[600];
    snprintf(arq, sizeof arq, "%s/%s.bmp", pasta, nome);
    if (!tela_salvar(arq)) { fprintf(stderr, "não salvou %s\n", arq); return 1; }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    const char *pasta = argv[1], *cena = argv[2];
    registro_iniciar();
    if (!tela_iniciar()) { fprintf(stderr, "tela não iniciou\n"); return 1; }
    assist_iniciar();
    int r = 0;
    if (!strcmp(cena, "completo")) {
        r |= quadro(pasta, "1-tema");
        tecla('v'); tecla('A');
        r |= quadro(pasta, "1b-tema-caixa");
        tecla('A');                          // sai para o NXThemes
        assist_iniciar();                    // volta do NXThemes
        r |= quadro(pasta, "2-perfil");
        tecla('v'); tecla('v'); tecla('A');
        r |= quadro(pasta, "3-app-fixo");
        tecla('v'); tecla('A');
        r |= quadro(pasta, "4-nuvem");
        tecla('X');
        r |= quadro(pasta, "4a-conquistas");   // Prompt R (D44-1)
        tecla('X');
        r |= quadro(pasta, "4b-fim");
        tecla('+');
        r |= quadro(pasta, "5-sair-caixa");
    } else if (!strcmp(cena, "sem-temas")) {
        r |= quadro(pasta, "6-sem-temas");
    } else if (!strcmp(cena, "sem-nxthemes")) {
        r |= quadro(pasta, "7-sem-nxthemes");
    } else if (!strcmp(cena, "lite")) {
        assist_ir(2);
        r |= quadro(pasta, "8-perfil-lite");
    } else if (!strcmp(cena, "erista")) {
        assist_ir(2);
        r |= quadro(pasta, "9-perfil-erista");
    } else if (!strcmp(cena, "muitos-apps")) {
        assist_ir(3);
        for (int i = 0; i < 7; i++) tecla('v');
        r |= quadro(pasta, "10-muitos-apps");
    } else if (!strcmp(cena, "nuvem-ligada")) {   // Prompt U: voltou do RH-Emu com a conta (o fim) e o passo 4
        assist_voltou_da_nuvem();
        r |= quadro(pasta, "11-nuvem-voltou-ligada");
        assist_ir(4);
        r |= quadro(pasta, "12-nuvem-conta-ligada");
    } else if (!strcmp(cena, "nuvem-nao-ligada")) {
        assist_voltou_da_nuvem();
        r |= quadro(pasta, "13-nuvem-voltou-sem-conta");
    } else if (!strcmp(cena, "conquistas-ligada")) {   // Prompt R: voltou do RH-Emu com a conta do RetroAchievements
        assist_voltou_das_conquistas();
        r |= quadro(pasta, "15-conquistas-voltou-ligada");
        assist_ir(5);
        r |= quadro(pasta, "16-conquistas-conta-ligada");
    } else if (!strcmp(cena, "sem-rhemu")) {
        assist_ir(4);
        r |= quadro(pasta, "14-nuvem-sem-rhemu");
        assist_ir(5);
        r |= quadro(pasta, "17-conquistas-sem-rhemu");
    }
    assist_fim();
    tela_fechar();
    return r;
}
