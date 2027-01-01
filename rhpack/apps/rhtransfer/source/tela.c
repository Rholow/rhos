// RH Transfer — tela gráfica (notas 4.7, "Depois (gráfico)").
//
// Caminho principal: SDL2 + SDL2_ttf com a fonte do próprio console (serviço pl), que tem ç, ã, õ.
// Desenha: QR Code do link (biblioteca nayuki/QR-Code-generator, MIT), link, código, destino,
// arquivo chegando com barra de progresso, velocidade em MB/s, tempo restante, últimos resultados e
// o aviso "Concluído" ao fim de cada arquivo.
// Reserva: o console de texto da libnx (consoleInit), cuja fonte não lê UTF-8: aí os acentos são
// trocados pelas letras sem acento e não há QR.
//
// Com -DRHT_TESTE_PC (testes/tela-pc.sh) o mesmo desenho sai numa imagem no PC: a fonte vem de
// $RHT_FONTE e não há console de texto.
#include <SDL.h>
#include <SDL_ttf.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef RHT_TESTE_PC
#include <switch.h>
#endif

#include "qrcodegen.h"
#include "registro.h"
#include "tela.h"

#define LARGURA 1280
#define ALTURA  720

// Cores do RH Transfer (as mesmas da página).
static const SDL_Color FUNDO   = { 0x12, 0x16, 0x1C, 0xFF };
static const SDL_Color CARTAO  = { 0x1C, 0x22, 0x2B, 0xFF };
static const SDL_Color ESCURO  = { 0x0E, 0x11, 0x16, 0xFF };
static const SDL_Color TRILHO  = { 0x2A, 0x32, 0x3D, 0xFF };
static const SDL_Color BORDA   = { 0x3A, 0x44, 0x52, 0xFF };
static const SDL_Color BRANCO  = { 0xF2, 0xF2, 0xF2, 0xFF };
static const SDL_Color PAPEL   = { 0xFF, 0xFF, 0xFF, 0xFF };
static const SDL_Color PRETO   = { 0x00, 0x00, 0x00, 0xFF };
static const SDL_Color CINZA   = { 0x9A, 0xA4, 0xB2, 0xFF };
static const SDL_Color AZUL    = { 0x4B, 0x8D, 0xF8, 0xFF };
static const SDL_Color AZUL_CL = { 0x8F, 0xB9, 0xFF, 0xFF };
static const SDL_Color VERDE   = { 0x5F, 0xD3, 0x8D, 0xFF };
static const SDL_Color VERDE_E = { 0x17, 0x3D, 0x29, 0xFF };
static const SDL_Color VERM    = { 0xFF, 0x6B, 0x6B, 0xFF };
static const SDL_Color VERM_E  = { 0x4A, 0x1E, 0x22, 0xFF };

static SDL_Window   *g_janela;
static SDL_Renderer *g_render;
static TTF_Font *g_f20, *g_f24, *g_f28, *g_f36, *g_f40, *g_f56;
static bool g_sdl = false;      // caminho principal ativo
static bool g_console = false;  // reserva ativa
static bool g_sair = false;

#ifdef RHT_TESTE_PC
static SDL_Surface *g_quadro;   // no PC desenha numa imagem
#endif

// ------------------------------------------------------------------ QR Code

static uint8_t g_qr[qrcodegen_BUFFER_LEN_MAX];
static uint8_t g_qr_temp[qrcodegen_BUFFER_LEN_MAX];
static char    g_qr_texto[128];   // link que está no QR agora ("" = nenhum)
static bool    g_qr_ok = false;

// Gera o QR só quando o link muda (IP, porta ou código).
static void qr_preparar(const char *link)
{
    if (strcmp(link, g_qr_texto) == 0)
        return;
    snprintf(g_qr_texto, sizeof g_qr_texto, "%s", link);
    // Correção M (aguenta ~15% de dano/reflexo da tela), versão e máscara automáticas.
    g_qr_ok = qrcodegen_encodeText(link, g_qr_temp, g_qr, qrcodegen_Ecc_MEDIUM,
                                   qrcodegen_VERSION_MIN, 10, qrcodegen_Mask_AUTO, true);
    if (!g_qr_ok)
        registro("tela: o QR Code não coube (%zu bytes)", strlen(link));
}

// ------------------------------------------------------------------ texto (com cache)
// Cada texto vira uma textura; as que se repetem de um quadro para o outro são reaproveitadas,
// para a tela gastar pouco processador enquanto o servidor recebe.

