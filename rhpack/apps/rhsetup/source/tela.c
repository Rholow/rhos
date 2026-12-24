// RH Setup — tela gráfica.
//
// O mesmo visual do RH Launcher e do RH Transfer: SDL2 + SDL2_ttf com a fonte do próprio console
// (serviço pl), as mesmas cores, cartões com cantos arredondados e o rodapé com os botões em
// círculos. As funções de desenho (texto com cache, cartões, botões, texto com quebra de linha)
// são cópias das do RH Launcher (apps/rhlauncher/source/tela.c).
// Reserva: console de texto da libnx (sem acentos), para o assistente nunca ficar sem tela.
//
// Com -DRHS_TESTE_PC (testes/tela-pc.sh) o mesmo desenho sai numa imagem no PC.
#include <SDL.h>
#include <SDL_ttf.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef RHS_TESTE_PC
#include <switch.h>
#endif

#include "qrcodegen.h"
#include "registro.h"
#include "tela.h"

#define LARGURA 1280
#define ALTURA  720


// Cores do RH (as mesmas do RH Transfer).
static const SDL_Color FUNDO    = { 0x12, 0x16, 0x1C, 0xFF };
static const SDL_Color CARTAO   = { 0x1C, 0x22, 0x2B, 0xFF };
static const SDL_Color ESCURO   = { 0x0E, 0x11, 0x16, 0xFF };
static const SDL_Color TRILHO   = { 0x2A, 0x32, 0x3D, 0xFF };
static const SDL_Color BORDA    = { 0x3A, 0x44, 0x52, 0xFF };
static const SDL_Color BRANCO   = { 0xF2, 0xF2, 0xF2, 0xFF };
static const SDL_Color CINZA    = { 0x9A, 0xA4, 0xB2, 0xFF };
static const SDL_Color AZUL     = { 0x4B, 0x8D, 0xF8, 0xFF };
static const SDL_Color AZUL_CL  = { 0x8F, 0xB9, 0xFF, 0xFF };
static const SDL_Color VERDE    = { 0x5F, 0xD3, 0x8D, 0xFF };
static const SDL_Color VERDE_E  = { 0x17, 0x3D, 0x29, 0xFF };
static const SDL_Color VERM     = { 0xFF, 0x6B, 0x6B, 0xFF };
static const SDL_Color VERM_E   = { 0x4A, 0x1E, 0x22, 0xFF };
static const SDL_Color AMARELO  = { 0xF5, 0xC2, 0x4C, 0xFF };
static const SDL_Color AMAR_E   = { 0x45, 0x37, 0x14, 0xFF };
static const SDL_Color SOMBRA   = { 0x00, 0x00, 0x00, 0xB4 };

static SDL_Window   *g_janela;
static SDL_Renderer *g_render;
static TTF_Font *g_f20, *g_f24, *g_f28, *g_f36, *g_f40;
static bool g_sdl = false;
static bool g_console = false;
static bool g_sair = false;

#ifdef RHS_TESTE_PC
static SDL_Surface *g_quadro;
#endif

// ------------------------------------------------------------------ texto (com cache)

typedef struct {
    TTF_Font    *fonte;
    Uint32       cor;
    char         texto[160];
    SDL_Texture *tex;
    int          w, h;
    bool         usado;
} Cache;

#define CACHE_MAX 96
static Cache g_cache[CACHE_MAX];

