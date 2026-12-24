// RH Launcher — "Relatório do teste" (ver relatorio.h).
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "config.h"
#include "nuvem_ini.h"
#include "registro.h"
#include "relatorio.h"
#include "sistema.h"
#include "updater_ini.h"
#include "util.h"

static bool contem(const char *s, const char *p)
{
    size_t n = strlen(p);
    for (; *s; s++)
        if (strncasecmp(s, p, n) == 0)
            return true;
    return false;
}

bool relatorio_linha_proibida(const char *l)
{
    // Pedaços que só aparecem em credencial: o fim do ID do Google, o começo da chave e nomes de token.
    static const char *nunca[] = { "googleusercontent", "GOC" "SPX-", "refresh_token", "access_token",
                                   "client_secret", "segredo=", "senha", "password", "prod.keys", "title.keys",
                                   "número de série", "ssid", NULL };
    for (int i = 0; nunca[i]; i++)
        if (contem(l, nunca[i]))
            return true;
    // Número de série do Switch: X + 2 letras maiúsculas + 10 algarismos ou mais (XAW10012345678).
    for (const char *q = l; *q; q++) {
        if (q[0] != 'X' || !(q[1] >= 'A' && q[1] <= 'Z') || !(q[2] >= 'A' && q[2] <= 'Z'))
            continue;
        int d = 0;
        while (q[3 + d] >= '0' && q[3 + d] <= '9')
            d++;
        if (d >= 10)
            return true;
    }
    return false;
}

static void linha(FILE *f, const char *l)
{
    fprintf(f, "%s\n", relatorio_linha_proibida(l) ? "(linha omitida: parecia ter conta, chave ou senha)" : l);
}

// O fim de um log: as últimas `n` linhas (no máximo 64 KB lidos do fim).
static void fim_do_log(FILE *saida, const char *titulo, const char *rel, int n)
{
    char p[600];
    util_sd(p, sizeof p, rel);
    fprintf(saida, "\n== %s (%s)\n", titulo, rel + 1);
    FILE *f = fopen(p, "rb");
    if (!f) {
        fprintf(saida, "(não existe)\n");
        return;
    }
    fseek(f, 0, SEEK_END);
    long tam = ftell(f);
    long ini = tam > 65536 ? tam - 65536 : 0;
    fseek(f, ini, SEEK_SET);
    static char buf[65537];
    size_t lido = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[lido] = '\0';
    char *comeco = buf;
    if (ini > 0) {   // começou no meio de uma linha
        char *q = strchr(buf, '\n');
        comeco = q ? q + 1 : buf + lido;
    }
    int linhas = 0;
    for (char *q = comeco; *q; q++)
        linhas += *q == '\n';
    if (lido && buf[lido - 1] != '\n')
        linhas++;
    int pular = linhas > n ? linhas - n : 0;
    fprintf(saida, "(%ld bytes; %s)\n", tam, pular ? "as últimas linhas" : "inteiro");
    char *l = comeco;
    for (int i = 0; l && *l; i++) {
        char *q = strchr(l, '\n');
        if (q)
            *q = '\0';
        size_t k = strlen(l);
        if (k && l[k - 1] == '\r')
            l[k - 1] = '\0';
        if (i >= pular)
            linha(saida, l);
        l = q ? q + 1 : NULL;
    }
}

// Os relatórios de erro do Atmosphère: só nome, tamanho (o conteúdo vai pelo RH Transfer).
static int listar_erros(FILE *saida, const char *pasta_rel)
{
    char p[600];
    util_sd(p, sizeof p, pasta_rel);
    DIR *d = opendir(p);
    if (!d)
        return 0;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.')
            continue;
        char arq[900];
        snprintf(arq, sizeof arq, "%s/%s", p, e->d_name);
        struct stat st;
        if (stat(arq, &st) != 0 || !S_ISREG(st.st_mode))
            continue;
        fprintf(saida, "%s/%s (%lld bytes)\n", pasta_rel + 1, e->d_name, (long long)st.st_size);
        n++;
    }
    closedir(d);
    return n;
}

