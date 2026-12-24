// RH Setup — servidor da tela "Nuvem do RH-Emu" (D3-17). Ver nuvem_srv.h.
//
// Rotas: GET / (a página), POST /api/codigo (o código de 4 números da tela → cookie "rhs"),
// GET /api/estado e POST /api/nuvem (só com o cookie). Como o RH Transfer: só redes locais, 5 erros
// seguidos trocam o código e esperam 30 s, uma conexão por vez, sempre "Connection: close".
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "nuvem_html.h"
#include "nuvem_ini.h"
#include "nuvem_srv.h"
#include "registro.h"

#define FATIA_MS       200
#define ESPERA_MAX_MS  5000
#define CABECALHO_MAX  8192
#define TENTATIVAS_MAX 5
#define PILHA_THREAD   (128 * 1024)
#ifdef RHS_TESTE_PC
#define SEM_SINAL      MSG_NOSIGNAL
#define BLOQUEIO_S     2
#else
#define SEM_SINAL      0
#define BLOQUEIO_S     30
#endif

static pthread_t g_thread;
static volatile bool g_parar;
static bool g_rodando;
static int g_escuta = -1;
static int g_porta;
static NsrvAleatorio g_aleatorio;
static char g_ini[600];

// Tudo abaixo é lido pela tela e escrito pela thread: com a trava.
static pthread_mutex_t g_trava = PTHREAD_MUTEX_INITIALIZER;
static char g_codigo[8];
static char g_sessao[20];
static int g_erros;
static time_t g_bloqueado_ate;
static NsrvVista g_vista;
static NuvemCliente g_pendente;   // o cliente novo esperando a resposta do console (só na memória)

static char g_req[CABECALHO_MAX + 1];
static char g_corpo[NUVEM_TEXTO_MAX + 1];

// ---------------------------------------------------------------- utilidades

static bool ip_local(uint32_t ip_rede)
{
    uint32_t ip = ntohl(ip_rede);
#ifdef RHS_TESTE_PC
    if ((ip >> 24) == 127)
        return true;
#endif
    return (ip >> 24) == 10 || (ip >> 20) == ((172u << 4) | 1u) || (ip >> 16) == ((192u << 8) | 168u);
}

static void sortear_codigo(void)   // com a trava
{
    uint32_t n = 0;
    g_aleatorio(&n, sizeof n);
    snprintf(g_codigo, sizeof g_codigo, "%04u", (unsigned)(n % 10000));
    g_sessao[0] = '\0';
}

static void nova_sessao(void)   // com a trava
{
    uint8_t b[8];
    g_aleatorio(b, sizeof b);
    for (int i = 0; i < 8; i++)
        snprintf(g_sessao + i * 2, 3, "%02x", b[i]);
}

static bool esperar_leitura(int s, int ms)
{
    while (ms > 0 && !g_parar) {
        struct pollfd p = { .fd = s, .events = POLLIN };
        int r = poll(&p, 1, ms < FATIA_MS ? ms : FATIA_MS);
        if (r > 0)
            return true;
        if (r < 0 && errno != EINTR)
            return false;
        ms -= FATIA_MS;
    }
    return false;
}

static bool enviar_tudo(int s, const void *dados, size_t n)
{
    const char *p = dados;
    while (n > 0) {
        ssize_t r = send(s, p, n, SEM_SINAL);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            return false;
        p += r;
        n -= (size_t)r;
    }
    return true;
}

static void responder_com(int s, int status, const char *tipo, const char *extra, const void *corpo, size_t n)
{
    const char *texto = status == 200 ? "OK" : status == 202 ? "Accepted" : status == 400 ? "Bad Request" :
                        status == 401 ? "Unauthorized" : status == 403 ? "Forbidden" : status == 404 ? "Not Found" :
                        status == 405 ? "Method Not Allowed" : status == 409 ? "Conflict" :
                        status == 411 ? "Length Required" : status == 413 ? "Payload Too Large" :
                        status == 422 ? "Unprocessable Entity" : status == 429 ? "Too Many Requests" :
                        status == 507 ? "Insufficient Storage" : "Internal Server Error";
    char cab[512];
    int c = snprintf(cab, sizeof cab,
                     "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\n"
                     "X-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n%sConnection: close\r\n\r\n",
                     status, texto, tipo, n, extra ? extra : "");
    if (enviar_tudo(s, cab, (size_t)c) && n > 0)
        enviar_tudo(s, corpo, n);
}

