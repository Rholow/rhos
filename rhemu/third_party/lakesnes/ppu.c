
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "ppu.h"
#include "snes.h"
#include "statehandler.h"

// array for layer definitions per mode:
//   0-7: mode 0-7; 8: mode 1 + l3prio; 9: mode 7 + extbg

//   0-3; layers 1-4; 4: sprites; 5: nonexistent
static const int layersPerMode[10][12] = {
  {4, 0, 1, 4, 0, 1, 4, 2, 3, 4, 2, 3},
  {4, 0, 1, 4, 0, 1, 4, 2, 4, 2, 5, 5},
  {4, 0, 4, 1, 4, 0, 4, 1, 5, 5, 5, 5},
  {4, 0, 4, 1, 4, 0, 4, 1, 5, 5, 5, 5},
  {4, 0, 4, 1, 4, 0, 4, 1, 5, 5, 5, 5},
  {4, 0, 4, 1, 4, 0, 4, 1, 5, 5, 5, 5},
  {4, 0, 4, 4, 0, 4, 5, 5, 5, 5, 5, 5},
  {4, 4, 4, 0, 4, 5, 5, 5, 5, 5, 5, 5},
  {2, 4, 0, 1, 4, 0, 1, 4, 4, 2, 5, 5},
  {4, 4, 1, 4, 0, 4, 1, 5, 5, 5, 5, 5}
};

static const int prioritysPerMode[10][12] = {
  {3, 1, 1, 2, 0, 0, 1, 1, 1, 0, 0, 0},
  {3, 1, 1, 2, 0, 0, 1, 1, 0, 0, 5, 5},
  {3, 1, 2, 1, 1, 0, 0, 0, 5, 5, 5, 5},
  {3, 1, 2, 1, 1, 0, 0, 0, 5, 5, 5, 5},
  {3, 1, 2, 1, 1, 0, 0, 0, 5, 5, 5, 5},
  {3, 1, 2, 1, 1, 0, 0, 0, 5, 5, 5, 5},
  {3, 1, 2, 1, 0, 0, 5, 5, 5, 5, 5, 5},
  {3, 2, 1, 0, 0, 5, 5, 5, 5, 5, 5, 5},
  {1, 3, 1, 1, 2, 0, 0, 1, 0, 0, 5, 5},
  {3, 2, 1, 1, 0, 0, 0, 5, 5, 5, 5, 5}
};

static const int layerCountPerMode[10] = {
  12, 10, 8, 8, 8, 8, 6, 5, 10, 7
};

static const int bitDepthsPerMode[10][4] = {
  {2, 2, 2, 2},
  {4, 4, 2, 5},
  {4, 4, 5, 5},
  {8, 4, 5, 5},
  {8, 2, 5, 5},
  {4, 2, 5, 5},
  {4, 5, 5, 5},
  {8, 5, 5, 5},
  {4, 4, 2, 5},
  {8, 7, 5, 5}
};

static const int spriteSizes[8][2] = {
  {8, 16}, {8, 32}, {8, 64}, {16, 32},
  {16, 64}, {32, 64}, {16, 32}, {16, 32}
};

// caches & luts to reduce cpu load
static uint32_t bright_lut[0x10];
static uint32_t bright_now;
static uint8_t color_clamp_lut[0x20 * 3];
static uint8_t *color_clamp_lut_i20 = &color_clamp_lut[0x20];

// RH-Emu (Prompt 9B, D-177): a PPU desenha por linha. Cada camada vai inteira para um buffer de linha (o tile é
// decodificado uma vez a cada 8 pixels), as janelas viram máscaras calculadas uma vez por linha, e só a composição
// principal/secundária e a matemática de cor ficam por pixel, com o mesmo resultado da versão pixel a pixel.
static uint8_t win_mask[6][256];        // 0-3 (bg) 4 (spr) 5 (janela de cor)
static uint16_t bg_line_pix[2][4][256]; // [0] tela principal, [1] secundária (só nos modos 5 e 6)
static uint8_t bg_line_pri[2][4][256];
static uint8_t m7_line_raw[2][256];     // pixel cru do modo 7, camadas 1 e 2 (EXTBG)
static bool line_hires[239 * 2];        // linha de alta resolução (modos 5 e 6), na ordem do pixelBuffer
static uint8_t bg_sub_set[4];           // 1: a camada tem a linha da tela secundária em bg_line_pix[1]
static uint8_t scr_layer[2][256];       // camada vencedora por pixel, telas principal e secundária
static uint16_t scr_pix[2][256];
static uint64_t spread_n[256], spread_f[256]; // byte -> 8 bits, um por byte (normal e espelhado)
static bool spread_ready = false;

static void ppu_renderLine(Ppu* ppu, int y);

// RH-Emu (Prompt 9B, D-188): a linha pode ser desenhada por outra thread. ppu_runLine passa a linha para "linha" e
// segue; antes de qualquer mudança no estado que o desenho lê (registros, VRAM, CGRAM, OAM, quadro novo, estado
// salvo, a imagem pronta), PPU_ESPERA espera a linha pendente terminar. Uma linha por vez: o resultado é o mesmo do
// desenho na mesma thread.
static void* hook_dono = NULL;
static PpuLinhaFn hook_linha = NULL;
static PpuEsperaFn hook_espera = NULL;
#define PPU_ESPERA() do { if(hook_espera) hook_espera(hook_dono); } while(0)

void ppu_setThreadHooks(void* dono, PpuLinhaFn linha, PpuEsperaFn espera) {
  PPU_ESPERA();
  hook_dono = dono;
  hook_linha = linha;
  hook_espera = espera;
}

void ppu_renderLineNow(Ppu* ppu, int line) {
  ppu_renderLine(ppu, line);
}
static uint16_t ppu_getOffsetValue(Ppu* ppu, int col, int row);
static void ppu_renderBgLine(Ppu* ppu, int layer, int y, bool withSub);
static void ppu_handleOPT(Ppu* ppu, int layer, int* lx, int* ly);
static void ppu_calculateMode7Starts(Ppu* ppu, int y);
static uint8_t ppu_getPixelForMode7Raw(Ppu* ppu, int x);
static bool ppu_getWindowState(Ppu* ppu, int layer, int x);
static void ppu_evaluateSprites(Ppu* ppu, int line);
static uint16_t ppu_getVramRemap(Ppu* ppu);

Ppu* ppu_init(Snes* snes) {
  Ppu* ppu = malloc(sizeof(Ppu));
  ppu->snes = snes;
  return ppu;
}

void ppu_free(Ppu* ppu) {
  PPU_ESPERA();
  free(ppu);
}

