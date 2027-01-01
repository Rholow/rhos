// RH Transfer — servidor HTTP numa thread própria.
//
// Etapa 3.3: entrega a página (GET /) e confere o código de 4 dígitos
// (POST /api/codigo). Código certo → cookie de sessão "rht" (notas 4.5).
// 5 erros seguidos, de qualquer aparelho → código novo e 30 s sem aceitar código.
// Etapa 3.4: GET /api/verificar (o arquivo pode ir? já existe?) e PUT /api/enviar
// (corpo = o arquivo, gravado em blocos de 1 MiB direto no SD, notas 4.4 e 4.6).
// Etapa 3.6: descobre se o microSD é FAT32 ou exFAT. No FAT32, .nsp/.xci acima de 4 GB em
// "Jogos para instalar" vão divididos em partes (arquivo de concatenação); os outros arquivos
// acima de 4 GB são recusados.
//
// Prompt 2 da v0.3 (D3-12 a D3-14): destinos "Jogos do RH-Emu" (pasta do console pela extensão, c=<id>
// quando a extensão serve a mais de um), "BIOS do RH-Emu" e "Nuvem do RH-Emu" (o nuvem.ini, conferido;
// o conteúdo e o nome do arquivo enviado nunca vão para o log nem para a tela), e "Pegar do console"
// (GET /api/arquivos e /api/baixar, só da lista fixa do pegar.c).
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
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#ifndef RHT_TESTE_PC
#include <switch.h>
#endif

#include "config.h"
#include "destinos.h"
#include "estado.h"
#include "gravar.h"
#include "nuvem_ini.h"
#include "pagina_html.h"
#include "pegar.h"
#include "registro.h"
#include "servidor.h"

#define FATIA_MS        200      // poll() curto para ver o pedido de parada
#define ESPERA_MAX_MS   5000     // cliente que não manda o pedido em 5 s é derrubado
#define CABECALHO_MAX   8192
#define CORPO_MAX       256
#define TENTATIVAS_MAX  5        // erros seguidos (de qualquer aparelho) antes de trocar o código
#define ESPERA_ENVIO_MS 30000    // envio parado por 30 s → cancelado (notas 4.2)
#define BLOCO_ENVIO     (4 * 1024 * 1024)           // Prompt T (D43-21): blocos de 4 MiB
#define N_BLOCOS        3                           // a rede enche um enquanto os outros são gravados
#define FOLGA_ESPACO    (16ULL * 1024 * 1024)       // exige tamanho + 16 MiB livres
#define PILHA_THREAD    (256 * 1024)
#ifdef RHT_TESTE_PC
#define SEM_SINAL       MSG_NOSIGNAL   // no PC, mandar para conexão fechada não derruba o teste
#else
#define SEM_SINAL       0              // no console não há SIGPIPE
#endif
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

// Os blocos do envio (12 MiB): a thread do servidor enche, a thread de gravação grava. Fora de um envio,
// o primeiro serve de buffer para o resto (descartar um corpo recusado, o "Pegar do console").
static uint8_t g_blocos[N_BLOCOS][BLOCO_ENVIO];
#define g_buffer g_blocos[0]
#define BUFFER_ENVIO BLOCO_ENVIO

// Sistema de arquivos do microSD: escrito pela thread, lido pela tela (um int basta).
static volatile int  g_fs = GRAVAR_FS_DESCONHECIDO;
static volatile bool g_fs_conferido = false;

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

static void responder_com(int s, int status, const char *tipo, const char *extra,
                         const void *corpo, size_t n)
{
    const char *texto =
        status == 200 ? "OK" : status == 204 ? "No Content" :
        status == 400 ? "Bad Request" : status == 401 ? "Unauthorized" :
        status == 403 ? "Forbidden" : status == 404 ? "Not Found" :
        status == 405 ? "Method Not Allowed" : status == 409 ? "Conflict" :
        status == 411 ? "Length Required" : status == 413 ? "Payload Too Large" :
        status == 415 ? "Unsupported Media Type" : status == 422 ? "Unprocessable Entity" :
        status == 429 ? "Too Many Requests" :
        status == 507 ? "Insufficient Storage" : "Internal Server Error";
    char cab[640];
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

// Copia texto para dentro de uma string JSON (escapa aspas, barra e controle).
static void json_texto(char *sai, size_t tam, const char *ent)
{
    size_t j = 0;
    for (const unsigned char *p = (const unsigned char *)ent; *p && j + 7 < tam; p++) {
        if (*p == '"' || *p == '\\') {
            sai[j++] = '\\';
            sai[j++] = (char)*p;
        } else if (*p < 0x20) {
            j += (size_t)snprintf(sai + j, tam - j, "\\u%04x", *p);
        } else {
            sai[j++] = (char)*p;
        }
    }
    sai[j] = '\0';
}

// {"ok":false,"erro":"<msg>"}
static void responder_erro(int s, int status, const char *msg)
{
    char esc[600], json[700];
    json_texto(esc, sizeof esc, msg);
    snprintf(json, sizeof json, "{\"ok\":false,\"erro\":\"%s\"}", esc);
    responder_json(s, status, json);
}

// Valor cru (ainda com %XX) do parâmetro `chave` da query "a=1&b=2", ou falso.
static bool parametro(const char *query, const char *chave, char *saida, size_t tam)
{
    size_t n = strlen(chave);
    for (const char *p = query; p && *p; ) {
        const char *fim = strchr(p, '&');
        size_t len = fim ? (size_t)(fim - p) : strlen(p);
        if (len > n && strncmp(p, chave, n) == 0 && p[n] == '=') {
            size_t v = len - n - 1;
            if (v >= tam)
                return false;
            memcpy(saida, p + n + 1, v);
            saida[v] = '\0';
            return true;
        }
        p = fim ? fim + 1 : NULL;
    }
    return false;
}

// "12,3 MB"
static void tamanho_texto(uint64_t b, char *s, size_t tam)
{
    static const char *u[] = { "B", "KB", "MB", "GB", "TB" };
    double v = (double)b;
    int i = 0;
    while (v >= 1024 && i < 4) {
        v /= 1024;
        i++;
    }
    if (i == 0)
        snprintf(s, tam, "%llu B", (unsigned long long)b);
    else
        snprintf(s, tam, "%.1f %s", v, u[i]);
    char *ponto = strchr(s, '.');
    if (ponto)
        *ponto = ',';
}

static const char *nome_fs(int fs)
{
    return fs == GRAVAR_FS_FAT32 ? "FAT32" : fs == GRAVAR_FS_EXFAT ? "exFAT" : "não identificado";
}

static void descobrir_fs(const char *quando)
{
    char det[200];
    g_fs = gravar_descobrir_fs(det, sizeof det);
    g_fs_conferido = true;
    registro("microSD: %s (%s)%s", nome_fs(g_fs), det, quando);
}

// O pedido tem o cookie da sessão atual?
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
        if (strncmp(p, "rht=", 4) == 0 && strncmp(p + 4, g_sessao, 16) == 0 &&
            (p[20] == '\0' || p[20] == ';' || p[20] == ' ')) {
            ok = true;
            break;
        }
        p = strchr(p, ';');
    }
    pthread_mutex_unlock(&g_trava);
    return ok;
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