static void responder_json(int s, int status, const char *json)
{
    responder_com(s, status, "application/json; charset=utf-8", NULL, json, strlen(json));
}

static void responder_erro(int s, int status, const char *msg)
{
    char json[600];
    size_t j = (size_t)snprintf(json, sizeof json, "{\"ok\":false,\"erro\":\"");
    for (const unsigned char *p = (const unsigned char *)msg; *p && j + 8 < sizeof json; p++) {
        if (*p == '"' || *p == '\\')
            json[j++] = '\\';
        json[j++] = *p >= 0x20 ? (char)*p : ' ';
    }
    snprintf(json + j, sizeof json - j, "\"}");
    responder_json(s, status, json);
}

static const char *cabecalho(const char *req, const char *nome, char *saida, size_t tam)
{
    size_t n = strlen(nome);
    const char *p = strstr(req, "\r\n");
    while (p && p[2] != '\r') {
        p += 2;
        if (strncasecmp(p, nome, n) == 0 && p[n] == ':') {
            p += n + 1;
            while (*p == ' ' || *p == '\t')
                p++;
            size_t i = 0;
            while (*p && *p != '\r' && i + 1 < tam)
                saida[i++] = *p++;
            saida[i] = '\0';
            return saida;
        }
        p = strstr(p, "\r\n");
    }
    return NULL;
}

static bool sessao_valida(const char *req)
{
    char c[512];
    if (!cabecalho(req, "Cookie", c, sizeof c))
        return false;
    pthread_mutex_lock(&g_trava);
    bool ok = false;
    for (char *p = c; g_sessao[0] && p && *p; ) {
        while (*p == ' ' || *p == ';')
            p++;
        if (strncmp(p, "rhs=", 4) == 0 && strncmp(p + 4, g_sessao, 16) == 0 &&
            (p[20] == '\0' || p[20] == ';' || p[20] == ' ')) {
            ok = true;
            break;
        }
        p = strchr(p, ';');
    }
    pthread_mutex_unlock(&g_trava);
    return ok;
}

static void mudou(void)   // com a trava
{
    g_vista.evento++;
}

// ---------------------------------------------------------------- rotas

static void rota_codigo(int s, const char *ip, const char *corpo)
{
    char dig[8];
    size_t n = 0;
    for (const char *p = corpo; *p && n < sizeof dig - 1; p++)
        if (*p >= '0' && *p <= '9')
            dig[n++] = *p;
    dig[n] = '\0';
    time_t agora = time(NULL);
    pthread_mutex_lock(&g_trava);
    if (g_bloqueado_ate > agora) {
        pthread_mutex_unlock(&g_trava);
        registro("nuvem: código de %s recusado, em espera", ip);
        responder_erro(s, 429, "Muitas tentativas. Espere 30 segundos e use o código novo da tela.");
        return;
    }
    if (n == 4 && strcmp(dig, g_codigo) == 0) {
        g_erros = 0;
        if (!g_sessao[0])
            nova_sessao();
        g_vista.entrou = true;
        mudou();
        char extra[96];
        snprintf(extra, sizeof extra, "Set-Cookie: rhs=%s; Path=/; HttpOnly; SameSite=Strict\r\n", g_sessao);
        pthread_mutex_unlock(&g_trava);
        registro("nuvem: código certo, de %s", ip);
        static const char ok[] = "{\"ok\":true}";
        responder_com(s, 200, "application/json; charset=utf-8", extra, ok, sizeof ok - 1);
        return;
    }
    int erros = ++g_erros;
    if (erros >= TENTATIVAS_MAX) {
        g_erros = 0;
        g_bloqueado_ate = agora + BLOQUEIO_S;
        sortear_codigo();
    }
    pthread_mutex_unlock(&g_trava);
    registro("nuvem: código errado, de %s (%d de %d)", ip, erros, TENTATIVAS_MAX);
    if (erros >= TENTATIVAS_MAX)
        responder_erro(s, 429, "Código incorreto. Muitas tentativas: o código mudou. Espere 30 segundos e use o "
                               "código novo da tela.");
    else
        responder_erro(s, 403, "Código incorreto");
}

