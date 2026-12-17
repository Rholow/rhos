// RH Launcher — menu de homebrew do RH Pack (substitui o hbmenu.nro da raiz do microSD).
//
// Funciona como o hbmenu: o hbloader (Atmosphère) abre o sdmc:/hbmenu.nro; ao escolher um app,
// o launcher chama envSetNextLoad(caminho, argv) e sai; o hbloader abre o app e, quando o app
// fecha, abre o launcher de novo.
//
// Controles: A abre, Y favorito, L/R trocam a aba (Todos / Favoritos / Recentes), + sai.
// Cima/baixo andam na lista (segurando repete); esquerda/direita pulam uma página.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <switch.h>

#include "apps.h"
#include "config.h"
#include "registro.h"
#include "tela.h"

#define AVISO_NS      3000000000ULL   // mensagem do rodapé fica 3 s
#define REPETIR_1_NS   400000000ULL   // segurar cima/baixo: começa a repetir em 0,4 s
#define REPETIR_NS      80000000ULL   // ... e anda uma linha a cada 0,08 s

static Biblioteca g_bib;
static int g_ind[RHL_MAX_APPS + RHL_N_FIXOS];

static char g_aviso[300];
static bool g_aviso_erro;
static u64  g_aviso_tick;

static void avisar(bool erro, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void avisar(bool erro, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_aviso, sizeof g_aviso, fmt, ap);
    va_end(ap);
    g_aviso_erro = erro;
    g_aviso_tick = armGetSystemTick();
}

// Monta o argv como o hbmenu: o primeiro argumento é o caminho do .nro (entre aspas se tiver espaço).
static void montar_argv(const char *caminho, char *argv, size_t tam)
{
    if (strchr(caminho, ' '))
        snprintf(argv, tam, "\"%s\"", caminho);
    else
        snprintf(argv, tam, "%s", caminho);
}