void ppu_reset(Ppu* ppu) {
  PPU_ESPERA();
  // create brightness and color clamp LUTs (rendering opti)
  for (int i = 0; i < 0x10; i++) {
    bright_lut[i] = (i * 0x10000) / 15;
  }
  for (int i = 0; i < 0x20*3; i++) {
    if (i < 0x20) {
      color_clamp_lut[i] = 0;
    }
    if (i >= 0x20 && i <= 0x3f) {
      color_clamp_lut[i] = i - 0x20; // 0 - 1f
    }
    if (i >= 0x40) {
      color_clamp_lut[i] = 0x1f;
    }
  }
  bright_now = bright_lut[0xf]; // default

  memset(ppu->vram, 0, sizeof(ppu->vram));
  ppu->vramPointer = 0;
  ppu->vramIncrementOnHigh = false;
  ppu->vramIncrement = 1;
  ppu->vramRemapMode = 0;
  ppu->vramReadBuffer = 0;
  memset(ppu->cgram, 0, sizeof(ppu->cgram));
  ppu->cgramPointer = 0;
  ppu->cgramSecondWrite = false;
  ppu->cgramBuffer = 0;
  memset(ppu->oam, 0, sizeof(ppu->oam));
  memset(ppu->highOam, 0, sizeof(ppu->highOam));
  ppu->oamAdr = 0;
  ppu->oamAdrWritten = 0;
  ppu->oamInHigh = false;
  ppu->oamInHighWritten = false;
  ppu->oamSecondWrite = false;
  ppu->oamBuffer = 0;
  ppu->objPriority = false;
  ppu->objTileAdr1 = 0;
  ppu->objTileAdr2 = 0;
  ppu->objSize = 0;
  memset(ppu->objPixelBuffer, 0, sizeof(ppu->objPixelBuffer));
  memset(ppu->objPriorityBuffer, 0, sizeof(ppu->objPriorityBuffer));
  ppu->timeOver = false;
  ppu->rangeOver = false;
  ppu->objInterlace = false;
  for(int i = 0; i < 4; i++) {
    ppu->bgLayer[i].hScroll = 0;
    ppu->bgLayer[i].vScroll = 0;
    ppu->bgLayer[i].tilemapWider = false;
    ppu->bgLayer[i].tilemapHigher = false;
    ppu->bgLayer[i].tilemapAdr = 0;
    ppu->bgLayer[i].tileAdr = 0;
    ppu->bgLayer[i].bigTiles = false;
    ppu->bgLayer[i].mosaicEnabled = false;
  }
  ppu->scrollPrev = 0;
  ppu->scrollPrev2 = 0;
  ppu->mosaicSize = 1;
  ppu->mosaicStartLine = 1;
  for(int i = 0; i < 5; i++) {
    ppu->layer[i].mainScreenEnabled = false;
    ppu->layer[i].subScreenEnabled = false;
    ppu->layer[i].mainScreenWindowed = false;
    ppu->layer[i].subScreenWindowed = false;
  }
  memset(ppu->m7matrix, 0, sizeof(ppu->m7matrix));
  ppu->m7prev = 0;
  ppu->m7largeField = false;
  ppu->m7charFill = false;
  ppu->m7xFlip = false;
  ppu->m7yFlip = false;
  ppu->m7extBg = false;
  ppu->m7startX = 0;
  ppu->m7startY = 0;
  for(int i = 0; i < 6; i++) {
    ppu->windowLayer[i].window1enabled = false;
    ppu->windowLayer[i].window2enabled = false;
    ppu->windowLayer[i].window1inversed = false;
    ppu->windowLayer[i].window2inversed = false;
    ppu->windowLayer[i].maskLogic = 0;
  }
  ppu->window1left = 0;
  ppu->window1right = 0;
  ppu->window2left = 0;
  ppu->window2right = 0;
  ppu->clipMode = 0;
  ppu->preventMathMode = 0;
  ppu->addSubscreen = false;
  ppu->subtractColor = false;
  ppu->halfColor = false;
  memset(ppu->mathEnabled, 0, sizeof(ppu->mathEnabled));
  ppu->fixedColorR = 0;
  ppu->fixedColorG = 0;
  ppu->fixedColorB = 0;
  ppu->forcedBlank = true;
  ppu->brightness = 0;
  ppu->mode = 0;
  ppu->bg3priority = false;
  ppu->evenFrame = false;
  ppu->pseudoHires = false;
  ppu->overscan = false;
  ppu->frameOverscan = false;
  ppu->interlace = false;
  ppu->frameInterlace = false;
  ppu->directColor = false;
  ppu->hCount = 0;
  ppu->vCount = 0;
  ppu->hCountSecond = false;
  ppu->vCountSecond = false;
  ppu->countersLatched = false;
  ppu->ppu1openBus = 0;
  ppu->ppu2openBus = 0;
  memset(ppu->pixelBuffer, 0, sizeof(ppu->pixelBuffer));
}

void ppu_handleState(Ppu* ppu, StateHandler* sh) {
  PPU_ESPERA();
  sh_handleBools(sh,
    &ppu->vramIncrementOnHigh, &ppu->cgramSecondWrite, &ppu->oamInHigh, &ppu->oamInHighWritten, &ppu->oamSecondWrite,
    &ppu->objPriority, &ppu->timeOver, &ppu->rangeOver, &ppu->objInterlace, &ppu->m7largeField, &ppu->m7charFill,
    &ppu->m7xFlip, &ppu->m7yFlip, &ppu->m7extBg, &ppu->addSubscreen, &ppu->subtractColor, &ppu->halfColor,
    &ppu->mathEnabled[0], &ppu->mathEnabled[1], &ppu->mathEnabled[2], &ppu->mathEnabled[3], &ppu->mathEnabled[4],
    &ppu->mathEnabled[5], &ppu->forcedBlank, &ppu->bg3priority, &ppu->evenFrame, &ppu->pseudoHires, &ppu->overscan,
    &ppu->frameOverscan, &ppu->interlace, &ppu->frameInterlace, &ppu->directColor, &ppu->hCountSecond, &ppu->vCountSecond,
    &ppu->countersLatched, NULL
  );
  sh_handleBytes(sh,
    &ppu->vramRemapMode, &ppu->cgramPointer, &ppu->cgramBuffer, &ppu->oamAdr, &ppu->oamAdrWritten, &ppu->oamBuffer,
    &ppu->objSize, &ppu->scrollPrev, &ppu->scrollPrev2, &ppu->mosaicSize, &ppu->mosaicStartLine, &ppu->m7prev,
    &ppu->window1left, &ppu->window1right, &ppu->window2left, &ppu->window2right, &ppu->clipMode, &ppu->preventMathMode,
    &ppu->fixedColorR, &ppu->fixedColorG, &ppu->fixedColorB, &ppu->brightness, &ppu->mode,
    &ppu->ppu1openBus, &ppu->ppu2openBus, NULL
  );
  sh_handleWords(sh,
    &ppu->vramPointer, &ppu->vramIncrement, &ppu->vramReadBuffer, &ppu->objTileAdr1, &ppu->objTileAdr2,
    &ppu->hCount, &ppu->vCount, NULL
  );
  sh_handleWordsS(sh,
    &ppu->m7matrix[0], &ppu->m7matrix[1], &ppu->m7matrix[2], &ppu->m7matrix[3], &ppu->m7matrix[4], &ppu->m7matrix[5],
    &ppu->m7matrix[6], &ppu->m7matrix[7], NULL
  );
  sh_handleIntsS(sh, &ppu->m7startX, &ppu->m7startY, NULL);
  for(int i = 0; i < 4; i++) {
    sh_handleBools(sh,
      &ppu->bgLayer[i].tilemapWider, &ppu->bgLayer[i].tilemapHigher, &ppu->bgLayer[i].bigTiles,
      &ppu->bgLayer[i].mosaicEnabled, NULL
    );
    sh_handleWords(sh,
      &ppu->bgLayer[i].hScroll, &ppu->bgLayer[i].vScroll, &ppu->bgLayer[i].tilemapAdr, &ppu->bgLayer[i].tileAdr, NULL
    );
  }
  for(int i = 0; i < 5; i++) {
    sh_handleBools(sh,
      &ppu->layer[i].mainScreenEnabled, &ppu->layer[i].subScreenEnabled, &ppu->layer[i].mainScreenWindowed,
      &ppu->layer[i].subScreenWindowed, NULL
    );
  }
  for(int i = 0; i < 6; i++) {
    sh_handleBools(sh,
      &ppu->windowLayer[i].window1enabled, &ppu->windowLayer[i].window1inversed, &ppu->windowLayer[i].window2enabled,
      &ppu->windowLayer[i].window2inversed, NULL
    );
    sh_handleBytes(sh, &ppu->windowLayer[i].maskLogic, NULL);
  }
  sh_handleWordArray(sh, ppu->vram, 0x8000);
  sh_handleWordArray(sh, ppu->cgram, 0x100);
  sh_handleWordArray(sh, ppu->oam, 0x100);
  sh_handleByteArray(sh, ppu->highOam, 0x20);
  sh_handleByteArray(sh, ppu->objPixelBuffer, 256);
  sh_handleByteArray(sh, ppu->objPriorityBuffer, 256);
}

bool ppu_checkOverscan(Ppu* ppu) {
  PPU_ESPERA();
  // called at (0,225)
  ppu->frameOverscan = ppu->overscan; // set if we have a overscan-frame
  return ppu->frameOverscan;
}