typedef struct {
    TTF_Font    *fonte;
    Uint32       cor;
    char         texto[160];
    SDL_Texture *tex;
    int          w, h;
    bool         usado;
} Cache;

#define CACHE_MAX 64
static Cache g_cache[CACHE_MAX];

static Uint32 cor_num(SDL_Color c)
{
    return (Uint32)c.r << 24 | (Uint32)c.g << 16 | (Uint32)c.b << 8 | c.a;
}

static SDL_Texture *criar_textura(TTF_Font *f, const char *txt, SDL_Color cor, int *w, int *h)
{
    SDL_Surface *s = TTF_RenderUTF8_Blended(f, txt, cor);
    if (!s)
        return NULL;
    SDL_Texture *t = SDL_CreateTextureFromSurface(g_render, s);
    *w = s->w;
    *h = s->h;
    SDL_FreeSurface(s);
    return t;
}

static void cache_limpar(bool tudo)
{
    for (int i = 0; i < CACHE_MAX; i++) {
        if (g_cache[i].tex && (tudo || !g_cache[i].usado)) {
            SDL_DestroyTexture(g_cache[i].tex);
            g_cache[i].tex = NULL;
        }
        g_cache[i].usado = false;
    }
}

// Desenha o texto com o canto superior esquerdo em (x, y); devolve a largura.
static int escrever(TTF_Font *f, const char *txt, int x, int y, SDL_Color cor)
{
    if (!txt || !*txt)
        return 0;
    Uint32 c = cor_num(cor);
    Cache *livre = NULL;
    if (strlen(txt) < sizeof g_cache[0].texto) {
        for (int i = 0; i < CACHE_MAX; i++) {
            Cache *k = &g_cache[i];
            if (k->tex && k->fonte == f && k->cor == c && strcmp(k->texto, txt) == 0) {
                k->usado = true;
                SDL_Rect r = { x, y, k->w, k->h };
                SDL_RenderCopy(g_render, k->tex, NULL, &r);
                return k->w;
            }
            if (!k->tex && !livre)
                livre = k;
        }
    }
    int w = 0, h = 0;
    SDL_Texture *t = criar_textura(f, txt, cor, &w, &h);
    if (!t)
        return 0;
    SDL_Rect r = { x, y, w, h };
    SDL_RenderCopy(g_render, t, NULL, &r);
    if (livre) {
        livre->fonte = f;
        livre->cor = c;
        snprintf(livre->texto, sizeof livre->texto, "%s", txt);
        livre->tex = t;
        livre->w = w;
        livre->h = h;
        livre->usado = true;
    } else {
        SDL_DestroyTexture(t);
    }
    return w;
}

static int largura(TTF_Font *f, const char *txt)
{
    int w = 0, h = 0;
    if (txt && *txt)
        TTF_SizeUTF8(f, txt, &w, &h);
    return w;
}

// Texto alinhado à direita em `xdir`.
static void escrever_dir(TTF_Font *f, const char *txt, int xdir, int y, SDL_Color cor)
{
    escrever(f, txt, xdir - largura(f, txt), y, cor);
}

// Texto centralizado em `xc`.
static void escrever_meio(TTF_Font *f, const char *txt, int xc, int y, SDL_Color cor)
{
    escrever(f, txt, xc - largura(f, txt) / 2, y, cor);
}

// Copia o texto cortando no fim (com "...") até caber em `maxw` px, sem partir caractere UTF-8.
static void encaixar(TTF_Font *f, const char *txt, int maxw, char *sai, size_t tam)
{
    snprintf(sai, tam, "%s", txt ? txt : "");
    int w = largura(f, sai);
    if (w <= maxw)
        return;
    char base[256];
    snprintf(base, sizeof base, "%s", sai);
    size_t len = strlen(base);
    size_t n = len * (size_t)maxw / (size_t)w + 2;   // estimativa; depois corta de um em um
    if (n > len)
        n = len;
    while (n > 0) {
        do {
            n--;
        } while (n > 0 && ((unsigned char)base[n] & 0xC0) == 0x80);
        size_t m = n;
        while (m > 0 && base[m - 1] == ' ')
            m--;
        snprintf(sai, tam, "%.*s...", (int)m, base);
        if (largura(f, sai) <= maxw)
            return;
    }
    snprintf(sai, tam, "...");
}