// Tenta abrir o app. Devolve true se o hbloader vai abrir o app ao sair do launcher.
static bool abrir(int i)
{
    App *a = &g_bib.apps[i];
    if (!a->existe) {
        avisar(true, "%s não está no microSD (falta %s)", a->nome, a->arquivo);
        return false;
    }
    if (!envHasNextLoad()) {
        avisar(true, "Não dá para abrir: o launcher não foi aberto pelo hbloader");
        registro("ERRO: envHasNextLoad() = false");
        return false;
    }
    biblioteca_abriu(&g_bib, i);
    if (!biblioteca_salvar(&g_bib))
        registro("aviso: recentes não gravados");
    char argv[600];
    montar_argv(a->caminho, argv, sizeof argv);
    Result rc = envSetNextLoad(a->caminho, argv);
    if (R_FAILED(rc)) {
        registro_erro("envSetNextLoad", rc);
        avisar(true, "Não deu para abrir %s (erro 0x%X)", a->nome, rc);
        return false;
    }
    registro("abrindo %s%s", a->rel, a->pesado ? " (pesado)" : "");
    return true;
}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;

    registro_iniciar();
    AppletType tipo = appletGetAppletType();
    bool modo_applet = tipo == AppletType_LibraryApplet;   // aberto pelo Álbum
    registro("início: %s v%s, applet tipo %d (%s)", RHL_NOME, APP_VERSION, (int)tipo,
             modo_applet ? "Álbum, memória limitada" : "jogo fixo, memória cheia");

    biblioteca_carregar(&g_bib);
    char ini[512];
    snprintf(ini, sizeof ini, "%s%s", rhl_sd(), RHL_INI);
    FILE *f = fopen(ini, "r");
    if (f)
        fclose(f);
    else if (biblioteca_salvar(&g_bib))   // primeira vez: cria a pasta e o .ini vazio
        registro("rhlauncher.ini criado");

    tela_iniciar();
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    Aba aba = ABA_TODOS;
    int n = biblioteca_vista(&g_bib, aba, g_ind, RHL_MAX_APPS + RHL_N_FIXOS);
    int sel = 0, topo = 0;
    bool dialogo = false;
    int dialogo_sel = 1, dialogo_app = -1;
    u64 segurando = 0, ultimo_passo = 0;
    bool vai_abrir = false;

    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 baixo = padGetButtonsDown(&pad);
        u64 seg = padGetButtons(&pad);
        u64 agora = armGetSystemTick();
        if (g_aviso[0] && armTicksToNs(agora - g_aviso_tick) > AVISO_NS)
            g_aviso[0] = '\0';

        if (dialogo) {
            if (baixo & (HidNpadButton_AnyLeft | HidNpadButton_AnyRight | HidNpadButton_AnyUp | HidNpadButton_AnyDown))
                dialogo_sel ^= 1;
            if (baixo & HidNpadButton_B) {
                dialogo = false;
            } else if (baixo & HidNpadButton_A) {
                dialogo = false;
                if (dialogo_sel == 0) {
                    registro("app pesado aberto pelo Álbum mesmo assim: %s", g_bib.apps[dialogo_app].rel);
                    if (abrir(dialogo_app)) {
                        vai_abrir = true;
                        break;
                    }
                }
            }
        } else {
            if (baixo & HidNpadButton_Plus) {
                registro("saída: botão +");
                break;
            }
            // Troca de aba (L/R, dando a volta)
            if (baixo & (HidNpadButton_L | HidNpadButton_R)) {
                aba = (Aba)(((int)aba + ((baixo & HidNpadButton_R) ? 1 : ABA_N - 1)) % ABA_N);
                n = biblioteca_vista(&g_bib, aba, g_ind, RHL_MAX_APPS + RHL_N_FIXOS);
                sel = topo = 0;
            }
            // Cima/baixo com repetição ao segurar
            int passo = 0;
            if (baixo & HidNpadButton_AnyUp) passo = -1;
            if (baixo & HidNpadButton_AnyDown) passo = 1;
            if (passo) {
                segurando = ultimo_passo = agora;
            } else if (seg & (HidNpadButton_AnyUp | HidNpadButton_AnyDown)) {
                if (armTicksToNs(agora - segurando) > REPETIR_1_NS &&
                    armTicksToNs(agora - ultimo_passo) > REPETIR_NS) {
                    passo = (seg & HidNpadButton_AnyUp) ? -1 : 1;
                    ultimo_passo = agora;
                }
            }
            if (baixo & HidNpadButton_AnyLeft) passo = -TELA_LINHAS;
            if (baixo & HidNpadButton_AnyRight) passo = TELA_LINHAS;
            if (passo && n) {
                if (passo == 1 && sel == n - 1 && (baixo & HidNpadButton_AnyDown))
                    sel = 0;                      // dá a volta só no toque, não segurando
                else if (passo == -1 && sel == 0 && (baixo & HidNpadButton_AnyUp))
                    sel = n - 1;
                else
                    sel += passo;
                if (sel < 0) sel = 0;
                if (sel > n - 1) sel = n - 1;
            }

            if (n && (baixo & HidNpadButton_Y)) {
                int i = g_ind[sel];
                App *a = &g_bib.apps[i];
                if (a->fixo >= 0) {
                    avisar(true, "%s é fixo e não pode ser desfixado", a->nome);
                } else if (biblioteca_favoritar(&g_bib, i)) {
                    bool fav = a->favorito;
                    biblioteca_salvar(&g_bib);
                    avisar(false, fav ? "%s entrou nos favoritos" : "%s saiu dos favoritos", a->nome);
                    // A lista muda de ordem: segue o app.
                    n = biblioteca_vista(&g_bib, aba, g_ind, RHL_MAX_APPS + RHL_N_FIXOS);
                    sel = 0;
                    for (int p = 0; p < n; p++)
                        if (g_ind[p] == i)
                            sel = p;
                    if (sel > n - 1) sel = n > 0 ? n - 1 : 0;
                } else {
                    avisar(true, "Limite de %d favoritos", RHL_MAX_FAVORITOS);
                }
            }

            if (n && (baixo & HidNpadButton_A)) {
                int i = g_ind[sel];
                if (modo_applet && g_bib.apps[i].pesado && g_bib.apps[i].existe) {
                    dialogo = true;
                    dialogo_sel = 1;   // "Voltar" vem marcado
                    dialogo_app = i;
                    registro("aviso de app pesado no Álbum: %s", g_bib.apps[i].rel);
                } else if (abrir(i)) {
                    vai_abrir = true;
                    break;
                }
            }
        }

        if (sel < topo) topo = sel;
        if (sel >= topo + TELA_LINHAS) topo = sel - TELA_LINHAS + 1;
        if (topo < 0) topo = 0;

        TelaInfo t = {
            .b = &g_bib, .aba = aba, .ind = g_ind, .n = n, .sel = sel, .topo = topo,
            .modo_applet = modo_applet, .aviso = g_aviso[0] ? g_aviso : NULL, .aviso_erro = g_aviso_erro,
            .dialogo = dialogo, .dialogo_sel = dialogo_sel, .dialogo_app = dialogo_app,
        };
        tela_desenhar(&t);
        if (tela_pediu_sair()) {
            registro("saída: pedido do sistema");
            break;
        }
    }

    tela_fechar();
    if (!vai_abrir)
        registro("fim");
    return 0;
}
