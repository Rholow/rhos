// RH Launcher — menu de homebrew do RH Pack (substitui o hbmenu.nro da raiz do microSD).
//
// Funciona como o hbmenu: o hbloader (Atmosphère) abre o sdmc:/hbmenu.nro; ao escolher um app,
// o launcher chama envSetNextLoad(caminho, argv) e sai; o hbloader abre o app e, quando o app
// fecha, abre o launcher de novo.
//
// Controles: A abre, Y favorito, L/R trocam a aba (Todos / Favoritos / Recentes / RH Updater / Ajustes), + sai.
// Na aba RH Updater: A atualiza, X procura (updater.c). Na aba Ajustes (D3-15): "Relatório do teste" (grava
// rhpack/relatorio/relatorio-<data>.txt), "Nuvem do RH-Emu" (abre o RH-Emu na tela do QR do Google, D43-5) e "Conquistas do
// RH-Emu" (abre a página de entrar no RetroAchievements do RH-Emu, D44-2).
// Cima/baixo andam na lista (segurando repete); esquerda/direita pulam uma página.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <switch.h>

#include "apps.h"
#include "config.h"
#include "registro.h"
#include "relatorio.h"
#include "sistema.h"
#include "tela.h"
#include "updater.h"
#include "meusapps.h"
#include "util.h"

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

// RH Setup (E6-4): na primeira vez o launcher abre o assistente e sai. Não abre se o RH Setup
// não está no microSD, se o estado.ini dele tem concluido=1 ou se a última abertura travou
// (o arquivo "abrindo" ficou: o RH Setup só apaga ao sair).
static bool abrir_rhsetup(void)
{
    char nro[512], estado[512], abrindo[512];
    snprintf(nro, sizeof nro, "%s%s", rhl_sd(), RHL_RHSETUP_NRO);
    snprintf(estado, sizeof estado, "%s%s", rhl_sd(), RHL_RHSETUP_ESTADO);
    snprintf(abrindo, sizeof abrindo, "%s%s", rhl_sd(), RHL_RHSETUP_ABRINDO);
    FILE *f = fopen(nro, "rb");
    if (!f)
        return false;
    fclose(f);
    if ((f = fopen(estado, "r"))) {
        char l[256];
        bool concluido = false;
        while (fgets(l, sizeof l, f))
            if (strncmp(l, "concluido=1", 11) == 0)
                concluido = true;
        fclose(f);
        if (concluido)
            return false;
    }
    if ((f = fopen(abrindo, "r"))) {
        fclose(f);
        registro("RH Setup não aberto sozinho: a última abertura não terminou (%s)", RHL_RHSETUP_ABRINDO);
        return false;
    }
    if (!envHasNextLoad())
        return false;
    if ((f = fopen(abrindo, "w")))
        fclose(f);
    Result rc = envSetNextLoad(nro, nro);
    if (R_FAILED(rc)) {
        registro_erro("envSetNextLoad (RH Setup)", rc);
        remove(abrindo);
        return false;
    }
    registro("abrindo o RH Setup (primeira vez)");
    return true;
}

