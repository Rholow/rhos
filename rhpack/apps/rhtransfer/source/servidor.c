// RH Transfer — servidor HTTP numa thread própria.
//
// Etapa 3.3: entrega a página (GET /) e confere o código de 4 dígitos
// (POST /api/codigo). Código certo → cookie de sessão "rht" (notas 4.5).
// 5 erros seguidos, de qualquer aparelho → código novo e 30 s sem aceitar código.
// O recebimento de arquivos vem na próxima etapa.
//
// Uma conexão por vez, sempre "Connection: close". A thread espera com poll()
// em fatias curtas para enxergar o pedido de parada logo.
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "config.h"
#include "pagina_html.h"
#include "registro.h"
#include "servidor.h"

#define FATIA_MS        200      // poll() curto para ver o pedido de parada
#define ESPERA_MAX_MS   5000     // cliente que não manda o pedido em 5 s é derrubado
#define CABECALHO_MAX   8192
#define CORPO_MAX       256
#define TENTATIVAS_MAX  5        // erros seguidos (de qualquer aparelho) antes de trocar o código
#ifdef RHT_TESTE_PC
#define BLOQUEIO_S      2        // teste no PC não espera 30 s
#else
#define BLOQUEIO_S      30
#endif

static pthread_t g_thread;
static volatile bool g_parar = false;
static bool g_rodando = false;
static int g_escuta = -1;
static int g_porta = 0;
static ServidorAleatorio g_aleatorio;

// Código e sessão: escritos pela thread, lidos pela tela → protegidos pela trava.
static pthread_mutex_t g_trava = PTHREAD_MUTEX_INITIALIZER;
static char g_codigo[8] = "";
static char g_sessao[20] = "";       // 16 hex; vazio = ninguém entrou ainda
static int g_erros = 0;
static time_t g_bloqueado_ate = 0;

// ---------------------------------------------------------------- utilidades

static void ip_texto(uint32_t ip_rede, char *s, size_t tam)
{
    const uint8_t *b = (const uint8_t *)&ip_rede;
    snprintf(s, tam, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
}

// Só redes locais: 10.0.0.0/8, 172.16.0.0/12 e 192.168.0.0/16.
static bool ip_local(uint32_t ip_rede)
{
    uint32_t ip = ntohl(ip_rede);
#ifdef RHT_TESTE_PC
    if ((ip >> 24) == 127)   // só no teste no PC (testes/servidor-pc.sh); o .nro não tem isto
        return true;
#endif
    return (ip >> 24) == 10 ||
           (ip >> 20) == ((172u << 4) | 1u) ||   // 172.16–172.31
           (ip >> 16) == ((192u << 8) | 168u);
}

// Sorteia um código novo (chamar com a trava). Também apaga a sessão antiga.
static void sortear_codigo(void)
{
    uint32_t n = 0;
    g_aleatorio(&n, sizeof n);
    snprintf(g_codigo, sizeof g_codigo, "%04u", (unsigned)(n % 10000));
    g_sessao[0] = '\0';
}

static void nova_sessao(void)
{
    uint8_t b[8];
    g_aleatorio(b, sizeof b);
    for (int i = 0; i < 8; i++)
        snprintf(g_sessao + i * 2, 3, "%02x", b[i]);
}

// Espera dados por até `ms`, em fatias, saindo cedo se pediram para parar.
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
        ssize_t r = send(s, p, n, 0);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            return false;
        p += r;
        n -= (size_t)r;
    }
    return true;
}

static void responder_com(int s, int status, const char *tipo, const char *extra,
                         const void *corpo, size_t n)
{
    const char *texto =
        status == 200 ? "OK" : status == 204 ? "No Content" :
        status == 400 ? "Bad Request" : status == 403 ? "Forbidden" :
        status == 404 ? "Not Found" : status == 405 ? "Method Not Allowed" :
        status == 413 ? "Payload Too Large" : status == 429 ? "Too Many Requests" :
        "Internal Server Error";
    char cab[512];
    int c = snprintf(cab, sizeof cab,
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Cache-Control: no-store\r\n"
        "X-Content-Type-Options: nosniff\r\n"
        "%s"
        "Connection: close\r\n\r\n",
        status, texto, tipo, n, extra ? extra : "");
    if (enviar_tudo(s, cab, (size_t)c) && n > 0)
        enviar_tudo(s, corpo, n);
}

static void responder(int s, int status, const char *tipo, const void *corpo, size_t n)
{
    responder_com(s, status, tipo, NULL, corpo, n);
}

static void responder_json(int s, int status, const char *json)
{
    responder(s, status, "application/json; charset=utf-8", json, strlen(json));
}

// Valor de um cabeçalho (sem diferenciar maiúsculas), ou NULL.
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

// ---------------------------------------------------------------- rotas