static const char *nome_fase(NsrvFase f)
{
    return f == NSRV_PERGUNTA ? "pergunta" : f == NSRV_GRAVADO ? "gravado" : f == NSRV_ERRO_GRAVAR ? "erro" :
           "esperando";
}

static void rota_estado(int s)
{
    char json[300];
    pthread_mutex_lock(&g_trava);
    snprintf(json, sizeof json, "{\"ok\":true,\"configurado\":%s,\"final\":\"%s\",\"fase\":\"%s\",\"novo\":\"%s\"}",
             g_vista.final_antigo[0] ? "true" : "false", g_vista.final_antigo, nome_fase(g_vista.fase),
             g_vista.final_novo);
    pthread_mutex_unlock(&g_trava);
    responder_json(s, 200, json);
}

static void rota_nuvem(int s, const char *ip, const char *corpo, size_t n)
{
    NuvemCliente c;
    char motivo[200], fim[8], json[300];
    if (!nuvem_ler(corpo, n, &c, motivo, sizeof motivo)) {
        registro("nuvem: recebido de %s, recusado (formato errado)", ip);
        responder_erro(s, 422, motivo);
        return;
    }
    nuvem_final6(&c, fim);
    pthread_mutex_lock(&g_trava);
    if (g_vista.fase == NSRV_PERGUNTA) {
        pthread_mutex_unlock(&g_trava);
        nuvem_limpar(&c);
        responder_erro(s, 409, "O console já está perguntando se troca: responda lá primeiro.");
        return;
    }
    NuvemCliente atual;
    bool tem = nuvem_estado(g_ini, &atual) == NUVEM_VALIDO;
    char fim_atual[8] = "";
    if (tem)
        nuvem_final6(&atual, fim_atual);
    bool igual = tem && !strcmp(atual.id, c.id) && !strcmp(atual.segredo, c.segredo);
    nuvem_limpar(&atual);
    snprintf(g_vista.final_antigo, sizeof g_vista.final_antigo, "%s", fim_atual);
    snprintf(g_vista.final_novo, sizeof g_vista.final_novo, "%s", fim);
    if (igual) {
        g_vista.fase = NSRV_GRAVADO;
        mudou();
        pthread_mutex_unlock(&g_trava);
        nuvem_limpar(&c);
        registro("nuvem: recebido de %s, igual ao que já estava (ID terminando em %s)", ip, fim);
        snprintf(json, sizeof json, "{\"ok\":true,\"gravado\":true,\"igual\":true,\"final\":\"%s\"}", fim);
        responder_json(s, 200, json);
        return;
    }
    if (tem) {
        g_pendente = c;
        g_vista.fase = NSRV_PERGUNTA;
        mudou();
        pthread_mutex_unlock(&g_trava);
        nuvem_limpar(&c);
        registro("nuvem: recebido de %s (ID terminando em %s); já há um válido (terminando em %s): o console pergunta",
                 ip, fim, fim_atual);
        snprintf(json, sizeof json, "{\"ok\":true,\"pergunta\":true,\"final\":\"%s\",\"antigo\":\"%s\"}", fim, fim_atual);
        responder_json(s, 202, json);
        return;
    }
    bool ok = nuvem_gravar(g_ini, &c);
    nuvem_limpar(&c);
    g_vista.fase = ok ? NSRV_GRAVADO : NSRV_ERRO_GRAVAR;
    if (ok)
        snprintf(g_vista.final_antigo, sizeof g_vista.final_antigo, "%s", fim);
    mudou();
    pthread_mutex_unlock(&g_trava);
    if (!ok) {
        registro("nuvem: ERRO ao gravar o nuvem.ini (ID terminando em %s)", fim);
        responder_erro(s, 507, "O console não conseguiu gravar no microSD. Confira o cartão e tente de novo.");
        return;
    }
    registro("nuvem: nuvem.ini gravado (ID terminando em %s), de %s", fim, ip);
    snprintf(json, sizeof json, "{\"ok\":true,\"gravado\":true,\"final\":\"%s\"}", fim);
    responder_json(s, 200, json);
}

// ---------------------------------------------------------------- conexão