void ppu_handleVblank(Ppu* ppu) {
  PPU_ESPERA();
  // called either right after ppu_checkOverscan at (0,225), or at (0,240)
  if(!ppu->forcedBlank) {
    ppu->oamAdr = ppu->oamAdrWritten;
    ppu->oamInHigh = ppu->oamInHighWritten;
    ppu->oamSecondWrite = false;
  }
  ppu->frameInterlace = ppu->interlace; // set if we have a interlaced frame
}

void ppu_handleFrameStart(Ppu* ppu) {
  PPU_ESPERA();
  // called at (0, 0)
  ppu->mosaicStartLine = 1;
  ppu->rangeOver = false;
  ppu->timeOver = false;
  ppu->evenFrame = !ppu->evenFrame;
}

// RH-Emu (Prompt O, D-476): o quadro pulado roda as linhas sem desenhar.
static bool sem_imagem;
void ppu_setSkip(bool skip) { sem_imagem = skip; }

void ppu_runLine(Ppu* ppu, int line) {
  PPU_ESPERA();
  // called for lines 1-224/239
  // evaluate sprites
  memset(ppu->objPixelBuffer, 0, sizeof(ppu->objPixelBuffer));
  if(!ppu->forcedBlank) ppu_evaluateSprites(ppu, line - 1);
  // NOTE: if frameskipping, return here. (ppu_evaluateSprites() must run regardless)
  if(sem_imagem) return;
  // actual line
  if(ppu->mode == 7) ppu_calculateMode7Starts(ppu, line);
  if(hook_linha) hook_linha(hook_dono, ppu, line);  // D-188: na outra thread
  else ppu_renderLine(ppu, line);
}

// Pinta uma tela (principal ou secundária) da linha: as entradas da ordem de prioridade do modo, da última para a
// primeira, cada uma por cima da anterior onde tiver pixel. Dá o mesmo vencedor que procurar, pixel a pixel, a
// primeira entrada com pixel.
static void ppu_paintScreen(Ppu* ppu, bool sub, int actMode, uint8_t* outLayer, uint16_t* outPix) {
  memset(outLayer, 5, 256);
  memset(outPix, 0, 256 * sizeof(uint16_t));
  for(int i = layerCountPerMode[actMode] - 1; i >= 0; i--) {
    const int L = layersPerMode[actMode][i];
    const int p = prioritysPerMode[actMode][i];
    const bool enabled = sub ? ppu->layer[L].subScreenEnabled : ppu->layer[L].mainScreenEnabled;
    if(!enabled) continue;
    const bool windowed = sub ? ppu->layer[L].subScreenWindowed : ppu->layer[L].mainScreenWindowed;
    const uint8_t* wm = win_mask[L];
    if(L < 4 && ppu->mode == 7) {
      const uint8_t* raw = m7_line_raw[L];
      for(int x = 0; x < 256; x++) {
        int v = raw[x];
        if(L == 1) v = (((bool) (v & 0x80)) != (bool) p) ? 0 : (v & 0x7f);
        if(v > 0 && !(windowed && wm[x])) {
          outLayer[x] = L;
          outPix[x] = v;
        }
      }
    } else if(L < 4) {
      const int set = sub ? bg_sub_set[L] : 0;
      const uint16_t* pv = bg_line_pix[set][L];
      const uint8_t* pr = bg_line_pri[set][L];
      for(int x = 0; x < 256; x++) {
        if(pv[x] > 0 && pr[x] == p && !(windowed && wm[x])) {
          outLayer[x] = L;
          outPix[x] = pv[x];
        }
      }
    } else {
      const uint8_t* pv = ppu->objPixelBuffer;
      const uint8_t* pr = ppu->objPriorityBuffer;
      for(int x = 0; x < 256; x++) {
        if(pv[x] > 0 && pr[x] == p && !(windowed && wm[x])) {
          outLayer[x] = L;
          outPix[x] = pv[x];
        }
      }
    }
  }
}

static inline int ppu_colorOf(Ppu* ppu, int actMode, int layer, int pixel, int* r, int* g, int* b) {
  if(ppu->directColor && layer < 4 && bitDepthsPerMode[actMode][layer] == 8) {
    *r = ((pixel & 0x7) << 2) | ((pixel & 0x100) >> 7);
    *g = ((pixel & 0x38) >> 1) | ((pixel & 0x200) >> 8);
    *b = ((pixel & 0xc0) >> 3) | ((pixel & 0x400) >> 8);
  } else {
    uint16_t color = ppu->cgram[pixel & 0xff];
    *r = color & 0x1f;
    *g = (color >> 5) & 0x1f;
    *b = (color >> 10) & 0x1f;
  }
  if(layer == 4 && pixel < 0xc0) layer = 6; // sprites with palette color < 0xc0
  return layer;
}

