// RH Setup — as telas do assistente.
//
// 1 Tema · 2 Perfil do Horizon OC · 3 App fixo · 4 Nuvem do RH-Emu · 5 Conquistas · 6 Fim. Cada tela pode ser pulada (X);
// B volta.
// A tela 4 (Prompt U, D43-1) não tem login próprio: A abre o RH-Emu com --nuvem --voltar rhsetup, que mostra o QR do
// Google e, ao entrar ou apertar B, abre o RH Setup de novo com --voltou-da-nuvem. Na volta o passo diz "Conta ligada"
// ou "Não ligada" olhando só se o switch/rhemu/nuvem/conta.txt existe (nunca o conteúdo).
// A tela 5 (Prompt R, D44-1) é o mesmo para o RetroAchievements: A abre o RH-Emu com --conquistas --voltar rhsetup (a página
// "Entrar no RetroAchievements" dele, pelo teclado do console ou pelo celular), que volta com --voltou-das-conquistas; "Conta
// ligada" é só se o switch/rhemu/conquistas/conta.txt existe. Sem login próprio aqui.
// O estado (tela e escolhas) fica em switch/rhsetup/estado.ini: ao abrir o NXThemes o RH Setup
// sai, e o RH Launcher abre o RH Setup de novo na tela 2 quando o NXThemes fecha (concluido=0).
// Tela 1, primeira opção (D3-84): "Instalar todos os temas" manda os 5 do pack de uma vez ao NXThemes
// (installtheme=<a>,<b>,...); na volta, a firma dos arquivos de cada tela diz quantos entraram.
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "arquivos.h"
#include "assistente.h"
#include "config.h"
#include "registro.h"
#include "sistema.h"

#define AVISO_QUADROS 180   // ~3 s a 60 quadros por segundo
#define AVISO_LONGO   600   // ~10 s: o resultado do "Instalar todos os temas"
#define TELA_NUVEM       4
#define TELA_CONQUISTAS  5
#define TELA_FIM         6

static Estado g_est;
static Modelo g_modelo;
static int    g_tela = 1;

static Tema   g_temas[RHS_MAX_TEMAS];
static int    g_n_temas;
static char   g_nxthemes[512];         // caminho do NXThemesInstaller.nro ("" = não achou)
static int    g_todos[RHS_TODOS_N];    // índice em g_temas de cada tema do pack (-1 = não está em /themes)
static int    g_n_todos;               // quantos dos 5 estão no microSD (0 = sem a opção "todos")
static const char *const TODOS_ARQ[RHS_TODOS_N]  = RHS_TODOS_ARQ;
static const char *const TODOS_TELA[RHS_TODOS_N] = RHS_TODOS_TELA;
static const char *const TODOS_DEST[RHS_TODOS_N] = RHS_TODOS_DEST;

static AppInstalado g_apps[RHS_MAX_APPS];
static int    g_n_apps = -2;           // -2 = ainda não listou; -1 = erro do ns
static uint64_t g_app_atual;

static Item   g_itens[RHS_MAX_APPS + 1];
static int    g_n;
static int    g_sel, g_topo;

static char   g_aviso[400];
static bool   g_aviso_erro;
static int    g_aviso_quadros;

static bool   g_dialogo;
static int    g_dlg_sel;
static enum { DLG_TEMA, DLG_TODOS, DLG_SAIR } g_dlg_tipo;

// Tela da nuvem (D43-1)
static bool   g_rhemu;                 // switch/rhemu/rhemu.nro no cartão
static bool   g_conta;                 // switch/rhemu/nuvem/conta.txt existe (a conta do Google ligada no RH-Emu)
static bool   g_conta_ra;              // switch/rhemu/conquistas/conta.txt existe (a do RetroAchievements, D44-1)
static bool   g_pelo_atalho;           // --nuvem de um RH Launcher antigo (D43-4): não mexe no "abrindo"
static char   g_dlg_texto[600];

static char   g_texto[1600];
static char   g_canto[80];

static void avisar(bool erro, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void avisar(bool erro, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_aviso, sizeof g_aviso, fmt, ap);
    va_end(ap);
    g_aviso_erro = erro;
    g_aviso_quadros = AVISO_QUADROS;
}

static void item(const char *texto, const char *sub, const char *etiqueta, CorEtiqueta cor, bool atual)
{
    if (g_n >= (int)(sizeof g_itens / sizeof g_itens[0]))
        return;
    Item *it = &g_itens[g_n++];
    snprintf(it->texto, sizeof it->texto, "%s", texto);
    snprintf(it->sub, sizeof it->sub, "%s", sub ? sub : "");
    snprintf(it->etiqueta, sizeof it->etiqueta, "%s", etiqueta ? etiqueta : "");
    it->cor = cor;
    it->atual = atual;
}

// ---------------------------------------------------------------- montar as listas