static const char *versao_app(const Biblioteca *b, const char *arquivo)
{
    for (int i = 0; i < b->n_apps; i++)
        if (b->apps[i].existe && strcasecmp(b->apps[i].arquivo, arquivo) == 0)
            return b->apps[i].versao[0] ? b->apps[i].versao : "(sem versão no NACP)";
    return "(não está no microSD)";
}

static void versao_pack(char *s, size_t tam)
{
    char p[600];
    util_sd(p, sizeof p, "/rhpack/version.json");
    size_t n = 0;
    char *t = util_ler(p, &n, 4096);
    snprintf(s, tam, "(sem rhpack/version.json)");
    if (!t)
        return;
    char *v = strstr(t, "\"versao\"");
    if (v && (v = strchr(v + 8, '"'))) {
        char *f = strchr(v + 1, '"');
        if (f && f - v - 1 < 32)
            snprintf(s, tam, "%.*s", (int)(f - v - 1), v + 1);
    }
    free(t);
}

// Conquistas do RH-Emu esperando o RetroAchievements (Prompt 6, D3-19): conta as linhas de
// switch/rhemu/conquistas/fila.json que começam com {"usuario" (o RH-Emu grava um item por linha, D-171).
// Só a quantidade: nada da linha (que tem o nome da conta) é guardado nem copiado.
int relatorio_conquistas_na_fila(const char *caminho)
{
    FILE *f = fopen(caminho, "r");
    if (!f)
        return 0;
    static const char inicio[] = "{\"usuario\"";
    const size_t n = sizeof inicio - 1;
    int total = 0;
    size_t pos = 0;        // quantos caracteres do começo da linha já bateram com `inicio`
    bool comeco = true;    // ainda no começo da linha (até n caracteres)
    int ch;
    while ((ch = fgetc(f)) != EOF) {
        if (ch == '\n') {
            pos = 0;
            comeco = true;
            continue;
        }
        if (!comeco)
            continue;
        if ((char)ch == inicio[pos]) {
            if (++pos == n) {
                total++;
                comeco = false;
            }
        } else {
            comeco = false;
        }
    }
    fclose(f);
    return total;
}

