// RH Transfer — tela em texto.
//
// Caminho principal: SDL2 + SDL2_ttf com a fonte do próprio console (serviço pl), que tem ç, ã, õ.
// Reserva: o console de texto da libnx (consoleInit), cuja fonte não lê UTF-8: aí os acentos
// são trocados pelas letras sem acento.
#include <SDL.h>
#include <SDL_ttf.h>
#include <stdio.h>
#include <string.h>
#include <switch.h>

#include "registro.h"
#include "tela.h"

#define LARGURA 1280
#define ALTURA  720
#define TAM_TITULO 48
#define TAM_TEXTO  28
#define TOPO       56
#define ESPACO_TITULO 20
#define ESPACO_TEXTO  14

static SDL_Window   *g_janela;
static SDL_Renderer *g_render;
static TTF_Font     *g_titulo;
static TTF_Font     *g_texto;
static bool g_sdl = false;      // caminho principal ativo
static bool g_console = false;  // reserva ativa
static bool g_sair = false;

static bool iniciar_sdl(void)
{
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

    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        registro("ERRO SDL_Init: %s", SDL_GetError());
        return false;
    }
    g_janela = SDL_CreateWindow("RH Transfer", 0, 0, LARGURA, ALTURA, 0);
    if (!g_janela) {
        registro("ERRO SDL_CreateWindow: %s", SDL_GetError());
        return false;
    }
    g_render = SDL_CreateRenderer(g_janela, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!g_render) {
        registro("ERRO SDL_CreateRenderer: %s", SDL_GetError());
        return false;
    }
    if (TTF_Init() < 0) {
        registro("ERRO TTF_Init: %s", TTF_GetError());
        return false;
    }
    // A fonte fica na memória compartilhada do sistema; o SDL_ttf só lê dela.
    g_titulo = TTF_OpenFontRW(SDL_RWFromConstMem(fonte.address, fonte.size), 1, TAM_TITULO);
    g_texto  = TTF_OpenFontRW(SDL_RWFromConstMem(fonte.address, fonte.size), 1, TAM_TEXTO);
    if (!g_titulo || !g_texto) {
        registro("ERRO TTF_OpenFontRW: %s", TTF_GetError());
        return false;
    }
    return true;
}

static void fechar_sdl(void)
{
    if (g_titulo) TTF_CloseFont(g_titulo);
    if (g_texto)  TTF_CloseFont(g_texto);
    g_titulo = g_texto = NULL;
    if (TTF_WasInit()) TTF_Quit();
    if (g_render) SDL_DestroyRenderer(g_render);
    if (g_janela) SDL_DestroyWindow(g_janela);
    g_render = NULL;
    g_janela = NULL;
    SDL_Quit();
    plExit();
}

bool tela_iniciar(void)
{
    if (iniciar_sdl()) {
        g_sdl = true;
        registro("tela: SDL2 + fonte do sistema");
        return true;
    }
    fechar_sdl();
    registro("tela: usando o console de texto (reserva)");
    consoleInit(NULL);
    g_console = true;
    return true;
}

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

static void escrever(TTF_Font *f, const char *txt, int x, int y, SDL_Color cor)
{
    if (!txt || !*txt)
        return;
    SDL_Surface *s = TTF_RenderUTF8_Blended(f, txt, cor);
    if (!s)
        return;
    SDL_Texture *t = SDL_CreateTextureFromSurface(g_render, s);
    if (t) {
        SDL_Rect r = { x, y, s->w, s->h };
        SDL_RenderCopy(g_render, t, NULL, &r);
        SDL_DestroyTexture(t);
    }
    SDL_FreeSurface(s);
}

void tela_desenhar(const char *linhas[], int n)
{
    if (n > TELA_MAX_LINHAS)
        n = TELA_MAX_LINHAS;

    if (g_sdl) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev))
            if (ev.type == SDL_QUIT)
                g_sair = true;

        SDL_SetRenderDrawColor(g_render, 0x12, 0x16, 0x1C, 0xFF);
        SDL_RenderClear(g_render);
        const SDL_Color branco = { 0xF2, 0xF2, 0xF2, 0xFF };
        const SDL_Color cinza  = { 0xA8, 0xB0, 0xBA, 0xFF };
        const SDL_Color verde  = { 0x5F, 0xD3, 0x8D, 0xFF };
        const SDL_Color verm   = { 0xFF, 0x6B, 0x6B, 0xFF };
        int y = TOPO;
        for (int i = 0; i < n; i++) {
            TTF_Font *f = i == 0 ? g_titulo : g_texto;
            const char *l = linhas[i] ? linhas[i] : "";
            SDL_Color cor = i == n - 1 ? cinza : branco;
            if (strncmp(l, "OK:", 3) == 0)
                cor = verde;
            else if (strncmp(l, "Falhou:", 7) == 0 || strncmp(l, "Recusado:", 9) == 0)
                cor = verm;
            escrever(f, l, 80, y, cor);
            y += i == 0 ? TAM_TITULO + ESPACO_TITULO : TAM_TEXTO + ESPACO_TEXTO;
        }
        SDL_RenderPresent(g_render);
        return;
    }

    if (g_console) {
        consoleClear();
        printf("\n");
        for (int i = 0; i < n; i++) {
            char buf[256];
            sem_acento(linhas[i] ? linhas[i] : "", buf, sizeof buf);
            printf("  %s\n%s", buf, n > 10 ? "" : "\n");
        }
        consoleUpdate(NULL);
    }
}

bool tela_pediu_sair(void)
{
    return g_sair;
}

void tela_fechar(void)
{
    if (g_sdl)
        fechar_sdl();
    if (g_console)
        consoleExit(NULL);
    g_sdl = g_console = false;
}