// Ajustes → Nuvem do RH-Emu (Prompt U, D43-5): o próprio RH-Emu abre direto na tela da nuvem (--nuvem --voltar
// rhlauncher): o QR do Google sem conta, a página Nuvem com ela. Ao entrar ou apertar B, ele volta para cá.
// Ajustes → Conquistas do RH-Emu (Prompt R, D44-2): o mesmo com --conquistas --voltar rhlauncher (a página de entrar no
// RetroAchievements sem conta; a página Conquistas, "Conectado como...", com ela). Um login só, o do RH-Emu.
static bool abrir_rhemu_com(bool conquistas)
{
    char nro[512], argv[600];
    if (!(conquistas ? util_conquistas_rhemu : util_nuvem_rhemu)(nro, sizeof nro, argv, sizeof argv)) {
        avisar(true, "O RH-Emu não está no microSD (%s): instale pelo RH Updater", RHL_RHEMU_NRO);
        return false;
    }
    if (!envHasNextLoad()) {
        avisar(true, "Não dá para abrir: o launcher não foi aberto pelo hbloader");
        return false;
    }
    Result rc = envSetNextLoad(nro, argv);
    if (R_FAILED(rc)) {
        registro_erro(conquistas ? "envSetNextLoad (RH-Emu, conquistas)" : "envSetNextLoad (RH-Emu, nuvem)", rc);
        avisar(true, "Não deu para abrir o RH-Emu (erro 0x%X)", rc);
        return false;
    }
    registro("abrindo o RH-Emu %s (%s)", conquistas ? "nas conquistas" : "na tela da nuvem", argv);
    return true;
}
static bool abrir_rhemu_nuvem(void) { return abrir_rhemu_com(false); }
static bool abrir_rhemu_conquistas(void) { return abrir_rhemu_com(true); }

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;

    registro_iniciar();
    AppletType tipo = appletGetAppletType();
    bool modo_applet = tipo == AppletType_LibraryApplet;   // aberto pelo Álbum
    registro("início: %s v%s, applet tipo %d (%s)", RHL_NOME, APP_VERSION, (int)tipo,
             modo_applet ? "Álbum, memória limitada" : "jogo com R ou app fixo, memória cheia");

    if (abrir_rhsetup())
        return 0;

    biblioteca_carregar(&g_bib);
    char ini[512];
    snprintf(ini, sizeof ini, "%s%s", rhl_sd(), RHL_INI);
    FILE *f = fopen(ini, "r");
    if (f)
        fclose(f);
    else if (biblioteca_salvar(&g_bib))   // primeira vez: cria a pasta e o .ini vazio
        registro("rhlauncher.ini criado");

    // RH Updater: termina arquivos pendentes e confere se há firmware copiado esperando.
    bool fw_esperando = updater_iniciar(modo_applet);

    tela_iniciar();
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    Aba aba = fw_esperando ? ABA_UPDATER : ABA_TODOS;
    if (aba == ABA_UPDATER)
        updater_entrou_na_aba();
    static UpdVista upd;
    bool reabrir = false, tocando = false;
    int n = biblioteca_vista(&g_bib, aba, g_ind, RHL_MAX_APPS + RHL_N_FIXOS);
    int sel = 0, topo = 0;
    bool dialogo = false;
    int dialogo_sel = 1, dialogo_app = -1;
    u64 segurando = 0, ultimo_passo = 0;
    bool vai_abrir = false, meusapps_ligado = false;
    int ajuste_sel = 0;
    static char relatorio[300] = "";

    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 baixo = padGetButtonsDown(&pad);
        u64 seg = padGetButtons(&pad);
        u64 agora = armGetSystemTick();
        if (g_aviso[0] && armTicksToNs(agora - g_aviso_tick) > AVISO_NS)
            g_aviso[0] = '\0';

        char txt_aviso[300];
        bool aviso_erro;
        if (updater_pegar_aviso(txt_aviso, sizeof txt_aviso, &aviso_erro))
            avisar(aviso_erro, "%s", txt_aviso);
        bool preso = updater_prende_tela();
        // Trabalhando: a tela não apaga nem o console dorme (download, cópia, firmware).
        if (preso != tocando) {
            appletSetMediaPlaybackState(preso);
            tocando = preso;
        }

        if (aba == ABA_UPDATER && (preso || !(baixo & (HidNpadButton_Plus | HidNpadButton_L | HidNpadButton_R)))) {
            UpdTeclas k = {
                .a = baixo & HidNpadButton_A, .b = baixo & HidNpadButton_B, .x = baixo & HidNpadButton_X,
                .y = baixo & HidNpadButton_Y, .cima = baixo & HidNpadButton_AnyUp,
                .baixo = baixo & HidNpadButton_AnyDown, .esq = baixo & HidNpadButton_AnyLeft,
                .dir = baixo & HidNpadButton_AnyRight,
            };
            // segurar cima/baixo repete, como na lista de apps
            if (k.cima || k.baixo) {
                segurando = ultimo_passo = agora;
            } else if ((seg & (HidNpadButton_AnyUp | HidNpadButton_AnyDown)) &&
                       armTicksToNs(agora - segurando) > REPETIR_1_NS &&
                       armTicksToNs(agora - ultimo_passo) > REPETIR_NS) {
                k.cima = seg & HidNpadButton_AnyUp;
                k.baixo = !k.cima;
                ultimo_passo = agora;
            }
            if (updater_entrada(&k) == UPD_REABRIR_LAUNCHER) {
                reabrir = true;
                break;
            }
        } else if (aba == ABA_AJUSTES && !(baixo & (HidNpadButton_Plus | HidNpadButton_L | HidNpadButton_R))) {
            if (baixo & (HidNpadButton_AnyUp | HidNpadButton_AnyDown))
                ajuste_sel = (ajuste_sel + 1) % TELA_AJUSTES;
            if ((baixo & HidNpadButton_A) && ajuste_sel == 0) {
                // Desenha o "Gerando..." antes, porque ler os logs leva um instante.
                avisar(false, "Gerando o relatório...");
                TelaInfo g = { .b = &g_bib, .aba = aba, .ind = g_ind, .n = 0, .modo_applet = modo_applet,
                               .aviso = g_aviso, .ajuste_sel = ajuste_sel, .relatorio = relatorio };
                tela_desenhar(&g);
                char erro[200];   // os serviços do console já estão abertos (updater_iniciar)
                if (relatorio_gerar(&g_bib, time(NULL), relatorio, sizeof relatorio, erro, sizeof erro))
                    avisar(false, "Relatório gravado. Baixe pelo RH Transfer: Pegar do console.");
                else
                    avisar(true, "%s", erro);
            } else if ((baixo & HidNpadButton_A) && ajuste_sel == 1 && abrir_rhemu_nuvem()) {
                vai_abrir = true;
                break;
            } else if ((baixo & HidNpadButton_A) && ajuste_sel == 2 && abrir_rhemu_conquistas()) {
                vai_abrir = true;
                break;
            }
        } else if (dialogo) {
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
                if (aba == ABA_UPDATER) {
                    updater_entrou_na_aba();
                    goto desenhar;
                }
                if (aba == ABA_AJUSTES)
                    goto desenhar;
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

    desenhar:
        if (sel < topo) topo = sel;
        if (sel >= topo + TELA_LINHAS) topo = sel - TELA_LINHAS + 1;
        if (topo < 0) topo = 0;

        TelaInfo t = {
            .b = &g_bib, .aba = aba, .ind = g_ind, .n = n, .sel = sel, .topo = topo,
            .modo_applet = modo_applet, .aviso = g_aviso[0] ? g_aviso : NULL, .aviso_erro = g_aviso_erro,
            .dialogo = dialogo, .dialogo_sel = dialogo_sel, .dialogo_app = dialogo_app,
            .ajuste_sel = ajuste_sel, .relatorio = relatorio,
        };
        if (aba == ABA_UPDATER) {
            updater_vista(&upd);
            t.upd = &upd;
        }
        tela_desenhar(&t);
        if (!meusapps_ligado) {
            // A lista já apareceu: só agora confere as cópias de switch/MeusApps/ (thread; D3-32).
            meusapps_iniciar();
            meusapps_ligado = true;
        }
        if (tela_pediu_sair()) {
            registro("saída: pedido do sistema");
            break;
        }
    }

    if (tocando)
        appletSetMediaPlaybackState(false);
    updater_fechar();
    meusapps_fechar();   // depois do RH Updater, que pode estar trocando uma cópia
    tela_fechar();
    if (reabrir) {
        // O RH Updater trocou o próprio hbmenu.nro: o hbloader abre o novo.
        Result rc = envHasNextLoad() ? envSetNextLoad("sdmc:/hbmenu.nro", "sdmc:/hbmenu.nro") : 1;
        registro(R_SUCCEEDED(rc) ? "abrindo o RH Launcher novo" : "RH Launcher novo: abra de novo pelo Álbum");
    } else if (!vai_abrir) {
        registro("fim");
    }
    return 0;
}