static void atender(int s, const char *ip)
{
    size_t n = 0;
    char *fim_cab = NULL;
    while (!fim_cab && n < CABECALHO_MAX) {
        if (!esperar_leitura(s, ESPERA_MAX_MS))
            return;
        ssize_t r = recv(s, g_req + n, CABECALHO_MAX - n, 0);
        if (r <= 0)
            return;
        n += (size_t)r;
        g_req[n] = '\0';
        fim_cab = strstr(g_req, "\r\n\r\n");
    }
    if (!fim_cab) {
        responder_erro(s, 413, "Pedido grande demais");
        return;
    }
    char metodo[8] = "", alvo[256] = "";
    if (sscanf(g_req, "%7s %255s", metodo, alvo) != 2) {
        responder_erro(s, 400, "Pedido inválido");
        return;
    }
    char *q = strchr(alvo, '?');
    if (q)
        *q = '\0';
    // Corpo (só nos POST): pelo Content-Length.
    size_t ja = n - (size_t)(fim_cab + 4 - g_req), tam = 0;
    char cl[32];
    bool post = !strcmp(metodo, "POST");
    if (post) {
        if (!cabecalho(g_req, "Content-Length", cl, sizeof cl)) {
            responder_erro(s, 411, "Falta o Content-Length");
            return;
        }
        long v = strtol(cl, NULL, 10);
        if (v < 0 || v > NUVEM_TEXTO_MAX) {
            responder_erro(s, 413, "Texto grande demais: cole só o ID e a chave, ou o .json do Google.");
            return;
        }
        tam = (size_t)v;
        if (ja > tam)
            ja = tam;
        memcpy(g_corpo, fim_cab + 4, ja);
        while (ja < tam) {
            if (!esperar_leitura(s, ESPERA_MAX_MS))
                return;
            ssize_t r = recv(s, g_corpo + ja, tam - ja, 0);
            if (r <= 0)
                return;
            ja += (size_t)r;
        }
        g_corpo[tam] = '\0';
    }
    if (!strcmp(metodo, "GET") && (!strcmp(alvo, "/") || !strcmp(alvo, "/index.html"))) {
        responder_com(s, 200, "text/html; charset=utf-8", NULL, nuvem_html, nuvem_html_size);
    } else if (!strcmp(alvo, "/api/codigo")) {
        if (post)
            rota_codigo(s, ip, g_corpo);
        else
            responder_erro(s, 405, "Use POST");
    } else if (!strcmp(alvo, "/api/estado") || !strcmp(alvo, "/api/nuvem")) {
        if (!sessao_valida(g_req))
            responder_erro(s, 401, "Digite o código que está na tela do Switch.");
        else if (!strcmp(alvo, "/api/estado"))
            rota_estado(s);
        else if (post)
            rota_nuvem(s, ip, g_corpo, tam);
        else
            responder_erro(s, 405, "Use POST");
    } else {
        responder_erro(s, 404, "Não encontrado");
    }
    // O texto colado não fica no buffer depois de atender.
    memset(g_corpo, 0, tam + 1);
    memset(g_req, 0, n + 1);
}