static void resumo_perfil(Perfil p, char *sai, size_t tam)
{
    IniPar v[32];
    int n = hoc_ler_perfil(p, modelo_arquivo(g_modelo), v, 32);
    if (n <= 0) {
        snprintf(sai, tam, "arquivo do perfil não encontrado");
        return;
    }
    const char *c = ini_valor(v, n, "handheld_cpu"), *g = ini_valor(v, n, "handheld_gpu");
    const char *dc = ini_valor(v, n, "docked_cpu"), *dg = ini_valor(v, n, "docked_gpu");
    if (dc && dg)
        snprintf(sai, tam, "CPU/GPU em MHz: portátil %s/%s · na base %s/%s", c ? c : "?", g ? g : "?", dc, dg);
    else
        snprintf(sai, tam, "CPU/GPU em MHz: portátil %s/%s", c ? c : "?", g ? g : "?");
}

// O RH-Emu está no cartão? A conta está ligada? Só a existência dos dois arquivos; o conta.txt nunca é aberto.
static void nuvem_olhar(void)
{
    char c[600];
    arq_sd(c, sizeof c, RHS_RHEMU_NRO);
    g_rhemu = arq_existe(c);
    arq_sd(c, sizeof c, RHS_RHEMU_CONTA);
    g_conta = arq_existe(c);
    arq_sd(c, sizeof c, RHS_RHEMU_RA_CONTA);
    g_conta_ra = arq_existe(c);
}

static void montar(void)
{
    g_n = 0;
    char sub[200];
    switch (g_tela) {
    case 1:
        if (g_n_todos) {
            snprintf(sub, sizeof sub, "%d %s de uma vez", g_n_todos, g_n_todos == 1 ? "tema" : "temas");
            item(RHS_TODOS_NOME, sub, NULL, ET_NENHUMA,
                 !g_est.tema[0] || strcmp(g_est.tema, RHS_TODOS_NOME) == 0);
        }
        for (int i = 0; i < g_n_temas; i++) {
            const char *rel = strstr(g_temas[i].caminho, "/themes/");
            snprintf(sub, sizeof sub, "%s", rel ? rel + 1 : g_temas[i].caminho);
            item(g_temas[i].nome, sub, NULL, ET_NENHUMA, strcmp(g_est.tema, g_temas[i].nome) == 0);
        }
        break;
    case 2: {
        Perfil atual = hoc_atual(modelo_arquivo(g_modelo));
        item("Original", "Clocks de fábrica", "Padrão", ET_VERDE, atual == PERFIL_ORIGINAL);
        if (modelo_arquivo(g_modelo)) {
            for (Perfil p = PERFIL_SEGURO; p < PERFIL_N; p++) {
                resumo_perfil(p, sub, sizeof sub);
                item(PERFIL_NOME[p], sub, NULL, ET_NENHUMA, atual == p);
            }
        }
        break;
    }
    case 3:
        item("Nenhum", "Álbum ou R em qualquer jogo abrem o RH Launcher", NULL, ET_NENHUMA, g_app_atual == 0);
        for (int i = 0; i < g_n_apps; i++) {
            snprintf(sub, sizeof sub, "ID %016" PRIX64, g_apps[i].id);
            item(g_apps[i].nome, sub, g_apps[i].demo ? "Demo" : NULL, ET_AMARELA, g_apps[i].id == g_app_atual);
        }
        break;
    case TELA_NUVEM:
        nuvem_olhar();
        if (g_rhemu)
            item(g_conta ? "Ver a conta no RH-Emu" : "Entrar com a conta do Google",
                 g_conta ? "A abre a página Nuvem do RH-Emu (Arquivos na nuvem, Sair da conta)"
                         : "A abre o RH-Emu direto na tela do QR",
                 g_conta ? "Conta ligada" : "Não ligada", g_conta ? ET_VERDE : ET_NENHUMA, false);
        break;   // sem o RH-Emu: sem item (o texto de `vazio` diz o que fazer)
    case TELA_CONQUISTAS:
        nuvem_olhar();
        if (g_rhemu)
            item(g_conta_ra ? "Ver a conta no RH-Emu" : "Entrar no RetroAchievements",
                 g_conta_ra ? "A abre a página Conquistas do RH-Emu (Conectado como..., Sair da conta)"
                            : "A abre o RH-Emu direto na página de entrar",
                 g_conta_ra ? "Conta ligada" : "Não ligada", g_conta_ra ? ET_VERDE : ET_NENHUMA, false);
        break;
    default: {
        // Fim: resumo (sem seleção)
        if (g_est.todos_n && !g_est.todos_antes[0]) {
            if (g_est.todos_ok == g_est.todos_n)
                snprintf(sub, sizeof sub, "Os %d temas entraram (aparecem depois de reiniciar)", g_est.todos_n);
            else
                snprintf(sub, sizeof sub, "%d de %d entraram; faltou: %s", g_est.todos_ok, g_est.todos_n,
                         g_est.todos_falhou);
            item("Temas", sub, "Reinicie", ET_AMARELA, false);
        } else if (g_est.tema[0])
            item("Tema", g_est.tema, "Enviado ao NXThemes", ET_AZUL, false);
        else
            item("Tema", "Pulado", NULL, ET_NENHUMA, false);
        if (g_est.perfil >= 0) {
            snprintf(sub, sizeof sub, "%s (%s)", PERFIL_NOME[g_est.perfil], modelo_nome(g_modelo));
            item("Perfil do Horizon OC", sub, "Vale agora", ET_VERDE, false);
        } else {
            Perfil p = hoc_atual(modelo_arquivo(g_modelo));
            snprintf(sub, sizeof sub, "Pulado (continua: %s)", p >= 0 ? PERFIL_NOME[p] : "personalizado");
            item("Perfil do Horizon OC", sub, NULL, ET_NENHUMA, false);
        }
        if (g_est.app_mudou && g_est.app_id) {
            snprintf(sub, sizeof sub, "%s (%016" PRIX64 ")", g_est.app_nome, g_est.app_id);
            item("App fixo", sub, "Reinicie", ET_AMARELA, false);
        } else if (g_est.app_mudou) {
            item("App fixo", "Nenhum (o Álbum abre o RH Launcher)", "Reinicie", ET_AMARELA, false);
        } else {
            uint64_t id = override_atual();
            if (id)
                snprintf(sub, sizeof sub, "Pulado (continua: %016" PRIX64 ")", id);
            else
                snprintf(sub, sizeof sub, "Pulado (continua: nenhum)");
            item("App fixo", sub, NULL, ET_NENHUMA, false);
        }
        nuvem_olhar();
        if (g_conta)
            item("Nuvem dos saves", "Conta do Google ligada no RH-Emu", "Conta ligada", ET_VERDE, false);
        else
            item("Nuvem dos saves", "Não ligada (depois: RH-Emu, − → Nuvem, ou RH Launcher → Ajustes)", "Não ligada",
                 ET_NENHUMA, false);
        if (g_conta_ra)
            item("Conquistas", "Conta do RetroAchievements ligada no RH-Emu", "Conta ligada", ET_VERDE, false);
        else
            item("Conquistas", "Não ligada (depois: RH-Emu, − → Conquistas, ou RH Launcher → Ajustes)", "Não ligada",
                 ET_NENHUMA, false);
        break;
    }
    }
    // seleção começa no item atual
    g_sel = g_tela == TELA_FIM ? -1 : 0;
    for (int i = 0; i < g_n && g_tela != TELA_FIM; i++)
        if (g_itens[i].atual) {
            g_sel = i;
            break;
        }
    g_topo = 0;
    if (g_sel >= TELA_LINHAS)
        g_topo = g_sel - TELA_LINHAS + 1;
}

