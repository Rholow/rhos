#!/usr/bin/env bash
# Desenha a tela do RH Launcher no PC (Linux), sem o console, com um microSD falso
# (testes/gerar-sd.py). Compila source/tela.c + apps.c + registro.c com -DRHL_TESTE_PC (SDL2,
# SDL2_ttf e SDL2_image do sistema; fonte de $RHL_FONTE ou DejaVu Sans no lugar da fonte do
# console) e grava uma imagem PNG por situação.
# Precisa: gcc, libsdl2-dev, libsdl2-ttf-dev, libsdl2-image-dev, python3 com Pillow.
# Uso: testes/tela-pc.sh [pasta-das-imagens]   (padrão: uma pasta temporária, apagada no fim)
set -euo pipefail
APP="$(cd "$(dirname "$0")/.." && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
SAIDA="${1:-$T/imagens}"
mkdir -p "$SAIDA"
export RHL_FONTE="${RHL_FONTE:-/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf}"
python3 -I "$APP/testes/gerar-sd.py" "$T/sd"

cat > "$T/teste.c" <<'C'
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "tela.h"
#include "registro.h"

static Biblioteca b;
static int ind[600];

static int achar(const char *arquivo)
{
    for (int i = 0; i < b.n_apps; i++)
        if (strcasecmp(b.apps[i].arquivo, arquivo) == 0) return i;
    return -1;
}

static int quadro(TelaInfo *t, const char *pasta, const char *nome)
{
    char arq[512];
    // dois quadros: os ícones carregam 3 por quadro (como no console); o segundo já tem os visíveis
    for (int k = 0; k < 3; k++) tela_desenhar(t);
    snprintf(arq, sizeof arq, "%s/%s.bmp", pasta, nome);
    if (!tela_salvar(arq)) { fprintf(stderr, "não salvou %s\n", arq); return 1; }
    printf("%s\n", arq);
    return 0;
}

static void vista(TelaInfo *t, Aba aba)
{
    t->aba = aba;
    t->n = biblioteca_vista(&b, aba, ind, 600);
    t->ind = ind;
}

int main(int argc, char **argv)
{
    const char *pasta = argc > 1 ? argv[1] : ".";
    registro_iniciar();
    biblioteca_carregar(&b);
    biblioteca_favoritar(&b, achar("DBI.nro"));
    biblioteca_favoritar(&b, achar("Goldleaf.nro"));
    if (!tela_iniciar()) return 1;
    TelaInfo t = { .b = &b };
    int erros = 0;

    vista(&t, ABA_TODOS);
    t.sel = 2;
    erros += quadro(&t, pasta, "1-todos");

    t.modo_applet = true;
    t.sel = 5; // OlympusPort? (depende da ordem) — procura
    for (int p = 0; p < t.n; p++) if (!strcmp(b.apps[ind[p]].arquivo, "OlympusPort.nro")) t.sel = p;
    if (t.sel >= TELA_LINHAS) t.topo = t.sel - TELA_LINHAS + 1;
    erros += quadro(&t, pasta, "2-modo-album");

    t.dialogo = true; t.dialogo_app = ind[t.sel]; t.dialogo_sel = 1;
    erros += quadro(&t, pasta, "3-aviso-pesado-voltar");
    t.dialogo_sel = 0;
    erros += quadro(&t, pasta, "4-aviso-pesado-abrir");
    t.dialogo = false; t.modo_applet = false; t.topo = 0;

    vista(&t, ABA_FAVORITOS); t.sel = 0;
    t.aviso = "NXThemes Installer é fixo e não pode ser desfixado"; t.aviso_erro = true;
    erros += quadro(&t, pasta, "5-favoritos-fixo");
    t.aviso = NULL;

    vista(&t, ABA_RECENTES);
    erros += quadro(&t, pasta, "6-recentes-vazio");
    biblioteca_abriu(&b, achar("Extra03.nro"));
    biblioteca_abriu(&b, achar("rh-transfer.nro"));
    biblioteca_abriu(&b, achar("Goldleaf.nro"));
    vista(&t, ABA_RECENTES); t.sel = 0;
    t.aviso = "Goldleaf entrou nos favoritos"; t.aviso_erro = false;
    erros += quadro(&t, pasta, "7-recentes");
    t.aviso = NULL;

    vista(&t, ABA_TODOS);
    t.sel = t.n - 1; t.topo = t.n - TELA_LINHAS;
    erros += quadro(&t, pasta, "8-rolagem-fim");

    // NXThemes faltando no microSD
    char p[600];
    snprintf(p, sizeof p, "%s/switch/NXThemesInstaller.nro", rhl_sd());
    remove(p);
    tela_fechar();
    biblioteca_carregar(&b);
    if (!tela_iniciar()) return 1;
    vista(&t, ABA_TODOS); t.sel = 0; t.topo = 0;
    t.aviso = "NXThemes Installer não está no microSD (falta NXThemesInstaller.nro)"; t.aviso_erro = true;
    erros += quadro(&t, pasta, "9-fixo-faltando");
    tela_fechar();
    return erros;
}
C
gcc -Wall -Wextra -Wno-format-truncation -O2 -DRHL_TESTE_PC -I"$APP/source" $(pkg-config --cflags sdl2 SDL2_ttf SDL2_image) \
    -o "$T/teste" "$APP/source/tela.c" "$APP/source/apps.c" "$APP/source/registro.c" "$T/teste.c" \
    $(pkg-config --libs sdl2 SDL2_ttf SDL2_image) -lm
RHL_SD="$T/sd" SDL_VIDEODRIVER=dummy "$T/teste" "$SAIDA" > "$T/lista.txt"
python3 -I - "$SAIDA" <<'PY'
import os, sys
from PIL import Image
pasta = sys.argv[1]
n = 0
for f in sorted(os.listdir(pasta)):
    if f.endswith('.bmp'):
        Image.open(os.path.join(pasta, f)).save(os.path.join(pasta, f[:-4] + '.png'))
        os.remove(os.path.join(pasta, f))
        n += 1
print(n, 'imagens em', pasta)
sys.exit(0 if n == 9 else 1)
PY