// ---------------------------------------------------------------- envio de arquivos

typedef struct {
    const Destino *d;
    const ConsoleRhemu *console;   // só em "Jogos do RH-Emu"
    char nome[DESTINO_NOME_MAX + 1];
    char mostrar[DESTINO_NOME_MAX + 1];   // o nome no log e na tela ("nuvem.ini" no destino da nuvem)
    char pasta[64];                       // pasta de verdade ("/switch/rhemu/jogos/ps1/")
    char final[DESTINO_NOME_MAX + 96];
    char parcial[DESTINO_NOME_MAX + 112];
    int  existe;   // gravar_tipo(final): 1 arquivo, 0 não existe (na nuvem: 1 = já há um nuvem.ini válido)
} Pedido;

// O nome do arquivo do Google ("client_secret_<ID>.json") tem o ID inteiro: no destino da nuvem ele nunca
// vai para o log nem para a tela.
static void nome_para_mostrar(Pedido *p)
{
    snprintf(p->mostrar, sizeof p->mostrar, "%s",
             p->d && p->d->tipo == DESTINO_NUVEM ? "nuvem.ini" : p->nome[0] ? p->nome : "?");
}

// Confere sessão, destino e nome. 0 = aceito; senão o status HTTP, com o motivo em `motivo`.
static int preparar(const char *req, const char *query, Pedido *p, char *motivo, size_t tam)
{
    char cru[DESTINO_NOME_MAX * 3 + 8];
    p->nome[0] = '\0';
    p->d = NULL;
    p->console = NULL;
    snprintf(p->mostrar, sizeof p->mostrar, "?");
    if (!sessao_valida(req)) {
        snprintf(motivo, tam, "Digite o código que aparece na tela do Switch.");
        return 401;
    }
    if (!parametro(query, "d", cru, 16) || !(p->d = destino_por_chave(cru))) {
        snprintf(motivo, tam, "Destino desconhecido.");
        return 400;
    }
    if (!parametro(query, "n", cru, sizeof cru) || !destino_decodificar(cru, p->nome, sizeof p->nome)) {
        p->nome[0] = '\0';
        snprintf(motivo, tam, "Nome do arquivo inválido ou grande demais (máximo %d bytes).",
                 DESTINO_NOME_MAX);
        return 400;
    }
    nome_para_mostrar(p);
    int e = destino_conferir_nome(p->d, p->nome, motivo, tam);
    if (e)
        return e;
    snprintf(p->pasta, sizeof p->pasta, "%s", p->d->pasta);
    if (p->d->tipo == DESTINO_RHEMU) {
        char c[24] = "";
        if (parametro(query, "c", cru, sizeof c) && !destino_decodificar(cru, c, sizeof c))
            c[0] = '\0';
        e = destino_console(p->nome, c, &p->console, motivo, tam);
        if (e)
            return e;
        snprintf(p->pasta, sizeof p->pasta, "%s%s/", p->d->pasta, p->console->pasta);
    }
    if (p->d->tipo == DESTINO_NUVEM) {
        char real[700];
        snprintf(p->final, sizeof p->final, "/%s", NUVEM_CAMINHO_REL);
        gravar_stdio(p->final, real, sizeof real);
        p->existe = nuvem_estado(real, NULL) == NUVEM_VALIDO ? 1 : 0;
        p->parcial[0] = '\0';
        return 0;
    }
    snprintf(p->final, sizeof p->final, "%s%s", p->pasta, p->nome);
    snprintf(p->parcial, sizeof p->parcial, "%s%s", p->final, GRAVAR_PARCIAL);
    p->existe = gravar_tipo(p->final);
    if (p->existe == 2) {
        snprintf(motivo, tam, "Já existe uma pasta chamada %s em %s.", p->nome, p->pasta);
        return 409;
    }
    if (p->existe < 0) {
        snprintf(motivo, tam, "Não deu para ler o microSD.");
        return 500;
    }
    return 0;
}