void assist_ir(int tela)
{
    if (tela < 1) tela = 1;
    if (tela > TELA_FIM) tela = TELA_FIM;
    g_tela = tela;
    if (tela == 3 && g_n_apps == -2) {
        g_n_apps = sistema_listar_apps(g_apps, RHS_MAX_APPS);
        g_app_atual = override_atual();
    }
    montar();
    registro("tela %d", tela);
}

void assist_fim(void)
{
    // O RH Launcher cria "abrindo" antes de abrir o RH Setup sozinho. Apagado só quando o RH Setup
    // sai sem travar: se ele travar, o arquivo fica e o launcher não abre o RH Setup de novo sozinho.
    if (g_pelo_atalho)
        return;   // o "abrindo" é da primeira vez; aberto pelo atalho dos Ajustes não mexe nele
    char c[600];
    arq_sd(c, sizeof c, RHS_ABRINDO);
    remove(c);
}

int assist_tela(void)
{
    return g_tela;
}

// Os 5 temas do pack (RHS_TODOS_ARQ) que estão direto em /themes.
static void achar_todos(void)
{
    g_n_todos = 0;
    for (int k = 0; k < RHS_TODOS_N; k++) {
        g_todos[k] = -1;
        for (int i = 0; i < g_n_temas; i++) {
            const char *rel = strstr(g_temas[i].caminho, "/themes/");
            if (rel && strcasecmp(rel + 8, TODOS_ARQ[k]) == 0) {
                g_todos[k] = i;
                g_n_todos++;
                break;
            }
        }
    }
}

// Na volta do NXThemes: compara a firma de cada destino com a de antes (todos_antes, uma por tela,
// separadas por vírgula; "x" = tema não mandado). Entrou = o arquivo existe e mudou. Avisa e segue.
static void contar_todos(void)
{
    char antes[sizeof g_est.todos_antes];
    snprintf(antes, sizeof antes, "%s", g_est.todos_antes);
    char *salvo = NULL, *f = strtok_r(antes, ",", &salvo);
    int ok = 0, mandados = 0;
    g_est.todos_falhou[0] = '\0';
    for (int k = 0; k < RHS_TODOS_N && f; k++, f = strtok_r(NULL, ",", &salvo)) {
        if (strcmp(f, "x") == 0)
            continue;
        mandados++;
        char agora[64];
        arq_firma(TODOS_DEST[k], agora, sizeof agora);
        bool entrou = strcmp(agora, "-") != 0 && strcmp(agora, f) != 0;
        registro("tema %s (%s): %s", TODOS_ARQ[k], TODOS_TELA[k], entrou ? "entrou" : "não entrou");
        if (entrou) {
            ok++;
        } else {
            size_t u = strlen(g_est.todos_falhou);
            snprintf(g_est.todos_falhou + u, sizeof g_est.todos_falhou - u, "%s%s", u ? ", " : "", TODOS_TELA[k]);
        }
    }
    g_est.todos_n = mandados;
    g_est.todos_ok = ok;
    g_est.todos_antes[0] = '\0';   // já contado: não conta de novo
    g_est.tela = 2;
    if (!estado_gravar(&g_est))
        registro("ERRO ao gravar o estado");
    registro("instalar todos: %d de %d temas entraram", ok, mandados);
    if (ok == mandados)
        avisar(false, "Voltou do NXThemes: os %d temas entraram. O tema aparece depois de reiniciar o console. "
               "Passo 2: perfil do Horizon OC", ok);
    else if (ok)
        avisar(true, "Voltou do NXThemes: %d de %d temas entraram; não entrou: %s (instale depois pelo NXThemes). "
               "Os que entraram aparecem depois de reiniciar. Passo 2: perfil do Horizon OC", ok, mandados,
               g_est.todos_falhou);
    else
        avisar(true, "Nenhum tema entrou (o NXThemes foi fechado antes de instalar?). Instale depois pelo NXThemes "
               "ou pelo RH Setup. Passo 2: perfil do Horizon OC");
    g_aviso_quadros = AVISO_LONGO;
}

