// RH Setup — as telas do assistente.
//
// 1 Tema · 2 Perfil do Horizon OC · 3 App fixo · 4 Fim. Cada tela pode ser pulada (X); B volta.
// O estado (tela e escolhas) fica em switch/rhsetup/estado.ini: ao abrir o NXThemes o RH Setup
// sai, e o RH Launcher abre o RH Setup de novo na tela 2 quando o NXThemes fecha (concluido=0).
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "arquivos.h"
#include "assistente.h"
#include "config.h"
#include "registro.h"
#include "sistema.h"

#define AVISO_QUADROS 180   // ~3 s a 60 quadros por segundo

static Estado g_est;
static Modelo g_modelo;
static int    g_tela = 1;

static Tema   g_temas[RHS_MAX_TEMAS];
static int    g_n_temas;
static char   g_nxthemes[512];         // caminho do NXThemesInstaller.nro ("" = não achou)

static AppInstalado g_apps[RHS_MAX_APPS];
static int    g_n_apps = -2;           // -2 = ainda não listou; -1 = erro do ns
static uint64_t g_app_atual;

static Item   g_itens[RHS_MAX_APPS + 1];
static int    g_n;
static int    g_sel, g_topo;

static char   g_aviso[300];
static bool   g_aviso_erro;
static int    g_aviso_quadros;

static bool   g_dialogo;
static int    g_dlg_sel;
static enum { DLG_TEMA, DLG_SAIR } g_dlg_tipo;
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

static void montar(void)
{
    g_n = 0;
    char sub[200];
    switch (g_tela) {
    case 1:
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
        item("Nenhum", "Só o Álbum abre o RH Launcher", NULL, ET_NENHUMA, g_app_atual == 0);
        for (int i = 0; i < g_n_apps; i++) {
            snprintf(sub, sizeof sub, "ID %016" PRIX64, g_apps[i].id);
            item(g_apps[i].nome, sub, g_apps[i].demo ? "Demo" : NULL, ET_AMARELA, g_apps[i].id == g_app_atual);
        }
        break;
    default: {
        // Fim: resumo (sem seleção)
        if (g_est.tema[0])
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
        break;
    }
    }
    // seleção começa no item atual
    g_sel = g_tela == 4 ? -1 : 0;
    for (int i = 0; i < g_n && g_tela != 4; i++)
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
    if (tela > 4) tela = 4;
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
    char c[600];
    arq_sd(c, sizeof c, RHS_ABRINDO);
    remove(c);
}

int assist_tela(void)
{
    return g_tela;
}

void assist_iniciar(void)
{
    estado_ler(&g_est);
    int tela = g_est.tela;
    if (g_est.concluido) {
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
    if (!achar_nro(RHS_NXTHEMES_ARQ, g_nxthemes, sizeof g_nxthemes))
        g_nxthemes[0] = '\0';
    registro("início: tela %d, concluido=%d, %d temas, NXThemes %s, modelo %s", tela, g_est.concluido, g_n_temas,
             g_nxthemes[0] ? g_nxthemes : "não encontrado", modelo_nome(g_modelo));
    if (tela == 2 && g_est.tema[0])
        avisar(false, "Voltou do NXThemes. Passo 2: perfil do Horizon OC");
    assist_ir(tela);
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

static AsResultado aplicar_tema(void)
{
    const Tema *t = &g_temas[g_sel];
    char argv[1400];
    if (!argv_nxthemes(t->caminho, argv, sizeof argv)) {
        avisar(true, "O nome do arquivo tem vírgula ou aspas: renomeie o tema e tente de novo");
        return AS_CONTINUA;
    }
    // Volta para o passo 2 quando o NXThemes fechar (o RH Launcher abre o RH Setup de novo).
    snprintf(g_est.tema, sizeof g_est.tema, "%s", t->nome);
    g_est.concluido = false;
    g_tela = 2;
    salvar_estado();
    if (!sistema_abrir_nro(g_nxthemes, argv)) {
        g_est.concluido = true;
        g_tela = 1;
        salvar_estado();
        avisar(true, "Não deu para abrir o NXThemes: abra pelo RH Launcher");
        return AS_CONTINUA;
    }
    return AS_ABRIR;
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
    if (g_tela != 4 && g_n) {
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
    if (k->x && g_tela < 4) {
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
        } else {
            g_dialogo = true;
            g_dlg_tipo = DLG_TEMA;
            g_dlg_sel = 0;
            snprintf(g_dlg_texto, sizeof g_dlg_texto,
                     "Abrir o NXThemes Installer para instalar \"%s\"? Quando ele terminar, saia dele: o "
                     "RH Setup continua no passo 2.",
                     g_temas[g_sel].nome);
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
        return "O app fixo é a porta de entrada do homebrew com a memória cheia, para apps pesados "
               "(emuladores, ports).\n\n"
               "Abrindo o app fixo, entra o RH Launcher com a memória cheia.\n"
               "Segurando R ao abrir, o jogo abre normal.\n\n"
               "Sugestão: use uma demo grátis, assim nenhum jogo seu fica preso.\n\n"
               "Vale depois de reiniciar o console.";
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
    static const char *const TITULO[4] = { "Tema", "Perfil do Horizon OC", "App fixo", "Tudo pronto" };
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
    if (g_aviso_quadros > 0) {
        v->aviso = g_aviso;
        v->aviso_erro = g_aviso_erro;
        g_aviso_quadros--;
    }
    switch (g_tela) {
    case 1: v->botao_a = (g_n_temas && g_nxthemes[0]) ? "Aplicar" : NULL; break;
    case 2: v->botao_a = "Escolher"; break;
    case 3: v->botao_a = "Escolher"; break;
    default: v->botao_a = "Concluir"; break;
    }
    v->pular = g_tela < 4;
    v->voltar = g_tela > 1;
    if (g_dialogo) {
        v->dialogo = true;
        v->dlg_sel = g_dlg_sel;
        v->dlg_texto = g_dlg_texto;
        if (g_dlg_tipo == DLG_TEMA) {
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