// Como encaixar, mas corta no meio ("começo...fim"): o fim (pasta ou motivo) continua visível.
static void encaixar_meio(TTF_Font *f, const char *txt, int maxw, char *sai, size_t tam)
{
    snprintf(sai, tam, "%s", txt ? txt : "");
    if (largura(f, sai) <= maxw)
        return;
    char base[256];
    snprintf(base, sizeof base, "%s", sai);
    size_t len = strlen(base);
    size_t ini = len / 2, fim = len / 2;   // tira base[ini..fim) e põe "..."
    while (ini > 0 || fim < len) {
        // tira um caractere de cada lado, alternando, sem partir UTF-8
        if (ini > 0 && (len - fim) <= ini) {
            do { ini--; } while (ini > 0 && ((unsigned char)base[ini] & 0xC0) == 0x80);
        } else if (fim < len) {
            do { fim++; } while (fim < len && ((unsigned char)base[fim] & 0xC0) == 0x80);
        }
        snprintf(sai, tam, "%.*s...%s", (int)ini, base, base + fim);
        if (largura(f, sai) <= maxw)
            return;
    }
    snprintf(sai, tam, "...");
}

// ------------------------------------------------------------------ formas

static void cor_de(SDL_Color c)
{
    SDL_SetRenderDrawColor(g_render, c.r, c.g, c.b, c.a);
}

// Retângulo cheio com cantos arredondados de raio r.
static void retangulo(int x, int y, int w, int h, int r, SDL_Color c)
{
    cor_de(c);
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    if (r <= 0) {
        SDL_Rect q = { x, y, w, h };
        SDL_RenderFillRect(g_render, &q);
        return;
    }
    SDL_Rect meio = { x, y + r, w, h - 2 * r };
    SDL_RenderFillRect(g_render, &meio);
    for (int i = 0; i < r; i++) {
        double dy = r - i - 0.5;
        int dx = (int)lround(r - sqrt((double)r * r - dy * dy));
        SDL_Rect cima  = { x + dx, y + i, w - 2 * dx, 1 };
        SDL_Rect baixo = { x + dx, y + h - 1 - i, w - 2 * dx, 1 };
        SDL_RenderFillRect(g_render, &cima);
        SDL_RenderFillRect(g_render, &baixo);
    }
}

// Linha grossa (vários traços lado a lado).
static void linha(int x1, int y1, int x2, int y2, int grossura, SDL_Color c)
{
    cor_de(c);
    for (int a = -grossura / 2; a <= grossura / 2; a++)
        for (int b = -grossura / 2; b <= grossura / 2; b++)
            SDL_RenderDrawLine(g_render, x1 + a, y1 + b, x2 + a, y2 + b);
}

// Ícone redondo com ✓ (ok) ou ✗, de diâmetro d, canto superior esquerdo em (x, y).
static void icone(int x, int y, int d, bool ok)
{
    retangulo(x, y, d, d, d / 2, ok ? VERDE : VERM);
    int g = d / 8;
    if (ok) {
        linha(x + d * 27 / 100, y + d * 52 / 100, x + d * 43 / 100, y + d * 68 / 100, g, FUNDO);
        linha(x + d * 43 / 100, y + d * 68 / 100, x + d * 74 / 100, y + d * 34 / 100, g, FUNDO);
    } else {
        linha(x + d * 32 / 100, y + d * 32 / 100, x + d * 68 / 100, y + d * 68 / 100, g, FUNDO);
        linha(x + d * 68 / 100, y + d * 32 / 100, x + d * 32 / 100, y + d * 68 / 100, g, FUNDO);
    }
}

// ------------------------------------------------------------------ números

// "12,3 MB" (vírgula decimal, como no Brasil).
static void formatar_tamanho(uint64_t b, char *s, size_t tam)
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

// Velocidade para mostrar: a ao vivo (últimos ~3 s, Prompt T, D43-24) e, no primeiro segundo, a média.
static double velocidade(const Estado *e)
{
    if (e->vel > 0)
        return e->vel;
    return e->segundos > 0 ? (double)e->recebido / e->segundos : 0;
}

// "8,4 MB/s" (sempre em MB/s).
static void formatar_velocidade(double bps, char *s, size_t tam)
{
    snprintf(s, tam, "%.1f MB/s", bps / (1024.0 * 1024.0));
    char *ponto = strchr(s, '.');
    if (ponto)
        *ponto = ',';
}