static Uint32 cor_num(SDL_Color c)
{
    return (Uint32)c.r << 24 | (Uint32)c.g << 16 | (Uint32)c.b << 8 | c.a;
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
    SDL_Surface *s = TTF_RenderUTF8_Blended(f, txt, cor);
    if (!s)
        return 0;
    SDL_Texture *t = SDL_CreateTextureFromSurface(g_render, s);
    int w = s->w, h = s->h;
    SDL_FreeSurface(s);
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

static void escrever_dir(TTF_Font *f, const char *txt, int xdir, int y, SDL_Color cor)
{
    escrever(f, txt, xdir - largura(f, txt), y, cor);
}

static void escrever_meio(TTF_Font *f, const char *txt, int xc, int y, SDL_Color cor)
{
    escrever(f, txt, xc - largura(f, txt) / 2, y, cor);
}

// Corta no fim (com "...") até caber em `maxw` px, sem partir caractere UTF-8.
static void encaixar(TTF_Font *f, const char *txt, int maxw, char *sai, size_t tam)
{
    snprintf(sai, tam, "%s", txt ? txt : "");
    int w = largura(f, sai);
    if (w <= maxw)
        return;
    char base[600];
    snprintf(base, sizeof base, "%s", sai);
    size_t len = strlen(base);
    size_t n = len * (size_t)maxw / (size_t)w + 2;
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

// ------------------------------------------------------------------ formas

static void cor_de(SDL_Color c)
{
    SDL_SetRenderDrawColor(g_render, c.r, c.g, c.b, c.a);
}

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

// Contorno arredondado de grossura g (dois retângulos: o de fora com a cor, o de dentro com `dentro`).
static void moldura(int x, int y, int w, int h, int r, int g, SDL_Color cor, SDL_Color dentro)
{
    retangulo(x, y, w, h, r, cor);
    retangulo(x + g, y + g, w - 2 * g, h - 2 * g, r - g > 0 ? r - g : 0, dentro);
}
// Botão do controle num círculo + texto, como no rodapé do RH Transfer. Devolve a largura.
static int botao(int x, int y, const char *tecla, const char *texto, bool desenhar)
{
    int d = 34;
    int wl = largura(g_f24, tecla);
    int wc = wl + 16 > d ? wl + 16 : d;         // "ZL" ou "+" cabem no círculo (ou numa pílula)
    int wt = texto ? largura(g_f24, texto) : 0;
    if (desenhar) {
        retangulo(x, y, wc, d, d / 2, BORDA);
        escrever_meio(g_f24, tecla, x + wc / 2, y + 3, BRANCO);
        if (texto)
            escrever(g_f24, texto, x + wc + 8, y + 3, CINZA);
    }
    return wc + (texto ? 8 + wt : 0);
}

// ------------------------------------------------------------------ ícones

static TTF_Font *abrir_fonte(const void *dados, size_t tam, int px)
{
    return TTF_OpenFontRW(SDL_RWFromConstMem(dados, (int)tam), 1, px);
}

static bool iniciar_sdl(void)
{
    const void *fonte_dados;
    size_t fonte_tam;
#ifdef RHS_TESTE_PC
    static char *dados_pc;
    const char *arq = getenv("RHS_FONTE");
    FILE *fa = arq ? fopen(arq, "rb") : NULL;
    if (!fa) {
        registro("ERRO: defina RHS_FONTE com uma fonte .ttf");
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
#ifdef RHS_TESTE_PC
    g_quadro = SDL_CreateRGBSurfaceWithFormat(0, LARGURA, ALTURA, 32, SDL_PIXELFORMAT_ARGB8888);
    g_render = g_quadro ? SDL_CreateSoftwareRenderer(g_quadro) : NULL;
#else
    g_janela = SDL_CreateWindow("RH Setup", 0, 0, LARGURA, ALTURA, 0);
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
    g_f20 = abrir_fonte(fonte_dados, fonte_tam, 20);
    g_f24 = abrir_fonte(fonte_dados, fonte_tam, 24);
    g_f28 = abrir_fonte(fonte_dados, fonte_tam, 28);
    g_f36 = abrir_fonte(fonte_dados, fonte_tam, 36);
    g_f40 = abrir_fonte(fonte_dados, fonte_tam, 40);
    if (!g_f20 || !g_f24 || !g_f28 || !g_f36 || !g_f40) {
        registro("ERRO TTF_OpenFontRW: %s", TTF_GetError());
        return false;
    }
    return true;
}

static void fechar_sdl(void)
{
    if (g_render) {
        cache_limpar(true);
    }
    TTF_Font **fs[] = { &g_f20, &g_f24, &g_f28, &g_f36, &g_f40 };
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
#ifdef RHS_TESTE_PC
    if (g_quadro) SDL_FreeSurface(g_quadro);
    g_quadro = NULL;
#endif
    SDL_Quit();
#ifndef RHS_TESTE_PC
    plExit();
#endif
}

bool tela_iniciar(void)
{
    if (iniciar_sdl()) {
        g_sdl = true;
        return true;
    }
    fechar_sdl();
#ifdef RHS_TESTE_PC
    return false;
#else
    registro("tela: usando o console de texto (reserva)");
    consoleInit(NULL);
    g_console = true;
    return true;
#endif
}

bool tela_grafica(void)
{
    return g_sdl;
}

// ------------------------------------------------------------------ desenho gráfico

// Escreve com quebra de linha (respeita "\n"). Devolve a altura usada.
static int escrever_bloco(TTF_Font *f, const char *txt, int x, int y, int maxw, SDL_Color cor, int max_linhas)
{
    int alt = TTF_FontLineSkip(f), linhas = 0;
    const char *p = txt ? txt : "";
    char linha[600];
    while (*p && linhas < max_linhas) {
        size_t fim = strcspn(p, "\n");
        // Maior pedaço até `fim` que cabe, cortando num espaço.
        size_t n = fim, ultimo_espaco = 0;
        size_t k = 0;
        while (k < fim) {
            size_t prox = k + 1;
            while (prox < fim && ((unsigned char)p[prox] & 0xC0) == 0x80)
                prox++;
            snprintf(linha, sizeof linha, "%.*s", (int)prox, p);
            if (largura(f, linha) > maxw) {
                n = ultimo_espaco ? ultimo_espaco : k;
                break;
            }
            if (p[k] == ' ')
                ultimo_espaco = k;
            k = prox;
        }
        if (n == 0)
            n = fim ? 1 : 0;
        bool ultima = linhas == max_linhas - 1 && (p[n] != '\0');
        snprintf(linha, sizeof linha, "%.*s", (int)n, p);
        if (ultima) {
            char cort[640];
            snprintf(cort, sizeof cort, "%s ...", linha);
            encaixar(f, cort, maxw, linha, sizeof linha);
        }
        escrever(f, linha, x, y + linhas * alt, cor);
        linhas++;
        p += n;
        while (*p == ' ')
            p++;
        if (*p == '\n')
            p++;
    }
    return linhas * alt;
}

// Pílula com texto à direita (xdir). Devolve a largura.
static int pilula(int xdir, int y, const char *txt, SDL_Color fundo, SDL_Color cor)
{
    int w = largura(g_f20, txt) + 28;
    retangulo(xdir - w, y, w, 34, 17, fundo);
    escrever_meio(g_f20, txt, xdir - w / 2, y + 4, cor);
    return w;
}


// ------------------------------------------------------------------ assistente

static const char *const PASSOS[5] = { "Tema", "Perfil do Horizon OC", "App fixo", "Nuvem do RH-Emu", "Fim" };
#define N_PASSOS 5

static void desenhar_cabecalho(const Vista *v)
{
    escrever(g_f40, "RH Setup", 48, 26, BRANCO);
    escrever(g_f20, v->so_nuvem ? "Saves do RH-Emu no Google Drive" : "Primeira configuração do RH Pack",
             48 + largura(g_f40, "RH Setup") + 20, 44, CINZA);
    if (v->canto)
        escrever_dir(g_f24, v->canto, 1232, 36, CINZA);
}

// Os passos como as abas do RH Launcher: o atual em azul, os feitos em verde.
static void desenhar_passos(const Vista *v)
{
    int y = 92, x = 48;
    if (v->so_nuvem) {   // aberto pelos Ajustes: só esta tela
        int w = largura(g_f24, PASSOS[3]) + 44;
        retangulo(x, y, w, 44, 22, AZUL);
        escrever_meio(g_f24, PASSOS[3], x + w / 2, y + 8, BRANCO);
        return;
    }
    for (int p = 0; p < N_PASSOS; p++) {
        char txt[64];
        if (p < N_PASSOS - 1)
            snprintf(txt, sizeof txt, "%d  %s", p + 1, PASSOS[p]);
        else
            snprintf(txt, sizeof txt, "%s", PASSOS[p]);
        int w = largura(g_f24, txt) + 44;
        bool atual = v->passo == p + 1, feito = v->passo > p + 1;
        retangulo(x, y, w, 44, 22, atual ? AZUL : feito ? VERDE_E : CARTAO);
        escrever_meio(g_f24, txt, x + w / 2, y + 8, atual ? BRANCO : feito ? VERDE : CINZA);
        x += w + 10;
        if (p < N_PASSOS - 1) {
            retangulo(x, y + 20, 18, 4, 2, feito ? VERDE : BORDA);
            x += 28;
        }
    }
}

#define LISTA_X 48
#define LISTA_W 712
#define LISTA_Y 164
#define LINHA_H 92

static void desenhar_lista(const Vista *v)
{
    if (v->n == 0) {
        retangulo(LISTA_X, LISTA_Y, LISTA_W, 5 * LINHA_H - 10, 18, CARTAO);
        escrever_bloco(g_f24, v->vazio ? v->vazio : "", LISTA_X + 32, LISTA_Y + 30, LISTA_W - 64, CINZA, 12);
        return;
    }
    char buf[400];
    for (int k = 0; k < TELA_LINHAS && v->topo + k < v->n; k++) {
        int i = v->topo + k;
        const Item *it = &v->itens[i];
        int y = LISTA_Y + k * LINHA_H, h = LINHA_H - 10;
        bool s = i == v->sel;
        if (s)
            moldura(LISTA_X, y, LISTA_W, h, 16, 3, AZUL, CARTAO);
        else
            retangulo(LISTA_X, y, LISTA_W, h, 16, CARTAO);
        // pílulas à direita
        int xdir = LISTA_X + LISTA_W - 20;
        if (it->atual)
            xdir -= pilula(xdir, y + (h - 34) / 2, "Atual", VERDE_E, VERDE) + 10;
        if (it->etiqueta[0]) {
            SDL_Color f = it->cor == ET_AMARELA ? AMAR_E : it->cor == ET_VERDE ? VERDE_E : TRILHO;
            SDL_Color c = it->cor == ET_AMARELA ? AMARELO : it->cor == ET_VERDE ? VERDE : AZUL_CL;
            xdir -= pilula(xdir, y + (h - 34) / 2, it->etiqueta, f, c) + 10;
        }
        int maxw = xdir - (LISTA_X + 24) - 10;
        encaixar(g_f28, it->texto, maxw, buf, sizeof buf);
        if (it->sub[0]) {
            escrever(g_f28, buf, LISTA_X + 24, y + 8, s ? BRANCO : BRANCO);
            encaixar(g_f20, it->sub, maxw, buf, sizeof buf);
            escrever(g_f20, buf, LISTA_X + 24, y + 46, CINZA);
        } else {
            escrever(g_f28, buf, LISTA_X + 24, y + (h - TTF_FontHeight(g_f28)) / 2, BRANCO);
        }
    }
    // barra de rolagem
    if (v->n > TELA_LINHAS) {
        int bx = LISTA_X + LISTA_W + 8, by = LISTA_Y, bh = TELA_LINHAS * LINHA_H - 10;
        retangulo(bx, by, 6, bh, 3, TRILHO);
        int ph = bh * TELA_LINHAS / v->n;
        if (ph < 30) ph = 30;
        int py = by + (bh - ph) * v->topo / (v->n - TELA_LINHAS);
        retangulo(bx, py, 6, ph, 3, BORDA);
    }
}

// ------------------------------------------------------------------ tela da nuvem (QR Code)

static uint8_t g_qr[qrcodegen_BUFFER_LEN_MAX];
static uint8_t g_qr_temp[qrcodegen_BUFFER_LEN_MAX];
static char    g_qr_texto[128];
static bool    g_qr_ok;

static void qr_preparar(const char *link)
{
    if (strcmp(link, g_qr_texto) == 0)
        return;
    snprintf(g_qr_texto, sizeof g_qr_texto, "%s", link);
    g_qr_ok = qrcodegen_encodeText(link, g_qr_temp, g_qr, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN, 10,
                                   qrcodegen_Mask_AUTO, true);
    if (!g_qr_ok)
        registro("tela: o QR Code não coube");
}

static void desenhar_qr(int x, int y, int lado)
{
    retangulo(x, y, lado, lado, 12, BRANCO);
    if (!g_qr_ok)
        return;
    int n = qrcodegen_getSize(g_qr), borda = 4, m = (lado) / (n + 2 * borda);
    if (m < 1) m = 1;
    int ox = x + (lado - m * n) / 2, oy = y + (lado - m * n) / 2;
    cor_de(ESCURO);
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++) {
            if (!qrcodegen_getModule(g_qr, i, j))
                continue;
            int i0 = i;
            while (i < n && qrcodegen_getModule(g_qr, i, j))
                i++;
            SDL_Rect r = { ox + i0 * m, oy + j * m, (i - i0) * m, m };
            SDL_RenderFillRect(g_render, &r);
        }
}

static void desenhar_nuvem(const Vista *v)
{
    const int h = 5 * LINHA_H - 10;
    retangulo(LISTA_X, LISTA_Y, LISTA_W, h, 18, CARTAO);
    int ey = LISTA_Y + h - 62;
    if (v->qr) {
        qr_preparar(v->qr);
        const int lado = 320, qx = LISTA_X + 28, qy = LISTA_Y + 28;
        desenhar_qr(qx, qy, lado);
        int tx = qx + lado + 32, tw = LISTA_X + LISTA_W - 28 - tx;
        char buf[200];
        int y = qy + 4;
        escrever(g_f20, "No celular ou no PC, abra:", tx, y, CINZA);
        y += 32;
        TTF_Font *f = largura(g_f28, v->endereco) <= tw ? g_f28 : g_f20;
        encaixar(f, v->endereco, tw, buf, sizeof buf);
        escrever(f, buf, tx, y, BRANCO);
        y += TTF_FontLineSkip(f) + 30;
        escrever(g_f20, "Código:", tx, y, CINZA);
        y += 30;
        char cod[16];
        snprintf(cod, sizeof cod, "%c %c %c %c", v->codigo[0], v->codigo[1], v->codigo[2], v->codigo[3]);
        escrever(g_f40, cod, tx, y, AZUL_CL);
        y += TTF_FontLineSkip(g_f40) + 24;
        escrever_bloco(g_f20, "O QR Code já leva o código.", tx, y, tw, CINZA, 3);
    } else {
        escrever_bloco(g_f24, v->vazio ? v->vazio : "", LISTA_X + 32, LISTA_Y + 30, LISTA_W - 64, CINZA, 9);
    }
    if (v->estado && v->estado[0]) {
        int w = largura(g_f20, v->estado) + 36;
        retangulo(LISTA_X + 28, ey, w, 40, 20, v->estado_ok ? VERDE_E : TRILHO);
        escrever(g_f20, v->estado, LISTA_X + 46, ey + 7, v->estado_ok ? VERDE : AZUL_CL);
    }
}

static void desenhar_explicacao(const Vista *v)
{
    const int x = 792, y = LISTA_Y, w = 440, h = 5 * LINHA_H - 10;
    retangulo(x, y, w, h, 18, CARTAO);
    int ty = y + 22;
    if (v->titulo) {
        escrever(g_f36, v->titulo, x + 26, ty, BRANCO);
        ty += TTF_FontLineSkip(g_f36) + 12;
    }
    int linhas = (y + h - 16 - ty) / TTF_FontLineSkip(g_f20);
    escrever_bloco(g_f20, v->texto, x + 26, ty, w - 52, CINZA, linhas);
}

static void desenhar_rodape(const Vista *v)
{
    const int fy = 668;
    // Botões à direita: A <ação> · X Pular · B Voltar · + Sair
    int w = 0;
    if (v->botao_a) w += botao(0, 0, "A", v->botao_a, false) + 24;
    if (v->pular)   w += botao(0, 0, "X", "Pular", false) + 24;
    if (v->voltar)  w += botao(0, 0, "B", "Voltar", false) + 24;
    w += botao(0, 0, "+", "Sair", false);
    int x = 1232 - w;
    if (v->botao_a) x += botao(x, fy + 6, "A", v->botao_a, true) + 24;
    if (v->pular)   x += botao(x, fy + 6, "X", "Pular", true) + 24;
    if (v->voltar)  x += botao(x, fy + 6, "B", "Voltar", true) + 24;
    botao(x, fy + 6, "+", "Sair", true);

    int disp = 1232 - w - 24 - 48;
    char buf[300];
    if (v->aviso && v->aviso[0]) {
        encaixar(g_f20, v->aviso, disp - 32, buf, sizeof buf);
        int wa = largura(g_f20, buf) + 32;
        retangulo(48, fy + 4, wa, 38, 12, v->aviso_erro ? VERM_E : VERDE_E);
        escrever(g_f20, buf, 64, fy + 11, v->aviso_erro ? VERM : VERDE);
    } else if (v->n > TELA_LINHAS && v->sel >= 0 && v->sel < v->n) {
        snprintf(buf, sizeof buf, "%d de %d", v->sel + 1, v->n);
        escrever(g_f20, buf, 52, fy + 12, CINZA);
    }
}

static void desenhar_dialogo(const Vista *v)
{
    retangulo(0, 0, LARGURA, ALTURA, 0, SOMBRA);
    const int w = 820, h = 380, x = (LARGURA - w) / 2, y = (ALTURA - h) / 2;
    retangulo(x, y, w, h, 22, AZUL);           // faixa azul em cima, com os cantos do cartão
    retangulo(x, y + 6, w, h - 6, 22, CARTAO);
    char buf[400];
    encaixar(g_f36, v->dlg_titulo ? v->dlg_titulo : "", w - 80, buf, sizeof buf);
    escrever(g_f36, buf, x + 40, y + 36, BRANCO);
    escrever_bloco(g_f24, v->dlg_texto, x + 40, y + 100, w - 80, BRANCO, 5);
    const char *op[2] = { v->dlg_sim, v->dlg_nao };
    int bw = 330, bh = 60, by = y + h - bh - 36;
    for (int k = 0; k < 2; k++) {
        int bx = x + 40 + k * (bw + 80);
        bool s = v->dlg_sel == k;
        if (s)
            moldura(bx, by, bw, bh, 16, 3, AZUL, AZUL);
        else
            moldura(bx, by, bw, bh, 16, 2, BORDA, ESCURO);
        escrever_meio(g_f28, op[k] ? op[k] : "", bx + bw / 2, by + 12, s ? BRANCO : CINZA);
    }
}

static void desenhar_sdl(const Vista *v)
{
    cor_de(FUNDO);
    SDL_RenderClear(g_render);
    desenhar_cabecalho(v);
    desenhar_passos(v);
    if (v->passo == 4)
        desenhar_nuvem(v);
    else
        desenhar_lista(v);
    desenhar_explicacao(v);
    desenhar_rodape(v);
    if (v->dialogo)
        desenhar_dialogo(v);
    SDL_RenderPresent(g_render);
    cache_limpar(false);
}

// ------------------------------------------------------------------ reserva em texto

#ifndef RHS_TESTE_PC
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
        while ((*ent & 0xC0) == 0x80 && c >= 0x80) ent++;
    }
    sai[j] = '\0';
}