bool relatorio_gerar(const Biblioteca *b, time_t agora, char *rel, size_t tam, char *erro, size_t tam_erro)
{
    struct tm *tm = localtime(&agora);
    char data[32] = "sem-data", quando[40] = "sem data";
    if (tm) {
        strftime(data, sizeof data, "%Y-%m-%d-%H%M%S", tm);
        strftime(quando, sizeof quando, "%d/%m/%Y %H:%M:%S", tm);
    }
    snprintf(rel, tam, "%s/relatorio-%s.txt", RHL_RELATORIO_PASTA + 1, data);
    char pasta[600], arq[700], tmp[720];
    util_sd(pasta, sizeof pasta, RHL_RELATORIO_PASTA);
    snprintf(arq, sizeof arq, "%s/relatorio-%s.txt", pasta, data);
    snprintf(tmp, sizeof tmp, "%s.parcial", arq);
    if (!util_criar_pasta(pasta)) {
        snprintf(erro, tam_erro, "Não deu para criar a pasta rhpack/relatorio no microSD");
        return false;
    }
    FILE *f = fopen(tmp, "w");
    if (!f) {
        snprintf(erro, tam_erro, "Não deu para gravar no microSD (rhpack/relatorio)");
        return false;
    }
    char buf[256];
    fprintf(f, "RH Pack — Relatório do teste\n");
    fprintf(f, "Gerado em %s pelo RH Launcher %s.\n", quando, APP_VERSION);
    fprintf(f, "Sem número de série, chaves, contas, rede Wi-Fi nem o conteúdo do nuvem.ini.\n");

    fprintf(f, "\n== Versões\n");
    versao_pack(buf, sizeof buf);
    fprintf(f, "RH Pack: %s\n", buf);
    fprintf(f, "RH Launcher: %s\n", APP_VERSION);
    fprintf(f, "RH Transfer: %s\n", versao_app(b, "rh-transfer.nro"));
    fprintf(f, "RH Setup: %s\n", versao_app(b, "rhsetup.nro"));
    fprintf(f, "RH-Emu: %s\n", versao_app(b, "rhemu.nro"));
    Versoes *v = calloc(1, sizeof *v);
    if (v) {
        versoes_carregar(v);
        fprintf(f, "Registradas pelo RH Updater (switch/rh-launcher/versoes.ini):%s\n", v->n ? "" : " nenhuma");
        for (int i = 0; i < v->n; i++)
            fprintf(f, "  %s = %s\n", v->nome[i], v->tag[i]);
        free(v);
    }

    fprintf(f, "\n== Sistema\n");
    uint32_t num = 0;
    fprintf(f, "Firmware: %s\n", sistema_firmware(buf, sizeof buf, &num) ? buf : "(não li)");
    fprintf(f, "Atmosphère: %s\n", sistema_atmosphere(buf, sizeof buf) ? buf : "(não li)");
    int emu = sistema_emunand();
    fprintf(f, "Rodando em: %s\n", emu == 1 ? "emuNAND" : emu == 0 ? "NAND original" : "(não sei)");
    bool carregando = false;
    int bat = sistema_bateria(&carregando);
    if (bat >= 0)
        fprintf(f, "Bateria: %d%%%s\n", bat, carregando ? " (carregando)" : "");
    char mb[32];
    util_mb(sistema_livre(), mb, sizeof mb);
    fprintf(f, "Livre no microSD: %s\n", mb);

    fprintf(f, "\n== Nuvem e conquistas do RH-Emu (switch/rhemu/nuvem.ini e conquistas/)\n");
    char p[600];
    util_sd(p, sizeof p, "/" NUVEM_CAMINHO_REL);
    NuvemEstado ne = nuvem_estado(p, NULL);
    fprintf(f, "Existe: %s\n", ne == NUVEM_NAO_EXISTE ? "não" : "sim");
    fprintf(f, "Tem as duas linhas (identificador e segredo, no formato certo): %s\n", ne == NUVEM_VALIDO ? "sim" : "não");
    util_sd(p, sizeof p, "/switch/rhemu/nuvem/conta.txt");
    fprintf(f, "Login no Google feito (nuvem/conta.txt existe): %s\n", util_existe(p) ? "sim" : "não");
    util_sd(p, sizeof p, "/switch/rhemu/conquistas/fila.json");
    fprintf(f, "Conquistas guardadas no microSD esperando o RetroAchievements: %d\n", relatorio_conquistas_na_fila(p));
    util_sd(p, sizeof p, "/switch/rhemu/conquistas/conta.txt");
    fprintf(f, "Login no RetroAchievements feito (conquistas/conta.txt existe): %s\n", util_existe(p) ? "sim" : "não");

    fprintf(f, "\n== Relatórios de erro do Atmosphère (baixe pelo RH Transfer)\n");
    int ne_ = listar_erros(f, "/atmosphere/crash_reports") + listar_erros(f, "/atmosphere/fatal_errors") +
              listar_erros(f, "/atmosphere/fatal_reports");
    if (!ne_)
        fprintf(f, "Nenhum.\n");

    fim_do_log(f, "RH-Emu: fim do log", "/switch/rhemu/log.txt", RHL_RELATORIO_LINHAS);
    fim_do_log(f, "RH Boot: fim do log da emuNAND", "/rhpack/logs/rhboot-emunand.txt", RHL_RELATORIO_LINHAS);
    fim_do_log(f, "RH Launcher: fim do log", RHL_LOG, 20);
    fprintf(f, "\n== Fim do relatório\n");
    bool ok = !ferror(f);
    ok = (fclose(f) == 0) && ok;
    if (ok) {
        remove(arq);
        ok = rename(tmp, arq) == 0;
    }
    if (!ok) {
        remove(tmp);
        snprintf(erro, tam_erro, "Não deu para gravar o relatório no microSD");
        return false;
    }
    registro("relatório do teste gravado: %s", rel);
    return true;
}