static void ppu_renderLine(Ppu* ppu, int y) {
  const int row = (y - 1) + (ppu->evenFrame ? 0 : 239);
  uint32_t* dest = (uint32_t*)&ppu->pixelBuffer[row * 2048];
  if(ppu->forcedBlank) {
    memset(dest, 0, 2048);
    line_hires[row] = false;
    return;
  }
  if(!spread_ready) {
    for(int v = 0; v < 256; v++) {
      uint64_t n = 0, f = 0;
      for(int c = 0; c < 8; c++) {
        n |= (uint64_t) ((v >> (7 - c)) & 1) << (c * 8);
        f |= (uint64_t) ((v >> c) & 1) << (c * 8);
      }
      spread_n[v] = n;
      spread_f[v] = f;
    }
    spread_ready = true;
  }
  // janelas: uma máscara por camada, uma vez por linha
  for(int l = 0; l < 6; l++) {
    if(!ppu->windowLayer[l].window1enabled && !ppu->windowLayer[l].window2enabled) {
      memset(win_mask[l], 0, 256);
    } else {
      for(int x = 0; x < 256; x++) win_mask[l][x] = ppu_getWindowState(ppu, l, x);
    }
  }
  int actMode = ppu->mode == 1 && ppu->bg3priority ? 8 : ppu->mode;
  actMode = ppu->mode == 7 && ppu->m7extBg ? 9 : actMode;
  const bool modeHires = ppu->mode == 5 || ppu->mode == 6;
  const bool bHighRes = ppu->pseudoHires || modeHires;
  // a tela secundária só é usada com alta resolução ou com a soma/subtração da secundária ligada em alguma camada
  bool anyMath = false;
  for(int l = 0; l < 6; l++) anyMath |= ppu->mathEnabled[l];
  const bool needSub = bHighRes || (ppu->addSubscreen && anyMath);
  // camadas usadas neste modo
  bool used[4] = {false, false, false, false};
  for(int i = 0; i < layerCountPerMode[actMode]; i++) {
    int l = layersPerMode[actMode][i];
    if(l < 4) used[l] = true;
  }
  for(int l = 0; l < 4; l++) {
    bg_sub_set[l] = 0;
    if(!used[l]) continue;
    const bool onMain = ppu->layer[l].mainScreenEnabled, onSub = ppu->layer[l].subScreenEnabled && needSub;
    if(!onMain && !onSub) continue;
    if(ppu->mode == 7) {
      const bool mosaic = ppu->bgLayer[l].mosaicEnabled && ppu->mosaicSize > 1;
      for(int x = 0; x < 256; x++) {
        int lx = x;
        if(mosaic) lx -= lx % ppu->mosaicSize;
        m7_line_raw[l][x] = ppu_getPixelForMode7Raw(ppu, lx);
      }
    } else {
      ppu_renderBgLine(ppu, l, y, modeHires && onSub && !ppu->bgLayer[l].mosaicEnabled);
    }
  }
  ppu_paintScreen(ppu, false, actMode, scr_layer[0], scr_pix[0]);
  if(needSub) ppu_paintScreen(ppu, true, actMode, scr_layer[1], scr_pix[1]);
  // brilho do momento, por cor de 5 bits
  uint32_t lut[32];
  for(int c = 0; c < 32; c++) lut[c] = (((c << 3) | (c >> 2)) * bright_now) >> 16;
  line_hires[row] = modeHires;
  for(int x = 0; x < 256; x++) {
    int r = 0, r2 = 0;
    int g = 0, g2 = 0;
    int b = 0, b2 = 0;
    bool halfColor = ppu->halfColor;
    int mainLayer = ppu_colorOf(ppu, actMode, scr_layer[0][x], scr_pix[0][x], &r, &g, &b);
    bool colorWindowState = win_mask[5][x];
    bool bClipIfHires = false;
    if(
      ppu->clipMode == 3 ||
      (ppu->clipMode == 2 && colorWindowState) ||
      (ppu->clipMode == 1 && !colorWindowState)
    ) {
      if(ppu->clipMode < 3) halfColor = false;
      r = 0;
      g = 0;
      b = 0;
      bClipIfHires = true;
    }
    int secondLayer = 5; // backdrop
    bool mathEnabled = mainLayer < 6 && ppu->mathEnabled[mainLayer] && !(
      ppu->preventMathMode == 3 ||
      (ppu->preventMathMode == 2 && colorWindowState) ||
      (ppu->preventMathMode == 1 && !colorWindowState)
    );
    if((mathEnabled && ppu->addSubscreen) || bHighRes) {
      secondLayer = ppu_colorOf(ppu, actMode, scr_layer[1][x], scr_pix[1][x], &r2, &g2, &b2);
      if (bHighRes && bClipIfHires) { r2 = g2 = b2 = 0; }
    }
    if(mathEnabled) {
      if(ppu->subtractColor) {
        if (ppu->addSubscreen && secondLayer != 5) {
          r -= r2;
          g -= g2;
          b -= b2;
        } else {
          r -= ppu->fixedColorR;
          g -= ppu->fixedColorG;
          b -= ppu->fixedColorB;
          if (bHighRes) {
            r2 = color_clamp_lut_i20[r2 - ppu->fixedColorR];
            g2 = color_clamp_lut_i20[g2 - ppu->fixedColorG];
            b2 = color_clamp_lut_i20[b2 - ppu->fixedColorB];
          }
        }
      } else {
        if (ppu->addSubscreen && secondLayer != 5) {
          r += r2;
          g += g2;
          b += b2;
        } else {
          r += ppu->fixedColorR;
          g += ppu->fixedColorG;
          b += ppu->fixedColorB;
          if (bHighRes) {
            r2 = color_clamp_lut_i20[r2 + ppu->fixedColorR];
            g2 = color_clamp_lut_i20[g2 + ppu->fixedColorG];
            b2 = color_clamp_lut_i20[b2 + ppu->fixedColorB];
          }
        }
      }
      if(halfColor && (secondLayer != 5 || !ppu->addSubscreen)) {
        r >>= 1;
        g >>= 1;
        b >>= 1;
      }
      r = color_clamp_lut_i20[r];
      g = color_clamp_lut_i20[g];
      b = color_clamp_lut_i20[b];
    }
    if(ppu->pseudoHires && ppu->mode < 5) {
      r = r2 = (r + r2) >> 1;
      b = b2 = (b + b2) >> 1;
      g = g2 = (g + g2) >> 1;
    }
    if(bHighRes == false) {
      r2 = r; g2 = g; b2 = b;
    }
    dest[x * 2] = lut[b2] | (lut[g2] << 8) | (lut[r2] << 16);
    dest[x * 2 + 1] = lut[b] | (lut[g] << 8) | (lut[r] << 16);
  }
}

static void ppu_handleOPT(Ppu* ppu, int layer, int* lx, int* ly) {
  int x = *lx;
  int y = *ly;
  int column = 0;
  if(ppu->mode == 6) {
    column = ((x - (x & 0xf)) - ((ppu->bgLayer[layer].hScroll * 2) & 0xfff0)) >> 4;
  } else {
    column = ((x - (x & 0x7)) - (ppu->bgLayer[layer].hScroll & 0xfff8)) >> 3;
  }
  if(column > 0) {
    // fetch offset values from layer 3 tilemap
    int valid = layer == 0 ? 0x2000 : 0x4000;
    uint16_t hOffset = ppu_getOffsetValue(ppu, column - 1, 0);
    uint16_t vOffset = 0;
    if(ppu->mode == 4) {
      if(hOffset & 0x8000) {
        vOffset = hOffset;
        hOffset = 0;
      }
    } else {
      vOffset = ppu_getOffsetValue(ppu, column - 1, 1);
    }
    if(ppu->mode == 6) {
      // TODO: not sure if correct
      if(hOffset & valid) *lx = (((hOffset & 0x3f8) + (column * 8)) * 2) | (x & 0xf);
    } else {
      if(hOffset & valid) *lx = ((hOffset & 0x3f8) + (column * 8)) | (x & 0x7);
    }
    // TODO: not sure if correct for interlace
    if(vOffset & valid) *ly = (vOffset & 0x3ff) + (y - ppu->bgLayer[layer].vScroll);
  }
}

static uint16_t ppu_getOffsetValue(Ppu* ppu, int col, int row) {
  int x = col * 8 + ppu->bgLayer[2].hScroll;
  int y = row * 8 + ppu->bgLayer[2].vScroll;
  int tileBits = ppu->bgLayer[2].bigTiles ? 4 : 3;
  int tileHighBit = ppu->bgLayer[2].bigTiles ? 0x200 : 0x100;
  uint16_t tilemapAdr = ppu->bgLayer[2].tilemapAdr + (((y >> tileBits) & 0x1f) << 5 | ((x >> tileBits) & 0x1f));
  if((x & tileHighBit) && ppu->bgLayer[2].tilemapWider) tilemapAdr += 0x400;
  if((y & tileHighBit) && ppu->bgLayer[2].tilemapHigher) tilemapAdr += ppu->bgLayer[2].tilemapWider ? 0x800 : 0x400;
  return ppu->vram[tilemapAdr & 0x7fff];
}

// Estado da decodificação de uma camada na linha: o último tile lido (uma fileira de 8 pixels).
typedef struct BgFetch {
  int lastKey;
  uint16_t rowPix[8];
  uint8_t rowPri;
} BgFetch;

static inline void ppu_bgFetch(Ppu* ppu, const BgLayer* bg, int layer, int lx, int ly, BgFetch* f) {
  const int mode = ppu->mode;
  const bool wideTiles = bg->bigTiles || mode == 5 || mode == 6;
  const int tileBitsX = wideTiles ? 4 : 3;
  const int tileHighBitX = wideTiles ? 0x200 : 0x100;
  const int tileBitsY = bg->bigTiles ? 4 : 3;
  const int tileHighBitY = bg->bigTiles ? 0x200 : 0x100;
  const int bitDepth = bitDepthsPerMode[mode][layer];
  uint16_t tilemapAdr = bg->tilemapAdr + (((ly >> tileBitsY) & 0x1f) << 5 | ((lx >> tileBitsX) & 0x1f));
  if((lx & tileHighBitX) && bg->tilemapWider) tilemapAdr += 0x400;
  if((ly & tileHighBitY) && bg->tilemapHigher) tilemapAdr += bg->tilemapWider ? 0x800 : 0x400;
  const uint16_t tile = ppu->vram[tilemapAdr & 0x7fff];
  f->rowPri = (tile >> 13) & 1;
  int paletteNum = (tile & 0x1c00) >> 10;
  const int trow = (tile & 0x8000) ? 7 - (ly & 0x7) : (ly & 0x7);
  const bool hflip = tile & 0x4000;
  int tileNum = tile & 0x3ff;
  if(wideTiles) {
    if(((bool) (lx & 8)) ^ hflip) tileNum += 1;
  }
  if(bg->bigTiles) {
    if(((bool) (ly & 8)) ^ ((bool) (tile & 0x8000))) tileNum += 0x10;
  }
  if(mode == 0) paletteNum += 8 * layer;
  const uint16_t base_addr = bg->tileAdr + ((tileNum & 0x3ff) * 4 * bitDepth);
  const uint64_t* sp = hflip ? spread_f : spread_n;
  uint64_t px = 0;
  if(bitDepth == 2 || bitDepth == 4 || bitDepth == 8) {
    const uint16_t p0 = ppu->vram[(base_addr + trow) & 0x7fff];
    px = sp[p0 & 0xff] | (sp[p0 >> 8] << 1);
  }
  if(bitDepth == 4 || bitDepth == 8) {
    const uint16_t p1 = ppu->vram[(base_addr + 8 + trow) & 0x7fff];
    px |= (sp[p1 & 0xff] << 2) | (sp[p1 >> 8] << 3);
  }
  if(bitDepth == 8) {
    const uint16_t p2 = ppu->vram[(base_addr + 16 + trow) & 0x7fff];
    const uint16_t p3 = ppu->vram[(base_addr + 24 + trow) & 0x7fff];
    px |= (sp[p2 & 0xff] << 4) | (sp[p2 >> 8] << 5) | (sp[p3 & 0xff] << 6) | (sp[p3 >> 8] << 7);
  }
  const int palBase = paletteNum << bitDepth;
  for(int c = 0; c < 8; c++) {
    const int pixel = (px >> (c * 8)) & 0xff;
    f->rowPix[c] = (pixel == 0) ? 0 : palBase + pixel;
  }
}