// voltou: 0 = abriu normal; TELA_NUVEM = voltou do RH-Emu com --voltou-da-nuvem; TELA_CONQUISTAS = com --voltou-das-conquistas.
static void iniciar(int voltou)
{
    estado_ler(&g_est);
    int tela = voltou ? voltou : g_est.tela;
    if (tela < 1 || tela > TELA_FIM)
        tela = 1;
    if (g_est.concluido && !voltou) {
        // Aberto de novo pela lista do RH Launcher: começa do zero.
        Estado novo;
        memset(&novo, 0, sizeof novo);
        novo.perfil = -2;
        novo.concluido = true;   // fechar no meio não faz o RH Launcher abrir o RH Setup sozinho
        g_est = novo;
        tela = 1;
    }
    g_modelo = sistema_modelo();
    snprintf(g_canto, sizeof g_canto, "%s", modelo_nome(g_modelo));
    g_n_temas = listar_temas(g_temas, RHS_MAX_TEMAS);
    achar_todos();
    if (!achar_nro(RHS_NXTHEMES_ARQ, g_nxthemes, sizeof g_nxthemes))
        g_nxthemes[0] = '\0';
    registro("início: tela %d, concluido=%d, %d temas (%d do pack), NXThemes %s, modelo %s", tela, g_est.concluido,
             g_n_temas, g_n_todos, g_nxthemes[0] ? g_nxthemes : "não encontrado", modelo_nome(g_modelo));
    if (tela == 2 && g_est.todos_n && g_est.todos_antes[0])
        contar_todos();
    else if (tela == 2 && g_est.tema[0])
        avisar(false, "Voltou do NXThemes. Passo 2: perfil do Horizon OC");
    if (voltou == TELA_NUVEM) {
        // Voltou do RH-Emu (D43-2): com a conta ligada, segue para o passo das conquistas (D44-1); sem, fica no passo (A tenta
        // de novo, X pula).
        nuvem_olhar();
        registro("voltou do RH-Emu: conta %s", g_conta ? "ligada" : "não ligada");
        if (g_conta) {
            avisar(false, "Voltou do RH-Emu: conta do Google ligada. Passo 5: conquistas");
            tela = TELA_CONQUISTAS;
        } else {
            avisar(true, "Voltou do RH-Emu: a conta não foi ligada. A tenta de novo; X pula");
        }
        g_aviso_quadros = AVISO_LONGO;
    } else if (voltou == TELA_CONQUISTAS) {
        // Voltou do RH-Emu (D44-1): com a conta do RetroAchievements, o fim; sem, fica no passo.
        nuvem_olhar();
        registro("voltou do RH-Emu (conquistas): conta %s", g_conta_ra ? "ligada" : "não ligada");
        if (g_conta_ra) {
            avisar(false, "Voltou do RH-Emu: conta do RetroAchievements ligada");
            tela = TELA_FIM;
        } else {
            avisar(true, "Voltou do RH-Emu: a conta do RetroAchievements não foi ligada. A tenta de novo; X pula");
        }
        g_aviso_quadros = AVISO_LONGO;
    }
    assist_ir(tela);
}

void assist_iniciar(void)
{
    g_pelo_atalho = false;
    iniciar(0);
}

void assist_voltou_da_nuvem(void)
{
    g_pelo_atalho = false;
    iniciar(TELA_NUVEM);
}

void assist_voltou_das_conquistas(void)
{
    g_pelo_atalho = false;
    iniciar(TELA_CONQUISTAS);
}

// ---------------------------------------------------------------- ações

static void salvar_estado(void)
{
    g_est.tela = g_tela;
    if (!estado_gravar(&g_est))
        registro("ERRO ao gravar o estado");
}

