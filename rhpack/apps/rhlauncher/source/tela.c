// RH Launcher — tela gráfica.
//
// Mesmo visual do RH Transfer: SDL2 + SDL2_ttf com a fonte do próprio console (serviço pl), as
// mesmas cores, cartões com cantos arredondados e o rodapé com os botões em círculos.
// Ícones dos apps: o JPEG da seção de assets do .nro, lido com SDL2_image só quando o app aparece
// na tela (no máximo 3 por quadro), com até 48 ícones na memória (o modo Álbum tem pouca memória).
// Sem ícone: o ícone padrão do RH (quadrado azul com "RH"), desenhado aqui.
// Reserva: console de texto da libnx (sem acentos e sem ícones), para o menu nunca ficar sem tela.
//
// Com -DRHL_TESTE_PC (testes/tela-pc.sh) o mesmo desenho sai numa imagem no PC.
#include <SDL.h>
#include <SDL_image.h>
#include <SDL_ttf.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef RHL_TESTE_PC
#include <switch.h>
#endif

#include "config.h"
#include "registro.h"
#include "tela.h"
#include "updater.h"
#include "util.h"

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

#ifdef RHL_TESTE_PC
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

// Estrela de 5 pontas cheia, centro (cx, cy), raio externo r.
static void estrela(int cx, int cy, int r, SDL_Color c)
{
    SDL_Vertex v[11];
    int idx[30];
    v[0].position.x = (float)cx;
    v[0].position.y = (float)cy;
    for (int i = 0; i < 10; i++) {
        double ang = -M_PI / 2 + i * M_PI / 5;
        double rr = (i % 2) ? r * 0.45 : r;
        v[i + 1].position.x = (float)(cx + rr * cos(ang));
        v[i + 1].position.y = (float)(cy + rr * sin(ang));
    }
    for (int i = 0; i < 11; i++) {
        v[i].color = c;
        v[i].tex_coord.x = v[i].tex_coord.y = 0;
    }
    for (int i = 0; i < 10; i++) {
        idx[i * 3] = 0;
        idx[i * 3 + 1] = i + 1;
        idx[i * 3 + 2] = (i + 1) % 10 + 1;
    }
    SDL_RenderGeometry(g_render, NULL, v, 11, idx, 30);
}