// A linha inteira de uma camada (modos 0 a 6): o mesmo pixel que a versão por pixel lia, com o tile decodificado
// uma vez por fileira de 8 pixels. Nos modos 5 e 6 sem mosaico, a secundária (meio pixel par) sai na mesma passada
// que a principal (meio pixel ímpar), em bg_line_pix[1].
static void ppu_renderBgLine(Ppu* ppu, int layer, int y, bool withSub) {
  const BgLayer* bg = &ppu->bgLayer[layer];
  const int mode = ppu->mode;
  const bool hires = mode == 5 || mode == 6;
  const bool opt = mode == 2 || mode == 4 || mode == 6;
  const bool mosaic = bg->mosaicEnabled && ppu->mosaicSize > 1;
  uint16_t* pixM = bg_line_pix[0][layer];
  uint8_t* priM = bg_line_pri[0][layer];
  uint16_t* pixS = bg_line_pix[1][layer];
  uint8_t* priS = bg_line_pri[1][layer];
  bg_sub_set[layer] = withSub ? 1 : 0;
  int ly0 = y;
  if(mosaic) ly0 -= (ly0 - ppu->mosaicStartLine) % ppu->mosaicSize;
  if(hires && ppu->interlace) {
    ly0 *= 2;
    ly0 += (ppu->evenFrame || bg->mosaicEnabled) ? 0 : 1;
  }
  ly0 += bg->vScroll;
  BgFetch f;
  f.lastKey = -1;
  for(int x = 0; x < 256; x++) {
    int base = x;
    if(mosaic) base -= base % ppu->mosaicSize;
    base += bg->hScroll;
    if(hires) {
      base *= 2;
      if(withSub) {
        // secundária: meio pixel par
        int lx = base, ly = ly0;
        if(opt) ppu_handleOPT(ppu, layer, &lx, &ly);
        lx &= 0x3ff;
        ly &= 0x3ff;
        const int key = (ly << 7) | (lx >> 3);
        if(key != f.lastKey) {
          f.lastKey = key;
          ppu_bgFetch(ppu, bg, layer, lx, ly, &f);
        }
        pixS[x] = f.rowPix[lx & 7];
        priS[x] = f.rowPri;
      }
      base += bg->mosaicEnabled ? 0 : 1;
    }
    int lx = base, ly = ly0;
    if(opt) ppu_handleOPT(ppu, layer, &lx, &ly);
    lx &= 0x3ff;
    ly &= 0x3ff;
    const int key = (ly << 7) | (lx >> 3);
    if(key != f.lastKey) {
      f.lastKey = key;
      ppu_bgFetch(ppu, bg, layer, lx, ly, &f);
    }
    pixM[x] = f.rowPix[lx & 7];
    priM[x] = f.rowPri;
  }
}

static void ppu_calculateMode7Starts(Ppu* ppu, int y) {
  // expand 13-bit values to signed values
  int hScroll = ((int16_t) (ppu->m7matrix[6] << 3)) >> 3;
  int vScroll = ((int16_t) (ppu->m7matrix[7] << 3)) >> 3;
  int xCenter = ((int16_t) (ppu->m7matrix[4] << 3)) >> 3;
  int yCenter = ((int16_t) (ppu->m7matrix[5] << 3)) >> 3;
  // do calculation
  int clippedH = hScroll - xCenter;
  int clippedV = vScroll - yCenter;
  clippedH = (clippedH & 0x2000) ? (clippedH | ~1023) : (clippedH & 1023);
  clippedV = (clippedV & 0x2000) ? (clippedV | ~1023) : (clippedV & 1023);
  if(ppu->bgLayer[0].mosaicEnabled && ppu->mosaicSize > 1) {
    y -= (y - ppu->mosaicStartLine) % ppu->mosaicSize;
  }
  uint8_t ry = ppu->m7yFlip ? 255 - y : y;
  ppu->m7startX = (
    ((ppu->m7matrix[0] * clippedH) & ~63) +
    ((ppu->m7matrix[1] * ry) & ~63) +
    ((ppu->m7matrix[1] * clippedV) & ~63) +
    (xCenter << 8)
  );
  ppu->m7startY = (
    ((ppu->m7matrix[2] * clippedH) & ~63) +
    ((ppu->m7matrix[3] * ry) & ~63) +
    ((ppu->m7matrix[3] * clippedV) & ~63) +
    (yCenter << 8)
  );
}

static uint8_t ppu_getPixelForMode7Raw(Ppu* ppu, int x) {
  uint8_t rx = ppu->m7xFlip ? 255 - x : x;
  int xPos = (ppu->m7startX + ppu->m7matrix[0] * rx) >> 8;
  int yPos = (ppu->m7startY + ppu->m7matrix[2] * rx) >> 8;
  bool outsideMap = xPos < 0 || xPos >= 1024 || yPos < 0 || yPos >= 1024;
  xPos &= 0x3ff;
  yPos &= 0x3ff;
  if(!ppu->m7largeField) outsideMap = false;
  uint8_t tile = outsideMap ? 0 : ppu->vram[(yPos >> 3) * 128 + (xPos >> 3)] & 0xff;
  uint8_t pixel = outsideMap && !ppu->m7charFill ? 0 : ppu->vram[tile * 64 + (yPos & 7) * 8 + (xPos & 7)] >> 8;
  return pixel;
}

static bool ppu_getWindowState(Ppu* ppu, int layer, int x) {
  if(!ppu->windowLayer[layer].window1enabled && !ppu->windowLayer[layer].window2enabled) {
    return false;
  }
  if(ppu->windowLayer[layer].window1enabled && !ppu->windowLayer[layer].window2enabled) {
    bool test = x >= ppu->window1left && x <= ppu->window1right;
    return ppu->windowLayer[layer].window1inversed ? !test : test;
  }
  if(!ppu->windowLayer[layer].window1enabled && ppu->windowLayer[layer].window2enabled) {
    bool test = x >= ppu->window2left && x <= ppu->window2right;
    return ppu->windowLayer[layer].window2inversed ? !test : test;
  }
  bool test1 = x >= ppu->window1left && x <= ppu->window1right;
  bool test2 = x >= ppu->window2left && x <= ppu->window2right;
  if(ppu->windowLayer[layer].window1inversed) test1 = !test1;
  if(ppu->windowLayer[layer].window2inversed) test2 = !test2;
  switch(ppu->windowLayer[layer].maskLogic) {
    case 0: return test1 || test2;
    case 1: return test1 && test2;
    case 2: return test1 != test2;
    case 3: return test1 == test2;
  }
  return false;
}

