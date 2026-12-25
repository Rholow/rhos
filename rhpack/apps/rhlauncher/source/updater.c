// RH Updater — estado da aba, procura de versões, instalação dos componentes e firmware.
//
// A tela (thread principal) só lê uma cópia do estado (updater_vista) e manda pedidos; o
// trabalho de rede e de microSD roda numa thread (pthread) com um pedido por vez.
//
// Regras de segurança (E5-x em docs/decisoes-v0.1.md):
// - só releases estáveis (/releases/latest; Atmosphère e Horizon OC só na versão aprovada pela
//   última release do RH Pack, porque o Horizon OC é recompilado para cada Atmosphère);
// - as partes do RH vêm do repositório do fonte-rh.ini; se o console não o enxerga (privado), elas
//   vêm pelo zip da release e a combinação aprovada é a que já está instalada (C9-1);
// - nada de chaves, firmware, sigpatches ou jogos (regras.c), item recusado no updater.ini;
// - payload.bin, update.bin, reboot_payload.bin, nyx.bin, .bso, hbmenu.nro e hoc.kip só vêm do RH,
//   e os payloads precisam da marca RHBT (o hekate oficial só vai para bootloader/payloads/);
// - arquivos de configuração que já existem não são trocados (preservar= no updater.ini).
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "config.h"
#include "firmware.h"
#include "github.h"
#include "rede.h"
#include "registro.h"
#include "regras.h"
#include "sistema.h"
#include "updater.h"
#include "meusapps.h"
#include "util.h"
#include "zipx.h"

#define ATMOSPHERE_LISTA 30   // releases do Atmosphère lidas para as notas de firmware
#define CONTA_REINICIO   5

typedef enum { JOB_NENHUM = 0, JOB_PROCURAR, JOB_ATUALIZAR, JOB_FW_PEDIDO, JOB_FW_INSTALAR, JOB_FW_PREPARAR } Job;
typedef enum { ACAO_NENHUMA = 0, ACAO_TUDO, ACAO_AMS_MESMO_ASSIM, ACAO_FW_COPIAR, ACAO_FW_PREPARAR } Acao;

// O console enxerga as releases do RH Pack?
typedef enum {
    FONTE_OK = 0,
    FONTE_ZIP,      // não (privado, sem release, endereço vazio ou inválido): só pelo zip
    FONTE_FALHA,    // não deu agora (sem rede, limite de pedidos): tente de novo
} Fonte;

// Release achada para cada componente (só a thread mexe).
typedef struct {
    bool      ok;
    GhRelease rel;
} Alvo;

static struct {
    pthread_mutex_t mtx;
    pthread_cond_t  cond;
    pthread_t       thr;
    bool            thr_ok, sair;
    Job             job;
    bool            job_lista[UPD_MAX_COMP];
    bool            ocupado;
    bool            cancelar;
    bool            reiniciar_agora;

    UpdaterIni      ini;
    Versoes         ver;
    bool            modo_applet;
    UpdVista        v;               // estado mostrado
    Acao            acao_pergunta;
    int             acao_comp;
    char            aviso[300];
    bool            aviso_erro, tem_aviso;
    bool            reabrir;
    bool            entrou;
    bool            aviso_preparado_mostrado;

    // da procura (só a thread escreve; lido com o lock)
    Alvo            alvo[UPD_MAX_COMP];
    bool            no_aprovado[UPD_MAX_COMP];   // já está na versão aprovada (não segura o grupo)
    Fonte           fonte;
    char            fonte_txt[200];  // por que não deu para ler (FONTE_ZIP e FONTE_FALHA)
    bool            aprov_falha;     // a lista existe, mas não deu para baixar agora
    bool            tem_aprovados;
    char            aprov_nome[UPD_MAX_COMP][64];
    char            aprov_tag[UPD_MAX_COMP][48];
    int             n_aprov;
    char            aprov_pkg1_max[16];
    GhRelease       rel_rh;          // última release do RH: uma consulta só para todas as partes
    bool            tem_rel_rh;
    uint32_t        ams_fw_max_inst, ams_fw_max_alvo;
    uint32_t        emu_num;
    SysNand         sys;
    FwCopiado       copiado;
} G = { .mtx = PTHREAD_MUTEX_INITIALIZER, .cond = PTHREAD_COND_INITIALIZER };

static void trancar(void) { pthread_mutex_lock(&G.mtx); }
static void soltar(void) { pthread_mutex_unlock(&G.mtx); }