static void linha_console(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void linha_console(const char *fmt, ...)
{
    char txt[600], limpo[600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(txt, sizeof txt, fmt, ap);
    va_end(ap);
    sem_acento(txt, limpo, sizeof limpo);
    for (size_t k = 0; k == 0 || k < strlen(limpo); k += 78)
        printf("%.78s\n", limpo + k);
}

static void desenhar_console(const Vista *v)
{
    consoleClear();
    linha_console(" RH Setup (tela simples: a fonte do sistema não carregou)  %s", v->canto ? v->canto : "");
    if (v->so_nuvem)
        linha_console(" %s", PASSOS[3]);
    else
        linha_console(" Passo %d de 4: %s", v->passo > 4 ? 4 : v->passo, PASSOS[v->passo - 1]);
    printf("\n");
    if (v->passo == 4) {
        if (v->qr)
            linha_console(" No celular ou no PC, abra %s e digite o codigo %s", v->endereco, v->codigo);
        if (v->estado)
            linha_console(" %s", v->estado);
        printf("\n");
    }
    if (v->dialogo) {
        linha_console(" %s", v->dlg_titulo);
        linha_console(" %s", v->dlg_texto);
        printf("\n");
        linha_console(" %s %s     %s %s", v->dlg_sel == 0 ? ">" : " ", v->dlg_sim, v->dlg_sel == 1 ? ">" : " ",
                      v->dlg_nao);
        linha_console(" (esquerda/direita escolhe, A confirma, B volta)");
        consoleUpdate(NULL);
        return;
    }
    char txt[1600];
    snprintf(txt, sizeof txt, "%s", v->texto ? v->texto : "");
    for (char *l = strtok(txt, "\n"); l; l = strtok(NULL, "\n"))
        linha_console(" %s", l);
    printf("\n");
    if (v->n == 0 && !v->qr)
        linha_console(" %s", v->vazio ? v->vazio : "(vazio)");
    for (int p = v->topo; p < v->n && p < v->topo + 12; p++) {
        const Item *it = &v->itens[p];
        linha_console("%s %-40.40s %s %s%s", p == v->sel ? ">" : " ", it->texto, it->sub, it->etiqueta,
                      it->atual ? " (atual)" : "");
    }
    printf("\n");
    if (v->aviso && v->aviso[0])
        linha_console(" %s", v->aviso);
    linha_console(" %s%s%s%s+ sair", v->botao_a ? "A " : "", v->botao_a ? v->botao_a : "", v->botao_a ? "   " : "",
                  v->pular ? (v->voltar ? "X pular   B voltar   " : "X pular   ") : (v->voltar ? "B voltar   " : ""));
    consoleUpdate(NULL);
}
#endif

void tela_desenhar(const Vista *v)
{
    if (g_sdl) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev))
            if (ev.type == SDL_QUIT)
                g_sair = true;
        desenhar_sdl(v);
        return;
    }
#ifndef RHS_TESTE_PC
    if (g_console)
        desenhar_console(v);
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
#ifndef RHS_TESTE_PC
    if (g_console)
        consoleExit(NULL);
#endif
    g_sdl = g_console = false;
}

#ifdef RHS_TESTE_PC
bool tela_salvar(const char *arquivo)
{
    return g_quadro && SDL_SaveBMP(g_quadro, arquivo) == 0;
}
#endif