static void ppu_evaluateSprites(Ppu* ppu, int line) {
  // TODO: rectangular sprites
  uint8_t index = ppu->objPriority ? (ppu->oamAdr & 0xfe) : 0;
  int spritesFound = 0;
  int tilesFound = 0;
  uint8_t foundSprites[32] = {};
  // iterate over oam to find sprites in range
  for(int i = 0; i < 128; i++) {
    uint8_t y = ppu->oam[index] >> 8;
    // check if the sprite is on this line and get the sprite size
    uint8_t row = line - y;
    int spriteSize = spriteSizes[ppu->objSize][(ppu->highOam[index >> 3] >> ((index & 7) + 1)) & 1];
    int spriteHeight = ppu->objInterlace ? spriteSize / 2 : spriteSize;
    if(row < spriteHeight) {
      // in y-range, get the x location, using the high bit as well
      int x = ppu->oam[index] & 0xff;
      x |= ((ppu->highOam[index >> 3] >> (index & 7)) & 1) << 8;
      if(x > 255) x -= 512;
      // if in x-range, record
      if(x > -spriteSize || x == -256) {
        // break if we found 32 sprites already
        spritesFound++;
        if(spritesFound > 32) {
          ppu->rangeOver = true;
          spritesFound = 32;
          break;
        }
        foundSprites[spritesFound - 1] = index;
      }
    }
    index += 2;
  }
  // iterate over found sprites backwards to fetch max 34 tile slivers
  for(int i = spritesFound; i > 0; i--) {
    index = foundSprites[i - 1];
    uint8_t y = ppu->oam[index] >> 8;
    uint8_t row = line - y;
    int spriteSize = spriteSizes[ppu->objSize][(ppu->highOam[index >> 3] >> ((index & 7) + 1)) & 1];
    int x = ppu->oam[index] & 0xff;
    x |= ((ppu->highOam[index >> 3] >> (index & 7)) & 1) << 8;
    if(x > 255) x -= 512;
    if(x > -spriteSize) {
      // update row according to obj-interlace
      if(ppu->objInterlace) row = row * 2 + (ppu->evenFrame ? 0 : 1);
      // get some data for the sprite and y-flip row if needed
      int tile = ppu->oam[index + 1] & 0xff;
      int palette = (ppu->oam[index + 1] & 0xe00) >> 9;
      bool hFlipped = ppu->oam[index + 1] & 0x4000;
      if(ppu->oam[index + 1] & 0x8000) row = spriteSize - 1 - row;
      // fetch all tiles in x-range
      for(int col = 0; col < spriteSize; col += 8) {
        if(col + x > -8 && col + x < 256) {
          // break if we found > 34 8*1 slivers already
          tilesFound++;
          if(tilesFound > 34) {
            ppu->timeOver = true;
            break;
          }
          // figure out which tile this uses, looping within 16x16 pages, and get it's data
          int usedCol = hFlipped ? spriteSize - 1 - col : col;
          uint8_t usedTile = (((tile >> 4) + (row / 8)) << 4) | (((tile & 0xf) + (usedCol / 8)) & 0xf);
          uint16_t objAdr = (ppu->oam[index + 1] & 0x100) ? ppu->objTileAdr2 : ppu->objTileAdr1;
          uint16_t plane1 = ppu->vram[(objAdr + usedTile * 16 + (row & 0x7)) & 0x7fff];
          uint16_t plane2 = ppu->vram[(objAdr + usedTile * 16 + 8 + (row & 0x7)) & 0x7fff];
          // go over each pixel
          for(int px = 0; px < 8; px++) {
            int shift = hFlipped ? px : 7 - px;
            int pixel = (plane1 >> shift) & 1;
            pixel |= ((plane1 >> (8 + shift)) & 1) << 1;
            pixel |= ((plane2 >> shift) & 1) << 2;
            pixel |= ((plane2 >> (8 + shift)) & 1) << 3;
            // draw it in the buffer if there is a pixel here
            int screenCol = col + x + px;
            if(pixel > 0 && screenCol >= 0 && screenCol < 256) {
              ppu->objPixelBuffer[screenCol] = 0x80 + 16 * palette + pixel;
              ppu->objPriorityBuffer[screenCol] = (ppu->oam[index + 1] & 0x3000) >> 12;
            }
          }
        }
      }
      if(tilesFound > 34) break; // break out of sprite-loop if max tiles found
    }
  }
}

static uint16_t ppu_getVramRemap(Ppu* ppu) {
  uint16_t adr = ppu->vramPointer;
  switch(ppu->vramRemapMode) {
    case 0: return adr;
    case 1: return (adr & 0xff00) | ((adr & 0xe0) >> 5) | ((adr & 0x1f) << 3);
    case 2: return (adr & 0xfe00) | ((adr & 0x1c0) >> 6) | ((adr & 0x3f) << 3);
    case 3: return (adr & 0xfc00) | ((adr & 0x380) >> 7) | ((adr & 0x7f) << 3);
  }
  return adr;
}

void ppu_latchHV(Ppu* ppu) {
  PPU_ESPERA();
  ppu->hCount = ppu->snes->hPos / 4;
  ppu->vCount = ppu->snes->vPos;
  ppu->countersLatched = true;
}

uint8_t ppu_read(Ppu* ppu, uint8_t adr) {
  PPU_ESPERA();
  switch(adr) {
    case 0x04: case 0x14: case 0x24:
    case 0x05: case 0x15: case 0x25:
    case 0x06: case 0x16: case 0x26:
    case 0x08: case 0x18: case 0x28:
    case 0x09: case 0x19: case 0x29:
    case 0x0a: case 0x1a: case 0x2a: {
      return ppu->ppu1openBus;
    }
    case 0x34:
    case 0x35:
    case 0x36: {
      int result = ppu->m7matrix[0] * (ppu->m7matrix[1] >> 8);
      ppu->ppu1openBus = (result >> (8 * (adr - 0x34))) & 0xff;
      return ppu->ppu1openBus;
    }
    case 0x37: {
      if(ppu->snes->ppuLatch) {
        ppu_latchHV(ppu);
      }
      return ppu->snes->openBus;
    }
    case 0x38: {
      uint8_t ret = 0;
      if(ppu->oamInHigh) {
        ret = ppu->highOam[((ppu->oamAdr & 0xf) << 1) | ppu->oamSecondWrite];
        if(ppu->oamSecondWrite) {
          ppu->oamAdr++;
          if(ppu->oamAdr == 0) ppu->oamInHigh = false;
        }
      } else {
        if(!ppu->oamSecondWrite) {
          ret = ppu->oam[ppu->oamAdr] & 0xff;
        } else {
          ret = ppu->oam[ppu->oamAdr++] >> 8;
          if(ppu->oamAdr == 0) ppu->oamInHigh = true;
        }
      }
      ppu->oamSecondWrite = !ppu->oamSecondWrite;
      ppu->ppu1openBus = ret;
      return ret;
    }
    case 0x39: {
      uint16_t val = ppu->vramReadBuffer;
      if(!ppu->vramIncrementOnHigh) {
        ppu->vramReadBuffer = ppu->vram[ppu_getVramRemap(ppu) & 0x7fff];
        ppu->vramPointer += ppu->vramIncrement;
      }
      ppu->ppu1openBus = val & 0xff;
      return val & 0xff;
    }
    case 0x3a: {
      uint16_t val = ppu->vramReadBuffer;
      if(ppu->vramIncrementOnHigh) {
        ppu->vramReadBuffer = ppu->vram[ppu_getVramRemap(ppu) & 0x7fff];
        ppu->vramPointer += ppu->vramIncrement;
      }
      ppu->ppu1openBus = val >> 8;
      return val >> 8;
    }
    case 0x3b: {
      uint8_t ret = 0;
      if(!ppu->cgramSecondWrite) {
        ret = ppu->cgram[ppu->cgramPointer] & 0xff;
      } else {
        ret = ((ppu->cgram[ppu->cgramPointer++] >> 8) & 0x7f) | (ppu->ppu2openBus & 0x80);
      }
      ppu->cgramSecondWrite = !ppu->cgramSecondWrite;
      ppu->ppu2openBus = ret;
      return ret;
    }
    case 0x3c: {
      uint8_t val = 0;
      if(ppu->hCountSecond) {
        val = ((ppu->hCount >> 8) & 1) | (ppu->ppu2openBus & 0xfe);
      } else {
        val = ppu->hCount & 0xff;
      }
      ppu->hCountSecond = !ppu->hCountSecond;
      ppu->ppu2openBus = val;
      return val;
    }
    case 0x3d: {
      uint8_t val = 0;
      if(ppu->vCountSecond) {
        val = ((ppu->vCount >> 8) & 1) | (ppu->ppu2openBus & 0xfe);
      } else {
        val = ppu->vCount & 0xff;
      }
      ppu->vCountSecond = !ppu->vCountSecond;
      ppu->ppu2openBus = val;
      return val;
    }
    case 0x3e: {
      uint8_t val = 0x1; // ppu1 version (4 bit)
      val |= ppu->ppu1openBus & 0x10;
      val |= ppu->rangeOver << 6;
      val |= ppu->timeOver << 7;
      ppu->ppu1openBus = val;
      return val;
    }
    case 0x3f: {
      uint8_t val = 0x3; // ppu2 version (4 bit)
      val |= ppu->snes->palTiming << 4; // ntsc/pal
      val |= ppu->ppu2openBus & 0x20;
      val |= ppu->countersLatched << 6;
      val |= ppu->evenFrame << 7;
      if(ppu->snes->ppuLatch) {
        ppu->countersLatched = false;
        ppu->hCountSecond = false;
        ppu->vCountSecond = false;
      }
      ppu->ppu2openBus = val;
      return val;
    }
    default: {
      return ppu->snes->openBus;
    }
  }
}