static void avisar(bool erro, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void avisar(bool erro, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(G.aviso, sizeof G.aviso, fmt, ap);
    va_end(ap);
    G.aviso_erro = erro;
    G.tem_aviso = true;
}

// Janela (chamar com o lock).
static void janela(DlgTipo tipo, const char *titulo, const char *texto, const char *ok, const char *nao, int sel)
{
    G.v.dlg = tipo;
    snprintf(G.v.dlg_titulo, sizeof G.v.dlg_titulo, "%s", titulo ? titulo : "");
    snprintf(G.v.dlg_texto, sizeof G.v.dlg_texto, "%s", texto ? texto : "");
    snprintf(G.v.dlg_ok, sizeof G.v.dlg_ok, "%s", ok ? ok : "OK");
    snprintf(G.v.dlg_nao, sizeof G.v.dlg_nao, "%s", nao ? nao : "");
    G.v.dlg_sel = sel;
}

static void passo(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void passo(const char *fmt, ...)
{
    trancar();
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(G.v.passo, sizeof G.v.passo, fmt, ap);
    va_end(ap);
    G.v.feito = G.v.total = 0;
    soltar();
    registro("updater: %s", G.v.passo);
}

static void progresso(uint64_t feito, uint64_t total)
{
    trancar();
    G.v.feito = feito;
    G.v.total = total;
    soltar();
}

static bool cancelado(void)
{
    trancar();
    bool c = G.cancelar;
    soltar();
    return c;
}

static int indice_de(const Componente *c)
{
    return (int)(c - G.ini.c);
}

// ------------------------------------------------------------------ arquivos pendentes

// Arquivos em uso não podem ser trocados: ficam como <arquivo>.rhnovo e são trocados na
// próxima vez que o launcher abre (depois do reinício).
static void pendente_anotar(const char *rel)
{
    char p[512];
    util_sd(p, sizeof p, RHL_PENDENTES);
    FILE *f = fopen(p, "a");
    if (f) {
        fprintf(f, "arquivo=%s\n", rel);
        fclose(f);
    }
    registro("em uso, fica para depois do reinício: %s", rel);
}

static void pendentes_terminar(void)
{
    char p[512];
    util_sd(p, sizeof p, RHL_PENDENTES);
    char *t = util_ler(p, NULL, 256 * 1024);
    if (!t)
        return;
    char resto[8192] = "";
    size_t nr = 0;
    char secao[32] = "";
    char *salvo = NULL;
    for (char *l = strtok_r(t, "\n", &salvo); l; l = strtok_r(NULL, "\n", &salvo)) {
        char *k, *v;
        if (!util_ini_linha(l, &k, &v, secao, sizeof secao) || strcmp(k, "arquivo") || !regras_caminho_seguro(v))
            continue;
        char dest[600], novo[640];
        util_sd(dest, sizeof dest, v);
        snprintf(novo, sizeof novo, "%s.rhnovo", dest);
        if (!util_existe(novo))
            continue;
        remove(dest);
        if (rename(novo, dest) == 0) {
            registro("pendente trocado: %s", v);
            meusapps_trocar(v);
        } else if (nr + strlen(v) + 10 < sizeof resto) {
            nr += (size_t)snprintf(resto + nr, sizeof resto - nr, "arquivo=%s\n", v);
            registro("pendente ainda em uso: %s", v);
        }
    }
    free(t);
    if (nr)
        util_gravar(p, resto, nr);
    else
        remove(p);
}

// ------------------------------------------------------------------ aprovados do RH

static const char *aprovada(const char *nome)
{
    for (int i = 0; i < G.n_aprov; i++)
        if (!strcmp(G.aprov_nome[i], nome))
            return G.aprov_tag[i];
    return NULL;
}

static void ler_aprovados(void)
{
    G.tem_aprovados = false;
    G.n_aprov = 0;
    G.aprov_pkg1_max[0] = '\0';
    if (G.tem_rel_rh)
        gh_liberar(&G.rel_rh);
    G.tem_rel_rh = false;
    G.aprov_falha = false;
    G.fonte = FONTE_ZIP;
    if (!G.ini.fonte[0]) {
        if (G.ini.fonte_erro[0])
            snprintf(G.fonte_txt, sizeof G.fonte_txt, "fonte-rh.ini: %s", G.ini.fonte_erro);
        else
            snprintf(G.fonte_txt, sizeof G.fonte_txt, "O fonte-rh.ini está sem repositório");
        registro("aprovados: %s", G.fonte_txt);
        return;
    }
    char erro[200] = "";
    GhRelease r;
    long http = 0;
    if (!gh_ultima(G.ini.fonte, &r, erro, sizeof erro, &http)) {
        registro("aprovados: %s: http %ld %s", G.ini.fonte, http, erro);
        // 404 = repositório privado, inexistente ou sem release. O resto passa (rede, limite de pedidos).
        if (http == 404) {
            snprintf(G.fonte_txt, sizeof G.fonte_txt, "O console não enxerga releases em %s (privado ou sem release)",
                     G.ini.fonte);
        } else {
            G.fonte = FONTE_FALHA;
            G.aprov_falha = true;
            snprintf(G.fonte_txt, sizeof G.fonte_txt, "%s", erro[0] ? erro : "Não consegui falar com o GitHub");
        }
        return;
    }
    G.fonte = FONTE_OK;
    G.rel_rh = r;
    G.tem_rel_rh = true;
    int achados = 0;
    const GhAsset *a = gh_achar(&r, G.ini.aprovados_arquivo, &achados);
    if (!a) {
        registro("aprovados: a release %s não tem %s", r.tag, G.ini.aprovados_arquivo);
        return;
    }
    http = 0;
    char *t = rede_get(a->url, false, NULL, &http, erro, sizeof erro);
    if (!t || http != 200) {
        registro("aprovados: download falhou (%ld %s)", http, erro);
        G.aprov_falha = true;
        free(t);
        return;
    }
    char secao[64] = "";
    char *salvo = NULL;
    for (char *l = strtok_r(t, "\n", &salvo); l; l = strtok_r(NULL, "\n", &salvo)) {
        char *k, *v;
        if (!util_ini_linha(l, &k, &v, secao, sizeof secao))
            continue;
        if (!strcmp(secao, "aprovados") && G.n_aprov < UPD_MAX_COMP) {
            snprintf(G.aprov_nome[G.n_aprov], sizeof G.aprov_nome[0], "%s", k);
            snprintf(G.aprov_tag[G.n_aprov], sizeof G.aprov_tag[0], "%s", v);
            G.n_aprov++;
        } else if (!strcmp(secao, "rh_boot") && !strcmp(k, "pkg1_max")) {
            snprintf(G.aprov_pkg1_max, sizeof G.aprov_pkg1_max, "%s", v);
        }
    }
    free(t);
    G.tem_aprovados = true;
    registro("aprovados: release %s do RH, %d itens, pkg1_max %s", r.tag, G.n_aprov, G.aprov_pkg1_max);
}

// ------------------------------------------------------------------ firmware nas notas

// Maior firmware citado nas notas das releases publicadas até a release `tag` (a release nova
// do Atmosphère sempre suporta o que as anteriores suportavam).
static uint32_t fw_max_ate(GhRelease *lista, int n, const char *tag)
{
    const char *data = NULL;
    for (int i = 0; i < n; i++)
        if (!strcmp(lista[i].tag, tag))
            data = lista[i].publicada;
    if (!data)
        return 0;
    uint32_t m = 0;
    for (int i = 0; i < n; i++)
        if (strcmp(lista[i].publicada, data) <= 0) {
            uint32_t f = gh_fw_nas_notas(lista[i].notas);
            if (f > m)
                m = f;
        }
    return m;
}

// ------------------------------------------------------------------ estado do firmware

static void calcular_fw(void)
{
    char a[16], b[16];
    G.v.fw_nota[0] = '\0';
    util_fw_txt(G.emu_num, a, sizeof a);
    int emu = sistema_emunand();
    if (emu == 0) {
        G.v.fw = FWE_SEM_EMUNAND;
        snprintf(G.v.fw_titulo, sizeof G.v.fw_titulo, "Firmware: só na emuNAND");
        snprintf(G.v.fw_nota, sizeof G.v.fw_nota, "O console está na NAND original. Entre na emuNAND para atualizar o firmware dela.");
        return;
    }
    if (G.copiado.existe && G.copiado.pasta_ok && G.copiado.num > G.emu_num) {
        G.v.fw = FWE_INSTALAR;
        snprintf(G.v.fw_titulo, sizeof G.v.fw_titulo, "Instalar o firmware %s na emuNAND", G.copiado.versao);
        snprintf(G.v.fw_nota, sizeof G.v.fw_nota, "Copiado da NAND original pelo RH Boot. A emuNAND está no %s.", a);
        return;
    }
    if (!G.sys.existe) {
        G.v.fw = FWE_SEM_LEITURA;
        snprintf(G.v.fw_titulo, sizeof G.v.fw_titulo, "Firmware: emuNAND %s", a);
        snprintf(G.v.fw_nota, sizeof G.v.fw_nota,
                 "Reinicie o console uma vez: o RH Boot lê a versão da NAND original a cada boot.");
        return;
    }
    if (!G.v.procurou) {
        G.v.fw = FWE_NADA;
        snprintf(G.v.fw_titulo, sizeof G.v.fw_titulo, "Firmware: emuNAND %s · NAND original %s", a,
                 G.sys.versao[0] ? G.sys.versao : "?");
        snprintf(G.v.fw_nota, sizeof G.v.fw_nota, "Aperte X para procurar (precisa de internet).");
        return;
    }
    bool rhb_alvo = G.aprov_pkg1_max[0] && G.sys.pkg1[0] && strcmp(G.aprov_pkg1_max, G.sys.pkg1) >= 0;
    if (!G.sys.num) {
        // O RH Boot não leu a versão: firmware mais novo que ele conhece, ou erro.
        if (!G.sys.rhboot_suporta) {
            snprintf(G.v.fw_titulo, sizeof G.v.fw_titulo, "NAND original com firmware novo (package1 %s)", G.sys.pkg1);
            if (rhb_alvo) {
                G.v.fw = FWE_PREPARAR;
                snprintf(G.v.fw_nota, sizeof G.v.fw_nota,
                         "Já existe RH Boot que conhece este firmware. A atualiza o RH Boot e reinicia.");
            } else {
                G.v.fw = FWE_ESPERAR;
                snprintf(G.v.fw_nota, sizeof G.v.fw_nota,
                         "O RH Boot ainda não conhece este firmware. Espere uma versão nova do RH Pack.");
            }
        } else {
            G.v.fw = FWE_ERRO;
            snprintf(G.v.fw_titulo, sizeof G.v.fw_titulo, "Firmware: não deu para ler a NAND original");
            snprintf(G.v.fw_nota, sizeof G.v.fw_nota, "%s", G.sys.erro[0] ? G.sys.erro : "Reinicie e tente de novo.");
        }
        return;
    }
    snprintf(G.v.fw_titulo, sizeof G.v.fw_titulo, "Firmware: emuNAND %s · NAND original %s", a, G.sys.versao);
    if (G.sys.num < G.emu_num) {
        G.v.fw = FWE_EMU_MAIS_NOVA;
        snprintf(G.v.fw_nota, sizeof G.v.fw_nota, "A emuNAND é mais nova que a NAND original. Nada a fazer.");
        return;
    }
    if (G.sys.num == G.emu_num) {
        G.v.fw = FWE_IGUAL;
        util_fw_txt(G.ams_fw_max_inst, b, sizeof b);
        if (G.ver.preparado)
            snprintf(G.v.fw_nota, sizeof G.v.fw_nota,
                     "Pronto: agora você pode atualizar a NAND original pelo jeito normal da Nintendo.");
        else if (G.ams_fw_max_inst)
            snprintf(G.v.fw_nota, sizeof G.v.fw_nota,
                     "Iguais. A prepara para atualizar a NAND original (o Atmosphère instalado vai até o %s).", b);
        else
            snprintf(G.v.fw_nota, sizeof G.v.fw_nota, "Iguais. A prepara para atualizar a NAND original.");
        return;
    }
    // NAND original mais nova: precisa de Atmosphère e RH Boot que suportem a versão dela.
    bool ams_inst = G.ams_fw_max_inst && G.ams_fw_max_inst >= G.sys.num;
    bool ams_alvo = G.ams_fw_max_alvo && G.ams_fw_max_alvo >= G.sys.num;
    bool rhb_inst = G.sys.rhboot_suporta;
    if (ams_inst && rhb_inst) {
        G.v.fw = FWE_COPIAR;
        snprintf(G.v.fw_nota, sizeof G.v.fw_nota,
                 "A NAND original está mais nova. A = Atualizar firmware (o RH Boot copia e volta).");
    } else if ((ams_inst || ams_alvo) && (rhb_inst || rhb_alvo)) {
        G.v.fw = FWE_PREPARAR;
        snprintf(G.v.fw_nota, sizeof G.v.fw_nota, "Primeiro atualize %s%s%s para o %s. A atualiza e reinicia.",
                 ams_inst ? "" : "o Atmosphère", (!ams_inst && !rhb_inst) ? " e " : "", rhb_inst ? "" : "o RH Boot",
                 G.sys.versao);
    } else {
        G.v.fw = FWE_ESPERAR;
        snprintf(G.v.fw_nota, sizeof G.v.fw_nota, "Espere: ainda não existe %s%s%s para o firmware %s.",
                 (ams_inst || ams_alvo) ? "" : "Atmosphère", (!(ams_inst || ams_alvo) && !(rhb_inst || rhb_alvo)) ? " nem " : "",
                 (rhb_inst || rhb_alvo) ? "" : "RH Boot", G.sys.versao);
    }
    if (G.ver.preparado) {
        G.ver.preparado = false;
        versoes_salvar(&G.ver);
    }
}

static void ler_local(void)
{
    char txt[16];
    if (!sistema_firmware(txt, sizeof txt, &G.emu_num))
        G.emu_num = 0;
    fw_ler_sysnand(&G.sys);
    fw_ler_copiado(&G.copiado);
    trancar();
    util_fw_txt(G.emu_num, G.v.fw_emu, sizeof G.v.fw_emu);
    if (!G.emu_num)
        snprintf(G.v.fw_emu, sizeof G.v.fw_emu, "?");
    calcular_fw();
    soltar();
}

// ------------------------------------------------------------------ procurar

static void linha_estado(int i, LinEstado e, const char *nova, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static void linha_estado(int i, LinEstado e, const char *nova, const char *fmt, ...)
{
    trancar();
    UpdLinha *l = &G.v.lin[i];
    l->estado = e;
    if (nova)
        snprintf(l->nova, sizeof l->nova, "%s", nova);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(l->nota, sizeof l->nota, fmt, ap);
    va_end(ap);
    l->motivo[0] = '\0';
    soltar();
}

static void linha_motivo(int i, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void linha_motivo(int i, const char *fmt, ...)
{
    trancar();
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(G.v.lin[i].motivo, sizeof G.v.lin[i].motivo, fmt, ap);
    va_end(ap);
    soltar();
}

static int contar(LinEstado e)
{
    int n = 0;
    for (int i = 0; i < G.v.n; i++)
        n += G.v.lin[i].estado == e;
    return n;
}

static void contar_novas(void)
{
    G.v.n_novas = contar(LIN_NOVA);
    G.v.n_erros = contar(LIN_ERRO);
}

// Parte do RH Pack: a release já foi lida uma vez em ler_aprovados. false = a linha já foi preenchida.
static bool release_rh(int i, GhRelease *r)
{
    if (G.fonte == FONTE_OK) {
        *r = G.rel_rh;
        r->notas = NULL;   // é da G.rel_rh
        return true;
    }
    if (G.fonte == FONTE_FALHA) {
        linha_estado(i, LIN_ERRO, NULL, "%s", G.fonte_txt);
        return false;
    }
    linha_estado(i, LIN_PELO_ZIP, NULL, "Atualize pelo zip da release");
    linha_motivo(i, "%s.\n"
                 "Baixe no GitHub, com a sua conta, o RH-Pack-<versão>-microSD.zip da release nova e copie por cima "
                 "(LEIA-ME.txt, parte 7).\n"
                 "O endereço fica em switch/rh-launcher/fonte-rh.ini: com um repositório público, esta parte "
                 "atualiza por aqui.", G.fonte_txt);
    return false;
}

// Atmosphère e Horizon OC na versão aprovada: Em dia, ou Travado se já saiu uma mais nova que ainda não
// pode entrar (o Horizon OC é feito para um Atmosphère só).
static void linha_no_aprovado(int i, const char *inst)
{
    const Componente *c = &G.ini.c[i];
    G.no_aprovado[i] = true;
    char erro[200] = "";
    char nova[48] = "";
    GhRelease *r = calloc(1, sizeof *r);   // fora da pilha: a da thread é pequena no console
    if (r && gh_ultima(c->repo, r, erro, sizeof erro, NULL)) {
        snprintf(nova, sizeof nova, "%s", r->tag);
        gh_liberar(r);
    }
    free(r);
    if (!nova[0]) {
        if (G.tem_aprovados)
            linha_estado(i, LIN_EM_DIA, inst, "Em dia (versão aprovada pelo RH Pack)");
        else
            linha_estado(i, LIN_ERRO, NULL, "%s", erro[0] ? erro : "Não consegui falar com o GitHub");
        return;
    }
    if (util_versao_cmp(nova, inst) <= 0) {
        linha_estado(i, LIN_EM_DIA, inst, "Em dia");
        return;
    }
    if (G.aprov_falha) {
        linha_estado(i, LIN_ERRO, nova, "Não consegui ler a lista aprovada do RH Pack: aperte X de novo");
        return;
    }
    // O outro do grupo, com a versão dele.
    char par[120] = "";
    for (int k = 0; k < G.ini.n && !par[0]; k++)
        if (k != i && c->grupo[0] && !strcmp(G.ini.c[k].grupo, c->grupo)) {
            const char *v = versoes_de(&G.ver, G.ini.c[k].nome);
            snprintf(par, sizeof par, "%s%s%s", G.ini.c[k].nome, v[0] ? " " : "", v);
        }
    if (par[0])
        linha_estado(i, LIN_TRAVADO, nova, "Só funciona com o %s; espere um RH Pack novo", par);
    else
        linha_estado(i, LIN_TRAVADO, nova, "Espere um RH Pack novo que aprove esta versão");
    linha_motivo(i, "O %s %s que está instalado é o certo para este RH Pack.\n"
                 "Já existe o %s, mas ele não pode entrar sozinho: o Horizon OC é feito para uma versão só do "
                 "Atmosphère, e trocar um sem o outro pode impedir a emuNAND de ligar.\n%s",
                 c->nome, inst, nova,
                 G.fonte == FONTE_ZIP ? "Quando sair um RH Pack com os dois novos, atualize pelo zip da release."
                                      : "Quando sair um RH Pack com os dois novos, o botão Atualizar aparece aqui.");
}

// Grupos (Atmosphère + Horizon OC): se um membro não pode, nenhum vai sozinho.
static void conferir_grupos(void)
{
    for (int i = 0; i < G.ini.n; i++) {
        const Componente *c = &G.ini.c[i];
        if (!c->grupo[0] || G.v.lin[i].estado != LIN_NOVA)
            continue;
        for (int k = 0; k < G.ini.n; k++) {
            if (k == i || strcmp(G.ini.c[k].grupo, c->grupo) || G.no_aprovado[k])
                continue;
            LinEstado e = G.v.lin[k].estado;
            if (e == LIN_TRAVADO || e == LIN_ERRO || e == LIN_AVISO_FW || e == LIN_RECUSADO) {
                G.v.lin[i].estado = e == LIN_AVISO_FW ? LIN_AVISO_FW : LIN_TRAVADO;
                snprintf(G.v.lin[i].nota, sizeof G.v.lin[i].nota, "Vai junto com %s, que não pode agora",
                         G.ini.c[k].nome);
                G.v.lin[i].motivo[0] = '\0';
            }
        }
    }
}

static void fazer_procurar(void)
{
    char motivo[200];
    trancar();
    G.v.procurou = false;
    for (int i = 0; i < G.v.n; i++) {
        G.v.lin[i].estado = G.ini.c[i].recusa[0] ? LIN_RECUSADO : LIN_PROCURANDO;
        G.v.lin[i].nova[0] = '\0';
        snprintf(G.v.lin[i].nota, sizeof G.v.lin[i].nota, "%s",
                 G.ini.c[i].recusa[0] ? G.ini.c[i].recusa : "Procurando...");
    }
    soltar();
    ler_local();
    passo("Conferindo a internet");
    if (!sistema_internet(motivo, sizeof motivo)) {
        trancar();
        for (int i = 0; i < G.v.n; i++)
            if (G.v.lin[i].estado == LIN_PROCURANDO) {
                G.v.lin[i].estado = LIN_ESPERA;
                snprintf(G.v.lin[i].nota, sizeof G.v.lin[i].nota, "Sem internet");
            }
        snprintf(G.v.resumo, sizeof G.v.resumo, "%s", motivo);
        avisar(true, "%s", motivo);
        soltar();
        return;
    }
    if (!rede_iniciar()) {
        trancar();
        avisar(true, "Não consegui ligar a internet do app");
        soltar();
        return;
    }

    passo("Lendo a lista aprovada do RH Pack");
    ler_aprovados();

    for (int i = 0; i < G.ini.n; i++) {
        if (G.alvo[i].ok)
            gh_liberar(&G.alvo[i].rel);
        G.alvo[i].ok = G.no_aprovado[i] = false;
    }

    int falhas_rede = 0, tentou = 0;
    for (int i = 0; i < G.ini.n; i++) {
        const Componente *c = &G.ini.c[i];
        if (c->recusa[0])
            continue;
        passo("Procurando %s", c->nome);
        char erro[200] = "";
        GhRelease r;
        bool ok;
        tentou++;
        if (c->rh) {
            if (!release_rh(i, &r)) {
                falhas_rede += G.fonte == FONTE_FALHA;
                continue;
            }
            ok = true;
        } else if (c->modo == VERSAO_APROVADA) {
            char inst[48];
            snprintf(inst, sizeof inst, "%s", versoes_de(&G.ver, c->nome));
            // Sem a lista da release, a combinação aprovada é a que veio no pack: a instalada.
            const char *tag = G.tem_aprovados ? aprovada(c->nome) : inst;
            if (!tag || !tag[0]) {
                if (G.aprov_falha)
                    linha_estado(i, LIN_ERRO, NULL, "Não consegui ler a lista aprovada do RH Pack: aperte X de novo");
                else if (G.tem_aprovados)
                    linha_estado(i, LIN_TRAVADO, NULL, "A release %s do RH Pack não aprovou uma versão", G.rel_rh.tag);
                else
                    linha_estado(i, LIN_TRAVADO, NULL, "Sem a versão instalada nem a aprovada: atualize pelo zip da release");
                continue;
            }
            if (inst[0] && !strcmp(inst, tag)) {
                linha_no_aprovado(i, inst);
                falhas_rede += G.v.lin[i].estado == LIN_ERRO;
                continue;
            }
            if (inst[0] && util_versao_cmp(inst, tag) > 0) {
                linha_estado(i, LIN_MAIS_NOVA, tag, "A instalada é mais nova que a aprovada pelo RH Pack");
                continue;
            }
            ok = gh_por_tag(c->repo, tag, &r, erro, sizeof erro);
        } else {
            ok = gh_ultima(c->repo, &r, erro, sizeof erro, NULL);
        }
        if (!ok) {
            linha_estado(i, LIN_ERRO, NULL, "%s", erro[0] ? erro : "Não consegui falar com o GitHub");
            falhas_rede++;
            continue;
        }
        for (int k = 0; k < c->n_arquivos && ok; k++) {
            int achados = 0;
            gh_achar(&r, c->arquivos[k], &achados);
            if (achados != 1) {
                linha_estado(i, LIN_ERRO, r.tag, "A release %s tem %d arquivos %s", r.tag, achados, c->arquivos[k]);
                ok = false;
            }
        }
        if (ok && c->extra_rh[0]) {
            int achados = 0;
            if (!G.tem_rel_rh || !gh_achar(&G.rel_rh, c->extra_rh, &achados) || achados != 1) {
                linha_estado(i, LIN_TRAVADO, r.tag, "Falta o %s na release do RH Pack", c->extra_rh);
                ok = false;
            }
        }
        if (!ok) {
            gh_liberar(&r);
            continue;
        }
        G.alvo[i].ok = true;
        G.alvo[i].rel = r;

        char inst[48];
        trancar();
        snprintf(inst, sizeof inst, "%s", versoes_de(&G.ver, c->nome));
        soltar();
        if (inst[0] && !strcmp(inst, r.tag))
            linha_estado(i, LIN_EM_DIA, r.tag, "Em dia");
        else if (inst[0] && util_versao_cmp(inst, r.tag) > 0)
            linha_estado(i, LIN_MAIS_NOVA, r.tag, "A instalada é mais nova que a release");
        else
            linha_estado(i, LIN_NOVA, r.tag, "%s%s", c->reiniciar ? "Reinicia o console no fim" : "Sem reiniciar",
                         c->grupo[0] ? " · vai com o grupo" : "");
    }

    // Atmosphère: firmware nas notas (o da emuNAND agora e o da NAND original).
    G.ams_fw_max_inst = G.ams_fw_max_alvo = 0;
    for (int i = 0; i < G.ini.n; i++) {
        const Componente *c = &G.ini.c[i];
        if (!c->firmware || c->recusa[0])
            continue;
        passo("Lendo as notas do %s", c->nome);
        GhRelease *lista = calloc(ATMOSPHERE_LISTA, sizeof *lista);
        char erro[200];
        int n = lista ? gh_lista(c->repo, lista, ATMOSPHERE_LISTA, erro, sizeof erro) : -1;
        const char *inst = versoes_de(&G.ver, c->nome);
        if (n > 0) {
            if (inst[0])
                G.ams_fw_max_inst = fw_max_ate(lista, n, inst);
            if (G.alvo[i].ok)
                G.ams_fw_max_alvo = fw_max_ate(lista, n, G.alvo[i].rel.tag);
        }
        for (int k = 0; k > -1 && k < n; k++)
            gh_liberar(&lista[k]);
        free(lista);
        if (G.alvo[i].ok && G.v.lin[i].estado == LIN_NOVA) {
            char fa[16], fb[16];
            util_fw_txt(G.emu_num, fa, sizeof fa);
            util_fw_txt(G.ams_fw_max_alvo, fb, sizeof fb);
            if (!G.ams_fw_max_alvo || !G.emu_num || G.ams_fw_max_alvo < G.emu_num)
                linha_estado(i, LIN_AVISO_FW, NULL,
                             "Não deu para confirmar nas notas que o %s suporta o firmware %s",
                             G.alvo[i].rel.tag, fa);
            else
                linha_estado(i, LIN_NOVA, NULL, "Suporta até o firmware %s (notas) · reinicia no fim", fb);
        }
        registro("Atmosphère: firmware nas notas: instalado até %08X, novo até %08X, emuNAND %08X",
                 G.ams_fw_max_inst, G.ams_fw_max_alvo, G.emu_num);
    }

    trancar();
    conferir_grupos();
    contar_novas();
    G.v.procurou = true;
    calcular_fw();
    if (tentou && falhas_rede == tentou)
        snprintf(G.v.resumo, sizeof G.v.resumo, "Não consegui falar com o GitHub");
    else if (G.v.n_novas) {
        int n = snprintf(G.v.resumo, sizeof G.v.resumo, "%d atualizaç%s disponíve%s", G.v.n_novas,
                         G.v.n_novas == 1 ? "ão" : "ões", G.v.n_novas == 1 ? "l" : "is");
        if (G.v.n_erros)
            snprintf(G.v.resumo + n, sizeof G.v.resumo - (size_t)n, "; %d com erro", G.v.n_erros);
    } else if (G.v.n_erros)
        snprintf(G.v.resumo, sizeof G.v.resumo, "%d ite%s com erro: veja a lista", G.v.n_erros,
                 G.v.n_erros == 1 ? "m" : "ns");
    else if (G.fonte == FONTE_ZIP)
        snprintf(G.v.resumo, sizeof G.v.resumo, "Tudo em dia; o que é do RH Pack atualiza pelo zip da release");
    else
        snprintf(G.v.resumo, sizeof G.v.resumo, "Tudo em dia");
    soltar();
}

// ------------------------------------------------------------------ instalação

typedef struct {
    char entrada[512];   // nome dentro do zip ("" = arquivo solto)
    char origem[640];    // arquivo baixado (solto) ou extraído em tmp/
    char rel[512];       // destino relativo à raiz do microSD
    uint64_t tam;
} Plano;

#define MAX_PLANO 4096

typedef struct {
    const Componente *c;
    Plano  *p;
    int     n;
    char    tmp[600];
    char    erro[300];
    uint64_t total;
    const char *rh_extra;   // destino do arquivo extra da release do RH (pode gravar protegido)
} Inst;

// Destino de um arquivo: renomear com "/" é relativo à raiz; sem "/", fica na pasta do item.
static void destino_de(const Componente *c, const char *rel_zip, char *out, size_t tam)
{
    const char *base = strrchr(rel_zip, '/');
    base = base ? base + 1 : rel_zip;
    for (int k = 0; k < c->n_renomear; k++) {
        if (regras_casa(c->ren_de[k], rel_zip) || regras_casa(c->ren_de[k], base)) {
            if (strchr(c->ren_para[k], '/')) {
                snprintf(out, tam, "%s", c->ren_para[k]);
            } else {
                char pasta[512];
                snprintf(pasta, sizeof pasta, "%.*s", (int)(base - rel_zip), rel_zip);
                snprintf(out, tam, "%s%s%s%s", c->destino, c->destino[0] ? "/" : "", pasta, c->ren_para[k]);
            }
            return;
        }
    }
    snprintf(out, tam, "%s%s%s", c->destino, c->destino[0] ? "/" : "", rel_zip);
}

static bool preservado(const char *rel)
{
    for (int k = 0; k < G.ini.n_preservar; k++)
        if (regras_casa(G.ini.preservar[k], rel)) {
            char p[600];
            util_sd(p, sizeof p, rel);
            return util_existe(p);
        }
    return false;
}

// Decide um arquivo. false = erro (para tudo). Pulados não entram no plano.
static bool planejar(Inst *in, const char *entrada, const char *origem, uint64_t tam)
{
    const Componente *c = in->c;
    char rel[512];
    const char *e = entrada;
    while (e[0] == '.' && e[1] == '/')
        e += 2;
    if (!regras_caminho_seguro(e)) {
        snprintf(in->erro, sizeof in->erro, "Caminho inseguro no zip: %s", entrada);
        return false;
    }
    if (in->rh_extra) {
        snprintf(rel, sizeof rel, "%s", in->rh_extra);
    } else {
        if (c->n_somente) {
            bool quer = false;
            for (int k = 0; k < c->n_somente; k++)
                quer |= regras_casa(c->somente[k], e);
            if (!quer)
                return true;
        }
        for (int k = 0; k < c->n_excluir; k++)
            if (regras_casa(c->excluir[k], e)) {
                registro("  (fica de fora) %s", e);
                return true;
            }
        destino_de(c, e, rel, sizeof rel);
    }
    if (!regras_caminho_seguro(rel)) {
        snprintf(in->erro, sizeof in->erro, "Destino inseguro: %s", rel);
        return false;
    }
    if (regras_do_dono(rel)) {   // nuvem.ini e contas do RH-Emu: nunca, de nenhum componente (D3-16)
        registro("  (arquivo do dono, nunca trocado) %s", rel);
        return true;
    }
    const char *cat = regras_proibido(rel);
    if (cat) {
        if (regras_casa("*.md", rel)) {   // documentação (o *.md da lista é ROM de Mega Drive)
            registro("  (documentação, pulado) %s", rel);
            return true;
        }
        snprintf(in->erro, sizeof in->erro, "%s traz %s (%s): nada foi instalado", c->nome, rel, cat);
        return false;
    }
    if (regras_protegido_rh(rel) && !c->rh && !in->rh_extra) {
        registro("  (protegido, fica o do RH) %s", rel);
        return true;
    }
    if (preservado(rel)) {
        registro("  (configuração existente, preservada) %s", rel);
        return true;
    }
    if (in->n >= MAX_PLANO) {
        snprintf(in->erro, sizeof in->erro, "%s tem arquivos demais", c->nome);
        return false;
    }
    Plano *p = &in->p[in->n++];
    snprintf(p->entrada, sizeof p->entrada, "%s", origem ? "" : entrada);
    if (origem)
        snprintf(p->origem, sizeof p->origem, "%s", origem);
    else
        snprintf(p->origem, sizeof p->origem, "%s/x/%s", in->tmp, rel);
    snprintf(p->rel, sizeof p->rel, "%s", rel);
    p->tam = tam;
    in->total += tam;
    return true;
}

static bool cada_zip(void *ctx, const char *nome, uint64_t tam, bool pasta)
{
    Inst *in = ctx;
    if (pasta)
        return true;
    return planejar(in, nome, NULL, tam);
}

static bool destino_zip(void *ctx, const char *nome, char *dest, size_t tam)
{
    Inst *in = ctx;
    for (int i = 0; i < in->n; i++)
        if (in->p[i].entrada[0] && !strcmp(in->p[i].entrada, nome)) {
            snprintf(dest, tam, "%s", in->p[i].origem);
            return true;
        }
    return false;
}

static void prog_zip(void *ctx, uint64_t feito, uint64_t total)
{
    (void)ctx;
    progresso(feito, total);
}

typedef struct {
    uint64_t base, total;
} ProgDl;

static bool prog_dl(void *ctx, uint64_t feito, uint64_t total)
{
    ProgDl *d = ctx;
    progresso(d->base + feito, d->total ? d->total : total);
    return cancelado();
}

static bool conferir_sha(const char *arq, const char *esperado)
{
    if (!esperado[0])
        return true;
    FILE *f = fopen(arq, "rb");
    if (!f)
        return false;
    Sha256 s;
    sha256_iniciar(&s);
    char *buf = malloc(256 * 1024);
    size_t n;
    while (buf && (n = fread(buf, 1, 256 * 1024, f)) > 0)
        sha256_somar(&s, buf, n);
    free(buf);
    fclose(f);
    uint8_t h[32];
    char hx[65];
    sha256_fim(&s, h);
    sha256_hex(h, hx);
    return !strcmp(hx, esperado);
}

static bool espaco(uint64_t precisa, char *erro, size_t tam)
{
    uint64_t livre = sistema_livre();
    precisa += (uint64_t)RHL_FOLGA_MB << 20;
    if (livre && livre < precisa) {
        char a[32], b[32];
        util_mb(precisa, a, sizeof a);
        util_mb(livre, b, sizeof b);
        snprintf(erro, tam, "Falta espaço no microSD: precisa de %s, livres %s", a, b);
        return false;
    }
    return true;
}

// Baixa um arquivo da release para tmp/dl e confere o SHA-256 (quando o GitHub informa).
static bool baixar(Inst *in, const GhAsset *a, int k, int n, char *arq, size_t tam_arq)
{
    snprintf(arq, tam_arq, "%s/dl/%s", in->tmp, a->nome);
    if (n > 1)
        passo("Baixando %s (%d de %d)", a->nome, k + 1, n);
    else
        passo("Baixando %s", a->nome);
    trancar();
    G.v.pode_cancelar = true;
    soltar();
    ProgDl d = { 0, a->tam };
    bool ok = rede_baixar(a->url, arq, prog_dl, &d, in->erro, sizeof in->erro);
    trancar();
    G.v.pode_cancelar = false;
    soltar();
    if (!ok)
        return false;
    if (!conferir_sha(arq, a->sha256)) {
        snprintf(in->erro, sizeof in->erro, "%s: o SHA-256 não bate com o do GitHub", a->nome);
        return false;
    }
    return true;
}

static bool e_zip(const char *nome)
{
    return regras_casa("*.zip", nome);
}

// Prepara um arquivo baixado: zip -> plano + extração em tmp/x; solto -> plano direto.
static bool preparar_arquivo(Inst *in, const char *arq, const char *nome)
{
    if (e_zip(nome) && !in->rh_extra) {
        int antes = in->n;
        uint64_t total_antes = in->total;
        if (!zipx_listar(arq, cada_zip, in, in->erro, sizeof in->erro))
            return false;
        if (!espaco(in->total - total_antes, in->erro, sizeof in->erro))
            return false;
        passo("Extraindo %s", nome);
        if (!zipx_extrair(arq, destino_zip, prog_zip, in, in->total - total_antes, in->erro, sizeof in->erro))
            return false;
        // Confere que cada arquivo do plano saiu do zip.
        for (int i = antes; i < in->n; i++)
            if (!util_existe(in->p[i].origem)) {
                snprintf(in->erro, sizeof in->erro, "Faltou extrair %s", in->p[i].rel);
                return false;
            }
        remove(arq);
        return true;
    }
    long long t = util_tamanho(arq);
    return planejar(in, nome, arq, t > 0 ? (uint64_t)t : 0);
}

// Payloads só com a marca RHBT (nunca o hekate oficial no lugar do RH Boot).
static bool conferir_rhbt(Inst *in)
{
    for (int i = 0; i < in->n; i++) {
        if (!regras_precisa_rhbt(in->p[i].rel))
            continue;
        size_t n = 0;
        char *b = util_ler(in->p[i].origem, &n, 0x40000);
        bool ok = b && regras_tem_rhbt(b, n);
        free(b);
        if (!ok) {
            snprintf(in->erro, sizeof in->erro, "%s não tem a marca do RH Boot (RHBT): nada foi instalado",
                     in->p[i].rel);
            return false;
        }
    }
    return true;
}

// Move cada arquivo de tmp/ para o lugar. Em uso -> .rhnovo + pendentes.ini.
static bool mover(Inst *in, bool *ficou_pendente)
{
    passo("Copiando %s para o microSD", in->c->nome);
    for (int i = 0; i < in->n; i++) {
        char dest[640], novo[680];
        util_sd(dest, sizeof dest, in->p[i].rel);
        util_criar_pastas_de(dest);
        remove(dest);
        if (rename(in->p[i].origem, dest) == 0) {
            meusapps_trocar(in->p[i].rel);   // um .nro da lista: troca a cópia em switch/MeusApps/ (D3-32)
            progresso((uint64_t)i + 1, (uint64_t)in->n);
            continue;
        }
        snprintf(novo, sizeof novo, "%s.rhnovo", dest);
        remove(novo);
        if (rename(in->p[i].origem, novo) == 0) {
            pendente_anotar(in->p[i].rel);
            *ficou_pendente = true;
            continue;
        }
        snprintf(in->erro, sizeof in->erro, "Não consegui copiar %s", in->p[i].rel);
        return false;
    }
    return true;
}

static bool instalar(int i, bool *pendente, bool *reiniciar, bool *launcher)
{
    const Componente *c = &G.ini.c[i];
    const GhRelease *r = &G.alvo[i].rel;
    Inst in = { .c = c };
    in.p = calloc(MAX_PLANO, sizeof *in.p);
    if (!in.p) {
        linha_estado(i, LIN_ERRO, NULL, "Sem memória");
        return false;
    }
    char tmp_raiz[512];
    util_sd(tmp_raiz, sizeof tmp_raiz, RHL_TMP);
    snprintf(in.tmp, sizeof in.tmp, "%s/%02d", tmp_raiz, i);
    util_apagar_tudo(in.tmp);
    registro("updater: instalando %s %s", c->nome, r->tag);

    bool ok = true;
    uint64_t soma = 0;
    for (int k = 0; k < c->n_arquivos; k++) {
        int achados;
        const GhAsset *a = gh_achar(r, c->arquivos[k], &achados);
        soma += a ? a->tam : 0;
    }
    ok = espaco(soma * 3, in.erro, sizeof in.erro);
    for (int k = 0; ok && k < c->n_arquivos; k++) {
        int achados;
        const GhAsset *a = gh_achar(r, c->arquivos[k], &achados);
        char arq[700];
        ok = a && baixar(&in, a, k, c->n_arquivos, arq, sizeof arq) && preparar_arquivo(&in, arq, a->nome);
    }
    if (ok && c->extra_rh[0]) {
        int achados;
        const GhAsset *a = G.tem_rel_rh ? gh_achar(&G.rel_rh, c->extra_rh, &achados) : NULL;
        char arq[700];
        ok = a && baixar(&in, a, 0, 1, arq, sizeof arq);
        for (int k = 0; ok && k < c->n_extra_destinos; k++) {
            // O arquivo baixado é movido para o 1º destino; os outros recebem uma cópia.
            char copia[720];
            snprintf(copia, sizeof copia, "%s", arq);
            if (k) {
                snprintf(copia, sizeof copia, "%s.%d", arq, k);
                size_t tam = 0;
                char *b = util_ler(arq, &tam, 16 << 20);
                ok = b && util_gravar(copia, b, tam);
                free(b);
                if (!ok) {
                    snprintf(in.erro, sizeof in.erro, "Não consegui copiar o %s", a->nome);
                    break;
                }
            }
            in.rh_extra = c->extra_rh_destino[k];
            ok = preparar_arquivo(&in, copia, a->nome);
        }
        in.rh_extra = NULL;
        if (!a)
            snprintf(in.erro, sizeof in.erro, "Falta o %s na release do RH Pack", c->extra_rh);
    }
    if (ok && !in.n) {
        snprintf(in.erro, sizeof in.erro, "Nada para copiar");
        ok = false;
    }
    ok = ok && conferir_rhbt(&in) && mover(&in, pendente);
    util_apagar_tudo(in.tmp);
    free(in.p);

    if (!ok) {
        linha_estado(i, LIN_ERRO, NULL, "%s", in.erro);
        registro("updater: ERRO %s: %s", c->nome, in.erro);
        return false;
    }
    trancar();
    versoes_por(&G.ver, c->nome, r->tag);
    versoes_salvar(&G.ver);
    soltar();
    linha_estado(i, LIN_INSTALADO, NULL, "Atualizado para %s", r->tag);
    trancar();
    snprintf(G.v.lin[i].instalada, sizeof G.v.lin[i].instalada, "%s", r->tag);
    soltar();
    registro("updater: %s %s instalado", c->nome, r->tag);
    *reiniciar |= c->reiniciar;
    *launcher |= c->launcher;
    return true;
}

// Bateria abaixo de 30% sem carregador: mostra a janela e espera o carregador (B cancela).
static bool esperar_carregador(int minimo, bool sempre_carregador)
{
    while (true) {
        bool carregando = false;
        int b = sistema_bateria(&carregando);
        trancar();
        G.v.bateria = b;
        G.v.carregando = carregando;
        bool precisa = sempre_carregador ? !carregando : (b >= 0 && b < minimo && !carregando);
        if (!precisa) {
            if (G.v.dlg == DLG_CARREGADOR)
                G.v.dlg = DLG_PROGRESSO;
            soltar();
            return true;
        }
        if (G.cancelar) {
            soltar();
            return false;
        }
        if (G.v.dlg != DLG_CARREGADOR) {
            char txt[300];
            if (sempre_carregador)
                snprintf(txt, sizeof txt, "A instalação do firmware só começa com o carregador ligado.\n"
                         "Bateria em %d%%. Ligue o carregador e espere.", b);
            else
                snprintf(txt, sizeof txt, "A bateria está em %d%% (mínimo %d%% sem carregador).\n"
                         "Ligue o carregador: continua sozinho.", b, minimo);
            janela(DLG_CARREGADOR, "Ligue o carregador", txt, NULL, "Cancelar", 1);
        }
        soltar();
        usleep(500000);
    }
}

static void reiniciar_rhboot(const char *titulo, const char *texto)
{
    trancar();
    janela(DLG_REINICIAR, titulo, texto, "Reiniciar agora", NULL, 0);
    G.reiniciar_agora = false;
    soltar();
    for (int s = CONTA_REINICIO; s > 0; s--) {
        trancar();
        G.v.conta = s;
        bool agora = G.reiniciar_agora;
        soltar();
        if (agora)
            break;
        for (int k = 0; k < 10; k++) {
            usleep(100000);
            trancar();
            agora = G.reiniciar_agora;
            soltar();
            if (agora)
                break;
        }
        if (agora)
            break;
    }
    char erro[200];
    if (!sistema_reiniciar_rhboot(erro, sizeof erro)) {
        trancar();
        janela(DLG_AVISO, "Reinicie o console", erro, "OK", NULL, 0);
        soltar();
        return;
    }
#ifdef RHL_TESTE_PC
    trancar();
    janela(DLG_AVISO, "Reiniciado (teste)", titulo, "OK", NULL, 0);
    soltar();
#endif
}

static void fazer_atualizar(const bool *lista, bool firmware_preparar)
{
    trancar();
    janela(DLG_PROGRESSO, firmware_preparar ? "Preparando o firmware" : "Atualizando", "", NULL, NULL, 0);
    soltar();
    char motivo[200];
    if (!sistema_internet(motivo, sizeof motivo) || !rede_iniciar()) {
        trancar();
        janela(DLG_AVISO, "Sem internet", motivo, "OK", NULL, 0);
        soltar();
        return;
    }
    if (!esperar_carregador(RHL_BATERIA_MIN, false)) {
        trancar();
        G.v.dlg = DLG_NENHUM;
        avisar(true, "Atualização cancelada");
        soltar();
        return;
    }
    bool pendente = false, reiniciar = false, launcher = false;
    int feitos = 0, erros = 0;
    char erro_txt[300] = "";
    for (int i = 0; i < G.ini.n; i++) {
        if (!lista[i])
            continue;
        if (cancelado())
            break;
        if (instalar(i, &pendente, &reiniciar, &launcher)) {
            feitos++;
        } else {
            erros++;
            trancar();
            snprintf(erro_txt, sizeof erro_txt, "%s: %s", G.ini.c[i].nome, G.v.lin[i].nota);
            soltar();
            // Grupo com erro: não instala os outros do mesmo grupo.
            for (int k = i + 1; k < G.ini.n; k++)
                if (G.ini.c[i].grupo[0] && !strcmp(G.ini.c[k].grupo, G.ini.c[i].grupo))
                    ((bool *)lista)[k] = false;
        }
    }
    char tmp[512];
    util_sd(tmp, sizeof tmp, RHL_TMP);
    util_apagar_tudo(tmp);
    bool cancel = cancelado();

    trancar();
    contar_novas();
    if (firmware_preparar && !erros && !cancel && G.v.fw == FWE_IGUAL) {
        G.ver.preparado = true;
        versoes_salvar(&G.ver);
    }
    soltar();

    if (cancel && !feitos) {
        trancar();
        G.v.dlg = DLG_NENHUM;
        avisar(true, "Atualização cancelada");
        soltar();
        return;
    }
    if (reiniciar || pendente) {
        char txt[600];
        snprintf(txt, sizeof txt, "%d componente%s atualizado%s%s%s.\nO console vai reiniciar no RH Boot%s.",
                 feitos, feitos == 1 ? "" : "s", feitos == 1 ? "" : "s", erros ? ". Com erro: " : "",
                 erros ? erro_txt : "", pendente ? " (alguns arquivos estavam em uso e são trocados depois)" : "");
        if (firmware_preparar && G.v.fw == FWE_IGUAL)
            snprintf(txt + strlen(txt), sizeof txt - strlen(txt),
                     "\nDepois: agora você pode atualizar a NAND original pelo jeito normal da Nintendo "
                     "(Configurações do sistema > Sistema > Atualização do sistema).");
        reiniciar_rhboot(erros ? "Atualizado, com erros" : "Atualizado", txt);
        return;
    }
    trancar();
    if (erros)
        janela(DLG_AVISO, "Atualização com erro", erro_txt, "OK", NULL, 0);
    else if (launcher) {
        janela(DLG_AVISO, "RH Launcher atualizado", "O RH Launcher novo abre quando você apertar OK.", "OK", NULL, 0);
        G.reabrir = true;
    } else
        janela(DLG_AVISO, "Pronto", feitos == 1 ? "1 componente atualizado." : "Componentes atualizados.", "OK", NULL, 0);
    if (firmware_preparar && !erros && G.ver.preparado)
        janela(DLG_AVISO, "Pronto para a NAND original",
               "Agora você pode atualizar a NAND original pelo jeito normal da Nintendo "
               "(Configurações do sistema > Sistema > Atualização do sistema).\n"
               "Para isso, reinicie e escolha \"NAND original\" no RH Boot.", "OK", NULL, 0);
    calcular_fw();
    soltar();
}

static void fazer_fw_pedido(void)
{
    if (!esperar_carregador(RHL_BATERIA_MIN, false)) {
        trancar();
        G.v.dlg = DLG_NENHUM;
        soltar();
        return;
    }
    if (!fw_gravar_pedido()) {
        trancar();
        janela(DLG_AVISO, "Não deu", "Não consegui gravar o pedido no microSD.", "OK", NULL, 0);
        soltar();
        return;
    }
    reiniciar_rhboot("Atualizar firmware",
                     "O console reinicia no RH Boot, que copia o firmware da NAND original para o "
                     "microSD (só leitura) e volta sozinho para a emuNAND.\n"
                     "Depois abra o RH Launcher para instalar.");
}

static void prog_fw(void *ctx, const char *p, uint64_t feito, uint64_t total)
{
    (void)ctx;
    trancar();
    snprintf(G.v.passo, sizeof G.v.passo, "%s", p);
    G.v.feito = feito;
    G.v.total = total;
    soltar();
}

static void fazer_fw_instalar(void)
{
    trancar();
    janela(DLG_PROGRESSO, "Instalando o firmware", "", NULL, NULL, 0);
    soltar();
    if (!esperar_carregador(100, true)) {
        trancar();
        G.v.dlg = DLG_NENHUM;
        avisar(true, "Instalação cancelada: nada foi mudado");
        soltar();
        return;
    }
    char erro[300];
    FwCopiado f;
    fw_ler_copiado(&f);
    if (f.num <= G.emu_num) {
        trancar();
        janela(DLG_AVISO, "Nada a instalar", "A emuNAND já está nesse firmware.", "OK", NULL, 0);
        soltar();
        return;
    }
    if (!espaco(32ull << 20, erro, sizeof erro) || !fw_instalar(&f, prog_fw, NULL, erro, sizeof erro)) {
        trancar();
        janela(DLG_AVISO, "Firmware não instalado", erro, "OK", NULL, 0);
        soltar();
        return;
    }
    fw_apagar_copiado();
    trancar();
    G.ver.preparado = false;
    versoes_salvar(&G.ver);
    soltar();
    char txt[300];
    snprintf(txt, sizeof txt, "Firmware %s instalado na emuNAND, com tudo mantido.\n"
             "O console vai reiniciar no RH Boot.", f.versao);
    reiniciar_rhboot("Firmware instalado", txt);
}

// ------------------------------------------------------------------ thread

static void *trabalhador(void *arg)
{
    (void)arg;
    while (true) {
        trancar();
        while (G.job == JOB_NENHUM && !G.sair)
            pthread_cond_wait(&G.cond, &G.mtx);
        if (G.sair) {
            soltar();
            break;
        }
        Job j = G.job;
        bool lista[UPD_MAX_COMP];
        memcpy(lista, G.job_lista, sizeof lista);
        G.ocupado = G.v.ocupado = true;
        G.cancelar = false;
        soltar();

        switch (j) {
        case JOB_PROCURAR:   fazer_procurar(); break;
        case JOB_ATUALIZAR:  fazer_atualizar(lista, false); break;
        case JOB_FW_PREPARAR: fazer_atualizar(lista, true); break;
        case JOB_FW_PEDIDO:  fazer_fw_pedido(); break;
        case JOB_FW_INSTALAR: fazer_fw_instalar(); break;
        default: break;
        }

        trancar();
        G.job = JOB_NENHUM;
        G.ocupado = G.v.ocupado = false;
        G.v.passo[0] = '\0';
        if (G.v.dlg == DLG_PROGRESSO || G.v.dlg == DLG_CARREGADOR)
            G.v.dlg = DLG_NENHUM;
        pthread_cond_broadcast(&G.cond);
        soltar();
    }
    return NULL;
}

// Com o lock.
static bool pedir(Job j, const bool *lista)
{
    if (G.ocupado || G.job != JOB_NENHUM)
        return false;
    G.job = j;
    if (lista)
        memcpy(G.job_lista, lista, sizeof G.job_lista);
    G.ocupado = G.v.ocupado = true;
    pthread_cond_broadcast(&G.cond);
    return true;
}

// ------------------------------------------------------------------ API

bool updater_iniciar(bool modo_applet)
{
    G.modo_applet = modo_applet;
    sistema_iniciar();
    pendentes_terminar();
    updini_carregar(&G.ini);
    versoes_carregar(&G.ver);
    trancar();
    G.v.n = G.ini.n;
    for (int i = 0; i < G.ini.n; i++) {
        UpdLinha *l = &G.v.lin[i];
        snprintf(l->nome, sizeof l->nome, "%s", G.ini.c[i].nome);
        snprintf(l->instalada, sizeof l->instalada, "%s", versoes_de(&G.ver, G.ini.c[i].nome));
        l->reiniciar = G.ini.c[i].reiniciar;
        l->estado = G.ini.c[i].recusa[0] ? LIN_RECUSADO : LIN_ESPERA;
        snprintf(l->nota, sizeof l->nota, "%s", G.ini.c[i].recusa[0] ? G.ini.c[i].recusa : "Aperte X para procurar");
    }
    snprintf(G.v.resumo, sizeof G.v.resumo, "%s", G.ini.embutido ? "updater.ini recriado com o padrão" : "");
    soltar();
    ler_local();

    // Cópia velha (a emuNAND já está nessa versão): apaga.
    if (G.copiado.existe && G.emu_num && G.copiado.num <= G.emu_num) {
        registro("firmware copiado %s já está na emuNAND: apagando a cópia", G.copiado.versao);
        fw_apagar_copiado();
        fw_ler_copiado(&G.copiado);
        trancar();
        calcular_fw();
        soltar();
    }

    G.thr_ok = pthread_create(&G.thr, NULL, trabalhador, NULL) == 0;
    if (!G.thr_ok)
        registro("ERRO: thread do updater não iniciou");

    trancar();
    bool instalar = G.v.fw == FWE_INSTALAR;
    if (instalar) {
        char txt[600], livre[32], tam[32];
        util_mb(sistema_livre(), livre, sizeof livre);
        util_mb(G.copiado.bytes, tam, sizeof tam);
        snprintf(txt, sizeof txt,
                 "O RH Boot copiou o firmware %s da NAND original (%d arquivos, %s).\n"
                 "A emuNAND está no %s. Jogos, saves e configurações ficam.\n"
                 "Espaço livre no microSD: %s. Ligue o carregador antes de instalar.",
                 G.copiado.versao, G.copiado.arquivos, tam, G.v.fw_emu, livre);
        janela(DLG_FW_INSTALAR, "Instalar o firmware na emuNAND", txt, "Instalar", "Depois", 1);
        G.v.sel = 1;
    }
    soltar();
    return instalar;
}

void updater_fechar(void)
{
    if (G.thr_ok) {
        trancar();
        G.sair = true;
        G.cancelar = true;
        pthread_cond_broadcast(&G.cond);
        soltar();
        pthread_join(G.thr, NULL);
        G.thr_ok = false;
    }
    for (int i = 0; i < G.ini.n; i++)
        if (G.alvo[i].ok)
            gh_liberar(&G.alvo[i].rel);
    if (G.tem_rel_rh)
        gh_liberar(&G.rel_rh);
    rede_fechar();
    sistema_fechar();
}

void updater_entrou_na_aba(void)
{
    trancar();
    if (!G.entrou && !G.v.procurou && G.v.dlg == DLG_NENHUM)
        pedir(JOB_PROCURAR, NULL);
    G.entrou = true;
    if (!G.aviso_preparado_mostrado && G.ver.preparado && G.v.dlg == DLG_NENHUM && G.sys.num &&
        G.sys.num == G.emu_num) {
        janela(DLG_AVISO, "Pronto para a NAND original",
               "Agora você pode atualizar a NAND original pelo jeito normal da Nintendo "
               "(Configurações do sistema > Sistema > Atualização do sistema).\n"
               "Para isso, reinicie e escolha \"NAND original\" no RH Boot.", "OK", NULL, 0);
        G.aviso_preparado_mostrado = true;
    }
    soltar();
}

static void marcar_grupo(bool *lista, int i)
{
    lista[i] = true;
    const char *g = G.ini.c[i].grupo;
    if (!g[0])
        return;
    for (int k = 0; k < G.ini.n; k++)
        if (!strcmp(G.ini.c[k].grupo, g) &&
            (G.v.lin[k].estado == LIN_NOVA || G.v.lin[k].estado == LIN_AVISO_FW))
            lista[k] = true;
}

static int achar_nome(const char *nome)
{
    const Componente *c = updini_achar(&G.ini, nome);
    return c ? indice_de(c) : -1;
}

// Linha do firmware: A. (com o lock)
static void acao_fw(void)
{
    char txt[600];
    switch (G.v.fw) {
    case FWE_INSTALAR: {
        char livre[32], tam[32];
        util_mb(sistema_livre(), livre, sizeof livre);
        util_mb(G.copiado.bytes, tam, sizeof tam);
        snprintf(txt, sizeof txt,
                 "Firmware %s copiado da NAND original (%d arquivos, %s).\n"
                 "A emuNAND está no %s. Jogos, saves e configurações ficam.\n"
                 "Espaço livre no microSD: %s. Ligue o carregador antes de instalar.",
                 G.copiado.versao, G.copiado.arquivos, tam, G.v.fw_emu, livre);
        janela(DLG_FW_INSTALAR, "Instalar o firmware na emuNAND", txt, "Instalar", "Voltar", 1);
        break;
    }
    case FWE_COPIAR:
        snprintf(txt, sizeof txt,
                 "A NAND original está no %s e a emuNAND no %s.\n"
                 "O console reinicia no RH Boot, que copia o firmware da NAND original (só leitura) "
                 "e volta sozinho para a emuNAND. Depois o RH Launcher instala.", G.sys.versao, G.v.fw_emu);
        janela(DLG_PERGUNTA, "Atualizar firmware", txt, "Atualizar firmware", "Voltar", 1);
        G.acao_pergunta = ACAO_FW_COPIAR;
        break;
    case FWE_PREPARAR:
    case FWE_IGUAL: {
        bool lista[UPD_MAX_COMP] = { false };
        int n = 0;
        int ams = -1;
        for (int i = 0; i < G.ini.n; i++)
            if (G.ini.c[i].firmware)
                ams = i;
        int rhb = achar_nome("RH Boot");
        // Sem saber a versão nova de um dos dois, não dá para dizer que está pronto.
        for (int k = 0; k < 2; k++) {
            int i = k ? rhb : ams;
            if (i >= 0 && G.v.lin[i].estado == LIN_ERRO) {
                avisar(true, "%s: %s", G.v.lin[i].nome, G.v.lin[i].nota);
                return;
            }
        }
        bool rhb_zip = rhb >= 0 && G.v.lin[rhb].estado == LIN_PELO_ZIP;
        if (ams >= 0 && (G.v.lin[ams].estado == LIN_NOVA || G.v.lin[ams].estado == LIN_AVISO_FW)) {
            marcar_grupo(lista, ams);
            n++;
        }
        if (rhb >= 0 && G.v.lin[rhb].estado == LIN_NOVA) {
            lista[rhb] = true;
            n++;
        }
        if (!n) {
            if (G.v.fw == FWE_IGUAL && rhb_zip) {
                janela(DLG_AVISO, "Confira se há um RH Pack novo",
                       "O RH Boot e a lista aprovada atualizam pelo zip da release, e daqui não dá para ver se já "
                       "saiu um mais novo.\n"
                       "Antes de atualizar a NAND original, veja no GitHub se há uma release nova do RH Pack e, se "
                       "houver, instale pelo zip (LEIA-ME.txt, parte 7).", "OK", NULL, 0);
            } else if (G.v.fw == FWE_IGUAL) {
                G.ver.preparado = true;
                versoes_salvar(&G.ver);
                char b[16];
                util_fw_txt(G.ams_fw_max_inst, b, sizeof b);
                snprintf(txt, sizeof txt,
                         "O Atmosphère e o RH Boot já estão nas versões mais novas aprovadas%s%s%s.\n"
                         "Agora você pode atualizar a NAND original pelo jeito normal da Nintendo "
                         "(Configurações do sistema > Sistema > Atualização do sistema).\n"
                         "Para isso, reinicie e escolha \"NAND original\" no RH Boot.",
                         G.ams_fw_max_inst ? " (o Atmosphère suporta até o " : "",
                         G.ams_fw_max_inst ? b : "", G.ams_fw_max_inst ? ")" : "");
                janela(DLG_AVISO, "Pronto para a NAND original", txt, "OK", NULL, 0);
                calcular_fw();
            } else {
                avisar(true, "Nada para atualizar agora: aperte X para procurar de novo");
            }
            return;
        }
        memcpy(G.job_lista, lista, sizeof lista);
        snprintf(txt, sizeof txt, "Atualiza %s%s%s e reinicia no RH Boot.%s",
                 (ams >= 0 && lista[ams]) ? "o Atmosphère (e o Horizon OC)" : "",
                 (ams >= 0 && lista[ams] && rhb >= 0 && lista[rhb]) ? " e " : "",
                 (rhb >= 0 && lista[rhb]) ? "o RH Boot" : "",
                 G.v.fw == FWE_IGUAL ? "\nDepois você pode atualizar a NAND original." : "");
        janela(DLG_PERGUNTA, G.v.fw == FWE_IGUAL ? "Preparar para a NAND original" : "Preparar o firmware",
               txt, "Atualizar", "Voltar", 1);
        G.acao_pergunta = ACAO_FW_PREPARAR;
        break;
    }
    case FWE_NADA:
        pedir(JOB_PROCURAR, NULL);
        break;
    default:
        avisar(G.v.fw == FWE_ESPERAR || G.v.fw == FWE_ERRO, "%s", G.v.fw_nota);
        break;
    }
}

// Linha de componente: A. (com o lock)
static void acao_comp(int i)
{
    UpdLinha *l = &G.v.lin[i];
    bool lista[UPD_MAX_COMP] = { false };
    switch (l->estado) {
    case LIN_NOVA:
        marcar_grupo(lista, i);
        pedir(JOB_ATUALIZAR, lista);
        break;
    case LIN_AVISO_FW: {
        char txt[500];
        snprintf(txt, sizeof txt, "%s.\nO RH Updater não atualiza sozinho. Se tiver certeza (por exemplo, "
                 "lendo as notas da release), dá para atualizar assim mesmo.", l->nota);
        janela(DLG_PERGUNTA, l->nome, txt, "Atualizar mesmo assim", "Voltar", 1);
        G.acao_pergunta = ACAO_AMS_MESMO_ASSIM;
        G.acao_comp = i;
        break;
    }
    case LIN_ESPERA:
        pedir(JOB_PROCURAR, NULL);
        break;
    case LIN_TRAVADO:
    case LIN_PELO_ZIP:
        janela(DLG_AVISO, l->nome, l->motivo[0] ? l->motivo : l->nota, "OK", NULL, 0);
        break;
    case LIN_EM_DIA:
    case LIN_INSTALADO:
        avisar(false, "%s já está na versão mais nova", l->nome);
        break;
    default:
        avisar(true, "%s: %s", l->nome, l->nota);
        break;
    }
}

static void confirmar(void)
{
    bool lista[UPD_MAX_COMP];
    switch (G.acao_pergunta) {
    case ACAO_TUDO:
        memset(lista, 0, sizeof lista);
        for (int i = 0; i < G.ini.n; i++)
            if (G.v.lin[i].estado == LIN_NOVA)
                lista[i] = true;
        G.v.dlg = DLG_NENHUM;
        pedir(JOB_ATUALIZAR, lista);
        break;
    case ACAO_AMS_MESMO_ASSIM:
        memset(lista, 0, sizeof lista);
        marcar_grupo(lista, G.acao_comp);
        registro("updater: %s atualizado mesmo sem confirmar o firmware (escolha do usuário)",
                 G.ini.c[G.acao_comp].nome);
        G.v.dlg = DLG_NENHUM;
        pedir(JOB_ATUALIZAR, lista);
        break;
    case ACAO_FW_COPIAR:
        G.v.dlg = DLG_NENHUM;
        pedir(JOB_FW_PEDIDO, NULL);
        break;
    case ACAO_FW_PREPARAR:
        memcpy(lista, G.job_lista, sizeof lista);
        G.v.dlg = DLG_NENHUM;
        pedir(JOB_FW_PREPARAR, lista);
        break;
    default:
        G.v.dlg = DLG_NENHUM;
        break;
    }
    G.acao_pergunta = ACAO_NENHUMA;
}

UpdAcao updater_entrada(const UpdTeclas *t)
{
    UpdAcao ret = UPD_NADA;
    trancar();
    UpdVista *v = &G.v;
    int total = v->n + 2;
    switch (v->dlg) {
    case DLG_PROGRESSO:
    case DLG_CARREGADOR:
        if (t->b && (v->pode_cancelar || v->dlg == DLG_CARREGADOR)) {
            G.cancelar = true;
            avisar(true, "Cancelando...");
        }
        break;
    case DLG_REINICIAR:
        if (t->a)
            G.reiniciar_agora = true;
        break;
    case DLG_AVISO:
        if (t->a || t->b) {
            v->dlg = DLG_NENHUM;
            if (G.reabrir)
                ret = UPD_REABRIR_LAUNCHER;
        }
        break;
    case DLG_PERGUNTA:
        if (t->esq || t->dir || t->cima || t->baixo)
            v->dlg_sel ^= 1;
        if (t->b) {
            v->dlg = DLG_NENHUM;
            G.acao_pergunta = ACAO_NENHUMA;
        } else if (t->a) {
            if (v->dlg_sel == 0)
                confirmar();
            else {
                v->dlg = DLG_NENHUM;
                G.acao_pergunta = ACAO_NENHUMA;
            }
        }
        break;
    case DLG_FW_INSTALAR:
        if (t->esq || t->dir || t->cima || t->baixo)
            v->dlg_sel ^= 1;
        if (t->b || (t->a && v->dlg_sel == 1)) {
            v->dlg = DLG_NENHUM;
        } else if (t->a) {
            v->dlg = DLG_NENHUM;
            pedir(JOB_FW_INSTALAR, NULL);
        }
        break;
    case DLG_NENHUM:
        if (t->cima)
            v->sel = v->sel > 0 ? v->sel - 1 : total - 1;
        if (t->baixo)
            v->sel = v->sel < total - 1 ? v->sel + 1 : 0;
        if (t->esq)
            v->sel = v->sel > UPD_LINHAS ? v->sel - UPD_LINHAS : 0;
        if (t->dir)
            v->sel = v->sel + UPD_LINHAS < total ? v->sel + UPD_LINHAS : total - 1;
        if (t->x) {
            if (!pedir(JOB_PROCURAR, NULL))
                avisar(true, "Espere terminar");
        } else if (t->a && !G.ocupado) {
            if (v->sel == 0) {
                if (!v->procurou)
                    pedir(JOB_PROCURAR, NULL);
                else if (!v->n_novas)
                    avisar(v->n_erros > 0, "%s", v->n_erros ? v->resumo : "Nada para atualizar");
                else {
                    char txt[600] = "";
                    size_t n = 0;
                    bool reinicia = false;
                    for (int i = 0; i < v->n; i++)
                        if (v->lin[i].estado == LIN_NOVA) {
                            n += (size_t)snprintf(txt + n, sizeof txt - n, "%s%s %s", n ? ", " : "",
                                                  v->lin[i].nome, v->lin[i].nova);
                            reinicia |= v->lin[i].reiniciar;
                            if (n >= sizeof txt - 1)
                                break;
                        }
                    if (n < sizeof txt - 80)
                        snprintf(txt + n, sizeof txt - n, ".%s", reinicia ? "\nNo fim o console reinicia no RH Boot." : "");
                    janela(DLG_PERGUNTA, "Atualizar tudo", txt, "Atualizar tudo", "Voltar", 0);
                    G.acao_pergunta = ACAO_TUDO;
                }
            } else if (v->sel == 1) {
                acao_fw();
            } else {
                acao_comp(v->sel - 2);
            }
        }
        break;
    }
    if (v->sel < v->topo)
        v->topo = v->sel;
    if (v->sel >= v->topo + UPD_LINHAS)
        v->topo = v->sel - UPD_LINHAS + 1;
    soltar();
    return ret;
}

void updater_vista(UpdVista *v)
{
    trancar();
    *v = G.v;
    soltar();
    bool carregando = false;
    v->bateria = sistema_bateria(&carregando);
    v->carregando = carregando;
}

bool updater_prende_tela(void)
{
    trancar();
    bool p = G.ocupado || G.v.dlg != DLG_NENHUM;
    soltar();
    return p;
}

bool updater_pegar_aviso(char *txt, int tam, bool *erro)
{
    trancar();
    bool tem = G.tem_aviso;
    if (tem) {
        snprintf(txt, (size_t)tam, "%s", G.aviso);
        *erro = G.aviso_erro;
        G.tem_aviso = false;
    }
    soltar();
    return tem;
}

void updater_esperar(void)
{
    trancar();
    while (G.ocupado || G.job != JOB_NENHUM)
        pthread_cond_wait(&G.cond, &G.mtx);
    soltar();
}
