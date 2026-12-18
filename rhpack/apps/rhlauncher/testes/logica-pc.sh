#!/usr/bin/env bash
# Testa no PC (Linux) a parte do RH Launcher que não depende do console: procura dos .nro,
# leitura do NACP e do ícone, fixos, favoritos, recentes, rhlauncher.ini e pesados.txt.
# Compila source/apps.c + registro.c com gcc e -DRHL_TESTE_PC (a raiz do microSD vem de $RHL_SD).
# Precisa: gcc, python3 com Pillow.
set -euo pipefail
APP="$(cd "$(dirname "$0")/.." && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
python3 -I "$APP/testes/gerar-sd.py" "$T/sd"

cat > "$T/teste.c" <<'C'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "apps.h"
#include "registro.h"

static int falhas = 0, total = 0;
#define CONFERE(cond, ...) do { total++; if (cond) { printf("ok     "); } else { falhas++; printf("FALHA  "); } \
                                printf(__VA_ARGS__); printf("\n"); } while (0)

static Biblioteca b;

static int achar(const char *arquivo)
{
    for (int i = 0; i < b.n_apps; i++)
        if (strcasecmp(b.apps[i].arquivo, arquivo) == 0)
            return i;
    return -1;
}

static char *ler(const char *rel)
{
    static char buf[8192];
    char p[600];
    snprintf(p, sizeof p, "%s%s", rhl_sd(), rel);
    FILE *f = fopen(p, "r");
    if (!f) return NULL;
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    buf[n] = 0;
    fclose(f);
    return buf;
}