// "falta 35 s", "falta 6 min 20 s", "falta 1 h 05 min".
static void formatar_falta(double seg, char *s, size_t tam)
{
    long t = (long)ceil(seg);
    if (t < 0)
        t = 0;
    if (t < 60)
        snprintf(s, tam, "falta %ld s", t);
    else if (t < 3600)
        snprintf(s, tam, "falta %ld min %02ld s", t / 60, t % 60);
    else
        snprintf(s, tam, "falta %ld h %02ld min", t / 3600, (t % 3600) / 60);
}

// ------------------------------------------------------------------ início e fim

static TTF_Font *abrir_fonte(const void *dados, size_t tam, int px)
{
    return TTF_OpenFontRW(SDL_RWFromConstMem(dados, (int)tam), 1, px);
}

static bool iniciar_sdl(void)
{
    const void *fonte_dados;
    size_t fonte_tam;
#ifdef RHT_TESTE_PC
    static char *dados_pc;
    const char *arq = getenv("RHT_FONTE");
    FILE *fa = arq ? fopen(arq, "rb") : NULL;
    if (!fa) {
        registro("ERRO: defina RHT_FONTE com uma fonte .ttf");
        return false;
    }
    fseek(fa, 0, SEEK_END);
    long n = ftell(fa);
    fseek(fa, 0, SEEK_SET);
    dados_pc = malloc((size_t)n);
    if (!dados_pc || fread(dados_pc, 1, (size_t)n, fa) != (size_t)n) {
        fclose(fa);
        return false;
    }
    fclose(fa);
    fonte_dados = dados_pc;
    fonte_tam = (size_t)n;
#else
    Result rc = plInitialize(PlServiceType_User);
    if (R_FAILED(rc)) {
        registro_erro("plInitialize", rc);
        return false;
    }
    PlFontData fonte;
    rc = plGetSharedFontByType(&fonte, PlSharedFontType_Standard);
    if (R_FAILED(rc)) {
        registro_erro("plGetSharedFontByType", rc);
        return false;
    }
    fonte_dados = fonte.address;
    fonte_tam = fonte.size;
#endif

    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        registro("ERRO SDL_Init: %s", SDL_GetError());
        return false;
    }
#ifdef RHT_TESTE_PC
    g_quadro = SDL_CreateRGBSurfaceWithFormat(0, LARGURA, ALTURA, 32, SDL_PIXELFORMAT_ARGB8888);
    g_render = g_quadro ? SDL_CreateSoftwareRenderer(g_quadro) : NULL;
#else
    g_janela = SDL_CreateWindow("RH Transfer", 0, 0, LARGURA, ALTURA, 0);
    if (!g_janela) {
        registro("ERRO SDL_CreateWindow: %s", SDL_GetError());
        return false;
    }
    g_render = SDL_CreateRenderer(g_janela, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
#endif
    if (!g_render) {
        registro("ERRO SDL_CreateRenderer: %s", SDL_GetError());
        return false;
    }
    SDL_SetRenderDrawBlendMode(g_render, SDL_BLENDMODE_BLEND);
    if (TTF_Init() < 0) {
        registro("ERRO TTF_Init: %s", TTF_GetError());
        return false;
    }
    // A fonte fica na memória compartilhada do sistema; o SDL_ttf só lê dela.
    g_f20 = abrir_fonte(fonte_dados, fonte_tam, 20);
    g_f24 = abrir_fonte(fonte_dados, fonte_tam, 24);
    g_f28 = abrir_fonte(fonte_dados, fonte_tam, 28);
    g_f36 = abrir_fonte(fonte_dados, fonte_tam, 36);
    g_f40 = abrir_fonte(fonte_dados, fonte_tam, 40);
    g_f56 = abrir_fonte(fonte_dados, fonte_tam, 56);
    if (!g_f20 || !g_f24 || !g_f28 || !g_f36 || !g_f40 || !g_f56) {
        registro("ERRO TTF_OpenFontRW: %s", TTF_GetError());
        return false;
    }
    return true;
}

