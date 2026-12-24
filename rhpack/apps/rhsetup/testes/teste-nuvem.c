// RH Setup — a tela "Nuvem do RH-Emu" no PC (D3-17): o servidor de verdade (nuvem_srv.c) numa porta local, este
// programa fazendo o papel do celular (pedidos HTTP) e do dono no console (assist_entrada). Rodado por nuvem-pc.sh.
// Nada de cliente do Google de verdade: os valores são de mentira e montados em pedaços, porque o GitHub recusa o
// push de qualquer coisa parecida com um cliente inteiro (D3-16).
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "arquivos.h"
#include "assistente.h"
#include "config.h"
#include "nuvem_ini.h"
#include "nuvem_srv.h"
#include "registro.h"

static int g_ok, g_falhas;
#define CONFERIR(cond, ...) do { if (cond) { g_ok++; printf("ok    "); } else { g_falhas++; printf("FALHA (linha %d) ", __LINE__); } \
                                 printf(__VA_ARGS__); printf("\n"); } while (0)

#define FIM ".apps.google" "usercontent.com"
#define PRE "GOC" "SPX-"
#define ID1 "123456789012-abcdefghijklmnopqrstuv1a2b3c" FIM
#define SEG1 PRE "AbCdEfGhIjKlMnOpQrStUvWx"
#define ID2 "987654321098-zyxwvutsrqponmlkjihgfe9x8y7z" FIM
#define SEG2 PRE "ZzYyXxWwVvUuTtSsRrQqPpOo"

static char g_cookie[64];
static char g_resp[200000];

// Um pedido HTTP; devolve o status (0 = sem resposta) e o corpo em g_resp.
static int http(const char *metodo, const char *caminho, const char *corpo, long tam_declarado)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)nsrv_porta()) };
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (struct sockaddr *)&a, sizeof a) != 0) {
        close(s);
        return 0;
    }
    size_t n = corpo ? strlen(corpo) : 0;
    char cab[600];
    int c = snprintf(cab, sizeof cab, "%s %s HTTP/1.1\r\nHost: x\r\n%s%s%s", metodo, caminho,
                     g_cookie[0] ? "Cookie: " : "", g_cookie, g_cookie[0] ? "\r\n" : "");
    if (!strcmp(metodo, "POST"))
        c += snprintf(cab + c, sizeof cab - c, "Content-Length: %ld\r\n", tam_declarado >= 0 ? tam_declarado : (long)n);
    c += snprintf(cab + c, sizeof cab - c, "\r\n");
    send(s, cab, (size_t)c, MSG_NOSIGNAL);
    if (n && tam_declarado < 0)
        send(s, corpo, n, MSG_NOSIGNAL);
    size_t lido = 0;
    ssize_t r;
    while (lido + 1 < sizeof g_resp && (r = recv(s, g_resp + lido, sizeof g_resp - 1 - lido, 0)) > 0)
        lido += (size_t)r;
    g_resp[lido] = '\0';
    close(s);
    int st = 0;
    sscanf(g_resp, "HTTP/1.1 %d", &st);
    char *k = strstr(g_resp, "Set-Cookie: ");
    if (k) {
        k += 12;
        size_t i = 0;
        while (k[i] && k[i] != ';' && i + 1 < sizeof g_cookie) {
            g_cookie[i] = k[i];
            i++;
        }
        g_cookie[i] = '\0';
    }
    return st;
}

static AsResultado tecla(char t)
{
    Teclas k = { 0 };
    if (t == 'A') k.a = true;
    if (t == 'B') k.b = true;
    if (t == 'X') k.x = true;
    if (t == '<') k.esq = true;
    if (t == '+') k.mais = true;
    return assist_entrada(&k);
}

static char *ler_ini(void)
{
    char c[600];
    arq_sd(c, sizeof c, "/" NUVEM_CAMINHO_REL);
    char *t = arq_ler(c, NULL);
    return t;
}

static bool vista_sem_segredo(const Vista *v, const char *id, const char *seg)
{
    const char *txt[] = { v->texto, v->aviso, v->estado, v->dlg_texto, v->dlg_titulo, v->vazio, v->qr, v->endereco };
    for (size_t i = 0; i < sizeof txt / sizeof txt[0]; i++)
        if (txt[i] && (strstr(txt[i], id) || strstr(txt[i], seg) || strstr(txt[i], "apps.google")))
            return false;
    return true;
}