int main(void)
{
    int ind[600], n;
    registro_iniciar();
    CONFERE(ler(RHL_PESADOS) == NULL, "pesados.txt ainda não existe");
    biblioteca_carregar(&b);
    char *p = ler(RHL_PESADOS);
    CONFERE(p && strstr(p, "OlympusPort.nro\n") && strstr(p, "RH-Emu.nro\n"), "pesados.txt criado com OlympusPort e RH-Emu");
    CONFERE(p && strstr(p, "opennow.nro\n") && strstr(p, "green-nx.nro\n") && strstr(p, "moonlight.nro\n"),
            "pesados.txt padrão tem GeForce NOW, Xbox Cloud Gaming e Moonlight");

    CONFERE(achar("hbmenu.nro") < 0, "hbmenu.nro não aparece (nem da raiz nem de /switch/)");
    CONFERE(achar("fundo-demais.nro") < 0, "2 níveis abaixo de /switch/ fica de fora");
    CONFERE(achar(".oculto.nro") < 0 && achar("._DBI.nro") < 0, "ocultos e ._ do macOS ficam de fora");
    CONFERE(achar("pasta.nro") < 0, "pasta com nome .nro fica de fora");
    CONFERE(achar("DBI.nro") >= 0 && achar("Goldleaf.nro") >= 0, "acha .nro em /switch/ e numa subpasta");
    int i = achar("DBI.nro");
    CONFERE(i >= 0 && !strcmp(b.apps[i].nome, "DBI") && !strcmp(b.apps[i].autor, "duckbill") &&
            !strcmp(b.apps[i].versao, "921") && b.apps[i].icone_tam > 0, "DBI: nome, autor, versão e ícone do NACP");
    i = achar("sem-assets.nro");
    CONFERE(i >= 0 && !strcmp(b.apps[i].nome, "sem-assets") && !b.apps[i].icone_tam, "sem assets: nome do arquivo e ícone padrão");
    i = achar("so-icone.nro");
    CONFERE(i >= 0 && !strcmp(b.apps[i].nome, "so-icone") && b.apps[i].icone_tam, "ícone sem NACP: nome do arquivo + ícone");
    i = achar("lixo.nro");
    CONFERE(i >= 0 && !strcmp(b.apps[i].nome, "lixo") && !b.apps[i].icone_tam, ".nro inválido aparece com o nome do arquivo");
    i = achar("Ícone Português.nro");
    CONFERE(i >= 0 && !strcmp(b.apps[i].nome, "Aplicativo em Português"), "nome em português do Brasil quando o NACP tem");
    i = achar("japones.nro");
    CONFERE(i >= 0 && !strcmp(b.apps[i].nome, "日本語のアプリ"), "só japonês: usa o idioma preenchido");
    size_t tam = 0;
    void *ico = app_ler_icone(&b.apps[achar("DBI.nro")], &tam);
    CONFERE(ico && tam > 4 && ((unsigned char *)ico)[0] == 0xFF && ((unsigned char *)ico)[1] == 0xD8, "ícone lido é JPEG (FF D8)");
    free(ico);
    CONFERE(b.apps[achar("OlympusPort.nro")].pesado && b.apps[achar("RH-Emu.nro")].pesado &&
            !b.apps[achar("DBI.nro")].pesado, "OlympusPort e RH-Emu marcados como pesados");
    i = achar("moonlight.nro");
    CONFERE(i >= 0 && !strcmp(b.apps[i].nome, "Moonlight (streaming do PC)") && b.apps[i].pesado,
            "moonlight.nro: nome do RH no lugar do NACP e marcado como pesado");

    n = biblioteca_vista(&b, ABA_TODOS, ind, 600);
    CONFERE(n >= 2 && !strcmp(b.apps[ind[0]].nome, "NXThemes Installer") && !strcmp(b.apps[ind[1]].nome, "RH Transfer"),
            "Todos: NXThemes e RH Transfer fixos no topo, nessa ordem");
    CONFERE(b.apps[ind[2]].fixo < 0 && strcasecmp(b.apps[ind[2]].nome, b.apps[ind[3]].nome) <= 0, "depois, por nome");

    // Fixo não pode ser desfixado nem favoritado
    CONFERE(!biblioteca_favoritar(&b, ind[0]) && !b.apps[ind[0]].favorito, "Y num fixo não muda nada");

    // Favoritos
    int g = achar("Goldleaf.nro"), d = achar("DBI.nro");
    CONFERE(biblioteca_favoritar(&b, g) && b.apps[g].favorito, "Y marca Goldleaf");
    CONFERE(biblioteca_favoritar(&b, d) && b.apps[d].favorito, "Y marca DBI");
    n = biblioteca_vista(&b, ABA_TODOS, ind, 600);
    CONFERE(b.apps[ind[2]].favorito && b.apps[ind[3]].favorito && ind[2] == d && ind[3] == g,
            "favoritos logo abaixo dos fixos, por nome");
    n = biblioteca_vista(&b, ABA_FAVORITOS, ind, 600);
    CONFERE(n == 4 && b.apps[ind[0]].fixo == 0 && b.apps[ind[1]].fixo == 1, "aba Favoritos: 2 fixos + 2 favoritos");
    biblioteca_favoritar(&b, g);
    n = biblioteca_vista(&b, ABA_FAVORITOS, ind, 600);
    CONFERE(n == 3 && !b.apps[g].favorito, "Y de novo desmarca");

    // Recentes: máx. 10, sem repetir, o mais novo primeiro
    for (int k = 0; k < 12; k++) {
        char nome[32];
        snprintf(nome, sizeof nome, "Extra%02d.nro", k);
        biblioteca_abriu(&b, achar(nome));
    }
    biblioteca_abriu(&b, achar("Extra05.nro"));
    n = biblioteca_vista(&b, ABA_RECENTES, ind, 600);
    CONFERE(n == 10, "Recentes: só os últimos 10 (%d)", n);
    CONFERE(!strcmp(b.apps[ind[0]].arquivo, "Extra05.nro") && !strcmp(b.apps[ind[1]].arquivo, "Extra11.nro"),
            "Recentes: o mais novo primeiro, sem repetir");
    int rep = 0;
    for (int k = 0; k < n; k++) rep += !strcmp(b.apps[ind[k]].arquivo, "Extra05.nro");
    CONFERE(rep == 1, "Extra05 aparece uma vez só");

    // Gravar e ler de novo
    CONFERE(biblioteca_salvar(&b), "rhlauncher.ini gravado");
    p = ler(RHL_INI);
    CONFERE(p && strstr(p, "[favoritos]\napp=/switch/DBI/DBI.nro\n[recentes]\napp=/switch/extra05/Extra05.nro\n"),
            "conteúdo do rhlauncher.ini");
    biblioteca_carregar(&b);
    CONFERE(b.apps[achar("DBI.nro")].favorito && !b.apps[achar("Goldleaf.nro")].favorito && b.n_recentes == 10,
            "favoritos e recentes voltam ao abrir de novo");

    // pesados.txt editado (sem .nro, com caminho, com comentário)
    char pp[600];
    snprintf(pp, sizeof pp, "%s%s", rhl_sd(), RHL_PESADOS);
    FILE *f = fopen(pp, "w");
    fputs("# comentário\nGoldleaf\n/switch/DBI/DBI.nro\n\n  RH-Emu.nro  \r\n", f);
    fclose(f);
    biblioteca_carregar(&b);
    CONFERE(b.apps[achar("Goldleaf.nro")].pesado && b.apps[achar("DBI.nro")].pesado && b.apps[achar("RH-Emu.nro")].pesado &&
            !b.apps[achar("OlympusPort.nro")].pesado, "pesados.txt editado: sem .nro, com caminho e com espaços");

    // Fixo que falta no microSD
    snprintf(pp, sizeof pp, "%s/switch/NXThemesInstaller.nro", rhl_sd());
    remove(pp);
    biblioteca_carregar(&b);
    n = biblioteca_vista(&b, ABA_TODOS, ind, 600);
    CONFERE(!strcmp(b.apps[ind[0]].nome, "NXThemes Installer") && !b.apps[ind[0]].existe,
            "NXThemes faltando: continua no topo como \"não encontrado\"");
    n = biblioteca_vista(&b, ABA_RECENTES, ind, 600);
    CONFERE(n == 10, "recentes continuam");

    // Sem a pasta rh-launcher: é criada ao gravar
    snprintf(pp, sizeof pp, "%s" RHL_INI, rhl_sd()); remove(pp);
    snprintf(pp, sizeof pp, "%s" RHL_PESADOS, rhl_sd()); remove(pp);
    snprintf(pp, sizeof pp, "%s" RHL_LOG, rhl_sd()); remove(pp);
    snprintf(pp, sizeof pp, "%s" RHL_PASTA, rhl_sd());
    CONFERE(rmdir(pp) == 0, "pasta rh-launcher apagada para o teste");
    biblioteca_carregar(&b);
    CONFERE(biblioteca_salvar(&b) && ler(RHL_INI) && ler(RHL_PESADOS), "pasta, .ini e pesados.txt criados de novo");

    printf("\n%d/%d\n", total - falhas, total);
    return falhas != 0;
}
C
gcc -Wall -Wextra -Wno-format-truncation -O2 -DRHL_TESTE_PC -I"$APP/source" -o "$T/teste" \
    "$APP/source/apps.c" "$APP/source/registro.c" "$T/teste.c"
RHL_SD="$T/sd" "$T/teste"