void ppu_write(Ppu* ppu, uint8_t adr, uint8_t val) {
  PPU_ESPERA();
  switch(adr) {
    case 0x00: {
      // TODO: oam address reset when written on first line of vblank, (and when forced blank is disabled?)
      ppu->brightness = val & 0xf;
      bright_now = bright_lut[ppu->brightness];
      ppu->forcedBlank = val & 0x80;
      break;
    }
    case 0x01: {
      ppu->objSize = val >> 5;
      ppu->objTileAdr1 = (val & 7) << 13;
      ppu->objTileAdr2 = ppu->objTileAdr1 + (((val & 0x18) + 8) << 9);
      break;
    }
    case 0x02: {
      ppu->oamAdr = val;
      ppu->oamAdrWritten = ppu->oamAdr;
      ppu->oamInHigh = ppu->oamInHighWritten;
      ppu->oamSecondWrite = false;
      break;
    }
    case 0x03: {
      ppu->objPriority = val & 0x80;
      ppu->oamInHigh = val & 1;
      ppu->oamInHighWritten = ppu->oamInHigh;
      ppu->oamAdr = ppu->oamAdrWritten;
      ppu->oamSecondWrite = false;
      break;
    }
    case 0x04: {
      if(ppu->oamInHigh) {
        ppu->highOam[((ppu->oamAdr & 0xf) << 1) | ppu->oamSecondWrite] = val;
        if(ppu->oamSecondWrite) {
          ppu->oamAdr++;
          if(ppu->oamAdr == 0) ppu->oamInHigh = false;
        }
      } else {
        if(!ppu->oamSecondWrite) {
          ppu->oamBuffer = val;
        } else {
          ppu->oam[ppu->oamAdr++] = (val << 8) | ppu->oamBuffer;
          if(ppu->oamAdr == 0) ppu->oamInHigh = true;
        }
      }
      ppu->oamSecondWrite = !ppu->oamSecondWrite;
      break;
    }
    case 0x05: {
      ppu->mode = val & 0x7;
      ppu->bg3priority = val & 0x8;
      ppu->bgLayer[0].bigTiles = val & 0x10;
      ppu->bgLayer[1].bigTiles = val & 0x20;
      ppu->bgLayer[2].bigTiles = val & 0x40;
      ppu->bgLayer[3].bigTiles = val & 0x80;
      break;
    }
    case 0x06: {
      // TODO: mosaic line reset specifics
      ppu->bgLayer[0].mosaicEnabled = val & 0x1;
      ppu->bgLayer[1].mosaicEnabled = val & 0x2;
      ppu->bgLayer[2].mosaicEnabled = val & 0x4;
      ppu->bgLayer[3].mosaicEnabled = val & 0x8;
      ppu->mosaicSize = (val >> 4) + 1;
      ppu->mosaicStartLine = ppu->snes->vPos;
      break;
    }
    case 0x07:
    case 0x08:
    case 0x09:
    case 0x0a: {
      ppu->bgLayer[adr - 7].tilemapWider = val & 0x1;
      ppu->bgLayer[adr - 7].tilemapHigher = val & 0x2;
      ppu->bgLayer[adr - 7].tilemapAdr = (val & 0xfc) << 8;
      break;
    }
    case 0x0b: {
      ppu->bgLayer[0].tileAdr = (val & 0xf) << 12;
      ppu->bgLayer[1].tileAdr = (val & 0xf0) << 8;
      break;
    }
    case 0x0c: {
      ppu->bgLayer[2].tileAdr = (val & 0xf) << 12;
      ppu->bgLayer[3].tileAdr = (val & 0xf0) << 8;
      break;
    }
    case 0x0d: {
      ppu->m7matrix[6] = ((val << 8) | ppu->m7prev) & 0x1fff;
      ppu->m7prev = val;
      // fallthrough to normal layer BG-HOFS
    }
    case 0x0f:
    case 0x11:
    case 0x13: {
      ppu->bgLayer[(adr - 0xd) / 2].hScroll = ((val << 8) | (ppu->scrollPrev & 0xf8) | (ppu->scrollPrev2 & 0x7)) & 0x3ff;
      ppu->scrollPrev = val;
      ppu->scrollPrev2 = val;
      break;
    }
    case 0x0e: {
      ppu->m7matrix[7] = ((val << 8) | ppu->m7prev) & 0x1fff;
      ppu->m7prev = val;
      // fallthrough to normal layer BG-VOFS
    }
    case 0x10:
    case 0x12:
    case 0x14: {
      ppu->bgLayer[(adr - 0xe) / 2].vScroll = ((val << 8) | ppu->scrollPrev) & 0x3ff;
      ppu->scrollPrev = val;
      break;
    }
    case 0x15: {
      if((val & 3) == 0) {
        ppu->vramIncrement = 1;
      } else if((val & 3) == 1) {
        ppu->vramIncrement = 32;
      } else {
        ppu->vramIncrement = 128;
      }
      ppu->vramRemapMode = (val & 0xc) >> 2;
      ppu->vramIncrementOnHigh = val & 0x80;
      break;
    }
    case 0x16: {
      ppu->vramPointer = (ppu->vramPointer & 0xff00) | val;
      ppu->vramReadBuffer = ppu->vram[ppu_getVramRemap(ppu) & 0x7fff];
      break;
    }
    case 0x17: {
      ppu->vramPointer = (ppu->vramPointer & 0x00ff) | (val << 8);
      ppu->vramReadBuffer = ppu->vram[ppu_getVramRemap(ppu) & 0x7fff];
      break;
    }
    case 0x18: {
      uint16_t vramAdr = ppu_getVramRemap(ppu);
	  if (ppu->forcedBlank || ppu->snes->inVblank) { // TODO: also cgram and oam?
		ppu->vram[vramAdr & 0x7fff] = (ppu->vram[vramAdr & 0x7fff] & 0xff00) | val;
	  }
      if(!ppu->vramIncrementOnHigh) ppu->vramPointer += ppu->vramIncrement;
      break;
    }
    case 0x19: {
      uint16_t vramAdr = ppu_getVramRemap(ppu);
	  if (ppu->forcedBlank || ppu->snes->inVblank) {
		ppu->vram[vramAdr & 0x7fff] = (ppu->vram[vramAdr & 0x7fff] & 0x00ff) | (val << 8);
	  }
      if(ppu->vramIncrementOnHigh) ppu->vramPointer += ppu->vramIncrement;
      break;
    }
    case 0x1a: {
      ppu->m7largeField = val & 0x80;
      ppu->m7charFill = val & 0x40;
      ppu->m7yFlip = val & 0x2;
      ppu->m7xFlip = val & 0x1;
      break;
    }
    case 0x1b:
    case 0x1c:
    case 0x1d:
    case 0x1e: {
      ppu->m7matrix[adr - 0x1b] = (val << 8) | ppu->m7prev;
      ppu->m7prev = val;
      break;
    }
    case 0x1f:
    case 0x20: {
      ppu->m7matrix[adr - 0x1b] = ((val << 8) | ppu->m7prev) & 0x1fff;
      ppu->m7prev = val;
      break;
    }
    case 0x21: {
      ppu->cgramPointer = val;
      ppu->cgramSecondWrite = false;
      break;
    }
    case 0x22: {
      if(!ppu->cgramSecondWrite) {
        ppu->cgramBuffer = val;
      } else {
        ppu->cgram[ppu->cgramPointer++] = (val << 8) | ppu->cgramBuffer;
      }
      ppu->cgramSecondWrite = !ppu->cgramSecondWrite;
      break;
    }
    case 0x23:
    case 0x24:
    case 0x25: {
      ppu->windowLayer[(adr - 0x23) * 2].window1inversed = val & 0x1;
      ppu->windowLayer[(adr - 0x23) * 2].window1enabled = val & 0x2;
      ppu->windowLayer[(adr - 0x23) * 2].window2inversed = val & 0x4;
      ppu->windowLayer[(adr - 0x23) * 2].window2enabled = val & 0x8;
      ppu->windowLayer[(adr - 0x23) * 2 + 1].window1inversed = val & 0x10;
      ppu->windowLayer[(adr - 0x23) * 2 + 1].window1enabled = val & 0x20;
      ppu->windowLayer[(adr - 0x23) * 2 + 1].window2inversed = val & 0x40;
      ppu->windowLayer[(adr - 0x23) * 2 + 1].window2enabled = val & 0x80;
      break;
    }
    case 0x26: {
      ppu->window1left = val;
      break;
    }
    case 0x27: {
      ppu->window1right = val;
      break;
    }
    case 0x28: {
      ppu->window2left = val;
      break;
    }
    case 0x29: {
      ppu->window2right = val;
      break;
    }
    case 0x2a: {
      ppu->windowLayer[0].maskLogic = val & 0x3;
      ppu->windowLayer[1].maskLogic = (val >> 2) & 0x3;
      ppu->windowLayer[2].maskLogic = (val >> 4) & 0x3;
      ppu->windowLayer[3].maskLogic = (val >> 6) & 0x3;
      break;
    }
    case 0x2b: {
      ppu->windowLayer[4].maskLogic = val & 0x3;
      ppu->windowLayer[5].maskLogic = (val >> 2) & 0x3;
      break;
    }
    case 0x2c: {
      ppu->layer[0].mainScreenEnabled = val & 0x1;
      ppu->layer[1].mainScreenEnabled = val & 0x2;
      ppu->layer[2].mainScreenEnabled = val & 0x4;
      ppu->layer[3].mainScreenEnabled = val & 0x8;
      ppu->layer[4].mainScreenEnabled = val & 0x10;
      break;
    }
    case 0x2d: {
      ppu->layer[0].subScreenEnabled = val & 0x1;
      ppu->layer[1].subScreenEnabled = val & 0x2;
      ppu->layer[2].subScreenEnabled = val & 0x4;
      ppu->layer[3].subScreenEnabled = val & 0x8;
      ppu->layer[4].subScreenEnabled = val & 0x10;
      break;
    }
    case 0x2e: {
      ppu->layer[0].mainScreenWindowed = val & 0x1;
      ppu->layer[1].mainScreenWindowed = val & 0x2;
      ppu->layer[2].mainScreenWindowed = val & 0x4;
      ppu->layer[3].mainScreenWindowed = val & 0x8;
      ppu->layer[4].mainScreenWindowed = val & 0x10;
      break;
    }
    case 0x2f: {
      ppu->layer[0].subScreenWindowed = val & 0x1;
      ppu->layer[1].subScreenWindowed = val & 0x2;
      ppu->layer[2].subScreenWindowed = val & 0x4;
      ppu->layer[3].subScreenWindowed = val & 0x8;
      ppu->layer[4].subScreenWindowed = val & 0x10;
      break;
    }
    case 0x30: {
      ppu->directColor = val & 0x1;
      ppu->addSubscreen = val & 0x2;
      ppu->preventMathMode = (val & 0x30) >> 4;
      ppu->clipMode = (val & 0xc0) >> 6;
      break;
    }
    case 0x31: {
      ppu->subtractColor = val & 0x80;
      ppu->halfColor = val & 0x40;
      for(int i = 0; i < 6; i++) {
        ppu->mathEnabled[i] = val & (1 << i);
      }
      break;
    }
    case 0x32: {
      if(val & 0x80) ppu->fixedColorB = val & 0x1f;
      if(val & 0x40) ppu->fixedColorG = val & 0x1f;
      if(val & 0x20) ppu->fixedColorR = val & 0x1f;
      break;
    }
    case 0x33: {
      ppu->interlace = val & 0x1;
      ppu->objInterlace = val & 0x2;
      ppu->overscan = val & 0x4;
      ppu->pseudoHires = val & 0x8;
      ppu->m7extBg = val & 0x40;
      break;
    }
    default: {
      break;
    }
  }
}