static void rota_codigo(int s, const char *ip_txt, const char *corpo)
{
    // Aceita só os dígitos do corpo ("1234" ou "c=1234").
    char dig[8];
    size_t n = 0;
    for (const char *p = corpo; *p && n < sizeof dig - 1; p++)
        if (*p >= '0' && *p <= '9')
            dig[n++] = *p;
    dig[n] = '\0';

    time_t agora = time(NULL);
    pthread_mutex_lock(&g_trava);

    if (g_bloqueado_ate > agora) {
        long falta = (long)(g_bloqueado_ate - agora);
        pthread_mutex_unlock(&g_trava);
        registro("código: de %s recusado, em espera (faltam %lds)", ip_txt, falta);
        responder_json(s, 429, "{\"ok\":false,\"erro\":\"Muitas tentativas. "
                               "Espere 30 segundos e use o código novo da tela.\"}");
        return;
    }

    if (n == 4 && strcmp(dig, g_codigo) == 0) {
        g_erros = 0;
        if (!g_sessao[0])
            nova_sessao();
        char extra[96];
        snprintf(extra, sizeof extra,
                 "Set-Cookie: rht=%s; Path=/; HttpOnly; SameSite=Strict\r\n", g_sessao);
        pthread_mutex_unlock(&g_trava);
        registro("código: certo, de %s", ip_txt);
        static const char ok[] = "{\"ok\":true}";
        responder_com(s, 200, "application/json; charset=utf-8", extra, ok, sizeof ok - 1);
        return;
    }

    g_erros++;
    int erros = g_erros;
    if (erros >= TENTATIVAS_MAX) {
        g_erros = 0;
        g_bloqueado_ate = agora + BLOQUEIO_S;
        sortear_codigo();
    }
    pthread_mutex_unlock(&g_trava);

    if (erros >= TENTATIVAS_MAX) {
        registro("código: errado, de %s (%d seguidos): código trocado, espera de %ds",
                 ip_txt, erros, BLOQUEIO_S);
        responder_json(s, 429, "{\"ok\":false,\"erro\":\"Código incorreto. Muitas tentativas: "
                               "o código mudou. Espere 30 segundos e use o código novo da tela.\"}");
    } else {
        registro("código: errado, de %s (%d de %d)", ip_txt, erros, TENTATIVAS_MAX);
        responder_json(s, 403, "{\"ok\":false,\"erro\":\"Código incorreto\"}");
    }
}

static void atender(int s, const char *ip_txt)
{
    char req[CABECALHO_MAX + CORPO_MAX + 1];
    size_t lido = 0;
    char *fim = NULL;

    // Lê até o fim dos cabeçalhos.
    while (!fim) {
        if (lido >= CABECALHO_MAX) {
            registro("conexão %s: cabeçalho grande demais", ip_txt);
            responder_json(s, 413, "{\"ok\":false}");
            return;
        }
        if (!esperar_leitura(s, ESPERA_MAX_MS)) {
            if (!g_parar)
                registro("conexão %s: sem pedido em %d s, fechada", ip_txt, ESPERA_MAX_MS / 1000);
            return;
        }
        ssize_t r = recv(s, req + lido, CABECALHO_MAX - lido, 0);
        if (r <= 0) {
            if (r < 0)
                registro("conexão %s: erro ao ler (errno %d)", ip_txt, errno);
            return;
        }
        lido += (size_t)r;
        req[lido] = '\0';
        fim = strstr(req, "\r\n\r\n");
    }

    char metodo[8] = "", caminho[128] = "";
    if (sscanf(req, "%7s %127s", metodo, caminho) != 2) {
        registro("conexão %s: pedido inválido", ip_txt);
        responder_json(s, 400, "{\"ok\":false}");
        return;
    }
    char *q = strchr(caminho, '?');
    if (q)
        *q = '\0';
    registro("conexão %s: %s %s", ip_txt, metodo, caminho);

    if (strcmp(caminho, "/") == 0 || strcmp(caminho, "/index.html") == 0) {
        if (strcmp(metodo, "GET") != 0 && strcmp(metodo, "HEAD") != 0) {
            responder_json(s, 405, "{\"ok\":false}");
            return;
        }
        bool head = strcmp(metodo, "HEAD") == 0;
        // Cabeçalho com o tamanho real; no HEAD não vai o corpo.
        char cab[320];
        int c = snprintf(cab, sizeof cab,
            "HTTP/1.1 200 OK\r\n"
            "Content-Type: text/html; charset=utf-8\r\n"
            "Content-Length: %u\r\n"
            "Cache-Control: no-store\r\n"
            "X-Content-Type-Options: nosniff\r\n"
            "Connection: close\r\n\r\n",
            (unsigned)pagina_html_size);
        if (enviar_tudo(s, cab, (size_t)c) && !head)
            enviar_tudo(s, pagina_html, pagina_html_size);
        return;
    }

    if (strcmp(caminho, "/api/codigo") == 0) {
        if (strcmp(metodo, "POST") != 0) {
            responder_json(s, 405, "{\"ok\":false}");
            return;
        }
        char valor[32];
        long tam = 0;
        if (cabecalho(req, "Content-Length", valor, sizeof valor))
            tam = strtol(valor, NULL, 10);
        if (tam < 0 || tam > CORPO_MAX) {
            responder_json(s, 413, "{\"ok\":false}");
            return;
        }
        // Parte do corpo pode já ter vindo junto com os cabeçalhos.
        char *corpo = fim + 4;
        size_t tem = lido - (size_t)(corpo - req);
        while ((long)tem < tam) {
            if (!esperar_leitura(s, ESPERA_MAX_MS))
                return;
            ssize_t r = recv(s, corpo + tem, (size_t)tam - tem, 0);
            if (r <= 0)
                return;
            tem += (size_t)r;
        }
        corpo[tam] = '\0';
        rota_codigo(s, ip_txt, corpo);
        return;
    }

    if (strcmp(caminho, "/favicon.ico") == 0) {
        responder(s, 204, "text/plain", NULL, 0);
        return;
    }

    responder_json(s, 404, "{\"ok\":false}");
}