// Monta o argv do NXThemes: "<nro> installtheme=<caminho>" com "(_)" no lugar dos espaços
// (formato aceito pelo NXThemes 3.0.2, GetArgsInstallList em SwitchThemesNX/source/main.cpp).
// Vários temas (D3-83): "installtheme=<a>,<b>,..." (o NXThemes separa por vírgula).
static bool argv_nxthemes_lista(const char *const *temas, int n, char *argv, size_t tam)
{
    char conv[1200];
    size_t j = 0;
    for (int i = 0; i < n; i++) {
        if (i && j + 1 < sizeof conv)
            conv[j++] = ',';
        for (const char *p = temas[i]; *p; p++) {
            if (*p == ',' || *p == '"' || j + 4 >= sizeof conv)
                return false;
            if (*p == ' ') {
                memcpy(conv + j, "(_)", 3);
                j += 3;
            } else {
                conv[j++] = *p;
            }
        }
    }
    conv[j] = '\0';
    int r = strchr(g_nxthemes, ' ') ? snprintf(argv, tam, "\"%s\" installtheme=%s", g_nxthemes, conv)
                                    : snprintf(argv, tam, "%s installtheme=%s", g_nxthemes, conv);
    return r > 0 && (size_t)r < tam;
}

static bool argv_nxthemes(const char *tema, char *argv, size_t tam)
{
    char conv[700];
    size_t j = 0;
    for (const char *p = tema; *p && j + 4 < sizeof conv; p++) {
        if (*p == ',' || *p == '"')
            return false;
        if (*p == ' ') {
            memcpy(conv + j, "(_)", 3);
            j += 3;
        } else {
            conv[j++] = *p;
        }
    }
    conv[j] = '\0';
    if (strchr(g_nxthemes, ' '))
        snprintf(argv, tam, "\"%s\" installtheme=%s", g_nxthemes, conv);
    else
        snprintf(argv, tam, "%s installtheme=%s", g_nxthemes, conv);
    return true;
}

static AsResultado abrir_nxthemes(const char *argv)
{
    // Volta para o passo 2 quando o NXThemes fechar (o RH Launcher abre o RH Setup de novo).
    g_est.concluido = false;
    g_tela = 2;
    salvar_estado();
    if (!sistema_abrir_nro(g_nxthemes, argv)) {
        g_est.concluido = true;
        g_est.todos_n = 0;
        g_est.todos_antes[0] = '\0';
        g_tela = 1;
        salvar_estado();
        avisar(true, "Não deu para abrir o NXThemes: abra pelo RH Launcher");
        return AS_CONTINUA;
    }
    return AS_ABRIR;
}

// Passo 4 (D43-1): o RH-Emu abre direto na tela da nuvem e, ao sair, abre o RH Setup de novo (--voltou-da-nuvem). Fica
// concluido=0 enquanto isso: se o RH-Emu fechar de outro jeito, o RH Launcher abre o RH Setup de novo neste passo.
// `args`: RHS_RHEMU_ARGS_NUVEM (passo 4), RHS_RHEMU_ARGS_RA (passo 5, D44-1) ou RHS_RHEMU_ARGS_NUVEM_RHL. Inteiros no .nro,
// como o conferir.py do pack procura (D44-5).
static bool abrir_rhemu(const char *args)
{
    char nro[600], argv[800];
    arq_sd(nro, sizeof nro, RHS_RHEMU_NRO);
    snprintf(argv, sizeof argv, strchr(nro, ' ') ? "\"%s\" %s" : "%s %s", nro, args);
    return sistema_abrir_nro(nro, argv);
}

static AsResultado abrir_no_rhemu(int tela, const char *o_que, const char *ajuste)
{
    bool antes = g_est.concluido;
    g_est.concluido = false;
    g_tela = tela;
    salvar_estado();
    if (!abrir_rhemu(o_que)) {
        g_est.concluido = antes;
        salvar_estado();
        avisar(true, "Não deu para abrir o RH-Emu: entre depois pelo RH Launcher → Ajustes → %s", ajuste);
        return AS_CONTINUA;
    }
    registro("abrindo o RH-Emu (%s)", o_que);
    return AS_ABRIR;
}

// --nuvem de um RH Launcher antigo (D43-4): vai direto ao RH-Emu, que volta para o RH Launcher. Sem o RH-Emu, o
// assistente abre no passo da nuvem, que diz o que falta.
AsResultado assist_so_nuvem(void)
{
    nuvem_olhar();
    registro("início: --nuvem (atalho antigo dos Ajustes): RH-Emu %s", g_rhemu ? "no cartão" : "não está no cartão");
    if (g_rhemu && abrir_rhemu(RHS_RHEMU_ARGS_NUVEM_RHL)) {
        g_pelo_atalho = true;
        return AS_ABRIR;
    }
    iniciar(0);
    g_pelo_atalho = true;
    assist_ir(TELA_NUVEM);
    return AS_CONTINUA;
}