static void fechar_sdl(void)
{
    if (g_render)
        cache_limpar(true);
    TTF_Font **fs[] = { &g_f20, &g_f24, &g_f28, &g_f36, &g_f40, &g_f56 };
    for (size_t i = 0; i < sizeof fs / sizeof fs[0]; i++) {
        if (*fs[i])
            TTF_CloseFont(*fs[i]);
        *fs[i] = NULL;
    }
    if (TTF_WasInit()) TTF_Quit();
    if (g_render) SDL_DestroyRenderer(g_render);
    if (g_janela) SDL_DestroyWindow(g_janela);
    g_render = NULL;
    g_janela = NULL;
#ifdef RHT_TESTE_PC
    if (g_quadro) SDL_FreeSurface(g_quadro);
    g_quadro = NULL;
#endif
    SDL_Quit();
#ifndef RHT_TESTE_PC
    plExit();
#endif
}

bool tela_iniciar(void)
{
    if (iniciar_sdl()) {
        g_sdl = true;
        registro("tela: gráfica (SDL2 + fonte do sistema)");
        return true;
    }
    fechar_sdl();
#ifdef RHT_TESTE_PC
    return false;
#else
    registro("tela: usando o console de texto (reserva)");
    consoleInit(NULL);
    g_console = true;
    return true;
#endif
}

// ------------------------------------------------------------------ desenho gráfico

static void desenhar_qr(int x, int y, int lado)
{
    retangulo(x, y, lado, lado, 18, PAPEL);
    int n = qrcodegen_getSize(g_qr);
    int borda = 4;                                // zona quieta pedida pela norma do QR
    int m = lado / (n + 2 * borda);               // módulo inteiro (cantos nítidos)
    if (m < 1) m = 1;
    int ox = x + (lado - n * m) / 2, oy = y + (lado - n * m) / 2;
    cor_de(PRETO);
    for (int j = 0; j < n; j++) {
        int i = 0;
        while (i < n) {   // junta módulos pretos seguidos da linha num retângulo só
            if (!qrcodegen_getModule(g_qr, i, j)) {
                i++;
                continue;
            }
            int ini = i;
            while (i < n && qrcodegen_getModule(g_qr, i, j))
                i++;
            SDL_Rect r = { ox + ini * m, oy + j * m, (i - ini) * m, m };
            SDL_RenderFillRect(g_render, &r);
        }
    }
}

// Linha de resultado ("Concluído: ...", "Falhou: ...", "Recusado: ...") com a cor certa.
static SDL_Color cor_resultado(const char *l)
{
    if (strncmp(l, "Concluído:", strlen("Concluído:")) == 0)
        return VERDE;
    if (strncmp(l, "Falhou:", 7) == 0 || strncmp(l, "Recusado:", 9) == 0)
        return VERM;
    return BRANCO;
}

