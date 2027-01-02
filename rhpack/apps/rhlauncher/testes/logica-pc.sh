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
#include <time.h>
#include <unistd.h>
#include <utime.h>
#include "apps.h"
#include "meusapps.h"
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

static long long tamanho(const char *rel)
{
    char p[600];
    struct stat st;
    snprintf(p, sizeof p, "%s%s", rhl_sd(), rel);
    return stat(p, &st) == 0 ? (long long)st.st_size : -1;
}

static int mesmo(const char *a, const char *b)   // conteúdo igual
{
    char pa[600], pb[600];
    snprintf(pa, sizeof pa, "%s%s", rhl_sd(), a);
    snprintf(pb, sizeof pb, "%s%s", rhl_sd(), b);
    FILE *fa = fopen(pa, "rb"), *fb = fopen(pb, "rb");
    int ok = fa && fb;
    while (ok) {
        int ca = fgetc(fa), cb = fgetc(fb);
        if (ca != cb) ok = 0;
        if (ca == EOF) break;
    }
    if (fa) fclose(fa);
    if (fb) fclose(fb);
    return ok;
}

static void escrever(const char *rel, const char *txt)
{
    char p[600];
    snprintf(p, sizeof p, "%s%s", rhl_sd(), rel);
    FILE *f = fopen(p, "wb");
    fputs(txt, f);
    fclose(f);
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
    CONFERE(p && strstr(p, "OlympusPort.nro\n") && strstr(p, "rhemu.nro\n"), "pesados.txt criado com OlympusPort e RH-Emu");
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
    CONFERE(b.apps[achar("OlympusPort.nro")].pesado && b.apps[achar("rhemu.nro")].pesado &&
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
    fputs("# comentário\nGoldleaf\n/switch/DBI/DBI.nro\n\n  rhemu.nro  \r\n", f);
    fclose(f);
    biblioteca_carregar(&b);
    CONFERE(b.apps[achar("Goldleaf.nro")].pesado && b.apps[achar("DBI.nro")].pesado && b.apps[achar("rhemu.nro")].pesado &&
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

    // ------------------------------------------------ switch/MeusApps/ (D3-32)
    biblioteca_carregar(&b);
    int antes = b.n_apps;
    static char rels[700][512];
    for (int k = 0; k < b.n_apps; k++) snprintf(rels[k], 512, "%s", b.apps[k].rel);
    CONFERE(tamanho("/switch/MeusApps") < 0, "sem a pasta MeusApps antes da conferência");
    int tr = meusapps_conferir();
    CONFERE(tr == 4, "conferência cria as 4 cópias dos originais que existem (%d)", tr);
    CONFERE(mesmo("/hbmenu.nro", "/switch/MeusApps/RH-Launcher.nro") && mesmo("/switch/DBI/DBI.nro", "/switch/MeusApps/DBI.nro") &&
            mesmo("/switch/rh-transfer/rh-transfer.nro", "/switch/MeusApps/RH-Transfer.nro") &&
            mesmo("/switch/moonlight/moonlight.nro", "/switch/MeusApps/Moonlight.nro"), "cada cópia igual byte a byte ao original");
    CONFERE(tamanho("/switch/MeusApps/NXThemes-Installer.nro") < 0, "original que falta (NXThemes): sem cópia, nada quebra");
    p = ler("/switch/MeusApps/LEIA-ME.txt");
    CONFERE(p && strstr(p, "DBI.nro  <-  switch/DBI/DBI.nro\r\n") && strstr(p, "RH-Launcher.nro  <-  hbmenu.nro\r\n"),
            "LEIA-ME.txt da pasta lista cada cópia e o original");
    biblioteca_carregar(&b);
    int iguais_lista = b.n_apps == antes;
    for (int k = 0; iguais_lista && k < b.n_apps; k++) iguais_lista = !strcmp(rels[k], b.apps[k].rel);
    CONFERE(iguais_lista, "lista do RH Launcher igual com a pasta MeusApps presente (%d apps)", b.n_apps);
    int em_meus = 0;
    for (int k = 0; k < b.n_apps; k++) em_meus += strncasecmp(b.apps[k].rel, "/switch/MeusApps/", 17) == 0;
    CONFERE(em_meus == 0 && achar("RH-Launcher.nro") < 0, "nenhum app de switch/MeusApps/ na lista (sem duplicar)");
    CONFERE(meusapps_conferir() == 0, "abrir de novo sem mudança: nada trocado");
    escrever("/switch/MeusApps/meu-arquivo.txt", "do dono");
    escrever("/switch/MeusApps/Meu-App.nro", "do dono");
    // original trocado à mão com o mesmo tamanho (só o conteúdo muda)
    long long t0 = tamanho("/switch/DBI/DBI.nro");
    char pp2[600];
    snprintf(pp2, sizeof pp2, "%s/switch/DBI/DBI.nro", rhl_sd());
    FILE *fd = fopen(pp2, "r+b"); fseek(fd, 0x40, SEEK_SET); fputc('Z', fd); fclose(fd);
    struct utimbuf ut = { .actime = time(NULL) + 60, .modtime = time(NULL) + 60 };   // data nova, mesmo tamanho
    snprintf(pp2, sizeof pp2, "%s/switch/DBI/DBI.nro", rhl_sd()); utime(pp2, &ut);
    CONFERE(tamanho("/switch/DBI/DBI.nro") == t0 && meusapps_conferir() == 1 && mesmo("/switch/DBI/DBI.nro", "/switch/MeusApps/DBI.nro"),
            "original mudado com o mesmo tamanho: compara o conteúdo e troca só essa cópia");
    escrever("/switch/rh-transfer/rh-transfer.nro", "RH Transfer novo, pelo RH Transfer");
    CONFERE(meusapps_conferir() == 1 && mesmo("/switch/rh-transfer/rh-transfer.nro", "/switch/MeusApps/RH-Transfer.nro"),
            "original trocado à mão (outro tamanho): cópia trocada");
    p = ler(RHL_LOG);
    CONFERE(p && strstr(p, "MeusApps: RH-Transfer.nro trocada (diferente do original"), "a troca fica no log.txt");
    snprintf(pp2, sizeof pp2, "%s/switch/MeusApps/Moonlight.nro", rhl_sd()); remove(pp2);
    CONFERE(meusapps_conferir() == 1 && mesmo("/switch/moonlight/moonlight.nro", "/switch/MeusApps/Moonlight.nro"),
            "cópia apagada pelo dono: volta");
    CONFERE(ler("/switch/MeusApps/meu-arquivo.txt") && !strcmp(ler("/switch/MeusApps/Meu-App.nro"), "do dono"),
            "arquivos do dono na pasta ficam como estão");
    escrever("/switch/DBI/DBI.nro", "DBI do RH Updater");
    CONFERE(meusapps_trocar("switch/DBI/DBI.nro") && mesmo("/switch/DBI/DBI.nro", "/switch/MeusApps/DBI.nro"),
            "RH Updater gravou o original: cópia trocada na hora");
    CONFERE(!meusapps_trocar("switch/DBI/translation.bin"), "arquivo fora da lista: nada");
    char cmd[700];
    snprintf(cmd, sizeof cmd, "rm -rf '%s/switch/MeusApps'", rhl_sd());
    CONFERE(system(cmd) == 0 && meusapps_conferir() == 4 && ler("/switch/MeusApps/LEIA-ME.txt"),
            "pasta apagada: volta inteira na próxima abertura");
    meusapps_iniciar();
    meusapps_fechar();
    CONFERE(1, "thread inicia e para sem travar");

    printf("\n%d/%d\n", total - falhas, total);
    return falhas != 0;
}
C
gcc -Wall -Wextra -Wno-format-truncation -O2 -DRHL_TESTE_PC -I"$APP/source" -o "$T/teste" \
    "$APP/source/apps.c" "$APP/source/meusapps.c" "$APP/source/registro.c" "$T/teste.c" -lpthread
RHL_SD="$T/sd" "$T/teste"

# ---------------------------------------------------------------- Relatório do teste (D3-15)
echo "== Relatório do teste"
R="$T/sd2"; mkdir -p "$R/switch/rhemu/nuvem" "$R/rhpack/logs" "$R/atmosphere/crash_reports" "$R/atmosphere/fatal_errors" \
  "$R/switch/rh-launcher"
printf '{\n  "nome": "RH Pack",\n  "versao": "0.3"\n}\n' > "$R/rhpack/version.json"
for i in $(seq 1 60); do echo "linha $i do RH-Emu: jogo Teste (USA)"; done > "$R/switch/rhemu/log.txt"
# Linhas que nunca podem ir para o relatório (montadas em pedaços: nada inteiro no repositório).
FIM=".apps.google""usercontent.com" PRE="GOC""SPX-"
echo "cliente 123-abc$FIM" >> "$R/switch/rhemu/log.txt"
echo "chave ${PRE}AbCdEfGhIjKlMnOpQrStUvWx" >> "$R/switch/rhemu/log.txt"
echo "console XAW10012345678 ligado" >> "$R/switch/rhemu/log.txt"
echo "ultima linha do RH-Emu" >> "$R/switch/rhemu/log.txt"
printf 'Etapa 1\nNa tela: emuNAND criada\n' > "$R/rhpack/logs/rhboot-emunand.txt"
printf 'identificador=123-abc%s\nsegredo=%sAbCdEfGhIjKlMnOpQrStUvWx\n' "$FIM" "$PRE" > "$R/switch/rhemu/nuvem.ini"
printf 'token-de-mentira' > "$R/switch/rhemu/nuvem/conta.txt"
printf 'crash' > "$R/atmosphere/crash_reports/01234_0100000000001000.log"
printf 'fatal' > "$R/atmosphere/fatal_errors/report_0123.bin"
printf '[versoes]\nAtmosphère=1.12.3\n' > "$R/switch/rh-launcher/versoes.ini"
# Fila das conquistas sem internet (D3-19), no formato do RH-Emu (um item por linha, D-171): 3 itens.
mkdir -p "$R/switch/rhemu/conquistas"
{ echo '{"versao":1,"fila":['
  for i in 1 2 3; do echo "{\"usuario\":\"ContaSecretaRA\",\"jogo\":1234,\"hash\":\"abcdef\",\"conquista\":10$i,\"modo\":\"normal\",\"quando\":179810820$i},"; done
  echo '  {"usuario" no meio de outra linha não conta'
  echo ']}'; } > "$R/switch/rhemu/conquistas/fila.json"
printf 'ContaSecretaRA\ntoken-ra-de-mentira\n' > "$R/switch/rhemu/conquistas/conta.txt"
cat > "$T/rel.c" <<'C'
#include <stdio.h>
#include <string.h>
#include "relatorio.h"
#include "registro.h"
int main(void)
{
    static Biblioteca b;
    registro_iniciar();
    biblioteca_carregar(&b);
    char rel[300], erro[200];
    if (!relatorio_gerar(&b, 1798108200, rel, sizeof rel, erro, sizeof erro)) { printf("erro: %s\n", erro); return 1; }
    printf("%s\n", rel);
    return 0;
}
C
gcc -Wall -Wextra -Wno-format-truncation -O2 -DRHL_TESTE_PC -I"$APP/source" -I"$APP/../comum" -o "$T/rel" "$T/rel.c" \
    "$APP/source/relatorio.c" "$APP/source/apps.c" "$APP/source/registro.c" "$APP/source/util.c" "$APP/source/sistema.c" \
    "$APP/source/updater_ini.c" "$APP/source/regras.c" "$APP/../comum/nuvem_ini.c"
REL="$(TZ=UTC RHL_SD="$R" RHL_FW=21.0.0 RHL_AMS=1.12.3 RHL_EMUNAND=1 "$T/rel")"
F="$R/$REL"
falhas=0
c() { if eval "$2"; then echo "ok     $1"; else echo "FALHA  $1"; falhas=$((falhas+1)); fi; }
c "caminho rhpack/relatorio/relatorio-<data>.txt" '[ "$REL" = rhpack/relatorio/relatorio-2026-12-24-103000.txt ] && [ -f "$F" ]'
c "versão do pack" 'grep -qx "RH Pack: 0.3" "$F"'
c "versão do RH Launcher" 'grep -q "^RH Launcher: " "$F"'
c "versão de cada app" 'grep -q "^RH Transfer: " "$F" && grep -q "^RH Setup: " "$F" && grep -q "^RH-Emu: " "$F"'
c "firmware e Atmosphère" 'grep -qx "Firmware: 21.0.0" "$F" && grep -qx "Atmosphère: 1.12.3" "$F"'
c "emuNAND" 'grep -qx "Rodando em: emuNAND" "$F"'
c "nuvem.ini: só sim" 'grep -qx "Existe: sim" "$F" && grep -qx "Tem as duas linhas (identificador e segredo, no formato certo): sim" "$F"'
c "login: só sim ou não" 'grep -qx "Login no Google feito (nuvem/conta.txt existe): sim" "$F"'
c "conquistas na fila: só a quantidade" 'grep -qx "Conquistas guardadas no microSD esperando o RetroAchievements: 3" "$F"'
c "login no RetroAchievements: só sim" 'grep -qx "Login no RetroAchievements feito (conquistas/conta.txt existe): sim" "$F"'
c "nenhuma linha da fila nem da conta do RetroAchievements" '! grep -q -e "ContaSecretaRA" -e "token-ra" -e "usuario" -e "\"jogo\"" -e "179810820" "$F"'
c "relatórios de erro listados" 'grep -q "atmosphere/crash_reports/01234_0100000000001000.log (5 bytes)" "$F" && grep -q "atmosphere/fatal_errors/report_0123.bin" "$F"'
c "fim do log do RH-Emu (sem as primeiras linhas)" 'grep -q "ultima linha do RH-Emu" "$F" && ! grep -q "linha 5 do RH-Emu" "$F"'
c "nome do jogo do log fica (está no log)" 'grep -q "jogo Teste (USA)" "$F"'
c "fim do log do RH Boot" 'grep -q "Na tela: emuNAND criada" "$F"'
c "nada do ID, da chave, do token nem do número de série" '! grep -q -e "$FIM" -e "$PRE" -e "abc" -e "token-de-mentira" -e "XAW100" "$F"'
c "linhas omitidas no lugar" '[ "$(grep -c "linha omitida" "$F")" = 3 ]'
c "sem .parcial no fim" '[ -z "$(ls "$R/rhpack/relatorio" | grep parcial)" ]'
rm "$R/switch/rhemu/nuvem.ini" "$R/switch/rhemu/conquistas/fila.json" "$R/switch/rhemu/conquistas/conta.txt"
REL2="$(TZ=UTC RHL_SD="$R" RHL_EMUNAND=0 "$T/rel")"
c "sem nuvem.ini: não" 'grep -qx "Existe: não" "$R/$REL2" && grep -qx "Rodando em: NAND original" "$R/$REL2"'
c "sem fila e sem conta: 0 e não" 'grep -qx "Conquistas guardadas no microSD esperando o RetroAchievements: 0" "$R/$REL2" && grep -qx "Login no RetroAchievements feito (conquistas/conta.txt existe): não" "$R/$REL2"'
# ---------------------------------------------------------------- Versões de três partes (v0.4.1, D41-21; v0.4.2, D42-21; v0.4.3, D43-41; v0.4.4, D44-41)
# A v0.4.1 tem de ficar acima da v0.4 e abaixo da v0.5 no RH Updater, a v0.4.2 acima da v0.4.1, a v0.4.3 acima da v0.4.2 e a v0.4.4 acima da v0.4.3, todas abaixo da v0.5, e ser aceitas pelo build.yml (decidir.py), pelo
# build.py e pelo limpeza.yml.
echo "== Versões de três partes"
cat > "$T/ver.c" <<'C'
#include <stdio.h>
#include "util.h"
int main(void)
{
    static const struct { const char *a, *b; int r; } casos[] = {
        { "v0.4.1", "v0.4", 1 }, { "v0.4", "v0.4.1", -1 }, { "v0.4.1", "v0.5", -1 }, { "v0.5", "v0.4.1", 1 },
        { "v0.4.1", "0.4.1", 0 }, { "v0.4", "v0.4.0", 0 }, { "v0.4.1", "v0.4.0", 1 }, { "v0.4.10", "v0.4.9", 1 },
        { "v0.4.1", "v0.3.2", 1 }, { "v1.0", "v0.4.1", 1 },
        { "v0.4.2", "v0.4.1", 1 }, { "v0.4.1", "v0.4.2", -1 }, { "v0.4.2", "v0.5", -1 }, { "v0.5", "v0.4.2", 1 },
        { "v0.4.2", "0.4.2", 0 }, { "v0.4.2", "v0.4", 1 }, { "v0.4.2", "v0.5.0", -1 }, { "v0.4.2", "v0.4.2.0", 0 },
        { "v0.4.3", "v0.4.2", 1 }, { "v0.4.2", "v0.4.3", -1 }, { "v0.4.3", "v0.5", -1 }, { "v0.5", "v0.4.3", 1 },
        { "v0.4.3", "0.4.3", 0 }, { "v0.4.3", "v0.4.1", 1 }, { "v0.4.3", "v0.4.3.0", 0 }, { "v0.4.3", "v0.4.10", -1 },
        { "v0.4.4", "v0.4.3", 1 }, { "v0.4.3", "v0.4.4", -1 }, { "v0.4.4", "v0.5", -1 }, { "v0.5", "v0.4.4", 1 },
        { "v0.4.4", "0.4.4", 0 }, { "v0.4.4", "v0.4.2", 1 }, { "v0.4.4", "v0.4.4.0", 0 }, { "v0.4.4", "v0.4.10", -1 },
    };
    int falhas = 0;
    for (unsigned i = 0; i < sizeof casos / sizeof casos[0]; i++) {
        int r = util_versao_cmp(casos[i].a, casos[i].b);
        r = r > 0 ? 1 : r < 0 ? -1 : 0;
        printf("%s  util_versao_cmp(%s, %s) = %d\n", r == casos[i].r ? "ok    " : "FALHA ", casos[i].a, casos[i].b, r);
        falhas += r != casos[i].r;
    }
    return falhas != 0;
}
C
gcc -Wall -Wextra -Wno-format-truncation -O2 -DRHL_TESTE_PC -I"$APP/source" -o "$T/ver" "$T/ver.c" \
    "$APP/source/util.c" "$APP/source/registro.c"
"$T/ver" || falhas=$((falhas+1))
RAIZ="$(cd "$APP/../../.." && pwd)"
LIMPEZA_RE="$(grep -o "grep -qxE '[^']*'" "$RAIZ/.github/workflows/limpeza.yml" | head -1 | cut -d"'" -f2)"
c "limpeza.yml aceita v0.4.1 (e recusa 0.4.1 e v0.4.)" \
  '[ -n "$LIMPEZA_RE" ] && printf v0.4.1 | grep -qxE "$LIMPEZA_RE" && ! printf 0.4.1 | grep -qxE "$LIMPEZA_RE" && ! printf v0.4. | grep -qxE "$LIMPEZA_RE"'
c "limpeza.yml aceita v0.4.2 (e recusa 0.4.2)" \
  '[ -n "$LIMPEZA_RE" ] && printf v0.4.2 | grep -qxE "$LIMPEZA_RE" && ! printf 0.4.2 | grep -qxE "$LIMPEZA_RE"'
c "limpeza.yml aceita v0.4.3 (e recusa 0.4.3)" \
  '[ -n "$LIMPEZA_RE" ] && printf v0.4.3 | grep -qxE "$LIMPEZA_RE" && ! printf 0.4.3 | grep -qxE "$LIMPEZA_RE"'
c "limpeza.yml aceita v0.4.4 (e recusa 0.4.4)" \
  '[ -n "$LIMPEZA_RE" ] && printf v0.4.4 | grep -qxE "$LIMPEZA_RE" && ! printf 0.4.4 | grep -qxE "$LIMPEZA_RE"'
c "decidir.py (build.yml) e build.py aceitam v0.4.1" '[ "$(cd "$RAIZ" && python3 -I -c "
import re
d = open(\"rhpack/tools/decidir.py\", encoding=\"utf-8\").read()
b = open(\"rhpack/build.py\", encoding=\"utf-8\").read()
rd = re.search(r\"re\.fullmatch\(r\\\"([^\\\"]+)\\\", versao\)\", d)[1]
rb = re.search(r\"re\.fullmatch\(r\\\"([^\\\"]+)\\\", str\(pack\", b)[1]
print(bool(re.fullmatch(rd, \"v0.4.1\")) and not re.fullmatch(rd, \"0.4.1\") and bool(re.fullmatch(rb, \"0.4.1\")))
")" = True ]'
c "decidir.py (build.yml) e build.py aceitam v0.4.2" '[ "$(cd "$RAIZ" && python3 -I -c "
import re
d = open(\"rhpack/tools/decidir.py\", encoding=\"utf-8\").read()
b = open(\"rhpack/build.py\", encoding=\"utf-8\").read()
rd = re.search(r\"re\.fullmatch\(r\\\"([^\\\"]+)\\\", versao\)\", d)[1]
rb = re.search(r\"re\.fullmatch\(r\\\"([^\\\"]+)\\\", str\(pack\", b)[1]
print(bool(re.fullmatch(rd, \"v0.4.2\")) and not re.fullmatch(rd, \"0.4.2\") and bool(re.fullmatch(rb, \"0.4.2\")))
")" = True ]'
c "decidir.py (build.yml) e build.py aceitam v0.4.3" '[ "$(cd "$RAIZ" && python3 -I -c "
import re
d = open(\"rhpack/tools/decidir.py\", encoding=\"utf-8\").read()
b = open(\"rhpack/build.py\", encoding=\"utf-8\").read()
rd = re.search(r\"re\.fullmatch\(r\\\"([^\\\"]+)\\\", versao\)\", d)[1]
rb = re.search(r\"re\.fullmatch\(r\\\"([^\\\"]+)\\\", str\(pack\", b)[1]
print(bool(re.fullmatch(rd, \"v0.4.3\")) and not re.fullmatch(rd, \"0.4.3\") and bool(re.fullmatch(rb, \"0.4.3\")))
")" = True ]'
c "decidir.py (build.yml) e build.py aceitam v0.4.4" '[ "$(cd "$RAIZ" && python3 -I -c "
import re
d = open(\"rhpack/tools/decidir.py\", encoding=\"utf-8\").read()
b = open(\"rhpack/build.py\", encoding=\"utf-8\").read()
rd = re.search(r\"re\.fullmatch\(r\\\"([^\\\"]+)\\\", versao\)\", d)[1]
rb = re.search(r\"re\.fullmatch\(r\\\"([^\\\"]+)\\\", str\(pack\", b)[1]
print(bool(re.fullmatch(rd, \"v0.4.4\")) and not re.fullmatch(rd, \"0.4.4\") and bool(re.fullmatch(rb, \"0.4.4\")))
")" = True ]'
c "depois da v0.4.1 vem a v0.5 (o \"em breve\" do LEIA-ME)" \
  '[ "$(cd "$RAIZ/rhpack/tools" && python3 -I -c "import sys; sys.path.insert(0, \".\"); import consoles; print(consoles.proxima(\"0.4.1\"), consoles.quando_em_breve(\"0.4.1\"))")" = "v0.5 v0.5" ]'
c "depois da v0.4.2 vem a v0.5 (o \"em breve\" do LEIA-ME)" \
  '[ "$(cd "$RAIZ/rhpack/tools" && python3 -I -c "import sys; sys.path.insert(0, \".\"); import consoles; print(consoles.proxima(\"0.4.2\"), consoles.quando_em_breve(\"0.4.2\"))")" = "v0.5 v0.5" ]'
c "depois da v0.4.3 vem a v0.5 (o \"em breve\" do LEIA-ME)" \
  '[ "$(cd "$RAIZ/rhpack/tools" && python3 -I -c "import sys; sys.path.insert(0, \".\"); import consoles; print(consoles.proxima(\"0.4.3\"), consoles.quando_em_breve(\"0.4.3\"))")" = "v0.5 v0.5" ]'
c "depois da v0.4.4 vem a v0.5 (o \"em breve\" do LEIA-ME)" \
  '[ "$(cd "$RAIZ/rhpack/tools" && python3 -I -c "import sys; sys.path.insert(0, \".\"); import consoles; print(consoles.proxima(\"0.4.4\"), consoles.quando_em_breve(\"0.4.4\"))")" = "v0.5 v0.5" ]'
c "a versão do pack (version.json e packages.json) é a 0.4.4" \
  '[ "$(cd "$RAIZ/rhpack" && python3 -I -c "import json; print(json.load(open(\"version.json\"))[\"versao\"], json.load(open(\"packages.json\"))[\"pack\"][\"versao\"])")" = "0.4.4 0.4.4" ]'
# Prompt U (D43-5): Ajustes → Nuvem do RH-Emu abre o RH-Emu com --nuvem --voltar rhlauncher (não mais o RH Setup).
cat > "$T/nuvem.c" <<'C'
#include <stdio.h>
#include "util.h"
int main(void)
{
    char nro[512], argv[600];
    bool tem = util_nuvem_rhemu(nro, sizeof nro, argv, sizeof argv);
    printf("%d\n%s\n%s\n", tem, nro, argv);
    return 0;
}
C
gcc -Wall -Wextra -Wno-format-truncation -O2 -DRHL_TESTE_PC -I"$APP/source" -o "$T/nuvem" "$T/nuvem.c" "$APP/source/util.c" \
    "$APP/source/apps.c" "$APP/source/registro.c"
N="$T/sd-nuvem"
mkdir -p "$N/switch/rhemu"
SEM="$(RHL_SD="$N" "$T/nuvem")"
touch "$N/switch/rhemu/rhemu.nro"
COM="$(RHL_SD="$N" "$T/nuvem")"
c "Nuvem do RH-Emu: sem o rhemu.nro, não abre" '[ "$(printf "%s\n" "$SEM" | head -1)" = 0 ]'
c "Nuvem do RH-Emu: abre o rhemu.nro com --nuvem --voltar rhlauncher" \
  '[ "$COM" = "$(printf "1\n%s\n%s" "$N/switch/rhemu/rhemu.nro" "$N/switch/rhemu/rhemu.nro --nuvem --voltar rhlauncher")" ]'
c "Nuvem do RH-Emu: o main.c usa o RH-Emu, não o RH Setup --nuvem" \
  'grep -q "abrir_rhemu_nuvem()" "$APP/source/main.c" && ! grep -q "rhsetup.*--nuvem\|RHL_RHSETUP_NRO.*nuvem" "$APP/source/main.c"'
# Prompt R (D44-2): Ajustes → Conquistas do RH-Emu abre o RH-Emu com --conquistas --voltar rhlauncher (o login é um só, o do RH-Emu).
cat > "$T/conq.c" <<'C'
#include <stdio.h>
#include "util.h"
int main(void)
{
    char nro[512], argv[600];
    bool tem = util_conquistas_rhemu(nro, sizeof nro, argv, sizeof argv);
    printf("%d\n%s\n%s\n", tem, nro, argv);
    return 0;
}
C
gcc -Wall -Wextra -Wno-format-truncation -O2 -DRHL_TESTE_PC -I"$APP/source" -o "$T/conq" "$T/conq.c" "$APP/source/util.c" \
    "$APP/source/apps.c" "$APP/source/registro.c"
Q="$T/sd conq"
mkdir -p "$Q/switch/rhemu"
SEMQ="$(RHL_SD="$Q" "$T/conq")"
touch "$Q/switch/rhemu/rhemu.nro"
COMQ="$(RHL_SD="$Q" "$T/conq")"
c "Conquistas do RH-Emu: sem o rhemu.nro, não abre" '[ "$(printf "%s\n" "$SEMQ" | head -1)" = 0 ]'
c "Conquistas do RH-Emu: abre o rhemu.nro com --conquistas --voltar rhlauncher (caminho com espaço entre aspas)" \
  '[ "$COMQ" = "$(printf "1\n%s\n\"%s\" %s" "$Q/switch/rhemu/rhemu.nro" "$Q/switch/rhemu/rhemu.nro" "--conquistas --voltar rhlauncher")" ]'
c "Conquistas do RH-Emu: o main.c abre no item 2 de Ajustes e não tem login próprio" \
  'grep -q "ajuste_sel == 2 && abrir_rhemu_conquistas()" "$APP/source/main.c" && ! grep -qiE "swkbd|\<senha\>" "$APP/source/main.c"'
c "Ajustes tem 3 itens, o último é Conquistas do RH-Emu" \
  'grep -q "#define TELA_AJUSTES 3" "$APP/source/tela.h" && grep -q "\"Conquistas do RH-Emu\" }" "$APP/source/tela.c"'
[ $falhas = 0 ] || exit 1