// ---------------------------------------------------------------- thread

static void *laco(void *arg)
{
    (void)arg;
    registro("servidor: ouvindo na porta %d", g_porta);
    while (!g_parar) {
        struct pollfd p = { .fd = g_escuta, .events = POLLIN };
        int r = poll(&p, 1, FATIA_MS);
        if (r == 0)
            continue;
        if (r < 0) {
            if (errno == EINTR)
                continue;
            registro("servidor: erro no poll (errno %d)", errno);
            break;
        }

        struct sockaddr_in de;
        socklen_t tam = sizeof de;
        int s = accept(g_escuta, (struct sockaddr *)&de, &tam);
        if (s < 0) {
            if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)
                registro("servidor: erro no accept (errno %d)", errno);
            continue;
        }

        char ip_txt[16];
        ip_texto(de.sin_addr.s_addr, ip_txt, sizeof ip_txt);
        if (!ip_local(de.sin_addr.s_addr)) {
            registro("conexão recusada: %s não é da rede local", ip_txt);
            close(s);
            continue;
        }
        atender(s, ip_txt);
        shutdown(s, SHUT_RDWR);
        close(s);
    }
    registro("servidor: thread terminou");
    return NULL;
}

// ---------------------------------------------------------------- início e fim

static int abrir_porta(int porta)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) {
        registro("servidor: socket() falhou (errno %d)", errno);
        return -1;
    }
    int um = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &um, sizeof um);

    struct sockaddr_in end = {0};
    end.sin_family = AF_INET;
    end.sin_port = htons((uint16_t)porta);
    end.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, (struct sockaddr *)&end, sizeof end) < 0) {
        registro("servidor: porta %d ocupada ou recusada (errno %d)", porta, errno);
        close(s);
        return -1;
    }
    if (listen(s, 4) < 0) {
        registro("servidor: listen na porta %d falhou (errno %d)", porta, errno);
        close(s);
        return -1;
    }
    return s;
}

bool servidor_iniciar(ServidorAleatorio aleatorio)
{
    if (g_rodando)
        return true;
    g_aleatorio = aleatorio;
    pthread_mutex_lock(&g_trava);
    sortear_codigo();
    g_erros = 0;
    g_bloqueado_ate = 0;
    pthread_mutex_unlock(&g_trava);

    for (int i = 0; i <= RHT_PORTAS_RESERVA && g_escuta < 0; i++) {
        g_escuta = abrir_porta(RHT_PORTA + i);
        if (g_escuta >= 0)
            g_porta = RHT_PORTA + i;
    }
    if (g_escuta < 0) {
        registro("servidor: nenhuma porta livre (%d a %d)", RHT_PORTA, RHT_PORTA + RHT_PORTAS_RESERVA);
        return false;
    }

    g_parar = false;
    int e = pthread_create(&g_thread, NULL, laco, NULL);
    if (e != 0) {
        registro("servidor: não criou a thread (erro %d)", e);
        close(g_escuta);
        g_escuta = -1;
        g_porta = 0;
        return false;
    }
    g_rodando = true;
    return true;
}

void servidor_codigo(char saida[8])
{
    pthread_mutex_lock(&g_trava);
    snprintf(saida, 8, "%s", g_codigo);
    pthread_mutex_unlock(&g_trava);
}

int servidor_porta(void)
{
    return g_rodando ? g_porta : 0;
}

void servidor_parar(void)
{
    if (!g_rodando)
        return;
    g_parar = true;
    pthread_join(g_thread, NULL);   // a thread vê g_parar em até FATIA_MS
    close(g_escuta);
    registro("servidor: parado, porta %d liberada", g_porta);
    g_escuta = -1;
    g_porta = 0;
    g_rodando = false;
}