// "Instalar todos os temas": os do pack que estão em /themes, cada um na sua tela, por cima do que estiver.
static AsResultado aplicar_todos(void)
{
    const char *caminhos[RHS_TODOS_N];
    int n = 0;
    char antes[sizeof g_est.todos_antes] = "";
    for (int k = 0; k < RHS_TODOS_N; k++) {
        char firma[64] = "x";
        if (g_todos[k] >= 0) {
            caminhos[n++] = g_temas[g_todos[k]].caminho;
            arq_firma(TODOS_DEST[k], firma, sizeof firma);
        }
        size_t u = strlen(antes);
        snprintf(antes + u, sizeof antes - u, "%s%s", k ? "," : "", firma);
    }
    char argv[1600];
    if (!n || !argv_nxthemes_lista(caminhos, n, argv, sizeof argv)) {
        avisar(true, "Não deu para montar a lista de temas (nome com vírgula ou aspas?)");
        return AS_CONTINUA;
    }
    snprintf(g_est.tema, sizeof g_est.tema, "%s", RHS_TODOS_NOME);
    g_est.todos_n = n;
    g_est.todos_ok = 0;
    g_est.todos_falhou[0] = '\0';
    snprintf(g_est.todos_antes, sizeof g_est.todos_antes, "%s", antes);
    registro("instalar todos: %d temas mandados ao NXThemes", n);
    return abrir_nxthemes(argv);
}

static AsResultado aplicar_tema(void)
{
    const Tema *t = &g_temas[g_sel - (g_n_todos ? 1 : 0)];
    char argv[1400];
    if (!argv_nxthemes(t->caminho, argv, sizeof argv)) {
        avisar(true, "O nome do arquivo tem vírgula ou aspas: renomeie o tema e tente de novo");
        return AS_CONTINUA;
    }
    snprintf(g_est.tema, sizeof g_est.tema, "%s", t->nome);
    g_est.todos_n = 0;
    g_est.todos_antes[0] = '\0';
    return abrir_nxthemes(argv);
}

static void aplicar_perfil(void)
{
    Perfil p = (Perfil)g_sel;
    if (!hoc_aplicar(p, modelo_arquivo(g_modelo))) {
        avisar(true, "Não deu para gravar o perfil %s (veja switch/rhsetup/log.txt)", PERFIL_NOME[p]);
        montar();
        return;
    }
    g_est.perfil = p;
    avisar(false, "Perfil %s gravado: vale agora, sem reiniciar", PERFIL_NOME[p]);
    assist_ir(3);
}

static void aplicar_app(void)
{
    uint64_t id = g_sel == 0 ? 0 : g_apps[g_sel - 1].id;
    if (!override_gravar(id)) {
        avisar(true, "Não deu para gravar o override_config.ini (veja switch/rhsetup/log.txt)");
        return;
    }
    g_app_atual = id;
    g_est.app_mudou = true;
    g_est.app_id = id;
    snprintf(g_est.app_nome, sizeof g_est.app_nome, "%s", id ? g_apps[g_sel - 1].nome : "");
    avisar(false, id ? "App fixo gravado: vale depois de reiniciar" : "Sem app fixo: vale depois de reiniciar");
    assist_ir(4);
}

static AsResultado concluir(void)
{
    g_est.concluido = true;
    g_est.app_mudou = false;
    g_tela = 1;
    salvar_estado();
    registro("concluído");
    return AS_SAIR;
}

AsResultado assist_entrada(const Teclas *k)
{
    if (g_dialogo) {
        if (k->esq || k->dir || k->cima || k->baixo)
            g_dlg_sel ^= 1;
        if (k->b) {
            g_dialogo = false;
        } else if (k->a) {
            g_dialogo = false;
            if (g_dlg_sel == 0) {
                if (g_dlg_tipo == DLG_TEMA)
                    return aplicar_tema();
                if (g_dlg_tipo == DLG_TODOS)
                    return aplicar_todos();
                return concluir();
            }
        }
        return AS_CONTINUA;
    }
    if (k->mais) {
        g_dialogo = true;
        g_dlg_tipo = DLG_SAIR;
        g_dlg_sel = 1;
        snprintf(g_dlg_texto, sizeof g_dlg_texto,
                 "O que já foi escolhido fica gravado. O RH Setup não abre mais sozinho: para abrir de novo, "
                 "escolha RH Setup na lista do RH Launcher.");
        return AS_CONTINUA;
    }
    // andar na lista
    if (g_tela != TELA_FIM && g_n) {
        int passo = 0;
        if (k->cima) passo = -1;
        if (k->baixo) passo = 1;
        if (k->esq) passo = -TELA_LINHAS;
        if (k->dir) passo = TELA_LINHAS;
        if (passo) {
            if (passo == 1 && g_sel == g_n - 1)
                g_sel = 0;
            else if (passo == -1 && g_sel == 0)
                g_sel = g_n - 1;
            else
                g_sel += passo;
            if (g_sel < 0) g_sel = 0;
            if (g_sel > g_n - 1) g_sel = g_n - 1;
            if (g_sel < g_topo) g_topo = g_sel;
            if (g_sel >= g_topo + TELA_LINHAS) g_topo = g_sel - TELA_LINHAS + 1;
        }
    }
    if (k->b && g_tela > 1) {
        assist_ir(g_tela - 1);
        return AS_CONTINUA;
    }
    if (k->x && g_tela < TELA_FIM) {
        registro("tela %d pulada", g_tela);
        assist_ir(g_tela + 1);
        return AS_CONTINUA;
    }
    if (!k->a)
        return AS_CONTINUA;
    switch (g_tela) {
    case 1:
        if (!g_n_temas) {
            avisar(true, "Nenhum tema no microSD: mande um pelo RH Transfer ou aperte X para pular");
        } else if (!g_nxthemes[0]) {
            avisar(true, "NXThemes Installer não encontrado em /switch/: veja o passo a passo ao lado");
        } else if (g_n_todos && g_sel == 0) {
            g_dialogo = true;
            g_dlg_tipo = DLG_TODOS;
            g_dlg_sel = 0;
            snprintf(g_dlg_texto, sizeof g_dlg_texto,
                     "Abrir o NXThemes Installer com os %d temas de uma vez? Cada um vai para a sua tela, por cima "
                     "do tema que estiver lá. No NXThemes, aperte + para instalar; no fim, escolha \"Exit to "
                     "homebrew launcher\": o RH Setup continua no passo 2 e mostra quantos entraram.",
                     g_n_todos);
        } else {
            g_dialogo = true;
            g_dlg_tipo = DLG_TEMA;
            g_dlg_sel = 0;
            snprintf(g_dlg_texto, sizeof g_dlg_texto,
                     "Abrir o NXThemes Installer para instalar \"%s\"? Quando ele terminar, saia dele: o "
                     "RH Setup continua no passo 2.",
                     g_temas[g_sel - (g_n_todos ? 1 : 0)].nome);
        }
        break;
    case 2:
        aplicar_perfil();
        break;
    case 3:
        if (g_n_apps < 0 && g_sel > 0)
            break;
        aplicar_app();
        break;
    case TELA_NUVEM:
        if (!g_rhemu) {
            avisar(true, "O RH-Emu não está no cartão: X pula este passo");
            break;
        }
        return abrir_no_rhemu(TELA_NUVEM, RHS_RHEMU_ARGS_NUVEM, "Nuvem do RH-Emu");
    case TELA_CONQUISTAS:
        if (!g_rhemu) {
            avisar(true, "O RH-Emu não está no cartão: X pula este passo");
            break;
        }
        return abrir_no_rhemu(TELA_CONQUISTAS, RHS_RHEMU_ARGS_RA, "Conquistas do RH-Emu");
    default:
        return concluir();
    }
    return AS_CONTINUA;
}