static void codigo_atual(char c[8])
{
    nsrv_codigo(c);
}

int main(void)
{
    registro_iniciar();
    Vista v;
    char cod[8], corpo[600], c[600];
    arq_sd(c, sizeof c, "/" NUVEM_CAMINHO_REL);

    printf("1. Tela da nuvem: QR Code, endereço e código\n");
    assist_iniciar();
    assist_ir(4);
    assist_vista(&v);
    CONFERIR(v.qr && v.endereco && v.codigo && nsrv_porta() > 0, "servidor aberto, QR e código na tela");
    CONFERIR(strncmp(v.qr, v.endereco, strlen(v.endereco)) == 0 && strstr(v.qr, "/?c=") &&
             !strcmp(strstr(v.qr, "/?c=") + 4, v.codigo), "o QR leva o endereço e o código (%s)", v.qr);
    CONFERIR(strstr(v.estado, "Ainda não configurado") && !v.estado_ok, "sem nuvem.ini: \"Ainda não configurado\"");
    CONFERIR(http("GET", "/", NULL, -1) == 200 && strstr(g_resp, "ID do cliente") && strstr(g_resp, "Chave secreta") &&
             strstr(g_resp, ".json"), "a página tem ID do cliente, Chave secreta e o .json");
    CONFERIR(http("GET", "/api/estado", NULL, -1) == 401, "sem o código: 401");
    CONFERIR(http("POST", "/api/nuvem", "identificador=" ID1 "\nsegredo=" SEG1 "\n", -1) == 401 && !ler_ini(),
             "mandar sem o código: 401 e nada gravado");

    printf("2. Código de 4 números, como no RH Transfer\n");
    codigo_atual(cod);
    char errado[8];
    snprintf(errado, sizeof errado, "%04d", (atoi(cod) + 1) % 10000);
    CONFERIR(http("POST", "/api/codigo", errado, -1) == 403, "código errado: 403");
    for (int i = 0; i < 3; i++)
        http("POST", "/api/codigo", errado, -1);
    CONFERIR(http("POST", "/api/codigo", errado, -1) == 429, "5 erros: 429");
    char novo[8];
    codigo_atual(novo);
    tecla(' ');
    assist_vista(&v);
    CONFERIR(!strcmp(v.codigo, novo) && strstr(v.qr, novo), "o código novo aparece na tela e no QR");
    CONFERIR(http("POST", "/api/codigo", novo, -1) == 429, "em espera: até o certo é recusado");
    sleep(3);
    CONFERIR(http("POST", "/api/codigo", novo, -1) == 200 && g_cookie[0], "depois da espera, o código certo entra");
    CONFERIR(http("GET", "/api/estado", NULL, -1) == 200 && strstr(g_resp, "\"configurado\":false"), "estado: não configurado");

    printf("3. Formato conferido no console\n");
    CONFERIR(http("POST", "/api/nuvem", "identificador=123-abc.example.com\nsegredo=" SEG1 "\n", -1) == 422 &&
             strstr(g_resp, "apps.googleusercontent.com") && !ler_ini(), "ID que não termina certo: 422, nada gravado");
    CONFERIR(http("POST", "/api/nuvem", "identificador=" ID1 "\nsegredo=semocomeco1234567890\n", -1) == 422 && !ler_ini(),
             "chave sem o começo certo: 422");
    CONFERIR(http("POST", "/api/nuvem", "qualquer coisa", -1) == 422 && !ler_ini(), "texto qualquer: 422");
    CONFERIR(http("POST", "/api/nuvem", "x", NUVEM_TEXTO_MAX + 1) == 413, "texto grande demais: 413");

    printf("4. Primeira vez: grava direto\n");
    CONFERIR(http("POST", "/api/nuvem", "identificador=" ID1 "\nsegredo=" SEG1 "\n", -1) == 200 &&
             strstr(g_resp, "\"gravado\":true") && strstr(g_resp, "\"final\":\"1a2b3c\""), "200, gravado, final 1a2b3c");
    char *t = ler_ini();
    CONFERIR(t && strstr(t, "\nidentificador=" ID1 "\n") && strstr(t, "\nsegredo=" SEG1 "\n"), "nuvem.ini com as duas linhas");
    free(t);
    tecla(' ');
    assist_vista(&v);
    CONFERIR(v.aviso && strstr(v.aviso, "configurada") && strstr(v.aviso, "1a2b3c"), "a tela avisa (só os 6 últimos)");
    CONFERIR(v.estado_ok && strstr(v.estado, "Já configurado: ID terminando em 1a2b3c"), "estado: Já configurado");
    CONFERIR(vista_sem_segredo(&v, ID1, SEG1), "a tela não mostra o ID nem a chave");
    CONFERIR(http("POST", "/api/nuvem", "identificador=" ID1 "\nsegredo=" SEG1 "\n", -1) == 200 &&
             strstr(g_resp, "\"igual\":true"), "o mesmo de novo: \"igual\", sem perguntar");

    printf("5. Já configurado: só troca se confirmar no console\n");
    snprintf(corpo, sizeof corpo, "{\"installed\":{\"client_id\":\"%s\",\"project_id\":\"rhos\",\"client_secret\":\"%s\","
             "\"redirect_uris\":[\"http://localhost\"]}}", ID2, SEG2);
    CONFERIR(http("POST", "/api/nuvem", corpo, -1) == 202 && strstr(g_resp, "\"pergunta\":true") &&
             strstr(g_resp, "\"final\":\"9x8y7z\""), "o .json do Google com um válido lá: 202, pergunta");
    t = ler_ini();
    CONFERIR(t && strstr(t, ID1) && !strstr(t, ID2), "enquanto pergunta, o arquivo continua o antigo");
    free(t);
    tecla(' ');
    assist_vista(&v);
    CONFERIR(v.dialogo && v.dlg_sel == 1 && strstr(v.dlg_texto, "1a2b3c") && strstr(v.dlg_texto, "9x8y7z") &&
             !strcmp(v.dlg_nao, "Manter o atual"), "o console pergunta, com Manter marcado");
    CONFERIR(vista_sem_segredo(&v, ID2, SEG2) && vista_sem_segredo(&v, ID1, SEG1), "a pergunta não mostra ID nem chave");
    CONFERIR(http("POST", "/api/nuvem", "identificador=" ID2 "\nsegredo=" SEG2 "\n", -1) == 409, "outro envio enquanto pergunta: 409");
    CONFERIR(http("GET", "/api/estado", NULL, -1) == 200 && strstr(g_resp, "\"fase\":\"pergunta\""), "a página vê que o console pergunta");
    tecla('A');   // Manter o atual
    t = ler_ini();
    CONFERIR(t && strstr(t, ID1) && !strstr(t, ID2), "Manter: o arquivo continua o antigo");
    free(t);
    CONFERIR(http("GET", "/api/estado", NULL, -1) == 200 && strstr(g_resp, "\"fase\":\"esperando\"") &&
             strstr(g_resp, "\"final\":\"1a2b3c\""), "a página vê que foi mantido");
    assist_vista(&v);
    CONFERIR(!v.dialogo && v.aviso && strstr(v.aviso, "Mantido"), "a tela avisa que manteve");
    CONFERIR(http("POST", "/api/nuvem", corpo, -1) == 202, "manda de novo: pergunta de novo");
    tecla(' ');
    tecla('B');   // B também mantém
    t = ler_ini();
    CONFERIR(t && strstr(t, ID1), "B na pergunta: mantém");
    free(t);
    CONFERIR(http("POST", "/api/nuvem", corpo, -1) == 202, "e mais uma vez");
    tecla(' ');
    tecla('<');   // marca Trocar
    tecla('A');
    t = ler_ini();
    CONFERIR(t && strstr(t, "\nidentificador=" ID2 "\n") && strstr(t, "\nsegredo=" SEG2 "\n") && !strstr(t, ID1),
             "Trocar no console: o novo foi gravado");
    free(t);
    char ant[700];
    snprintf(ant, sizeof ant, "%s.antigo", c);
    char nov[700];
    snprintf(nov, sizeof nov, "%s.novo", c);
    CONFERIR(!arq_existe(ant) && !arq_existe(nov), "sem .antigo nem .novo sobrando");
    CONFERIR(http("GET", "/api/estado", NULL, -1) == 200 && strstr(g_resp, "\"fase\":\"gravado\"") &&
             strstr(g_resp, "\"final\":\"9x8y7z\""), "a página vê que trocou");
    assist_vista(&v);
    CONFERIR(strstr(v.estado, "9x8y7z"), "estado na tela com o novo final");

    printf("6. Sair da tela fecha o servidor\n");
    tecla('A');
    CONFERIR(assist_tela() == 5 && nsrv_porta() == 0, "Continuar: fim, servidor parado");
    assist_vista(&v);
    CONFERIR(v.n == 4 && strstr(v.itens[3].sub, "9x8y7z") && !strcmp(v.itens[3].etiqueta, "Gravado"), "o fim mostra a nuvem gravada");

    printf("7. Modelo vazio do RH-Emu: grava sem perguntar\n");
    FILE *f = fopen(c, "w");
    fputs("; modelo do RH-Emu\nidentificador=\nsegredo=\n", f);
    fclose(f);
    assist_ir(4);
    assist_vista(&v);
    CONFERIR(strstr(v.estado, "vazio ou incompleto") && !v.estado_ok, "modelo vazio: \"vazio ou incompleto\"");
    g_cookie[0] = '\0';
    codigo_atual(cod);
    CONFERIR(http("POST", "/api/codigo", cod, -1) == 200, "entra com o código novo da tela");
    CONFERIR(http("POST", "/api/nuvem", "client_id = \"" ID1 "\"\r\nclient_secret = " SEG1 "\r\n", -1) == 200,
             "com aspas, CRLF e nomes em inglês: gravado");
    t = ler_ini();
    CONFERIR(t && strstr(t, "\nidentificador=" ID1 "\n"), "o modelo vazio virou o cliente");
    free(t);

    printf("8. --nuvem (RH Launcher → Ajustes)\n");
    assist_ir(5);
    char ab[600];
    arq_sd(ab, sizeof ab, RHS_ABRINDO);
    f = fopen(ab, "w");
    fclose(f);
    arq_sd(corpo, sizeof corpo, RHS_ESTADO);
    char *est_antes = arq_ler(corpo, NULL);
    assist_iniciar_nuvem();
    assist_vista(&v);
    CONFERIR(assist_tela() == 4 && v.so_nuvem && v.qr && !v.pular && !v.voltar && !strcmp(v.botao_a, "Concluir"),
             "abre direto na nuvem, só A Concluir e + Sair");
    CONFERIR(v.estado_ok && strstr(v.estado, "1a2b3c"), "mostra Já configurado");
    tecla('X');
    CONFERIR(assist_tela() == 4, "X não sai da tela");
    CONFERIR(tecla('B') == AS_SAIR, "B sai (volta para o RH Launcher)");
    assist_fim();
    CONFERIR(nsrv_porta() == 0 && arq_existe(ab), "servidor parado; o \"abrindo\" da primeira vez não é mexido");
    char *est_depois = arq_ler(corpo, NULL);
    CONFERIR((!est_antes && !est_depois) || (est_antes && est_depois && !strcmp(est_antes, est_depois)),
             "o estado do assistente não muda");
    free(est_antes);
    free(est_depois);

    printf("9. Sem Wi-Fi\n");
    setenv("RHS_IP", "", 1);
    assist_iniciar_nuvem();
    assist_vista(&v);
    CONFERIR(!v.qr && v.vazio && strstr(v.vazio, "Sem Wi-Fi") && strstr(v.vazio, "RH Transfer") && nsrv_porta() == 0,
             "sem IP: explica e lembra do RH Transfer");
    setenv("RHS_IP", "127.0.0.1", 1);
    for (int i = 0; i < 61; i++)
        tecla(' ');
    assist_vista(&v);
    CONFERIR(v.qr && nsrv_porta() > 0, "o Wi-Fi volta: o endereço aparece sozinho");
    assist_fim();

    printf("10. O log nunca tem o ID nem a chave\n");
    char lg[600];
    arq_sd(lg, sizeof lg, RHS_LOG);
    char *log = arq_ler(lg, NULL);
    CONFERIR(log && strstr(log, "nuvem: nuvem.ini gravado (ID terminando em 1a2b3c)"), "o log tem só os 6 últimos");
    CONFERIR(log && !strstr(log, ID1) && !strstr(log, ID2) && !strstr(log, SEG1) && !strstr(log, SEG2) &&
             !strstr(log, "googleusercontent") && !strstr(log, PRE), "nem ID, nem chave, nem pedaço deles no log");
    free(log);

    printf("\n%d ok, %d falha(s)\n", g_ok, g_falhas);
    return g_falhas ? 1 : 0;
}