// Cabe no SD (tamanho + 16 MiB de folga)? 0 ou 507/500 com o motivo.
static int conferir_espaco(uint64_t tamanho, char *motivo, size_t tam)
{
    uint64_t livre = 0;
    if (!gravar_livre(&livre)) {
        snprintf(motivo, tam, "Não deu para ler o espaço livre do microSD.");
        return 500;
    }
    if (tamanho + FOLGA_ESPACO > livre) {
        char a[24], b[24];
        tamanho_texto(tamanho + FOLGA_ESPACO, a, sizeof a);
        tamanho_texto(livre, b, sizeof b);
        snprintf(motivo, tam, "Falta espaço no microSD: precisa de %s, livre %s.", a, b);
        return 507;
    }
    return 0;
}

// .nsp ou .xci em "Jogos para instalar": pode ir dividido em partes no FAT32.
static bool pode_dividir(const Pedido *p)
{
    const char *ext = strrchr(p->nome, '.');
    return strcmp(p->d->chave, "jogos") == 0 && ext &&
           (strcasecmp(ext, ".nsp") == 0 || strcasecmp(ext, ".xci") == 0);
}

#define MSG_FAT32 "Arquivo maior que 4 GB: o microSD em FAT32 não aceita."

// Acima de 4 GB no FAT32: divide (.nsp/.xci em Jogos) ou recusa (413). 0 = pode ir.
static int conferir_fat32(const Pedido *p, uint64_t total, bool *dividir, char *motivo, size_t tam)
{
    *dividir = false;
    if (total <= gravar_limite_fat32())
        return 0;
    if (g_fs == GRAVAR_FS_DESCONHECIDO)
        descobrir_fs(", conferido de novo para um arquivo acima de 4 GB");
    if (g_fs == GRAVAR_FS_EXFAT)
        return 0;
    if (pode_dividir(p)) {
        *dividir = true;   // no FAT32, ou sem saber (o arquivo dividido funciona nos dois)
        return 0;
    }
    if (g_fs == GRAVAR_FS_FAT32) {
        snprintf(motivo, tam, MSG_FAT32);
        return 413;
    }
    return 0;   // não identificado: tenta o arquivo comum
}

// Prompt T (D43-20): quanto tempo do envio foi gasto esperando a rede (poll + recv) e gravando no
// cartão (gravar_escrever), para achar o que segura a velocidade. Uma linha no registro por arquivo.
typedef struct {
    double rede;      // segundos em poll() + recv()
    double gravar;    // segundos em gravar_escrever()
    double espera;    // segundos que a rede ficou parada esperando um bloco livre (o cartão atrasado)
} Medida;

// "12,3" (vírgula, como no resto do registro)
static void num_txt(double v, char *s, size_t tam)
{
    snprintf(s, tam, "%.1f", v);
    char *p = strchr(s, '.');
    if (p)
        *p = ',';
}

static void registrar_medida(const char *nome, uint64_t bytes, double total, const Medida *m,
                             int blocos, size_t bloco)
{
    double mb = (double)bytes / (1024.0 * 1024.0);
    char a[16], b[16], c[16], d[16], e[16], f[16], g[16], h[16];
    num_txt(mb, a, sizeof a);
    num_txt(total, b, sizeof b);
    num_txt(total > 0 ? mb / total : 0, c, sizeof c);
    num_txt(m->rede, d, sizeof d);
    num_txt(m->rede > 0 ? mb / m->rede : 0, e, sizeof e);
    num_txt(m->gravar, f, sizeof f);
    num_txt(m->gravar > 0 ? mb / m->gravar : 0, g, sizeof g);
    num_txt(m->espera, h, sizeof h);
    registro("envio: medição \"%s\": %s MB em %s s (%s MB/s); rede %s s (%s MB/s); cartão %s s (%s MB/s); "
             "rede parada esperando o cartão %s s; %d bloco%s de %u MiB",
             nome, a, b, c, d, e, f, g, h, blocos, blocos == 1 ? "" : "s", (unsigned)(bloco >> 20));
}

// ---------------------------------------------------------------- receber e gravar ao mesmo tempo (D43-21)
// A thread do servidor enche um bloco pela rede e passa para a thread de gravação, que grava os blocos na
// ordem; enquanto isso a rede já enche o próximo. A rede só para quando todos os blocos esperam o cartão.
// Com um bloco só, é o jeito antigo (recebe, grava, volta a receber): o teste do PC usa para comparar.
typedef struct {
    pthread_mutex_t m;
    pthread_cond_t  cv;
    Gravacao *g;
    int       n;                      // blocos em uso (1 a N_BLOCOS)
    size_t    tam;                    // tamanho de cada bloco
    size_t    cheio[N_BLOCOS];
    uint64_t  pos[N_BLOCOS];
    int       ocupados;               // blocos entregues e ainda não gravados
    int       prox_gravar;            // o próximo bloco a gravar
    bool      fim;                    // a rede não manda mais blocos
    bool      cancelar;               // não grava o que sobrou (envio falhou)
    bool      erro;                   // uma gravação falhou: a rede para
    double    t_gravar;               // segundos em gravar_escrever
} Fila;

static void nucleo(const char *quem, int n);

static void *laco_gravar(void *arg)
{
    Fila *f = arg;
    nucleo("gravação", 2);
    pthread_mutex_lock(&f->m);
    for (;;) {
        while (f->ocupados == 0 && !f->fim)
            pthread_cond_wait(&f->cv, &f->m);
        if (f->ocupados == 0 || f->cancelar || f->erro)
            break;
        int b = f->prox_gravar;
        pthread_mutex_unlock(&f->m);
        double t = estado_relogio();
        bool ok = gravar_escrever(f->g, f->pos[b], g_blocos[b], f->cheio[b]);
        t = estado_relogio() - t;
        pthread_mutex_lock(&f->m);
        f->t_gravar += t;
        if (!ok) {
            f->erro = true;
            registro("envio: erro ao gravar no deslocamento %llu (%s)", (unsigned long long)f->pos[b], gravar_erro());
        }
        f->prox_gravar = (b + 1) % f->n;
        f->ocupados--;
        pthread_cond_broadcast(&f->cv);
        if (!ok)
            break;
    }
    pthread_mutex_unlock(&f->m);
    return NULL;
}

