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
    t.aviso = NULL;

    // Aba RH Updater (vista montada à mão, como o updater.c entrega)
    static UpdVista u;
    const char *nomes[] = { "Atmosphère", "Horizon OC", "RH Boot", "Hekate oficial", "RH Launcher", "RH Transfer",
                            "DBI", "MissionControl", "Ultrahand", "sys-ftpd-light", "NXThemes Installer", "Lockpick" };
    const char *inst[] = { "1.12.2", "2.6.1", "0.1.0", "v6.5.5", "0.1.0", "0.1.0", "860", "v0.13.0", "v2.6.5",
                           "1.0.4", "v3.0.0", "" };
    const char *nova[] = { "1.12.3", "2.6.2", "v0.2.0", "v6.5.6", "v0.2.0", "v0.2.0", "864", "v0.13.0", "v2.6.5",
                           "1.0.5", "v3.1.0", "" };
    LinEstado est[] = { LIN_NOVA, LIN_NOVA, LIN_NOVA, LIN_NOVA, LIN_NOVA, LIN_EM_DIA, LIN_NOVA, LIN_EM_DIA,
                        LIN_ERRO, LIN_NOVA, LIN_INSTALADO, LIN_RECUSADO };
    const char *nota[] = { "Suporta até o firmware 21.0.0 (notas) · reinicia no fim", "Reinicia o console no fim · vai com o grupo",
                           "Reinicia o console no fim", "Sem reiniciar", "Sem reiniciar", "Em dia", "Sem reiniciar",
                           "Em dia", "Não consegui falar com o GitHub", "Reinicia o console no fim",
                           "Atualizado para v3.1.0", "o repositório aponta para chaves/firmware (Lockpick)" };
    u.n = 12;
    for (int i = 0; i < u.n; i++) {
        snprintf(u.lin[i].nome, sizeof u.lin[i].nome, "%s", nomes[i]);
        snprintf(u.lin[i].instalada, sizeof u.lin[i].instalada, "%s", inst[i]);
        snprintf(u.lin[i].nova, sizeof u.lin[i].nova, "%s", nova[i]);
        snprintf(u.lin[i].nota, sizeof u.lin[i].nota, "%s", nota[i]);
        u.lin[i].estado = est[i];
    }
    u.procurou = true; u.n_novas = 7; u.bateria = 64;
    snprintf(u.resumo, sizeof u.resumo, "7 atualizações disponíveis");
    snprintf(u.fw_emu, sizeof u.fw_emu, "20.1.0");
    u.fw = FWE_COPIAR;
    snprintf(u.fw_titulo, sizeof u.fw_titulo, "Firmware: emuNAND 20.1.0 · NAND original 21.0.0");
    snprintf(u.fw_nota, sizeof u.fw_nota, "A NAND original está mais nova. A = Atualizar firmware (o RH Boot copia e volta).");
    vista(&t, ABA_UPDATER); t.upd = &u; t.sel = 0;
    erros += quadro(&t, pasta, "10-updater-lista");
    u.sel = 4; u.topo = 2;
    erros += quadro(&t, pasta, "11-updater-rolagem");
    u.sel = 0; u.topo = 0;
    u.dlg = DLG_PERGUNTA; u.dlg_sel = 0;
    snprintf(u.dlg_titulo, sizeof u.dlg_titulo, "Atualizar tudo");
    snprintf(u.dlg_texto, sizeof u.dlg_texto, "Atmosphère 1.12.3, Horizon OC 2.6.2, RH Boot v0.2.0, Hekate oficial v6.5.6, "
             "RH Launcher v0.2.0, DBI 864, sys-ftpd-light 1.0.5.\nNo fim o console reinicia no RH Boot.");
    snprintf(u.dlg_ok, sizeof u.dlg_ok, "Atualizar tudo"); snprintf(u.dlg_nao, sizeof u.dlg_nao, "Voltar");
    erros += quadro(&t, pasta, "12-updater-pergunta");
    u.dlg = DLG_PROGRESSO; u.ocupado = true; u.pode_cancelar = true;
    snprintf(u.dlg_titulo, sizeof u.dlg_titulo, "Atualizando");
    snprintf(u.passo, sizeof u.passo, "Baixando atmosphere-1.12.3-master-5a18bc2f0+hbl-2.4.5+hbmenu-3.6.1.zip");
    u.feito = 3100000; u.total = 4773348;
    erros += quadro(&t, pasta, "13-updater-progresso");
    u.dlg = DLG_CARREGADOR; u.bateria = 22;
    snprintf(u.dlg_titulo, sizeof u.dlg_titulo, "Ligue o carregador");
    snprintf(u.dlg_texto, sizeof u.dlg_texto, "A bateria está em 22%% (mínimo 30%% sem carregador).\nLigue o carregador: continua sozinho.");
    snprintf(u.dlg_nao, sizeof u.dlg_nao, "Cancelar");
    erros += quadro(&t, pasta, "14-updater-carregador");
    u.dlg = DLG_REINICIAR; u.conta = 4; u.bateria = 64;
    snprintf(u.dlg_titulo, sizeof u.dlg_titulo, "Atualizado");
    snprintf(u.dlg_texto, sizeof u.dlg_texto, "7 componentes atualizados.\nO console vai reiniciar no RH Boot.");
    erros += quadro(&t, pasta, "15-updater-reiniciar");
    u.dlg = DLG_FW_INSTALAR; u.dlg_sel = 1; u.ocupado = false; u.carregando = true; u.bateria = 71;
    snprintf(u.dlg_titulo, sizeof u.dlg_titulo, "Instalar o firmware na emuNAND");
    snprintf(u.dlg_texto, sizeof u.dlg_texto, "O RH Boot copiou o firmware 21.0.0 da NAND original (312 arquivos, 402,6 MB).\n"
             "A emuNAND está no 20.1.0. Jogos, saves e configurações ficam.\n"
             "Espaço livre no microSD: 48.210,3 MB. Ligue o carregador antes de instalar.");
    snprintf(u.dlg_ok, sizeof u.dlg_ok, "Instalar"); snprintf(u.dlg_nao, sizeof u.dlg_nao, "Depois");
    erros += quadro(&t, pasta, "16-updater-fw-instalar");
    u.dlg = DLG_AVISO;
    snprintf(u.dlg_titulo, sizeof u.dlg_titulo, "Pronto para a NAND original");
    snprintf(u.dlg_texto, sizeof u.dlg_texto, "Agora você pode atualizar a NAND original pelo jeito normal da Nintendo "
             "(Configurações do sistema > Sistema > Atualização do sistema).\n"
             "Para isso, reinicie e escolha \"NAND original\" no RH Boot.");
    snprintf(u.dlg_ok, sizeof u.dlg_ok, "OK");
    erros += quadro(&t, pasta, "17-updater-nand-original");
    // Repositório do RH Pack fora do alcance e Atmosphère novo que o Horizon OC não aceita (C9-1)
    u.dlg = DLG_NENHUM; u.sel = 2; u.topo = 0; u.n_novas = 0; u.carregando = false; u.fw = FWE_IGUAL;
    snprintf(u.resumo, sizeof u.resumo, "Tudo em dia; o que é do RH Pack atualiza pelo zip da release");
    snprintf(u.fw_titulo, sizeof u.fw_titulo, "Firmware: emuNAND 20.1.0 · NAND original 20.1.0");
    snprintf(u.fw_nota, sizeof u.fw_nota, "Iguais. A prepara para atualizar a NAND original.");
    LinEstado est2[] = { LIN_TRAVADO, LIN_EM_DIA, LIN_PELO_ZIP, LIN_EM_DIA };
    const char *inst2[] = { "1.12.3", "2.6.2", "v0.1", "v6.5.6" }, *nova2[] = { "1.13.0", "", "", "" };
    const char *nota2[] = { "Só funciona com o Horizon OC 2.6.2; espere um RH Pack novo", "Em dia",
                            "Atualize pelo zip da release", "Em dia" };
    for (int i = 0; i < 4; i++) {
        u.lin[i].estado = est2[i];
        snprintf(u.lin[i].instalada, sizeof u.lin[i].instalada, "%s", inst2[i]);
        snprintf(u.lin[i].nova, sizeof u.lin[i].nova, "%s", nova2[i]);
        snprintf(u.lin[i].nota, sizeof u.lin[i].nota, "%s", nota2[i]);
    }
    erros += quadro(&t, pasta, "18-updater-pelo-zip");
    u.dlg = DLG_AVISO;
    snprintf(u.dlg_titulo, sizeof u.dlg_titulo, "Atmosphère");
    snprintf(u.dlg_texto, sizeof u.dlg_texto, "O Atmosphère 1.12.3 que está instalado é o certo para este RH Pack.\n"
             "Já existe o 1.13.0, mas ele não pode entrar sozinho: o Horizon OC é feito para uma versão só do "
             "Atmosphère, e trocar um sem o outro pode impedir a emuNAND de ligar.\n"
             "Quando sair um RH Pack com os dois novos, atualize pelo zip da release.");
    erros += quadro(&t, pasta, "19-updater-travado");
    snprintf(u.dlg_titulo, sizeof u.dlg_titulo, "RH Boot");
    snprintf(u.dlg_texto, sizeof u.dlg_texto, "O console não enxerga releases em Rholow/rhos (privado ou sem release).\n"
             "Baixe no GitHub, com a sua conta, o RH-Pack-<versão>-microSD.zip da release nova e copie por cima "
             "(LEIA-ME.txt, parte 7).\n"
             "O endereço fica em switch/rh-launcher/fonte-rh.ini: com um repositório público, esta parte "
             "atualiza por aqui.");
    erros += quadro(&t, pasta, "20-updater-explica-zip");

    // Aba Ajustes (D3-15): Relatório do teste, Nuvem do RH-Emu e Conquistas do RH-Emu (D44-2)
    t.upd = NULL; vista(&t, ABA_AJUSTES); t.ajuste_sel = 0; t.relatorio = "";
    erros += quadro(&t, pasta, "21-ajustes");
    t.relatorio = "rhpack/relatorio/relatorio-2026-12-24-103000.txt";
    t.aviso = "Relatório gravado. Baixe pelo RH Transfer: Pegar do console.";
    t.aviso_erro = false;
    erros += quadro(&t, pasta, "22-ajustes-relatorio-gravado");
    t.aviso = NULL; t.ajuste_sel = 1;
    erros += quadro(&t, pasta, "23-ajustes-nuvem");
    t.ajuste_sel = 2;
    erros += quadro(&t, pasta, "24-ajustes-conquistas");
    tela_fechar();
    return erros;
}
C
gcc -Wall -Wextra -Wno-format-truncation -O2 -DRHL_TESTE_PC -I"$APP/source" $(pkg-config --cflags sdl2 SDL2_ttf SDL2_image) \
    -o "$T/teste" "$APP/source/tela.c" "$APP/source/apps.c" "$APP/source/registro.c" "$APP/source/util.c" "$T/teste.c" \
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
sys.exit(0 if n == 24 else 1)
PY