static void desenhar_sdl(const TelaInfo *t)
{
    const Estado *e = t->est;
    char buf[256], buf2[256], a[32], b[32];

    cor_de(FUNDO);
    SDL_RenderClear(g_render);

    // ---- cabeçalho
    escrever(g_f40, "RH Transfer", 48, 26, BRANCO);
    escrever(g_f20, "Envio de arquivos pela rede Wi-Fi", 48 + largura(g_f40, "RH Transfer") + 20, 44, CINZA);
    if (t->tem_ip) {
        snprintf(buf, sizeof buf, "Wi-Fi conectado  ·  %s", t->ip);
        int w = largura(g_f24, buf);
        retangulo(1232 - w - 26, 38, 14, 14, 7, VERDE);
        escrever_dir(g_f24, buf, 1232, 26, CINZA);
    } else {
        escrever_dir(g_f24, "Sem Wi-Fi", 1232, 26, VERM);
    }

    bool pronto = t->servidor_ok && t->tem_ip;
    char link[96] = "", link_qr[128] = "";
    if (pronto) {
        snprintf(link, sizeof link, "http://%s:%d", t->ip, t->porta);
        snprintf(link_qr, sizeof link_qr, "%s/?c=%s", link, t->codigo);
        qr_preparar(link_qr);
    }

    // ---- QR Code (o link do QR já leva o código: quem escaneia não digita nada)
    const int qx = 48, qy = 96, ql = 360;
    if (pronto && g_qr_ok) {
        desenhar_qr(qx, qy, ql);
    } else {
        retangulo(qx, qy, ql, ql, 18, CARTAO);
        retangulo(qx + 16, qy + 16, ql - 32, ql - 32, 12, ESCURO);
        escrever_meio(g_f28, "QR Code", qx + ql / 2, qy + ql / 2 - 40, CINZA);
        escrever_meio(g_f20, !t->servidor_ok ? "indisponível" : "aparece com o Wi-Fi", qx + ql / 2,
                      qy + ql / 2 + 4, CINZA);
    }

    // ---- como conectar: link, código e destino
    const int ix = 432, iy = 96, iw = 800, ih = 360, x0 = ix + 36;
    retangulo(ix, iy, iw, ih, 18, CARTAO);
    if (!t->servidor_ok) {
        escrever(g_f36, "O servidor não iniciou.", x0, iy + 40, VERM);
        escrever(g_f24, "Feche e abra o RH Transfer de novo.", x0, iy + 100, BRANCO);
        escrever(g_f24, "Se repetir, veja /switch/rh-transfer/log.txt", x0, iy + 140, CINZA);
    } else if (!t->tem_ip) {
        escrever(g_f36, "Conecte o console ao Wi-Fi", x0, iy + 40, BRANCO);
        escrever(g_f24, "Configurações do sistema > Internet.", x0, iy + 100, CINZA);
        escrever(g_f24, "O link e o QR Code aparecem aqui sozinhos.", x0, iy + 140, CINZA);
    } else {
        escrever(g_f28, "1. Aponte a câmera do celular para o QR Code", x0, iy + 26, BRANCO);
        escrever(g_f24, "ou abra no navegador do PC:", x0 + 30, iy + 68, CINZA);
        escrever(g_f36, link, x0 + 30, iy + 100, AZUL_CL);

        escrever(g_f28, "2. Código:", x0, iy + 184, BRANCO);
        int cx = x0 + largura(g_f28, "2. Código:") + 24;
        for (int i = 0; i < 4 && t->codigo[i]; i++) {
            int bx = cx + i * 74;
            retangulo(bx, iy + 160, 62, 80, 10, ESCURO);
            char d[2] = { t->codigo[i], '\0' };
            escrever_meio(g_f56, d, bx + 31, iy + 168, BRANCO);
        }
        escrever(g_f20, "(pelo QR Code já vai junto)", cx + 4 * 74 + 10, iy + 192, CINZA);

        escrever(g_f28, "3. Destino:", x0, iy + 270, BRANCO);
        int dx = x0 + largura(g_f28, "3. Destino:") + 16;
        if (e->rotulo[0]) {
            int w = escrever(g_f28, e->rotulo, dx, iy + 270, BRANCO);
            escrever(g_f24, e->pasta, dx + w + 14, iy + 274, CINZA);
        } else {
            escrever(g_f24, "escolha na página (Jogos, Homebrew, Temas, RH-Emu...)", dx, iy + 274, CINZA);
        }
        escrever(g_f20, "Só funciona na mesma rede Wi-Fi, com esta tela aberta.", x0, iy + 320, CINZA);
    }

    // ---- arquivo chegando
    const int tx = 48, ty = 476, tw = 1184, th = 180, lx = tx + 32, lw = 740;
    retangulo(tx, ty, tw, th, 18, CARTAO);
    if (e->recebendo) {
        snprintf(buf, sizeof buf, "RECEBENDO  ·  %s  %s", e->rotulo, e->pasta);
        encaixar(g_f20, buf, lw, buf2, sizeof buf2);
        escrever(g_f20, buf2, lx, ty + 20, AZUL_CL);
        encaixar(g_f28, e->nome, lw, buf, sizeof buf);
        escrever(g_f28, buf, lx, ty + 50, BRANCO);

        double frac = e->total ? (double)e->recebido / (double)e->total : 1.0;
        if (frac > 1) frac = 1;
        retangulo(lx, ty + 96, lw, 22, 11, TRILHO);
        int pw = (int)(lw * frac);
        if (pw > 0)
            retangulo(lx, ty + 96, pw < 22 ? 22 : pw, 22, 11, AZUL);

        formatar_tamanho(e->recebido, a, sizeof a);
        formatar_tamanho(e->total, b, sizeof b);
        snprintf(buf, sizeof buf, "%s de %s  (%d%%)", a, b, (int)(frac * 100));
        escrever(g_f24, buf, lx, ty + 132, BRANCO);
        if (e->segundos >= 1.0 && e->recebido > 0) {
            double vel = velocidade(e);
            char v[32], f[48];
            formatar_velocidade(vel, v, sizeof v);
            formatar_falta((double)(e->total - e->recebido) / vel, f, sizeof f);
            snprintf(buf, sizeof buf, "%s  ·  %s", v, f);
        } else {
            snprintf(buf, sizeof buf, "calculando a velocidade...");
        }
        escrever_dir(g_f24, buf, lx + lw, ty + 132, AZUL_CL);   // a velocidade em destaque (Prompt T)
    } else {
        escrever(g_f28, "Nenhum arquivo chegando agora.", lx, ty + 36, BRANCO);
        escrever(g_f24, "Escolha os arquivos na página e toque em Enviar.", lx, ty + 80, CINZA);
        snprintf(buf, sizeof buf, "Recebidos: %d    Falhas: %d", e->ok, e->falhas);
        escrever(g_f24, buf, lx, ty + 126, e->ok || e->falhas ? BRANCO : CINZA);
    }

    // ---- últimos resultados
    const int rx = tx + 812, rw = tw - 812 - 28;
    cor_de(BORDA);
    SDL_Rect sep = { tx + 790, ty + 20, 2, th - 40 };
    SDL_RenderFillRect(g_render, &sep);
    escrever(g_f20, "ÚLTIMOS", rx, ty + 20, CINZA);
    if (e->n_linhas == 0)
        escrever(g_f20, "Nada ainda.", rx, ty + 54, CINZA);
    for (int i = 0; i < e->n_linhas; i++) {
        // "Concluído: nome em /pasta/" vira ícone ✓ + "nome em /pasta/" (✗ para falha ou recusa)
        const char *l = e->linhas[i];
        SDL_Color c = cor_resultado(l);
        const char *resto = l;
        if (c.r != BRANCO.r || c.g != BRANCO.g) {
            const char *dp = strstr(l, ": ");
            if (dp)
                resto = dp + 2;
            icone(rx, ty + 56 + i * 30, 20, c.g == VERDE.g);
        }
        encaixar_meio(g_f20, resto, rw - 30, buf, sizeof buf);
        escrever(g_f20, buf, rx + 30, ty + 52 + i * 30, resto == l ? BRANCO : c);
    }

    // ---- rodapé: aviso de sair, aviso "Concluído" ou as teclas
    const int fy = 668, fh = 44;
    if (t->aviso_sair) {
        retangulo(48, fy, 1184, fh, 12, VERM_E);
        escrever(g_f24, "Envio em andamento: aperte + de novo para cancelar e sair (o incompleto é apagado)",
                 68, fy + 8, VERM);
    } else if (e->fim_n && t->agora - e->fim_em < TELA_AVISO_SEGUNDOS) {
        retangulo(48, fy, 1184, fh, 12, e->fim_ok ? VERDE_E : VERM_E);
        icone(60, fy + 7, 30, e->fim_ok);
        const char *tit = e->fim_ok ? "Concluído:" : "Falhou:";
        int w = escrever(g_f24, tit, 104, fy + 8, e->fim_ok ? VERDE : VERM);
        // O nome pode ser cortado; a pasta (ou o motivo) aparece inteira sempre que couber.
        int x = 104 + w + 12, disp = 1232 - 24 - x;
        int wd = largura(g_f24, e->fim_detalhe);
        if (wd > disp / 2) {
            snprintf(buf2, sizeof buf2, "%.120s  %.120s", e->fim_nome, e->fim_detalhe);
            encaixar_meio(g_f24, buf2, disp, buf, sizeof buf);
            escrever(g_f24, buf, x, fy + 8, BRANCO);
        } else {
            encaixar_meio(g_f24, e->fim_nome, disp - wd - 14, buf, sizeof buf);
            int wn = escrever(g_f24, buf, x, fy + 8, BRANCO);
            escrever(g_f24, e->fim_detalhe, x + wn + 14, fy + 8, e->fim_ok ? VERDE : CINZA);
        }
    } else {
        if (t->microsd) {
            const char *m = t->microsd;
            if (!m[0])
                snprintf(buf, sizeof buf, "microSD: conferindo FAT32 ou exFAT...");
            else if (strcmp(m, "FAT32") == 0)
                snprintf(buf, sizeof buf, "microSD em FAT32  ·  .nsp e .xci acima de 4 GB vão em partes");
            else
                snprintf(buf, sizeof buf, "microSD em %s", m);
            escrever(g_f20, buf, 52, fy + 12, CINZA);
        }
        retangulo(1232 - 150, fy + 6, 34, 34, 17, BORDA);
        escrever_meio(g_f28, "+", 1232 - 133, fy + 6, BRANCO);
        escrever(g_f24, "Sair", 1232 - 106, fy + 10, CINZA);
    }

    SDL_RenderPresent(g_render);
    cache_limpar(false);
}