// Quantos blocos e de que tamanho (no PC, RHT_BLOCOS e RHT_BLOCO_MIB mudam, para o teste comparar).
static void fila_tamanhos(int *n, size_t *tam)
{
    *n = N_BLOCOS;
    *tam = BLOCO_ENVIO;
#ifdef RHT_TESTE_PC
    const char *v = getenv("RHT_BLOCOS");
    if (v && atoi(v) >= 1 && atoi(v) <= N_BLOCOS)
        *n = atoi(v);
    v = getenv("RHT_BLOCO_MIB");
    if (v && atoi(v) >= 1 && atoi(v) <= BLOCO_ENVIO / (1024 * 1024))
        *tam = (size_t)atoi(v) * 1024 * 1024;
#endif
}

// GET /api/verificar?d=..&n=..&t=<bytes>: a página pergunta antes de enviar cada arquivo.
static void rota_verificar(int s, const char *ip_txt, const char *req, const char *query)
{
    Pedido p;
    char motivo[400], t[24];
    bool dividir = false;
    uint64_t total = 0;
    int e = preparar(req, query, &p, motivo, sizeof motivo);
    if (!e && parametro(query, "t", t, sizeof t)) {
        total = strtoull(t, NULL, 10);
        if (p.d->tipo == DESTINO_NUVEM && total > NUVEM_TEXTO_MAX) {
            snprintf(motivo, sizeof motivo, "Grande demais para um nuvem.ini: mande o nuvem.ini ou o .json do Google.");
            e = 413;
        }
        if (!e)
            e = conferir_espaco(total, motivo, sizeof motivo);
        if (!e)
            e = conferir_fat32(&p, total, &dividir, motivo, sizeof motivo);
    }
    if (e) {
        registro("verificar: \"%s\" recusado para %s (%d: %s)", p.mostrar, ip_txt, e, motivo);
        responder_erro(s, e, motivo);
        return;
    }
    char nome[600], json[1200], extra[400] = "";
    json_texto(nome, sizeof nome, p.d->tipo == DESTINO_NUVEM ? "nuvem.ini" : p.nome);
    if (p.console && !p.console->pronto) {
        char a[300];
        snprintf(a, sizeof a, "%s ainda não abre no RH-Emu (em breve): o arquivo fica guardado em %s.",
                 p.console->nome, p.pasta);
        json_texto(extra, sizeof extra, a);
    }
    snprintf(json, sizeof json, "{\"ok\":true,\"existe\":%s,\"nome\":\"%s\",\"pasta\":\"%s\",\"partes\":%u%s%s%s}",
             p.existe == 1 ? "true" : "false", nome, p.pasta, dividir ? gravar_n_partes(total) : 0u,
             extra[0] ? ",\"aviso\":\"" : "", extra, extra[0] ? "\"" : "");
    responder_json(s, 200, json);
}

// Depois de recusar um envio, lê e joga fora o resto do corpo (até 10 s), para o navegador
// conseguir ler a resposta em vez de ver a conexão cortada.
static void descartar(int s, uint64_t resta)
{
    double limite = estado_relogio() + 10;
    while (resta > 0 && estado_relogio() < limite && esperar_leitura(s, 2000)) {
        ssize_t r = recv(s, g_buffer, resta < BUFFER_ENVIO ? (size_t)resta : BUFFER_ENVIO, 0);
        if (r <= 0)
            break;
        resta -= (uint64_t)r;
    }
}