// Alfinete (tachinha): cabeça redonda, corpo, aba e ponta. Caixa de ~24×30 em (x, y).
static void alfinete(int x, int y, SDL_Color c)
{
    retangulo(x + 6, y, 12, 12, 6, c);         // cabeça
    retangulo(x + 8, y + 8, 8, 9, 0, c);       // corpo
    retangulo(x + 2, y + 16, 20, 4, 2, c);     // aba
    retangulo(x + 11, y + 20, 2, 10, 0, c);    // ponta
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

#define ICONES_MAX 48
static SDL_Texture *g_icone[RHL_MAX_APPS + RHL_N_FIXOS];
static unsigned char g_icone_estado[RHL_MAX_APPS + RHL_N_FIXOS];   // 0 = não tentado, 1 = ok, 2 = sem ícone
static unsigned g_icone_uso[RHL_MAX_APPS + RHL_N_FIXOS];
static int g_icones_carregados = 0;
static unsigned g_quadro_n = 0;

static void icone_liberar_antigo(void)
{
    int pior = -1;
    for (int i = 0; i < RHL_MAX_APPS + RHL_N_FIXOS; i++)
        if (g_icone[i] && (pior < 0 || g_icone_uso[i] < g_icone_uso[pior]))
            pior = i;
    if (pior >= 0) {
        SDL_DestroyTexture(g_icone[pior]);
        g_icone[pior] = NULL;
        g_icone_estado[pior] = 0;
        g_icones_carregados--;
    }
}

static SDL_Texture *icone_de(const Biblioteca *b, int i, int *carregar)
{
    if (g_icone[i]) {
        g_icone_uso[i] = g_quadro_n;
        return g_icone[i];
    }
    if (g_icone_estado[i] || *carregar <= 0)
        return NULL;
    (*carregar)--;
    g_icone_estado[i] = 2;
    size_t tam = 0;
    void *buf = app_ler_icone(&b->apps[i], &tam);
    if (!buf)
        return NULL;
    SDL_Surface *s = IMG_Load_RW(SDL_RWFromConstMem(buf, (int)tam), 1);
    free(buf);
    if (!s)
        return NULL;
    if (g_icones_carregados >= ICONES_MAX)
        icone_liberar_antigo();
    g_icone[i] = SDL_CreateTextureFromSurface(g_render, s);
    SDL_FreeSurface(s);
    if (!g_icone[i])
        return NULL;
    SDL_SetTextureScaleMode(g_icone[i], SDL_ScaleModeLinear);
    g_icone_estado[i] = 1;
    g_icone_uso[i] = g_quadro_n;
    g_icones_carregados++;
    return g_icone[i];
}

// Ícone padrão do RH: quadrado azul arredondado com "RH".
static void icone_padrao(int x, int y, int lado, bool apagado)
{
    retangulo(x, y, lado, lado, lado / 6, apagado ? TRILHO : AZUL);
    TTF_Font *f = lado >= 60 ? g_f28 : g_f20;
    escrever_meio(f, "RH", x + lado / 2, y + lado / 2 - TTF_FontHeight(f) / 2, apagado ? CINZA : BRANCO);
}

static void desenhar_icone(const Biblioteca *b, int i, int x, int y, int lado, int *carregar)
{
    const App *a = &b->apps[i];
    SDL_Texture *t = a->existe ? icone_de(b, i, carregar) : NULL;
    if (t) {
        SDL_Rect r = { x, y, lado, lado };
        SDL_RenderCopy(g_render, t, NULL, &r);
    } else {
        icone_padrao(x, y, lado, !a->existe);
    }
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
#ifdef RHL_TESTE_PC
    static char *dados_pc;
    const char *arq = getenv("RHL_FONTE");
    FILE *fa = arq ? fopen(arq, "rb") : NULL;
    if (!fa) {
        registro("ERRO: defina RHL_FONTE com uma fonte .ttf");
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
#ifdef RHL_TESTE_PC
    g_quadro = SDL_CreateRGBSurfaceWithFormat(0, LARGURA, ALTURA, 32, SDL_PIXELFORMAT_ARGB8888);
    g_render = g_quadro ? SDL_CreateSoftwareRenderer(g_quadro) : NULL;
#else
    g_janela = SDL_CreateWindow("RH Launcher", 0, 0, LARGURA, ALTURA, 0);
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
    if ((IMG_Init(IMG_INIT_JPG) & IMG_INIT_JPG) == 0)
        registro("aviso: SDL2_image sem JPEG (%s); ícones padrão", IMG_GetError());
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
        for (int i = 0; i < RHL_MAX_APPS + RHL_N_FIXOS; i++)
            if (g_icone[i]) {
                SDL_DestroyTexture(g_icone[i]);
                g_icone[i] = NULL;
            }
        memset(g_icone_estado, 0, sizeof g_icone_estado);
        g_icones_carregados = 0;
    }
    TTF_Font **fs[] = { &g_f20, &g_f24, &g_f28, &g_f36, &g_f40 };
    for (size_t i = 0; i < sizeof fs / sizeof fs[0]; i++) {
        if (*fs[i])
            TTF_CloseFont(*fs[i]);
        *fs[i] = NULL;
    }
    if (TTF_WasInit()) TTF_Quit();
    IMG_Quit();
    if (g_render) SDL_DestroyRenderer(g_render);
    if (g_janela) SDL_DestroyWindow(g_janela);
    g_render = NULL;
    g_janela = NULL;
#ifdef RHL_TESTE_PC
    if (g_quadro) SDL_FreeSurface(g_quadro);
    g_quadro = NULL;
#endif
    SDL_Quit();
#ifndef RHL_TESTE_PC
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
#ifdef RHL_TESTE_PC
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

static void desenhar_bateria(int xdir, int y, int pct, bool carregando);

static const char *NOME_ABA[ABA_N] = { "Todos", "Favoritos", "Recentes", "RH Updater", "Ajustes" };

static void desenhar_cabecalho(const TelaInfo *t)
{
    escrever(g_f40, "RH Launcher", 48, 26, BRANCO);
    escrever(g_f20, t->aba == ABA_UPDATER ? "Atualizações do RH Pack" : t->aba == ABA_AJUSTES ? "Ajustes do RH Pack" : "Apps do microSD",
             48 + largura(g_f40, "RH Launcher") + 20, 44, CINZA);
    if (t->aba == ABA_UPDATER && t->upd) {
        desenhar_bateria(1232, 34, t->upd->bateria, t->upd->carregando);
    } else if (t->modo_applet) {
        // Aviso pequeno do modo Álbum (memória limitada).
        const char *txt = "Modo Álbum: memória limitada";
        int w = largura(g_f20, txt) + 54;
        int x = 1232 - w;
        retangulo(x, 32, w, 36, 18, AMAR_E);
        retangulo(x + 14, 42, 16, 16, 8, AMARELO);
        escrever_meio(g_f20, "!", x + 22, 38, AMAR_E);
        escrever(g_f20, txt, x + 40, 38, AMARELO);
    } else {
        int n = 0;
        for (int i = 0; i < t->b->n_apps; i++)
            n += t->b->apps[i].existe;
        char buf[48];
        snprintf(buf, sizeof buf, n == 1 ? "%d app" : "%d apps", n);
        escrever_dir(g_f24, buf, 1232, 36, CINZA);
    }
}

static void desenhar_abas(const TelaInfo *t)
{
    int y = 92, x = 48;
    x += botao(x, y + 5, "L", NULL, true) + 14;
    for (int a = 0; a < ABA_N; a++) {
        int w = largura(g_f24, NOME_ABA[a]) + 44;
        bool ativa = (int)t->aba == a;
        retangulo(x, y, w, 44, 22, ativa ? AZUL : CARTAO);
        escrever_meio(g_f24, NOME_ABA[a], x + w / 2, y + 8, ativa ? BRANCO : CINZA);
        x += w + 10;
    }
    botao(x + 4, y + 5, "R", NULL, true);
}

static void desenhar_lista(const TelaInfo *t)
{
    const Biblioteca *b = t->b;
    const int lx = 48, ly = 152, lw = 1184, lh = 504;
    const int alt = 80, x0 = lx + 16;
    retangulo(lx, ly, lw, lh, 18, CARTAO);
    char buf[600], buf2[600];

    if (t->n == 0) {
        const char *l1, *l2;
        if (t->aba == ABA_RECENTES) {
            l1 = "Nenhum app aberto ainda.";
            l2 = "Os últimos 10 apps abertos aparecem aqui.";
        } else {
            l1 = "Nenhum app em /switch/.";
            l2 = "Envie arquivos .nro pelo RH Transfer.";
        }
        escrever_meio(g_f28, l1, lx + lw / 2, ly + lh / 2 - 40, BRANCO);
        escrever_meio(g_f24, l2, lx + lw / 2, ly + lh / 2 + 4, CINZA);
        return;
    }

    int carregar = 3;   // ícones novos por quadro (o resto aparece nos próximos quadros)
    for (int r = 0; r < TELA_LINHAS && t->topo + r < t->n; r++) {
        int pos = t->topo + r;
        int i = t->ind[pos];
        const App *a = &b->apps[i];
        int y = ly + 12 + r * alt;
        bool sel = pos == t->sel;
        if (sel)
            moldura(x0 - 4, y - 2, lw - 32 - 12, alt - 4, 14, 3, AZUL, TRILHO);

        desenhar_icone(b, i, x0 + 10, y + 6, 64, &carregar);

        // Marca à direita: alfinete (fixo) ou estrela (favorito); etiqueta "Pesado".
        int xd = lx + lw - 60;
        int wmarca = 0;
        if (a->fixo >= 0) {
            alfinete(xd - 4, y + 22, AZUL_CL);
            escrever_dir(g_f20, "Fixo", xd - 14, y + 26, AZUL_CL);
            wmarca = 80;
        } else if (a->favorito) {
            estrela(xd + 8, y + 37, 15, AMARELO);
            escrever_dir(g_f20, "Favorito", xd - 14, y + 26, AMARELO);
            wmarca = 120;
        }
        if (a->pesado) {
            const char *p = "Pesado";
            int wp = largura(g_f20, p) + 24;
            int xp = xd - wmarca - wp - (wmarca ? 10 : 0);
            retangulo(xp, y + 22, wp, 32, 16, t->modo_applet ? AMAR_E : ESCURO);
            escrever_meio(g_f20, p, xp + wp / 2, y + 25, t->modo_applet ? AMARELO : CINZA);
            wmarca += wp + 10;
        }

        int tx = x0 + 96, tw = xd - wmarca - 24 - tx;
        encaixar(g_f28, a->nome, tw, buf, sizeof buf);
        escrever(g_f28, buf, tx, y + 8, a->existe ? BRANCO : CINZA);
        if (!a->existe) {
            snprintf(buf2, sizeof buf2, "Não encontrado: envie %s para /switch/", a->arquivo);
        } else if (a->versao[0] && a->autor[0]) {
            snprintf(buf2, sizeof buf2, "v%s  ·  %s", a->versao, a->autor);
        } else if (a->versao[0] || a->autor[0]) {
            snprintf(buf2, sizeof buf2, "%s%s", a->versao[0] ? "v" : "", a->versao[0] ? a->versao : a->autor);
        } else {
            snprintf(buf2, sizeof buf2, "%s", a->rel);
        }
        encaixar(g_f20, buf2, tw, buf, sizeof buf);
        escrever(g_f20, buf, tx, y + 44, a->existe ? CINZA : VERM);
    }

    // Barra de rolagem quando não cabe tudo.
    if (t->n > TELA_LINHAS) {
        int bx = lx + lw - 14, by = ly + 16, bh = lh - 32;
        retangulo(bx, by, 6, bh, 3, TRILHO);
        int ph = bh * TELA_LINHAS / t->n;
        if (ph < 30) ph = 30;
        int py = by + (bh - ph) * t->topo / (t->n - TELA_LINHAS);
        retangulo(bx, py, 6, ph, 3, BORDA);
    }
}

static void desenhar_rodape(const TelaInfo *t)
{
    const int fy = 668;
    // Botões à direita: A Abrir · Y Favorito · L/R Aba · + Sair
    int w = botao(0, 0, "A", "Abrir", false) + 24 + botao(0, 0, "Y", "Favorito", false) + 24 +
            botao(0, 0, "L", NULL, false) + 6 + botao(0, 0, "R", "Aba", false) + 24 +
            botao(0, 0, "+", "Sair", false);
    int x = 1232 - w;
    x += botao(x, fy + 6, "A", "Abrir", true) + 24;
    x += botao(x, fy + 6, "Y", "Favorito", true) + 24;
    x += botao(x, fy + 6, "L", NULL, true) + 6;
    x += botao(x, fy + 6, "R", "Aba", true) + 24;
    botao(x, fy + 6, "+", "Sair", true);

    int disp = 1232 - w - 24 - 48;
    char buf[300];
    if (t->aviso && t->aviso[0]) {
        encaixar(g_f20, t->aviso, disp - 32, buf, sizeof buf);
        int wa = largura(g_f20, buf) + 32;
        retangulo(48, fy + 4, wa, 38, 12, t->aviso_erro ? VERM_E : VERDE_E);
        escrever(g_f20, buf, 64, fy + 11, t->aviso_erro ? VERM : VERDE);
    } else if (t->n && t->sel < t->n) {
        const App *a = &t->b->apps[t->ind[t->sel]];
        encaixar(g_f20, a->existe ? a->rel : "", disp, buf, sizeof buf);
        escrever(g_f20, buf, 52, fy + 12, CINZA);
    }
}

static void desenhar_dialogo(const TelaInfo *t)
{
    retangulo(0, 0, LARGURA, ALTURA, 0, SOMBRA);
    const int w = 1000, h = 420, x = (LARGURA - w) / 2, y = (ALTURA - h) / 2;
    retangulo(x, y, w, h, 22, AMARELO);        // faixa amarela em cima, com os cantos do cartão
    retangulo(x, y + 6, w, h - 6, 22, CARTAO);
    const App *a = &t->b->apps[t->dialogo_app];
    char buf[600];

    // Triângulo de aviso + título
    retangulo(x + 40, y + 40, 44, 44, 22, AMARELO);
    escrever_meio(g_f28, "!", x + 62, y + 44, AMAR_E);
    encaixar(g_f36, a->nome, w - 140, buf, sizeof buf);
    escrever(g_f36, buf, x + 100, y + 38, BRANCO);

    escrever(g_f28, "Este app precisa de memória cheia.", x + 40, y + 112, BRANCO);
    escrever(g_f28, "Pelo Álbum ele pode travar ou fechar sem aviso.", x + 40, y + 152, BRANCO);
    // D3-29: uma linha de ajuda, quebrada em três para caber.
    escrever(g_f20, "Segure R ao abrir qualquer jogo para abrir o RH Launcher com a memória cheia;", x + 40, y + 200, CINZA);
    escrever(g_f20, "abrir o Álbum abre o RH Launcher em modo applet; segurando R no Álbum,", x + 40, y + 228, CINZA);
    escrever(g_f20, "abre o Álbum de verdade. O app fixo do RH Setup também abre com a memória cheia.", x + 40, y + 256, CINZA);

    const char *op[2] = { "Abrir mesmo assim", "Voltar" };
    int bw = 330, bh = 60, by = y + h - bh - 36;
    for (int k = 0; k < 2; k++) {
        int bx = x + 40 + k * (bw + 80);
        bool s = t->dialogo_sel == k;
        if (s)
            moldura(bx, by, bw, bh, 16, 3, AZUL, AZUL);
        else
            moldura(bx, by, bw, bh, 16, 2, BORDA, ESCURO);
        escrever_meio(g_f28, op[k], bx + bw / 2, by + 12, s ? BRANCO : CINZA);
    }
}

// ------------------------------------------------------------------ aba RH Updater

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

static void upd_estado(LinEstado e, const char **txt, SDL_Color *fundo, SDL_Color *cor, SDL_Color *nota)
{
    *nota = CINZA;
    switch (e) {
    case LIN_NOVA:       *txt = "Atualizar"; *fundo = AZUL; *cor = BRANCO; *nota = AZUL_CL; break;
    case LIN_EM_DIA:     *txt = "Em dia"; *fundo = VERDE_E; *cor = VERDE; break;
    case LIN_INSTALADO:  *txt = "Atualizado"; *fundo = VERDE_E; *cor = VERDE; *nota = VERDE; break;
    case LIN_AVISO_FW:   *txt = "Confira"; *fundo = AMAR_E; *cor = AMARELO; *nota = AMARELO; break;
    case LIN_TRAVADO:    *txt = "Travado"; *fundo = ESCURO; *cor = CINZA; break;
    case LIN_PELO_ZIP:   *txt = "Pelo zip"; *fundo = ESCURO; *cor = AZUL_CL; break;
    case LIN_RECUSADO:   *txt = "Recusado"; *fundo = VERM_E; *cor = VERM; *nota = VERM; break;
    case LIN_ERRO:       *txt = "Erro"; *fundo = VERM_E; *cor = VERM; *nota = VERM; break;
    case LIN_MAIS_NOVA:  *txt = "Mais nova"; *fundo = ESCURO; *cor = CINZA; break;
    case LIN_PROCURANDO: *txt = "Procurando"; *fundo = ESCURO; *cor = CINZA; break;
    default:             *txt = "Procurar"; *fundo = ESCURO; *cor = CINZA; break;
    }
}

static void upd_fw_estado(FwEstado e, const char **txt, SDL_Color *fundo, SDL_Color *cor)
{
    switch (e) {
    case FWE_COPIAR:   *txt = "Atualizar firmware"; *fundo = AZUL; *cor = BRANCO; break;
    case FWE_INSTALAR: *txt = "Instalar"; *fundo = VERDE; *cor = ESCURO; break;
    case FWE_PREPARAR: *txt = "Preparar"; *fundo = AZUL; *cor = BRANCO; break;
    case FWE_IGUAL:    *txt = "Preparar"; *fundo = ESCURO; *cor = AZUL_CL; break;
    case FWE_ESPERAR:  *txt = "Esperar"; *fundo = AMAR_E; *cor = AMARELO; break;
    case FWE_ERRO:     *txt = "Erro"; *fundo = VERM_E; *cor = VERM; break;
    case FWE_NADA:     *txt = "Procurar"; *fundo = ESCURO; *cor = CINZA; break;
    default:           *txt = "—"; *fundo = ESCURO; *cor = CINZA; break;
    }
}

// Ícone pequeno de cada linha especial: seta (tudo) e chip (firmware).
static void upd_icone(int x, int y, int tipo, SDL_Color c)
{
    retangulo(x, y, 64, 64, 12, tipo == 0 ? AZUL : TRILHO);
    if (tipo == 0) {   // seta para baixo
        retangulo(x + 28, y + 14, 8, 24, 0, BRANCO);
        SDL_Vertex v[3] = {
            { { (float)x + 18, (float)y + 36 }, BRANCO, { 0, 0 } },
            { { (float)x + 46, (float)y + 36 }, BRANCO, { 0, 0 } },
            { { (float)x + 32, (float)y + 50 }, BRANCO, { 0, 0 } },
        };
        SDL_RenderGeometry(g_render, NULL, v, 3, NULL, 0);
    } else {           // chip
        retangulo(x + 18, y + 18, 28, 28, 4, c);
        retangulo(x + 23, y + 23, 18, 18, 2, TRILHO);
        for (int k = 0; k < 3; k++) {
            retangulo(x + 22 + k * 8, y + 11, 3, 7, 0, c);
            retangulo(x + 22 + k * 8, y + 46, 3, 7, 0, c);
            retangulo(x + 11, y + 22 + k * 8, 7, 3, 0, c);
            retangulo(x + 46, y + 22 + k * 8, 7, 3, 0, c);
        }
    }
}

static void desenhar_updater(const UpdVista *v)
{
    const int lx = 48, ly = 152, lw = 1184, lh = 504;
    const int alt = 80, x0 = lx + 16;
    retangulo(lx, ly, lw, lh, 18, CARTAO);
    char buf[600], buf2[600];
    int total = v->n + 2;
    for (int r = 0; r < UPD_LINHAS && v->topo + r < total; r++) {
        int pos = v->topo + r;
        int y = ly + 12 + r * alt;
        bool sel = pos == v->sel;
        if (sel)
            moldura(x0 - 4, y - 2, lw - 32 - 12, alt - 4, 14, 3, AZUL, TRILHO);
        int xd = lx + lw - 40;
        const char *ptxt;
        SDL_Color fundo, cor, nota;
        const char *titulo, *linha2;
        if (pos == 0) {
            upd_icone(x0 + 10, y + 6, 0, BRANCO);
            if (v->ocupado && !v->procurou) {
                ptxt = "Procurando"; fundo = ESCURO; cor = CINZA;
            } else if (v->n_novas) {
                snprintf(buf2, sizeof buf2, "Atualizar tudo (%d)", v->n_novas);
                ptxt = buf2; fundo = AZUL; cor = BRANCO;
            } else if (v->procurou && v->n_erros) {
                ptxt = "Veja a lista"; fundo = AMAR_E; cor = AMARELO;
            } else {
                ptxt = v->procurou ? "Em dia" : "Procurar"; fundo = v->procurou ? VERDE_E : ESCURO;
                cor = v->procurou ? VERDE : CINZA;
            }
            titulo = "Atualizar tudo";
            linha2 = v->resumo[0] ? v->resumo : (v->procurou ? "" : "Aperte X para procurar atualizações");
            nota = v->n_novas ? AZUL_CL : CINZA;
        } else if (pos == 1) {
            upd_fw_estado(v->fw, &ptxt, &fundo, &cor);
            upd_icone(x0 + 10, y + 6, 1, v->fw == FWE_INSTALAR ? VERDE : v->fw == FWE_COPIAR ? AZUL_CL : CINZA);
            titulo = v->fw_titulo;
            linha2 = v->fw_nota;
            nota = v->fw == FWE_ESPERAR ? AMARELO : v->fw == FWE_ERRO ? VERM :
                   (v->fw == FWE_COPIAR || v->fw == FWE_INSTALAR) ? AZUL_CL : CINZA;
        } else {
            const UpdLinha *l = &v->lin[pos - 2];
            upd_estado(l->estado, &ptxt, &fundo, &cor, &nota);
            icone_padrao(x0 + 10, y + 6, 64, l->estado == LIN_RECUSADO);
            titulo = l->nome;
            if (l->nova[0] && strcmp(l->nova, l->instalada) && l->estado != LIN_EM_DIA)
                snprintf(buf2, sizeof buf2, "%s → %s  ·  %s", l->instalada[0] ? l->instalada : "?", l->nova, l->nota);
            else
                snprintf(buf2, sizeof buf2, "%s%s%s", l->instalada[0] ? l->instalada : "Versão desconhecida",
                         l->nota[0] ? "  ·  " : "", l->nota);
            linha2 = buf2;
        }
        int wp = pilula(xd, y + 22, ptxt, fundo, cor);
        int tx = x0 + 96, tw = xd - wp - 24 - tx;
        encaixar(g_f28, titulo, tw, buf, sizeof buf);
        escrever(g_f28, buf, tx, y + 8, BRANCO);
        encaixar(g_f20, linha2, tw, buf, sizeof buf);
        escrever(g_f20, buf, tx, y + 44, nota);
    }
    if (total > UPD_LINHAS) {
        int bx = lx + lw - 14, by = ly + 16, bh = lh - 32;
        retangulo(bx, by, 6, bh, 3, TRILHO);
        int ph = bh * UPD_LINHAS / total;
        int py = by + (bh - ph) * v->topo / (total - UPD_LINHAS);
        retangulo(bx, py, 6, ph, 3, BORDA);
    }
}

static void desenhar_bateria(int xdir, int y, int pct, bool carregando)
{
    char txt[32];
    if (pct >= 0)
        snprintf(txt, sizeof txt, "%d%%%s", pct, carregando ? " · carregando" : "");
    else
        snprintf(txt, sizeof txt, "?%s", carregando ? " · carregando" : "");
    int wt = largura(g_f24, txt);
    int x = xdir - wt - 58;
    SDL_Color c = carregando ? VERDE : (pct >= 0 && pct < RHL_BATERIA_MIN) ? VERM : CINZA;
    moldura(x, y + 6, 40, 22, 4, 2, c, FUNDO);
    retangulo(x + 40, y + 12, 4, 10, 1, c);
    int cheio = pct > 0 ? 34 * (pct > 100 ? 100 : pct) / 100 : 0;
    if (cheio)
        retangulo(x + 3, y + 9, cheio, 16, 2, c);
    escrever(g_f24, txt, x + 56, y + 1, c);
}

static void barra(int x, int y, int w, uint64_t feito, uint64_t total)
{
    retangulo(x, y, w, 20, 10, TRILHO);
    if (total) {
        int p = (int)((double)w * (double)(feito > total ? total : feito) / (double)total);
        if (p > 20)
            retangulo(x, y, p, 20, 10, AZUL);
    }
}

static void desenhar_upd_dialogo(const UpdVista *v)
{
    retangulo(0, 0, LARGURA, ALTURA, 0, SOMBRA);
    const int w = 900, h = 440, x = (LARGURA - w) / 2, y = (ALTURA - h) / 2;
    SDL_Color faixa = v->dlg == DLG_CARREGADOR ? AMARELO : v->dlg == DLG_FW_INSTALAR ? VERDE :
                      v->dlg == DLG_REINICIAR ? AZUL_CL : AZUL;
    retangulo(x, y, w, h, 22, faixa);
    retangulo(x, y + 6, w, h - 6, 22, CARTAO);
    char buf[600];
    const char *titulo = v->dlg == DLG_PROGRESSO ? (v->dlg_titulo[0] ? v->dlg_titulo : "Trabalhando") : v->dlg_titulo;
    encaixar(g_f36, titulo, w - 80, buf, sizeof buf);
    escrever(g_f36, buf, x + 40, y + 34, BRANCO);
    int ty = y + 96;

    if (v->dlg == DLG_PROGRESSO) {
        encaixar(g_f28, v->passo[0] ? v->passo : "Começando...", w - 80, buf, sizeof buf);
        escrever(g_f28, buf, x + 40, ty, BRANCO);
        barra(x + 40, ty + 70, w - 80, v->feito, v->total);
        if (v->total) {
            char a[32], b[32];
            if (v->total > 2 * 1024 * 1024) {
                util_mb(v->feito, a, sizeof a);
                util_mb(v->total, b, sizeof b);
                snprintf(buf, sizeof buf, "%s de %s", a, b);
            } else {
                snprintf(buf, sizeof buf, "%llu de %llu", (unsigned long long)v->feito, (unsigned long long)v->total);
            }
            escrever(g_f24, buf, x + 40, ty + 104, CINZA);
            snprintf(buf, sizeof buf, "%d%%", (int)(100.0 * (double)v->feito / (double)v->total));
            escrever_dir(g_f24, buf, x + w - 40, ty + 104, CINZA);
        }
        escrever_bloco(g_f20, "Não desligue o console nem tire o microSD.", x + 40, ty + 170, w - 80, AMARELO, 2);
        desenhar_bateria(x + w - 40, y + 36, v->bateria, v->carregando);
        if (v->pode_cancelar)
            botao(x + 40, y + h - 70, "B", "Cancelar", true);
        return;
    }
    if (v->dlg == DLG_CARREGADOR) {
        escrever_bloco(g_f28, v->dlg_texto, x + 40, ty, w - 80, BRANCO, 5);
        desenhar_bateria(x + w - 40, y + 36, v->bateria, v->carregando);
        botao(x + 40, y + h - 70, "B", "Cancelar", true);
        return;
    }
    escrever_bloco(v->dlg == DLG_FW_INSTALAR ? g_f24 : g_f24, v->dlg_texto, x + 40, ty, w - 80, BRANCO, 8);
    if (v->dlg == DLG_REINICIAR) {
        snprintf(buf, sizeof buf, "Reiniciando no RH Boot em %d s", v->conta);
        escrever(g_f28, buf, x + 40, y + h - 120, AZUL_CL);
        botao(x + 40, y + h - 70, "A", "Reiniciar agora", true);
        return;
    }
    int nb = v->dlg_nao[0] && v->dlg != DLG_AVISO ? 2 : 1;
    int bw = 360, bh = 60, by = y + h - bh - 32;
    if (v->dlg == DLG_FW_INSTALAR)   // em cima dos botões (o título é comprido)
        desenhar_bateria(x + w - 40, by - 52, v->bateria, v->carregando);
    for (int k = 0; k < nb; k++) {
        int bx = nb == 1 ? x + (w - bw) / 2 : x + 40 + k * (bw + (w - 80 - 2 * bw));
        bool s = nb == 1 || v->dlg_sel == k;
        if (s)
            moldura(bx, by, bw, bh, 16, 3, AZUL, AZUL);
        else
            moldura(bx, by, bw, bh, 16, 2, BORDA, ESCURO);
        encaixar(g_f28, k == 0 ? v->dlg_ok : v->dlg_nao, bw - 24, buf, sizeof buf);
        escrever_meio(g_f28, buf, bx + bw / 2, by + 12, s ? BRANCO : CINZA);
    }
}

static void desenhar_upd_rodape(const TelaInfo *t)
{
    const UpdVista *v = t->upd;
    const int fy = 668;
    int w = botao(0, 0, "A", "Atualizar", false) + 24 + botao(0, 0, "X", "Procurar", false) + 24 +
            botao(0, 0, "L", NULL, false) + 6 + botao(0, 0, "R", "Aba", false) + 24 +
            botao(0, 0, "+", "Sair", false);
    int x = 1232 - w;
    x += botao(x, fy + 6, "A", "Atualizar", true) + 24;
    x += botao(x, fy + 6, "X", "Procurar", true) + 24;
    x += botao(x, fy + 6, "L", NULL, true) + 6;
    x += botao(x, fy + 6, "R", "Aba", true) + 24;
    botao(x, fy + 6, "+", "Sair", true);
    int disp = 1232 - w - 24 - 48;
    char buf[300];
    if (t->aviso && t->aviso[0]) {
        encaixar(g_f20, t->aviso, disp - 32, buf, sizeof buf);
        int wa = largura(g_f20, buf) + 32;
        retangulo(48, fy + 4, wa, 38, 12, t->aviso_erro ? VERM_E : VERDE_E);
        escrever(g_f20, buf, 64, fy + 11, t->aviso_erro ? VERM : VERDE);
    } else if (v->ocupado && v->passo[0]) {
        encaixar(g_f20, v->passo, disp, buf, sizeof buf);
        escrever(g_f20, buf, 52, fy + 12, AZUL_CL);
    } else {
        snprintf(buf, sizeof buf, "Firmware da emuNAND: %s", v->fw_emu[0] ? v->fw_emu : "?");
        escrever(g_f20, buf, 52, fy + 12, CINZA);
    }
}

// ------------------------------------------------------------------ aba Ajustes (D3-15)

static const char *AJ_TITULO[TELA_AJUSTES] = { "Relatório do teste", "Nuvem do RH-Emu", "Conquistas do RH-Emu" };
static const char *AJ_TEXTO[TELA_AJUSTES] = {
    "Junta num arquivo as versões, o firmware, o Atmosphère, o fim dos logs do RH-Emu e do RH Boot e os erros. "
    "Depois baixe pelo RH Transfer, em \"Pegar do console\".",
    "Entrar com a sua conta do Google pelo QR, para os saves irem ao seu Drive (abre o RH-Emu na tela da nuvem; "
    "com a conta já ligada, mostra a conta e o Sair da conta).",
    "Entrar no RetroAchievements com o nome de usuário (não o e-mail) e a senha, pelo teclado ou pelo celular (abre o "
    "RH-Emu na página de entrar; com a conta já ligada, mostra a conta e o Sair da conta).",
};

static void desenhar_ajustes(const TelaInfo *t)
{
    const int lx = 48, ly = 152, lw = 1184, lh = 504, x0 = lx + 16, alt = 150;
    retangulo(lx, ly, lw, lh, 18, CARTAO);
    for (int i = 0; i < TELA_AJUSTES; i++) {
        int y = ly + 16 + i * (alt + 10);
        if (i == t->ajuste_sel)
            moldura(x0 - 4, y - 2, lw - 32 - 12, alt, 14, 3, AZUL, TRILHO);
        escrever(g_f28, AJ_TITULO[i], x0 + 20, y + 14, BRANCO);
        escrever_bloco(g_f20, AJ_TEXTO[i], x0 + 20, y + 56, lw - 120, CINZA, 2);
        if (i == 0 && t->relatorio && t->relatorio[0]) {
            char buf[400];
            snprintf(buf, sizeof buf, "Último: %s", t->relatorio);
            escrever(g_f20, buf, x0 + 20, y + 112, VERDE);
        }
    }
}

static void desenhar_ajustes_rodape(const TelaInfo *t)
{
    const int fy = 668;
    int w = botao(0, 0, "A", "Escolher", false) + 24 + botao(0, 0, "L", NULL, false) + 6 +
            botao(0, 0, "R", "Aba", false) + 24 + botao(0, 0, "+", "Sair", false);
    int x = 1232 - w;
    x += botao(x, fy + 6, "A", "Escolher", true) + 24;
    x += botao(x, fy + 6, "L", NULL, true) + 6;
    x += botao(x, fy + 6, "R", "Aba", true) + 24;
    botao(x, fy + 6, "+", "Sair", true);
    if (t->aviso && t->aviso[0]) {
        char buf[300];
        encaixar(g_f20, t->aviso, 1232 - w - 24 - 48 - 32, buf, sizeof buf);
        int wa = largura(g_f20, buf) + 32;
        retangulo(48, fy + 4, wa, 38, 12, t->aviso_erro ? VERM_E : VERDE_E);
        escrever(g_f20, buf, 64, fy + 11, t->aviso_erro ? VERM : VERDE);
    }
}

static void desenhar_sdl(const TelaInfo *t)
{
    g_quadro_n++;
    cor_de(FUNDO);
    SDL_RenderClear(g_render);
    desenhar_cabecalho(t);
    desenhar_abas(t);
    if (t->aba == ABA_UPDATER && t->upd) {
        desenhar_updater(t->upd);
        desenhar_upd_rodape(t);
        if (t->upd->dlg != DLG_NENHUM)
            desenhar_upd_dialogo(t->upd);
    } else if (t->aba == ABA_AJUSTES) {
        desenhar_ajustes(t);
        desenhar_ajustes_rodape(t);
    } else {
        desenhar_lista(t);
        desenhar_rodape(t);
        if (t->dialogo)
            desenhar_dialogo(t);
    }
    SDL_RenderPresent(g_render);
    cache_limpar(false);
}

// ------------------------------------------------------------------ reserva em texto

#ifndef RHL_TESTE_PC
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
    char txt[300], limpo[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(txt, sizeof txt, fmt, ap);
    va_end(ap);
    sem_acento(txt, limpo, sizeof limpo);
    printf("%.78s\n", limpo);
}

static void desenhar_upd_console(const TelaInfo *t)
{
    const UpdVista *v = t->upd;
    if (v->dlg != DLG_NENHUM) {
        linha_console(" == %s ==", v->dlg == DLG_PROGRESSO ? "Trabalhando" : v->dlg_titulo);
        if (v->dlg == DLG_PROGRESSO) {
            linha_console(" %s", v->passo);
            if (v->total)
                linha_console(" %d%%", (int)(100.0 * (double)v->feito / (double)v->total));
            linha_console(" Bateria %d%%%s", v->bateria, v->carregando ? " (carregando)" : "");
            if (v->pode_cancelar)
                linha_console(" B cancela");
        } else {
            char txt[700];
            snprintf(txt, sizeof txt, "%s", v->dlg_texto);
            for (char *l = strtok(txt, "\n"); l; l = strtok(NULL, "\n")) {
                for (size_t k = 0; k < strlen(l); k += 76)
                    linha_console(" %.76s", l + k);
            }
            printf("\n");
            if (v->dlg == DLG_REINICIAR)
                linha_console(" Reiniciando em %d s (A agora)", v->conta);
            else if (v->dlg == DLG_CARREGADOR)
                linha_console(" Bateria %d%%. B cancela", v->bateria);
            else if (v->dlg == DLG_AVISO)
                linha_console(" > %s (A)", v->dlg_ok);
            else
                linha_console(" %s %s     %s %s", v->dlg_sel == 0 ? ">" : " ", v->dlg_ok, v->dlg_sel == 1 ? ">" : " ",
                              v->dlg_nao);
        }
        consoleUpdate(NULL);
        return;
    }
    linha_console("%s Atualizar tudo (%d)  %s", v->sel == 0 ? ">" : " ", v->n_novas, v->resumo);
    linha_console("%s %s", v->sel == 1 ? ">" : " ", v->fw_titulo);
    linha_console("    %s", v->fw_nota);
    for (int i = 0; i < v->n; i++) {
        const UpdLinha *l = &v->lin[i];
        linha_console("%s %-20.20s %-12.12s %-12.12s %s", v->sel == i + 2 ? ">" : " ", l->nome,
                      l->instalada[0] ? l->instalada : "?", l->nova, l->estado == LIN_NOVA ? "[Atualizar]" : l->estado == LIN_PELO_ZIP ? "[pelo zip]" : "");
        if (v->sel == i + 2)
            linha_console("    %s", l->nota);
    }
    printf("\n");
    if (t->aviso && t->aviso[0])
        linha_console(" %s", t->aviso);
    else if (v->ocupado)
        linha_console(" %s", v->passo);
    linha_console(" A atualizar   X procurar   L/R aba   + sair");
    consoleUpdate(NULL);
}

static void desenhar_console(const TelaInfo *t)
{
    consoleClear();
    linha_console(" RH Launcher (tela simples: a fonte do sistema não carregou)");
    if (t->modo_applet)
        linha_console(" Modo Álbum: memória limitada");
    char abas[120] = "";
    for (int a = 0; a < ABA_N; a++)
        snprintf(abas + strlen(abas), sizeof abas - strlen(abas), (int)t->aba == a ? "[%s] " : "%s ", NOME_ABA[a]);
    linha_console(" Aba: %s  (L/R troca)", abas);
    printf("\n");
    if (t->aba == ABA_UPDATER && t->upd) {
        desenhar_upd_console(t);
        return;
    }
    if (t->aba == ABA_AJUSTES) {
        for (int i = 0; i < TELA_AJUSTES; i++)
            linha_console("%s %s", i == t->ajuste_sel ? ">" : " ", AJ_TITULO[i]);
        if (t->relatorio && t->relatorio[0])
            linha_console(" Ultimo: %s", t->relatorio);
        if (t->aviso && t->aviso[0])
            linha_console(" %s", t->aviso);
        linha_console(" A escolher   L/R aba   + sair");
        consoleUpdate(NULL);
        return;
    }
    if (t->dialogo) {
        const App *a = &t->b->apps[t->dialogo_app];
        linha_console(" %s", a->nome);
        linha_console(" Este app precisa de memória cheia.");
        linha_console(" Segure R ao abrir qualquer jogo para abrir o RH Launcher com a memória cheia;");
        linha_console(" abrir o Álbum abre o RH Launcher em modo applet; segurando R no Álbum, abre o Álbum de verdade.");
        printf("\n");
        linha_console(" %s Abrir mesmo assim     %s Voltar", t->dialogo_sel == 0 ? ">" : " ",
                      t->dialogo_sel == 1 ? ">" : " ");
        linha_console(" (esquerda/direita escolhe, A confirma, B volta)");
        consoleUpdate(NULL);
        return;
    }
    if (t->n == 0)
        linha_console(" (vazio)");
    int linhas = 30;
    int topo = t->sel - linhas / 2;
    if (topo > t->n - linhas) topo = t->n - linhas;
    if (topo < 0) topo = 0;
    for (int p = topo; p < t->n && p < topo + linhas; p++) {
        const App *a = &t->b->apps[t->ind[p]];
        linha_console("%s %s %-44.44s %s%s", p == t->sel ? ">" : " ",
                      a->fixo >= 0 ? "[fixo]" : a->favorito ? "  *   " : "      ", a->nome,
                      a->existe ? "" : "(nao encontrado)", a->pesado ? " (pesado)" : "");
    }
    printf("\n");
    if (t->aviso && t->aviso[0])
        linha_console(" %s", t->aviso);
    linha_console(" A abrir   Y favorito   L/R aba   + sair");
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
#ifndef RHL_TESTE_PC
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
#ifndef RHL_TESTE_PC
    if (g_console)
        consoleExit(NULL);
#endif
    g_sdl = g_console = false;
}

#ifdef RHL_TESTE_PC
bool tela_salvar(const char *arquivo)
{
    return g_quadro && SDL_SaveBMP(g_quadro, arquivo) == 0;
}
#endif