// ------------------------------------------------------------------ reserva em texto

#ifndef RHT_TESTE_PC
// Copia o texto trocando letras acentuadas comuns do português (UTF-8) pela letra sem acento.
static void sem_acento(const char *ent, char *sai, size_t tam)
{
    static const char *de[]  = { "á","à","â","ã","é","ê","í","ó","ô","õ","ú","ç",
                                 "Á","À","Â","Ã","É","Ê","Í","Ó","Ô","Õ","Ú","Ç" };
    static const char  para[] = "aaaaeeiooouc" "AAAAEEIOOOUC";
    size_t j = 0;
    while (*ent && j + 1 < tam) {
        bool trocou = false;
        for (size_t k = 0; k < sizeof de / sizeof de[0]; k++) {
            size_t n = strlen(de[k]);
            if (strncmp(ent, de[k], n) == 0) {
                sai[j++] = para[k];
                ent += n;
                trocou = true;
                break;
            }
        }
        if (trocou)
            continue;
        unsigned char c = (unsigned char)*ent++;
        sai[j++] = c < 0x80 ? (char)c : '?';
        while ((*ent & 0xC0) == 0x80 && c >= 0x80) ent++;   // pula o resto do caractere
    }
    sai[j] = '\0';
}

static void linha_console(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void linha_console(const char *fmt, ...)
{
    char txt[256], limpo[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(txt, sizeof txt, fmt, ap);
    va_end(ap);
    sem_acento(txt, limpo, sizeof limpo);
    printf("  %s\n", limpo);
}

static void desenhar_console(const TelaInfo *t)
{
    const Estado *e = t->est;
    consoleClear();
    printf("\n");
    linha_console("RH Transfer (tela simples: a fonte do sistema nao carregou)");
    printf("\n");
    if (!t->servidor_ok)
        linha_console("Servidor não iniciou (veja o log)");
    else if (!t->tem_ip)
        linha_console("Sem Wi-Fi conectado");
    else
        linha_console("Endereço: http://%s:%d", t->ip, t->porta);
    linha_console("Código: %s", t->codigo);
    if (t->microsd && t->microsd[0])
        linha_console("microSD em %s", t->microsd);
    printf("\n");
    if (e->recebendo) {
        char a[32], b[32], v[32] = "", f[48] = "";
        formatar_tamanho(e->recebido, a, sizeof a);
        formatar_tamanho(e->total, b, sizeof b);
        if (e->segundos >= 1.0 && e->recebido > 0) {
            double vel = velocidade(e);
            formatar_velocidade(vel, v, sizeof v);
            formatar_falta((double)(e->total - e->recebido) / vel, f, sizeof f);
        }
        linha_console("Recebendo: %s para %s", e->nome, e->pasta);
        linha_console("%s de %s (%d%%)  %s  %s", a, b,
                      e->total ? (int)(e->recebido * 100 / e->total) : 100, v, f);
    } else {
        linha_console("Nenhum arquivo chegando agora.");
    }
    printf("\n");
    linha_console("Recebidos: %d   Falhas: %d", e->ok, e->falhas);
    for (int i = 0; i < e->n_linhas; i++)
        linha_console("%s", e->linhas[i]);
    printf("\n");
    linha_console("%s", t->aviso_sair ? "Envio em andamento: aperte + de novo para cancelar e sair"
                                      : "Aperte + para sair");
    consoleUpdate(NULL);
}
#endif

void tela_desenhar(const TelaInfo *t)
{
    if (g_sdl) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev))
            if (ev.type == SDL_QUIT)
                g_sair = true;
        desenhar_sdl(t);
        return;
    }
#ifndef RHT_TESTE_PC
    if (g_console)
        desenhar_console(t);
#endif
}

bool tela_pediu_sair(void)
{
    return g_sair;
}

void tela_fechar(void)
{
    if (g_sdl)
        fechar_sdl();
#ifndef RHT_TESTE_PC
    if (g_console)
        consoleExit(NULL);
#endif
    g_sdl = g_console = false;
}

#ifdef RHT_TESTE_PC
bool tela_salvar(const char *arquivo)
{
    return g_quadro && SDL_SaveBMP(g_quadro, arquivo) == 0;
}
#endif