// RH-Emu (Prompt 9B, D-177): a imagem no tamanho de verdade. 256 de largura quando nenhuma linha do quadro é de
// alta resolução (modos 5 e 6; nas outras os dois meios pixels são iguais), 512 quando alguma é; 224 ou 239 linhas, o
// dobro só com entrelaçado. Mesmos pixels da ppu_putPixels, sem as bordas pretas nem as linhas repetidas.
void ppu_putPixelsVar(Ppu* ppu, uint8_t* pixels, int* width, int* height) {
  PPU_ESPERA();
  const int lines = ppu->frameOverscan ? 239 : 224;
  const bool inter = ppu->frameInterlace;
  bool hires = false;
  for(int y = 0; y < lines && !hires; y++) {
    if(inter) hires = line_hires[y] || line_hires[y + 239];
    else hires = line_hires[y + (ppu->evenFrame ? 0 : 239)];
  }
  const int w = hires ? 512 : 256;
  *width = w;
  *height = inter ? lines * 2 : lines;
  uint32_t* out = (uint32_t*) pixels;
  for(int y = 0; y < lines; y++) {
    int y1 = y, y2 = y + 239;
    if(!inter) {
      y1 = y + (ppu->evenFrame ? 0 : 239);
      y2 = y1;
    }
    for(int k = 0; k < (inter ? 2 : 1); k++) {
      const uint32_t* src = (const uint32_t*) &ppu->pixelBuffer[(k ? y2 : y1) * 2048];
      if(hires) {
        memcpy(out, src, 2048);
      } else {
        for(int x = 0; x < 256; x++) out[x] = src[x * 2 + 1];
      }
      out += w;
    }
  }
}

void ppu_putPixels(Ppu* ppu, uint8_t* pixels) {
  PPU_ESPERA();
  for(int y = 0; y < (ppu->frameOverscan ? 239 : 224); y++) {
    int dest = y * 2 + (ppu->frameOverscan ? 2 : 16);
    int y1 = y, y2 = y + 239;
    if(!ppu->frameInterlace) {
      y1 = y + (ppu->evenFrame ? 0 : 239);
      y2 = y1;
    }
    memcpy(pixels + (dest * 2048), &ppu->pixelBuffer[y1 * 2048], 2048);
    memcpy(pixels + ((dest + 1) * 2048), &ppu->pixelBuffer[y2 * 2048], 2048);
  }
  // clear top 2 lines, and following 14 and last 16 lines if not overscanning
  memset(pixels, 0, 2048 * 2);
  if(!ppu->frameOverscan) {
    memset(pixels + (2 * 2048), 0, 2048 * 14);
    memset(pixels + (464 * 2048), 0, 2048 * 16);
  }
}