// ---------------------------------------------------------------- vista

static const char *texto_tela(void)
{
    switch (g_tela) {
    case 1:
        if (!g_nxthemes[0])
            return "O NXThemes Installer não está no microSD (/switch/NXThemesInstaller.nro).\n\n"
                   "Para aplicar um tema à mão:\n"
                   "1. Ponha o NXThemesInstaller.nro em /switch/ (vem no RH Pack).\n"
                   "2. Abra o NXThemes Installer pelo RH Launcher.\n"
                   "3. Na aba Themes, escolha o arquivo .nxtheme e aperte A.\n"
                   "4. Reinicie o console quando ele pedir.\n\n"
                   "X pula este passo.";
        if (!g_n_temas)
            return "Para mandar um tema:\n"
                   "1. Abra o RH Transfer (fixo no topo do RH Launcher).\n"
                   "2. No PC ou no celular, abra o endereço que aparece na tela e digite o código.\n"
                   "3. Escolha o destino \"Temas\" e envie o arquivo .nxtheme.\n"
                   "4. Abra o RH Setup de novo pela lista do RH Launcher.\n\n"
                   "Só .nxtheme (o RH Pack não aceita .szs). X pula este passo.";
        if (g_n_todos)
            return "A primeira opção instala os 5 temas TOTK Pattern de uma vez, cada um na sua tela. "
                   "Ou escolha um só.\n\n"
                   "No NXThemes, aperte +; no fim, \"Exit to homebrew launcher\": o RH Setup segue no "
                   "passo 2 e diz quantos entraram.\n\n"
                   "Os temas aparecem depois de reiniciar. X pula.";
        return "Escolha um tema e aperte A: o NXThemes Installer abre já instalando o tema.\n\n"
               "Quando ele terminar, saia dele (botão +): o RH Launcher volta e o RH Setup continua no "
               "passo 2.\n\n"
               "O tema aparece depois de reiniciar o console (o NXThemes oferece reiniciar).\n\n"
               "Mais temas: RH Transfer, destino \"Temas\".";
    case 2:
        if (!modelo_arquivo(g_modelo)) {
            snprintf(g_texto, sizeof g_texto,
                     "Os perfis do RH Pack são para o Switch OLED e o Switch Lite. Este console (%s) fica no "
                     "Original.\n\nO undervolt e o hoc.kip não mudam.",
                     modelo_nome(g_modelo));
            return g_texto;
        }
        snprintf(g_texto, sizeof g_texto,
                 "O perfil muda os clocks máximos que o Horizon OC usa em todos os jogos. Vale na hora, sem "
                 "reiniciar.\n\n"
                 "Original: clocks de fábrica.\n"
                 "Seguro: um pouco mais de CPU e GPU.\n"
                 "Desempenho: o máximo do RH Pack para o %s.\n\n"
                 "O undervolt e o hoc.kip não mudam.\n\n"
                 "Para trocar depois: RH Perfis no Ultrahand (L + baixo + R3) ou o RH Setup de novo.",
                 modelo_nome(g_modelo));
        return g_texto;
    case 3:
        if (g_n_apps < 0)
            return "Não deu para ler a lista de jogos instalados (veja switch/rhsetup/log.txt).\n\n"
                   "\"Nenhum\" ainda funciona; X pula este passo.";
        return "Segure R ao abrir qualquer jogo para abrir o RH Launcher com a memória cheia; abrir o Álbum "
               "abre o RH Launcher em modo applet; segurando R no Álbum, abre o Álbum de verdade.\n\n"
               "O app fixo abre o RH Launcher com a memória cheia sem segurar nada (segurando R, o jogo "
               "abre normal). Use uma demo grátis.\n\n"
               "Vale depois de reiniciar o console.";
    case TELA_NUVEM:
        return "Nuvem dos saves: entre com a sua conta do Google pelo QR.\n\n"
               "A abre o RH-Emu direto na tela do QR: aponte a câmera do celular, digite o código e escolha a "
               "conta. Depois ele volta para cá sozinho.\n\n"
               "Os saves, os estados e os ajustes do RH-Emu vão para o seu Google Drive.\n\n"
               "X pula. Depois: RH-Emu, − → Nuvem, ou RH Launcher → Ajustes → Nuvem do RH-Emu.";
    case TELA_CONQUISTAS:
        return "Conquistas: entre com a sua conta do RetroAchievements.\n\n"
               "A abre o RH-Emu na página de entrar: o nome de usuário (não o e-mail) e a senha, pelo console ou "
               "pelo celular. Depois ele volta para cá.\n\n"
               "O RH-Emu guarda só a autorização do site, nunca a senha.\n\n"
               "X pula. Depois: RH-Emu, − → Conquistas, ou RH Launcher → Ajustes.";
    default:
        snprintf(g_texto, sizeof g_texto,
                 "Pronto!\n\n%s"
                 "Para mudar alguma coisa depois, abra o RH Setup pela lista do RH Launcher.\n\n"
                 "A conclui e volta para o RH Launcher.",
                 g_est.app_mudou ? "Reinicie o console para o app fixo valer.\n\n" : "");
        return g_texto;
    }
}

