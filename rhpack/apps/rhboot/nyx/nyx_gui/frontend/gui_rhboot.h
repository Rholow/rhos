/*
 * RH Boot: tela inicial do RH Boot, por cima do Nyx do hekate.
 * Licença: GPLv2, como o hekate.
 */

#ifndef _GUI_RHBOOT_H_
#define _GUI_RHBOOT_H_

#include <bdk.h>
#include <libs/lvgl/lvgl.h>

// Cria a tela do RH Boot por cima do menu do Nyx (chamado no fim de _nyx_main_menu).
void rhboot_create_screen(lv_theme_t *th);

// Botões do Joy-Con. Devolve true quando a tela do RH Boot tratou a leitura
// (o cursor virtual do Nyx não anda nesse caso).
bool rhboot_jc_input(jc_gamepad_rpt_t *jc, lv_obj_t *cursor);

// Converte texto UTF-8 (com acentos do português) para os códigos da fonte rhboot_pt.
const char *rh_pt(const char *txt);

#endif