static void *laco(void *arg)
{
    (void)arg;
    while (!g_parar) {
        struct pollfd p = { .fd = g_escuta, .events = POLLIN };
        if (poll(&p, 1, FATIA_MS) <= 0)
            continue;
        struct sockaddr_in de;
        socklen_t dl = sizeof de;
        int s = accept(g_escuta, (struct sockaddr *)&de, &dl);
        if (s < 0)
            continue;
        char ip[32];
        const uint8_t *b = (const uint8_t *)&de.sin_addr.s_addr;
        snprintf(ip, sizeof ip, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
        if (!ip_local(de.sin_addr.s_addr)) {
            registro("nuvem: conexão de fora da rede local (%s) recusada", ip);
            close(s);
            continue;
        }
        atender(s, ip);
        shutdown(s, SHUT_RDWR);
        close(s);
    }
    return NULL;
}

// ---------------------------------------------------------------- API

bool nsrv_iniciar(NsrvAleatorio aleatorio, const char *ini)
{
    if (g_rodando)
        return true;
    g_aleatorio = aleatorio;
    snprintf(g_ini, sizeof g_ini, "%s", ini);
    pthread_mutex_lock(&g_trava);
    memset(&g_vista, 0, sizeof g_vista);
    NuvemCliente atual;
    if (nuvem_estado(g_ini, &atual) == NUVEM_VALIDO)
        nuvem_final6(&atual, g_vista.final_antigo);
    nuvem_limpar(&atual);
    g_erros = 0;
    g_bloqueado_ate = 0;
    sortear_codigo();
    pthread_mutex_unlock(&g_trava);

    g_escuta = socket(AF_INET, SOCK_STREAM, 0);
    if (g_escuta < 0) {
        registro("nuvem: socket() falhou (%d)", errno);
        return false;
    }
    int um = 1;
    setsockopt(g_escuta, SOL_SOCKET, SO_REUSEADDR, &um, sizeof um);
    int base = NSRV_PORTA;
#ifdef RHS_TESTE_PC
    if (getenv("RHS_PORTA"))
        base = atoi(getenv("RHS_PORTA"));
#endif
    g_porta = 0;
    for (int p = base; p < base + 5 && !g_porta; p++) {
        struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)p), .sin_addr.s_addr = INADDR_ANY };
        if (bind(g_escuta, (struct sockaddr *)&a, sizeof a) == 0)
            g_porta = p;
    }
    if (!g_porta || listen(g_escuta, 4) != 0) {
        registro("nuvem: não deu para abrir a porta %d (%d)", base, errno);
        close(g_escuta);
        g_escuta = -1;
        g_porta = 0;
        return false;
    }
    g_parar = false;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, PILHA_THREAD);
    if (pthread_create(&g_thread, &at, laco, NULL) != 0) {
        pthread_attr_destroy(&at);
        registro("nuvem: pthread_create falhou");
        close(g_escuta);
        g_escuta = -1;
        g_porta = 0;
        return false;
    }
    pthread_attr_destroy(&at);
    g_rodando = true;
    registro("nuvem: servidor na porta %d (já configurado: %s)", g_porta, g_vista.final_antigo[0] ? "sim" : "não");
    return true;
}

void nsrv_codigo(char saida[8])
{
    pthread_mutex_lock(&g_trava);
    snprintf(saida, 8, "%s", g_codigo);
    pthread_mutex_unlock(&g_trava);
}

int nsrv_porta(void)
{
    return g_rodando ? g_porta : 0;
}

void nsrv_vista(NsrvVista *v)
{
    pthread_mutex_lock(&g_trava);
    *v = g_vista;
    pthread_mutex_unlock(&g_trava);
}

void nsrv_responder(bool trocar)
{
    pthread_mutex_lock(&g_trava);
    if (g_vista.fase != NSRV_PERGUNTA) {
        pthread_mutex_unlock(&g_trava);
        return;
    }
    if (!trocar) {
        g_vista.fase = NSRV_ESPERANDO;
        registro("nuvem: troca recusada no console; o nuvem.ini continua o mesmo (ID terminando em %s)",
                 g_vista.final_antigo);
        g_vista.final_novo[0] = '\0';
    } else if (nuvem_gravar(g_ini, &g_pendente)) {
        g_vista.fase = NSRV_GRAVADO;
        snprintf(g_vista.final_antigo, sizeof g_vista.final_antigo, "%s", g_vista.final_novo);
        registro("nuvem: troca confirmada no console; nuvem.ini gravado (ID terminando em %s)", g_vista.final_novo);
    } else {
        g_vista.fase = NSRV_ERRO_GRAVAR;
        registro("nuvem: ERRO ao gravar a troca; o antigo continua (ID terminando em %s)", g_vista.final_antigo);
    }
    nuvem_limpar(&g_pendente);
    mudou();
    pthread_mutex_unlock(&g_trava);
}

void nsrv_parar(void)
{
    if (!g_rodando)
        return;
    g_parar = true;
    pthread_join(g_thread, NULL);
    close(g_escuta);
    g_escuta = -1;
    g_porta = 0;
    g_rodando = false;
    pthread_mutex_lock(&g_trava);
    nuvem_limpar(&g_pendente);
    if (g_vista.fase == NSRV_PERGUNTA)
        g_vista.fase = NSRV_ESPERANDO;
    g_sessao[0] = '\0';
    pthread_mutex_unlock(&g_trava);
    registro("nuvem: servidor parado");
}