void assist_vista(Vista *v)
{
    static const char *const TITULO[TELA_FIM] = { "Tema", "Perfil do Horizon OC", "App fixo", "Nuvem dos saves",
                                                  "Conquistas", "Tudo pronto" };
    memset(v, 0, sizeof *v);
    v->passo = g_tela;
    v->titulo = TITULO[g_tela - 1];
    v->texto = texto_tela();
    v->itens = g_itens;
    v->n = g_n;
    v->sel = g_sel;
    v->topo = g_topo;
    v->canto = g_canto;
    if (g_tela == 1 && !g_n_temas)
        v->vazio = "Nenhum tema .nxtheme na pasta themes do microSD.";
    if (g_tela == TELA_NUVEM && !g_rhemu)
        v->vazio = "O RH-Emu não está no cartão (switch/rhemu/rhemu.nro), e a nuvem dos saves é dele.\n\n"
                   "X pula este passo. Com o RH-Emu no cartão (RH Launcher → RH Updater), entre depois pelo "
                   "RH Launcher → Ajustes → Nuvem do RH-Emu.";
    if (g_tela == TELA_CONQUISTAS && !g_rhemu)
        v->vazio = "O RH-Emu não está no cartão (switch/rhemu/rhemu.nro), e as conquistas são dele.\n\n"
                   "X pula este passo. Com o RH-Emu no cartão (RH Launcher → RH Updater), entre depois pelo "
                   "RH Launcher → Ajustes → Conquistas do RH-Emu.";
    if (g_aviso_quadros > 0) {
        v->aviso = g_aviso;
        v->aviso_erro = g_aviso_erro;
        g_aviso_quadros--;
    }
    switch (g_tela) {
    case 1: v->botao_a = (g_n_temas && g_nxthemes[0]) ? (g_n_todos && g_sel == 0 ? "Instalar" : "Aplicar") : NULL; break;
    case 2: v->botao_a = "Escolher"; break;
    case 3: v->botao_a = "Escolher"; break;
    case TELA_NUVEM: v->botao_a = !g_rhemu ? NULL : g_conta ? "Ver no RH-Emu" : "Entrar pelo QR"; break;
    case TELA_CONQUISTAS: v->botao_a = !g_rhemu ? NULL : g_conta_ra ? "Ver no RH-Emu" : "Entrar"; break;
    default: v->botao_a = "Concluir"; break;
    }
    v->pular = g_tela < TELA_FIM;
    v->voltar = g_tela > 1;
    if (g_dialogo) {
        v->dialogo = true;
        v->dlg_sel = g_dlg_sel;
        v->dlg_texto = g_dlg_texto;
        if (g_dlg_tipo == DLG_TODOS) {
            v->dlg_titulo = "Instalar todos os temas";
            v->dlg_sim = "Abrir o NXThemes";
            v->dlg_nao = "Voltar";
        } else if (g_dlg_tipo == DLG_TEMA) {
            v->dlg_titulo = "Aplicar o tema";
            v->dlg_sim = "Abrir o NXThemes";
            v->dlg_nao = "Voltar";
        } else {
            v->dlg_titulo = "Sair do RH Setup?";
            v->dlg_sim = "Sair";
            v->dlg_nao = "Continuar";
        }
    }
}