// PUT /api/enviar?d=..&n=..&sub=0|1, corpo = o arquivo. `ja` = bytes do corpo que vieram
// junto com os cabeçalhos.
// PUT /api/enviar?d=nuvem: o corpo (o nuvem.ini ou o .json do Google, até 16 KB) fica só na memória, é conferido
// e vira o switch/rhemu/nuvem.ini (nuvem_ini.c). Já há um nuvem.ini válido → 409, a não ser com sub=1 (a página
// pergunta). No log e na tela: só "nuvem.ini" e os 6 últimos caracteres do ID.
static void rota_nuvem(int s, const char *ip_txt, const char *req, const char *query, Pedido *p,
                       bool tem_tamanho, uint64_t total, const char *ja, size_t ja_n)
{
    char motivo[300], valor[16];
    int e = 0;
    bool substituir = parametro(query, "sub", valor, sizeof valor) && strcmp(valor, "1") == 0;
    (void)req;
    if (!tem_tamanho) {
        snprintf(motivo, sizeof motivo, "O navegador não mandou o tamanho do arquivo.");
        e = 411;
    } else if (total > NUVEM_TEXTO_MAX) {
        snprintf(motivo, sizeof motivo, "Grande demais para um nuvem.ini: mande o nuvem.ini ou o .json do Google.");
        e = 413;
    } else if (p->existe == 1 && !substituir) {
        snprintf(motivo, sizeof motivo, "A nuvem do RH-Emu já está configurada. Para trocar, confirme a troca.");
        e = 409;
    }
    static char texto[NUVEM_TEXTO_MAX + 1];
    size_t tem = ja_n < total ? ja_n : (size_t)total;
    if (!e) {
        memcpy(texto, ja, tem);
        while (tem < total) {
            if (!esperar_leitura(s, ESPERA_MAX_MS))
                break;
            ssize_t r = recv(s, texto + tem, (size_t)total - tem, 0);
            if (r <= 0)
                break;
            tem += (size_t)r;
        }
        if (tem < total) {
            snprintf(motivo, sizeof motivo, "O envio parou no meio.");
            e = 400;
        }
    }
    NuvemCliente c;
    memset(&c, 0, sizeof c);
    if (!e && !nuvem_ler(texto, tem, &c, motivo, sizeof motivo))
        e = 422;
    memset(texto, 0, sizeof texto);
    char real[700], fim6[8] = "";
    if (!e) {
        gravar_stdio("/switch/rhemu", real, sizeof real);
        if (!gravar_criar_pasta("/switch/rhemu/")) {
            snprintf(motivo, sizeof motivo, "Não deu para criar a pasta switch/rhemu no microSD.");
            e = 500;
        } else {
            gravar_stdio(p->final, real, sizeof real);
            nuvem_final6(&c, fim6);
            if (!nuvem_gravar(real, &c)) {
                snprintf(motivo, sizeof motivo, "Não deu para gravar o nuvem.ini no microSD (o anterior ficou).");
                e = 500;
            }
        }
    }
    nuvem_limpar(&c);
    if (e) {
        registro("nuvem: nuvem.ini recusado para %s (%d: %s)", ip_txt, e, motivo);
        char resto[340];
        snprintf(resto, sizeof resto, " (%s)", motivo);
        estado_fim(false, "Recusado:", "nuvem.ini", resto);
        responder_erro(s, e, motivo);
        if (tem_tamanho && e != 400 && e != 422)
            descartar(s, total > ja_n ? total - ja_n : 0);
        return;
    }
    registro("nuvem: nuvem.ini gravado em %s (ID terminando em %s)%s, de %s", p->final, fim6,
             p->existe == 1 ? ", trocou o anterior" : "", ip_txt);
    char resto[120];
    snprintf(resto, sizeof resto, " em /switch/rhemu/ (ID terminando em %s)", fim6);
    estado_fim(true, "Concluído:", "nuvem.ini", resto);
    char json[300];
    snprintf(json, sizeof json, "{\"ok\":true,\"nome\":\"nuvem.ini\",\"pasta\":\"/switch/rhemu/\",\"substituiu\":%s,"
             "\"partes\":0,\"final\":\"%s\"}", p->existe == 1 ? "true" : "false", fim6);
    responder_json(s, 200, json);
}

// ---------------------------------------------------------------- pegar do console

// GET /api/arquivos: a lista fixa (pegar.c) com o que existe agora no microSD.
static void rota_arquivos(int s, const char *ip_txt, const char *req)
{
    if (!sessao_valida(req)) {
        responder_erro(s, 401, "Digite o código que aparece na tela do Switch.");
        return;
    }
    static char json[64 * 1024];
    size_t n = pegar_listar(json, sizeof json);
    if (!n) {
        responder_erro(s, 500, "Arquivos demais para listar.");
        return;
    }
    registro("pegar: lista pedida por %s", ip_txt);
    responder(s, 200, "application/json; charset=utf-8", json, n);
}

// GET /api/baixar?a=<caminho>: só um caminho da lista fixa; o arquivo vai em pedaços de 1 MiB.
static void rota_baixar(int s, const char *ip_txt, const char *req, const char *query)
{
    char cru[700], rel[600];
    if (!sessao_valida(req)) {
        responder_erro(s, 401, "Digite o código que aparece na tela do Switch.");
        return;
    }
    if (!parametro(query, "a", cru, sizeof cru) || !destino_decodificar(cru, rel, sizeof rel) ||
        !pegar_permitido(rel)) {
        registro("pegar: recusado para %s (fora da lista)", ip_txt);
        responder_erro(s, 404, "Esse arquivo não está na lista do \"Pegar do console\".");
        return;
    }
    char c[620], real[700];
    snprintf(c, sizeof c, "/%s", rel);
    gravar_stdio(c, real, sizeof real);
    FILE *f = fopen(real, "rb");
    if (!f || fseek(f, 0, SEEK_END) != 0) {
        if (f)
            fclose(f);
        responder_erro(s, 404, "O arquivo não está mais no microSD.");
        return;
    }
    long tam = ftell(f);
    rewind(f);
    if (tam < 0 || (unsigned long)tam > PEGAR_MAX_ARQUIVO) {
        fclose(f);
        responder_erro(s, 413, "Arquivo grande demais.");
        return;
    }
    char nome[300], extra[400];
    pegar_nome_download(rel, nome, sizeof nome);
    for (char *q = nome; *q; q++)
        if (*q == '"' || *q == '\\' || (unsigned char)*q < 0x20)
            *q = '_';
    const char *ext = strrchr(rel, '.');
    bool texto = ext && (strcasecmp(ext, ".txt") == 0 || strcasecmp(ext, ".log") == 0);
    snprintf(extra, sizeof extra, "Content-Disposition: attachment; filename=\"%s\"\r\n", nome);
    char cab[700];
    int k = snprintf(cab, sizeof cab,
        "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %ld\r\nCache-Control: no-store\r\n"
        "X-Content-Type-Options: nosniff\r\n%sConnection: close\r\n\r\n",
        texto ? "text/plain; charset=utf-8" : "application/octet-stream", tam, extra);
    estado_baixando(true);   // console sem dormir e processador rápido enquanto manda (D43-23)
    bool ok = enviar_tudo(s, cab, (size_t)k);
    long foi = 0;
    while (ok && foi < tam) {
        size_t n = fread(g_buffer, 1, BUFFER_ENVIO, f);
        if (n == 0)
            break;
        ok = enviar_tudo(s, g_buffer, n);
        foi += (long)n;
    }
    fclose(f);
    estado_baixando(false);
    char t[24];
    tamanho_texto((uint64_t)tam, t, sizeof t);
    registro("pegar: %s (%s) %s para %s", rel, t, ok && foi == tam ? "baixado" : "interrompido", ip_txt);
    if (ok && foi == tam)
        estado_fim(true, "Baixado:", nome, "");
}

static void rota_enviar(int s, const char *ip_txt, const char *req, const char *query,
                        const char *ja, size_t ja_n)
{
    Pedido p;
    char motivo[400], valor[32], resto[440];
    uint64_t total = 0;
    bool tem_tamanho = cabecalho(req, "Content-Length", valor, sizeof valor) &&
                       valor[0] >= '0' && valor[0] <= '9';
    if (tem_tamanho)
        total = strtoull(valor, NULL, 10);

    int e = preparar(req, query, &p, motivo, sizeof motivo);
    if (!e && p.d->tipo == DESTINO_NUVEM) {
        rota_nuvem(s, ip_txt, req, query, &p, tem_tamanho, total, ja, ja_n);
        return;
    }
    if (!e && (!tem_tamanho || cabecalho(req, "Transfer-Encoding", valor, sizeof valor))) {
        snprintf(motivo, sizeof motivo, "O navegador não mandou o tamanho do arquivo.");
        e = 411;
    }
    bool substituir = parametro(query, "sub", valor, sizeof valor) && strcmp(valor, "1") == 0;
    if (!e && p.existe == 1 && !substituir) {
        snprintf(motivo, sizeof motivo, "Já existe %s em %s.", p.nome, p.pasta);
        e = 409;
    }
    if (!e)
        e = conferir_espaco(total, motivo, sizeof motivo);
    bool dividir = false;
    if (!e)
        e = conferir_fat32(&p, total, &dividir, motivo, sizeof motivo);
    if (!e && !gravar_criar_pasta(p.pasta)) {
        registro("envio: não criou a pasta %s (%s)", p.pasta, gravar_erro());
        snprintf(motivo, sizeof motivo, "Não deu para criar a pasta %s no microSD.", p.pasta);
        e = 500;
    }
    if (!e && gravar_tipo(p.parcial) != 0)
        gravar_apagar_parcial(p.parcial);   // sobra de um envio anterior com o mesmo nome
    Gravacao *g = NULL;
    if (!e && !(g = gravar_abrir(p.parcial, total, dividir))) {
        registro("envio: não criou %s%s (%s)", p.parcial, dividir ? " (pasta de partes)" : "", gravar_erro());
        bool grande = total > gravar_limite_fat32();
        if (!dividir && grande && pode_dividir(&p)) {
            // O arquivo comum acima de 4 GB não foi aceito (FAT32 não identificado antes): vai em partes.
            dividir = true;
            if (!(g = gravar_abrir(p.parcial, total, true)))
                registro("envio: não criou %s (pasta de partes) (%s)", p.parcial, gravar_erro());
        }
        if (!g && grande && !pode_dividir(&p) && g_fs != GRAVAR_FS_EXFAT) {
            snprintf(motivo, sizeof motivo, MSG_FAT32);
            e = 413;
        } else if (!g) {
            snprintf(motivo, sizeof motivo, "Não deu para criar o arquivo no microSD.");
            e = 500;
        }
    }
    if (e) {
        registro("envio: \"%s\" recusado para %s (%d: %s)", p.mostrar, ip_txt, e, motivo);
        if (p.nome[0] && e != 401) {
            snprintf(resto, sizeof resto, " (%s)", motivo);
            estado_fim(false, "Recusado:", p.mostrar, resto);
        }
        responder_erro(s, e, motivo);
        if (tem_tamanho)
            descartar(s, total > ja_n ? total - ja_n : 0);
        return;
    }

    // curl e alguns programas esperam o "100 Continue" antes de mandar o corpo (navegador não).
    if (cabecalho(req, "Expect", valor, sizeof valor) && strcasecmp(valor, "100-continue") == 0 && ja_n == 0)
        enviar_tudo(s, "HTTP/1.1 100 Continue\r\n\r\n", 25);

    char tam_txt[24];
    tamanho_texto(total, tam_txt, sizeof tam_txt);
    unsigned partes = dividir ? gravar_n_partes(total) : 0;
    char partes_txt[96] = "";
    if (partes)
        snprintf(partes_txt, sizeof partes_txt, ", em %u partes de até 0x%llX bytes (microSD %s)", partes,
                 (unsigned long long)gravar_tamanho_parte(), nome_fs(g_fs));
    registro("envio: início \"%s\" para %s, %s (%llu bytes), de %s%s%s", p.nome, p.pasta, tam_txt,
             (unsigned long long)total, ip_txt, p.existe == 1 ? ", substituindo" : "", partes_txt);
    estado_inicio(p.nome, p.console ? p.console->nome : p.d->rotulo, p.pasta, total);
    double t0 = estado_relogio();

    // Recebe em blocos de 4 MiB e grava noutra thread, ao mesmo tempo; o arquivo nunca fica inteiro na memória.
    Fila f;
    memset(&f, 0, sizeof f);
    pthread_mutex_init(&f.m, NULL);
    pthread_cond_init(&f.cv, NULL);
    f.g = g;
    fila_tamanhos(&f.n, &f.tam);
    const char *falha = NULL;
    Medida med = { 0, 0, 0 };
    pthread_t tg;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, PILHA_THREAD);
    bool com_thread = pthread_create(&tg, &attr, laco_gravar, &f) == 0;
    pthread_attr_destroy(&attr);
    if (!com_thread) {
        registro("envio: não criou a thread de gravação");
        falha = "erro ao gravar no microSD";
    }

    uint64_t recebido = 0;
    const char *ja_p = ja;
    size_t ja_resto = ja_n < total ? ja_n : (size_t)total;
    int b = 0;                          // o bloco que a rede enche agora
    while (!falha && recebido < total) {
        // Espera o bloco b ficar livre (a thread de gravação ainda pode estar com ele).
        pthread_mutex_lock(&f.m);
        if (f.ocupados == f.n && !f.erro) {
            double te = estado_relogio();
            while (f.ocupados == f.n && !f.erro)
                pthread_cond_wait(&f.cv, &f.m);
            med.espera += estado_relogio() - te;
        }
        bool erro = f.erro;
        pthread_mutex_unlock(&f.m);
        if (erro) {
            falha = "erro ao gravar no microSD";
            break;
        }
        size_t quer = f.tam;
        if ((uint64_t)quer > total - recebido)
            quer = (size_t)(total - recebido);
        size_t cheio = 0;
        if (ja_resto) {                   // o começo do corpo, que veio junto com os cabeçalhos
            size_t k = ja_resto < quer ? ja_resto : quer;
            memcpy(g_blocos[b], ja_p, k);
            ja_p += k;
            ja_resto -= k;
            cheio = k;
            recebido += k;
        }
        while (cheio < quer) {
            double tr = estado_relogio();
            if (!esperar_leitura(s, ESPERA_ENVIO_MS)) {
                falha = g_parar ? "o RH Transfer foi fechado" : "nada chegou em 30 s";
                break;
            }
            ssize_t r = recv(s, g_blocos[b] + cheio, quer - cheio, 0);
            med.rede += estado_relogio() - tr;
            if (r < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
                continue;
            if (r <= 0) {
                falha = "a conexão caiu ou o envio foi cancelado";
                break;
            }
            cheio += (size_t)r;
            recebido += (uint64_t)r;
            estado_progresso(recebido);
        }
        if (falha)
            break;
        // Bloco cheio (ou o último): vai para a gravação.
        pthread_mutex_lock(&f.m);
        f.cheio[b] = cheio;
        f.pos[b] = recebido - cheio;
        f.ocupados++;
        pthread_cond_broadcast(&f.cv);
        pthread_mutex_unlock(&f.m);
        b = (b + 1) % f.n;
    }
    // Fim: a gravação termina o que falta (ou para, se o envio falhou) e a thread acaba.
    pthread_mutex_lock(&f.m);
    f.fim = true;
    f.cancelar = falha != NULL;
    pthread_cond_broadcast(&f.cv);
    pthread_mutex_unlock(&f.m);
    if (com_thread)
        pthread_join(tg, NULL);
    if (!falha && f.erro)
        falha = "erro ao gravar no microSD";
    med.gravar = f.t_gravar;
    pthread_mutex_destroy(&f.m);
    pthread_cond_destroy(&f.cv);
    estado_progresso(recebido);
    registrar_medida(p.mostrar, recebido, estado_relogio() - t0, &med, f.n, f.tam);

    bool gravou = gravar_fechar(g, falha == NULL);
    if (!falha && !gravou) {
        registro("envio: erro ao fechar %s (%s)", p.parcial, gravar_erro());
        falha = "erro ao gravar no microSD";
    }
    // Substituir: o antigo só sai depois que o novo chegou inteiro (notas 4.6).
    if (!falha && p.existe == 1 && gravar_tipo(p.final) == 1 && !gravar_apagar(p.final)) {
        registro("envio: não apagou o antigo %s (%s)", p.final, gravar_erro());
        falha = "não deu para apagar o arquivo antigo";
    }
    if (!falha && !gravar_renomear(p.parcial, p.final)) {
        registro("envio: não renomeou %s (%s)", p.parcial, gravar_erro());
        falha = "não deu para renomear o arquivo";
    }

    double seg = estado_relogio() - t0;
    char seg_txt[24];
    snprintf(seg_txt, sizeof seg_txt, "%.1f s", seg);
    char *virgula = strchr(seg_txt, '.');
    if (virgula)
        *virgula = ',';
    if (falha) {
        bool apagou = gravar_apagar_parcial(p.parcial);
        char rec_txt[24];
        tamanho_texto(recebido, rec_txt, sizeof rec_txt);
        registro("envio: erro \"%s\": %s, depois de %s de %s em %s; incompleto %s",
                 p.nome, falha, rec_txt, tam_txt, seg_txt,
                 apagou ? "apagado" : "NÃO apagado");
        snprintf(resto, sizeof resto, " (%s; incompleto %s)", falha, apagou ? "apagado" : "NÃO apagado");
        estado_fim(false, "Falhou:", p.nome, resto);
        snprintf(motivo, sizeof motivo, "Falhou: %s. O arquivo incompleto foi apagado.", falha);
        responder_erro(s, 500, motivo);   // só chega se a conexão ainda estiver aberta
        return;
    }

    char vel_txt[40] = "";
    if (seg >= 0.1) {
        char v[24];
        tamanho_texto((uint64_t)((double)total / seg), v, sizeof v);
        snprintf(vel_txt, sizeof vel_txt, " (%s/s)", v);
    }
    registro("envio: fim \"%s\" em %s: %s em %s%s%s%s", p.nome, p.pasta, tam_txt, seg_txt,
             vel_txt, p.existe == 1 ? ", substituiu o anterior" : "",
             partes ? ", arquivo dividido (pasta com as partes e o atributo de concatenação)" : "");
    // Na tela, junto do "Concluído": a velocidade média do arquivo (Prompt T, D43-24).
    char media[24] = "";
    if (seg >= 0.1) {
        char v[16];
        num_txt((double)total / (1024.0 * 1024.0) / seg, v, sizeof v);
        snprintf(media, sizeof media, ", %s MB/s", v);
    }
    if (partes)
        snprintf(resto, sizeof resto, " em %s (%u partes%s)", p.pasta, partes, media);
    else if (media[0])
        snprintf(resto, sizeof resto, " em %s (%s)", p.pasta, media + 2);
    else
        snprintf(resto, sizeof resto, " em %s", p.pasta);
    estado_fim(true, "Concluído:", p.nome, resto);

    char nome[600], json[800];
    json_texto(nome, sizeof nome, p.nome);
    snprintf(json, sizeof json, "{\"ok\":true,\"nome\":\"%s\",\"pasta\":\"%s\",\"substituiu\":%s,\"partes\":%u}",
             nome, p.pasta, p.existe == 1 ? "true" : "false", partes);
    responder_json(s, 200, json);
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

    char metodo[8] = "", caminho[1024] = "";
    if (sscanf(req, "%7s %1023s", metodo, caminho) != 2) {
        registro("conexão %s: pedido inválido", ip_txt);
        responder_json(s, 400, "{\"ok\":false}");
        return;
    }
    const char *query = "";
    char *q = strchr(caminho, '?');
    if (q) {
        *q = '\0';
        query = q + 1;
    }
    registro("conexão %s: %s %s", ip_txt, metodo, caminho);
    char *corpo_ja = fim + 4;
    size_t ja_n = lido - (size_t)(corpo_ja - req);

    if (strcmp(caminho, "/api/enviar") == 0) {
        if (strcmp(metodo, "PUT") != 0)
            responder_json(s, 405, "{\"ok\":false}");
        else
            rota_enviar(s, ip_txt, req, query, corpo_ja, ja_n);
        return;
    }
    if (strcmp(caminho, "/api/arquivos") == 0 || strcmp(caminho, "/api/baixar") == 0 ||
        strcmp(caminho, "/api/consoles") == 0) {
        if (strcmp(metodo, "GET") != 0)
            responder_json(s, 405, "{\"ok\":false}");
        else if (caminho[5] == 'a')
            rota_arquivos(s, ip_txt, req);
        else if (caminho[5] == 'b')
            rota_baixar(s, ip_txt, req, query);
        else if (!sessao_valida(req))
            responder_erro(s, 401, "Digite o código que aparece na tela do Switch.");
        else
            responder_json(s, 200, destino_consoles_json());
        return;
    }
    if (strcmp(caminho, "/api/verificar") == 0) {
        if (strcmp(metodo, "GET") != 0)
            responder_json(s, 405, "{\"ok\":false}");
        else
            rota_verificar(s, ip_txt, req, query);
        return;
    }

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
        char *corpo = corpo_ja;
        size_t tem = ja_n;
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

// Prompt T (D43-21): no console, a thread do servidor e a de gravação vão para núcleos próprios (a pthread
// da libnx nasce no núcleo do programa, o mesmo da tela). Se o sistema recusar, fica onde está.
static void nucleo(const char *quem, int n)
{
#ifdef RHT_TESTE_PC
    (void)quem;
    (void)n;
#else
    Result rc = svcSetThreadCoreMask(CUR_THREAD_HANDLE, n, 1u << n);
    static bool dito[2];
    bool *d = &dito[n == 2];
    if (!*d) {
        *d = true;
        if (R_FAILED(rc))
            registro("thread de %s: ficou no núcleo do app (rc 0x%X)", quem, rc);
        else
            registro("thread de %s: núcleo %d", quem, n);
    }
#endif
}

static void *laco(void *arg)
{
    (void)arg;
    nucleo("rede", 1);
    // Antes de aceitar conexões: FAT32 ou exFAT? (a tela mostra "conferindo" enquanto isso)
    descobrir_fs("");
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
#ifdef RHT_TESTE_PC
        // Teste de velocidade no PC: o buffer de recepção do tamanho do Switch (o Linux aumenta sozinho e
        // esconderia a rede parada enquanto o cartão grava).
        if (getenv("RHT_RCVBUF")) {
            int rb = atoi(getenv("RHT_RCVBUF"));
            setsockopt(s, SOL_SOCKET, SO_RCVBUF, &rb, sizeof rb);
        }
#endif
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

    // Sobras de envios interrompidos com o app fechado (notas 4.6).
    for (int i = 0; destino_numero(i); i++) {
        int n = gravar_limpar_parciais(destino_numero(i)->pasta);
        if (n > 0)
            registro("servidor: %d arquivo(s) incompleto(s) apagado(s) em %s", n, destino_numero(i)->pasta);
    }
    for (int i = 0; destino_console_numero(i); i++) {   // as pastas dos consoles do RH-Emu
        char pasta[96];
        snprintf(pasta, sizeof pasta, "/switch/rhemu/jogos/%s/", destino_console_numero(i)->pasta);
        int n = gravar_limpar_parciais(pasta);
        if (n > 0)
            registro("servidor: %d arquivo(s) incompleto(s) apagado(s) em %s", n, pasta);
    }

    g_parar = false;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, PILHA_THREAD);
    int e = pthread_create(&g_thread, &attr, laco, NULL);
    pthread_attr_destroy(&attr);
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

const char *servidor_microsd(void)
{
    if (!g_fs_conferido)
        return "";
    return nome_fs(g_fs);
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
