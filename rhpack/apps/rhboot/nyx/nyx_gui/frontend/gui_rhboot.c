/*
 * RH Boot: tela inicial do RH Boot, por cima do Nyx do hekate.
 *
 * Topo: logo e nome à esquerda, hora e bateria à direita.
 * Meio: cartões "NAND original" e "Entrar na emuNAND" (ou "Criar emuNAND").
 * Embaixo: caixa "Usar padrão" e botão "Avançado". Rodapé: botões do Joy-Con e versão.
 *
 * As entradas são achadas pelo nome no bootloader/hekate_ipl.ini e iniciadas como o botão
 * "Launch" do Nyx faz (nyx_launch_entry -> _launch_hos). Nada aqui grava no microSD.
 *
 * Licença: GPLv2, como o hekate. Baseado no Nyx (CTCaer e colaboradores).
 */

#include <stdlib.h>
#include <string.h>

#include <bdk.h>
#include <libs/fatfs/ff.h>
#include <libs/lvgl/lvgl.h>

#include "gui.h"
#include "gui_rhboot.h"
#include "fe_emummc_tools.h"
#include "rhboot_tema.h"

extern lv_font_t rhboot_pt_20;
extern lv_font_t rhboot_pt_30;

#define COR(x) LV_COLOR_HEX(x)

// Nomes das entradas no bootloader/hekate_ipl.ini (rhpack/sd-overlay).
#define ENTRADA_NAND     "NAND original"
#define ENTRADA_EMUNAND  "emuNAND"
#define ARQ_INI          "bootloader/hekate_ipl.ini"
#define ARQ_VERSAO       "rhpack/version.json"

enum { CARTAO_NAND = 0, CARTAO_EMU = 1 };
enum { TELA_INICIAL = 0, TELA_AVANCADO, TELA_AVISO };

// Direções do direcional/analógico, juntas com os botões (bits 0..23).
#define DIR_ESQ   BIT(24)
#define DIR_DIR   BIT(25)
#define DIR_CIMA  BIT(26)
#define DIR_BAIXO BIT(27)

#define BTN_A     BIT(3)
#define BTN_B     BIT(2)
#define BTN_X     BIT(1)
#define BTN_MAIS  BIT(9)
#define BTN_MENOS BIT(8)

typedef struct _rhboot_ctx_t
{
	bool ativo;
	int  tela;
	int  sel;
	bool tem_emummc;
	bool ini_ok;
	u32  idx_nand;      // posição da entrada no ini (1..), 0 = não achada
	u32  idx_emu;
	lv_obj_t *raiz;
	lv_obj_t *cartao[2];
	lv_obj_t *cb_padrao;
	lv_obj_t *cb_caixa;
	lv_obj_t *popup;
	lv_obj_t *lbl_hora;
	lv_obj_t *lbl_bateria;
	lv_task_t *task_status;
	lv_obj_t *ocultos[16];
	u32  n_ocultos;
	u32  botoes_ant;
	bool primeira_leitura;
	char versao[24];
} rhboot_ctx_t;

static rhboot_ctx_t rh;

static lv_style_t st_fundo, st_linha, st_logo, st_logo_txt, st_nome;
static lv_style_t st_cartao, st_cartao_sel, st_cartao_toque;
static lv_style_t st_icone, st_titulo, st_sub;
static lv_style_t st_botao, st_botao_toque, st_botao_txt;
static lv_style_t st_chip, st_chip_txt, st_rodape;
static lv_style_t st_cb_bg, st_cb_box;
static lv_style_t st_painel, st_item_sel, st_item_toque;

/* ------------------------------------------------------------------ texto */

// Ordem igual a LETRAS de rhboot_fonte.py: código 0x80 + índice.
static const u8 rh_pt_letras[] = {
	0xE1, 0xE0, 0xE2, 0xE3, 0xE9, 0xEA, 0xED, 0xF3, 0xF4, 0xF5, 0xFA, 0xE7, // áàâãéêíóôõúç
	0xC1, 0xC0, 0xC2, 0xC3, 0xC9, 0xCA, 0xCD, 0xD3, 0xD4, 0xD5, 0xDA, 0xC7, // ÁÀÂÃÉÊÍÓÔÕÚÇ
	0xE8                                                                    // è
};

const char *rh_pt(const char *txt)
{
	static char buf[4][256];
	static u32 vez = 0;
	char *out = buf[vez++ & 3];
	u32 j = 0;

	for (u32 i = 0; txt[i] && j < sizeof(buf[0]) - 1; i++)
	{
		u8 c = txt[i];
		// Letra latina em UTF-8 (0xC3 0x80..0xBF). Os símbolos do hekate (0xC0..0xF1
		// sozinhos) nunca vêm seguidos de 0x80..0xBF, então passam sem mudança.
		if (c == 0xC3 && ((u8)txt[i + 1] & 0xC0) == 0x80)
		{
			u8 cp = 0xC0 | ((u8)txt[i + 1] & 0x3F);
			char r = '?';
			for (u32 k = 0; k < sizeof(rh_pt_letras); k++)
			{
				if (rh_pt_letras[k] == cp)
				{
					r = (char)(0x80 + k);
					break;
				}
			}
			out[j++] = r;
			i++;
		}
		else
			out[j++] = c;
	}
	out[j] = 0;

	return out;
}

/* ----------------------------------------------------------- microSD */

static void _ler_ini()
{
	rh.idx_nand = 0;
	rh.idx_emu = 0;

	LIST_INIT(secoes);
	rh.ini_ok = !ini_parse(&secoes, ARQ_INI, false);
	if (!rh.ini_ok)
		return;

	// Mesma contagem do botão "Launch" do Nyx e do autoboot do bootloader:
	// só seções [ ], sem o [config].
	u32 idx = 1;
	LIST_FOREACH_ENTRY(ini_sec_t, sec, &secoes, link)
	{
		if (!strcmp(sec->name, "config") || sec->type != INI_CHOICE)
			continue;

		if (!rh.idx_nand && !strcmp(sec->name, ENTRADA_NAND))
			rh.idx_nand = idx;
		else if (!rh.idx_emu && !strcmp(sec->name, ENTRADA_EMUNAND))
			rh.idx_emu = idx;

		idx++;
	}

	ini_free(&secoes);
}

static bool _tem_emummc()
{
	// Como o Nyx: emuMMC/emummc.ini com enabled diferente de 0.
	emummc_cfg_t emu;
	load_emummc_cfg(&emu);

	bool ok = emu.enabled != 0;

	// emuMMC em arquivo: o bootloader precisa de <path>/eMMC/00 (emummc_storage_init_mmc).
	if (ok && !emu.sector && emu.path)
	{
		char *caminho = (char *)malloc(strlen(emu.path) + 16);
		s_printf(caminho, "%s/eMMC/00", emu.path);
		if (f_stat(caminho, NULL))
			ok = false;
		free(caminho);
	}

	free(emu.path);
	free(emu.nintendo_path);

	return ok;
}

static void _ler_versao()
{
	strcpy(rh.versao, "?");

	FIL f;
	if (f_open(&f, ARQ_VERSAO, FA_READ))
		return;

	char buf[256];
	UINT lidos = 0;
	f_read(&f, buf, sizeof(buf) - 1, &lidos);
	f_close(&f);
	buf[lidos] = 0;

	// Procura "versao": "x.y" sem precisar de um leitor de JSON.
	char *p = strstr(buf, "\"versao\"");
	if (!p)
		return;
	p = strchr(p + 8, ':');
	if (!p)
		return;
	p = strchr(p, '"');
	if (!p)
		return;
	p++;

	u32 j = 0;
	while (*p && *p != '"' && j < sizeof(rh.versao) - 1)
	{
		char c = *p++;
		if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '-')
			rh.versao[j++] = c;
	}
	if (j)
		rh.versao[j] = 0;
}

/* ------------------------------------------------------------- estilos */

static void _estilos()
{
	lv_style_copy(&st_fundo, &lv_style_plain);
	st_fundo.body.main_color = COR(RH_COR_FUNDO);
	st_fundo.body.grad_color = st_fundo.body.main_color;

	lv_style_copy(&st_linha, &lv_style_plain);
	st_linha.body.main_color = COR(RH_COR_LINHA);
	st_linha.body.grad_color = st_linha.body.main_color;

	lv_style_copy(&st_logo, &lv_style_plain);
	st_logo.body.main_color = COR(RH_COR_DESTAQUE);
	st_logo.body.grad_color = st_logo.body.main_color;
	st_logo.body.radius = RH_LOGO_RAIO;

	lv_style_copy(&st_logo_txt, &lv_style_plain);
	st_logo_txt.text.color = COR(RH_COR_TEXTO_ESCURO);
	st_logo_txt.text.font = &interui_20;
	st_logo_txt.text.letter_space = 1;

	lv_style_copy(&st_nome, &lv_style_plain);
	st_nome.text.color = COR(RH_COR_TEXTO);
	st_nome.text.font = &interui_30;
	st_nome.text.letter_space = 1;

	lv_style_copy(&st_cartao, &lv_style_plain);
	st_cartao.body.main_color = COR(RH_COR_CARTAO);
	st_cartao.body.grad_color = st_cartao.body.main_color;
	st_cartao.body.radius = 16;
	st_cartao.body.border.color = COR(RH_COR_BORDA);
	st_cartao.body.border.width = 2;
	st_cartao.body.border.opa = LV_OPA_COVER;

	lv_style_copy(&st_cartao_sel, &st_cartao);
	st_cartao_sel.body.main_color = COR(RH_COR_CARTAO_SEL);
	st_cartao_sel.body.grad_color = st_cartao_sel.body.main_color;
	st_cartao_sel.body.border.color = COR(RH_COR_DESTAQUE);
	st_cartao_sel.body.border.width = 4;

	lv_style_copy(&st_cartao_toque, &st_cartao_sel);
	st_cartao_toque.body.main_color = COR(RH_COR_CARTAO_TOQUE);
	st_cartao_toque.body.grad_color = st_cartao_toque.body.main_color;

	lv_style_copy(&st_icone, &lv_style_plain);
	st_icone.text.color = COR(RH_COR_DESTAQUE);
	st_icone.text.font = &hekate_symbol_120;

	lv_style_copy(&st_titulo, &lv_style_plain);
	st_titulo.text.color = COR(RH_COR_TEXTO);
	st_titulo.text.font = &interui_30;
	st_titulo.text.letter_space = 1;

	lv_style_copy(&st_sub, &lv_style_plain);
	st_sub.text.color = COR(RH_COR_TEXTO_2);
	st_sub.text.font = &interui_20;
	st_sub.text.letter_space = 1;

	lv_style_copy(&st_botao, &lv_style_plain);
	st_botao.body.main_color = COR(RH_COR_BOTAO);
	st_botao.body.grad_color = st_botao.body.main_color;
	st_botao.body.radius = 12;
	st_botao.body.border.color = COR(RH_COR_BORDA);
	st_botao.body.border.width = 2;
	st_botao.body.border.opa = LV_OPA_COVER;

	lv_style_copy(&st_botao_toque, &st_botao);
	st_botao_toque.body.main_color = COR(RH_COR_BOTAO_TOQUE);
	st_botao_toque.body.grad_color = st_botao_toque.body.main_color;
	st_botao_toque.body.border.color = COR(RH_COR_DESTAQUE);

	lv_style_copy(&st_botao_txt, &st_sub);
	st_botao_txt.text.color = COR(RH_COR_TEXTO);

	lv_style_copy(&st_chip, &lv_style_plain);
	st_chip.body.main_color = COR(RH_COR_TEXTO_2);
	st_chip.body.grad_color = st_chip.body.main_color;
	st_chip.body.radius = LV_RADIUS_CIRCLE;

	lv_style_copy(&st_chip_txt, &lv_style_plain);
	st_chip_txt.text.color = COR(RH_COR_TEXTO_ESCURO);
	st_chip_txt.text.font = &interui_20;

	lv_style_copy(&st_rodape, &st_sub);

	// Caixa "Usar padrão".
	lv_style_copy(&st_cb_bg, &lv_style_transp);

	lv_style_copy(&st_cb_box, &lv_style_plain);
	st_cb_box.body.main_color = COR(RH_COR_CARTAO);
	st_cb_box.body.grad_color = st_cb_box.body.main_color;
	st_cb_box.body.radius = 6;
	st_cb_box.body.border.color = COR(RH_COR_TEXTO_2);
	st_cb_box.body.border.width = 2;
	st_cb_box.body.border.opa = LV_OPA_COVER;

	// Janelas por cima (Avançado e avisos).
	lv_style_copy(&st_painel, &st_cartao);
	st_painel.body.padding.hor = 0;
	st_painel.body.padding.ver = 0;

	lv_style_copy(&st_item_sel, &st_cartao_sel);
	st_item_sel.body.radius = 12;

	lv_style_copy(&st_item_toque, &st_cartao_toque);
	st_item_toque.body.radius = 12;
}

/* ----------------------------------------------------------- ajudantes */

static lv_obj_t *_label(lv_obj_t *pai, lv_style_t *st, const char *txt)
{
	lv_obj_t *l = lv_label_create(pai, NULL);
	lv_obj_set_style(l, st);
	lv_label_set_recolor(l, true);
	lv_label_set_text(l, rh_pt(txt));
	return l;
}

static lv_obj_t *_retangulo(lv_obj_t *pai, lv_style_t *st, lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h)
{
	lv_obj_t *o = lv_obj_create(pai, NULL);
	lv_obj_set_style(o, st);
	lv_obj_set_click(o, false);
	lv_obj_set_size(o, w, h);
	lv_obj_set_pos(o, x, y);
	return o;
}

// Botão do Joy-Con desenhado como um círculo com a letra, seguido do texto.
static lv_coord_t _chip(lv_obj_t *pai, lv_coord_t x, lv_coord_t y, const char *letra, const char *txt)
{
	lv_obj_t *c = _retangulo(pai, &st_chip, x, y, 30, 30);
	lv_obj_t *l = _label(c, &st_chip_txt, letra);
	lv_obj_align(l, NULL, LV_ALIGN_CENTER, 0, 0);

	l = _label(pai, &st_rodape, txt);
	lv_obj_align(l, c, LV_ALIGN_OUT_RIGHT_MID, 10, 0);

	return lv_obj_get_x(l) + lv_obj_get_width(l) + 36;
}

static void _atualizar_selecao()
{
	for (int i = 0; i < 2; i++)
		lv_btn_set_style(rh.cartao[i], LV_BTN_STYLE_REL, i == rh.sel ? &st_cartao_sel : &st_cartao);
}

static void _fechar_popup()
{
	if (rh.popup)
	{
		lv_obj_del(rh.popup);
		rh.popup = NULL;
	}
	rh.tela = TELA_INICIAL;
}

static lv_obj_t *_criar_popup(lv_coord_t w, lv_coord_t h, lv_obj_t **painel)
{
	_fechar_popup();

	rh.popup = lv_obj_create(lv_scr_act(), NULL);
	lv_obj_set_style(rh.popup, &mbox_darken);
	lv_obj_set_size(rh.popup, LV_HOR_RES, LV_VER_RES);

	*painel = lv_cont_create(rh.popup, NULL);
	lv_cont_set_style(*painel, &st_painel);
	lv_cont_set_layout(*painel, LV_LAYOUT_OFF);
	lv_obj_set_size(*painel, w, h);
	lv_obj_align(*painel, NULL, LV_ALIGN_CENTER, 0, 0);

	return rh.popup;
}

/* ------------------------------------------------------------- avisos */

static lv_res_t _aviso_ok(lv_obj_t *btn)
{
	_fechar_popup();
	return LV_RES_INV;
}

static void _aviso(const char *titulo, const char *texto)
{
	lv_obj_t *painel;
	_criar_popup(640, 300, &painel);
	rh.tela = TELA_AVISO;

	lv_obj_t *l = _label(painel, &st_titulo, titulo);
	lv_obj_align(l, NULL, LV_ALIGN_IN_TOP_MID, 0, 36);

	l = _label(painel, &st_sub, texto);
	lv_label_set_align(l, LV_LABEL_ALIGN_CENTER);
	lv_obj_align(l, NULL, LV_ALIGN_IN_TOP_MID, 0, 100);

	lv_obj_t *b = lv_btn_create(painel, NULL);
	lv_btn_set_style(b, LV_BTN_STYLE_REL, &st_item_sel);
	lv_btn_set_style(b, LV_BTN_STYLE_PR, &st_item_toque);
	lv_obj_set_size(b, 200, 60);
	lv_obj_align(b, NULL, LV_ALIGN_IN_BOTTOM_MID, 0, -30);
	lv_btn_set_action(b, LV_BTN_ACTION_CLICK, _aviso_ok);
	_label(b, &st_botao_txt, "OK");
}

static void _em_breve(const char *o_que)
{
	char txt[160];
	s_printf(txt, "%s chega numa próxima versão do RH Boot.", o_que);
	_aviso("Em breve", txt);
}

/* ----------------------------------------------------------- ações */

static void _iniciar(int cartao)
{
	if (cartao == CARTAO_EMU && !rh.tem_emummc)
	{
		_em_breve("\"Criar emuNAND\"");
		return;
	}

	if (!rh.ini_ok)
	{
		_aviso("Erro", "Não achei o bootloader/hekate_ipl.ini no microSD.\nUse Avançado > Nyx original.");
		return;
	}

	u32 idx = cartao == CARTAO_NAND ? rh.idx_nand : rh.idx_emu;
	if (!idx)
	{
		char txt[160];
		s_printf(txt, "A entrada [%s] não está no hekate_ipl.ini.\nUse Avançado > Nyx original.",
			cartao == CARTAO_NAND ? ENTRADA_NAND : ENTRADA_EMUNAND);
		_aviso("Erro", txt);
		return;
	}

	nyx_launch_entry(idx); // Não volta: o bootloader inicia a entrada.
}

static void _usar_padrao()
{
	lv_obj_set_style(rh.cb_caixa, &st_cb_box); // continua desmarcada nesta versão
	_em_breve("\"Usar padrão\"");
}

static lv_res_t _cartao_acao(lv_obj_t *btn)
{
	rh.sel = btn == rh.cartao[CARTAO_NAND] ? CARTAO_NAND : CARTAO_EMU;
	_atualizar_selecao();
	_iniciar(rh.sel);
	return LV_RES_OK;
}

static lv_res_t _cb_acao(lv_obj_t *cb)
{
	_usar_padrao();
	return LV_RES_OK;
}

static void _fechar_tela()
{
	_fechar_popup();

	if (rh.task_status)
	{
		lv_task_del(rh.task_status);
		rh.task_status = NULL;
	}

	lv_obj_del(rh.raiz);
	rh.raiz = NULL;

	// Devolve a barra de status e as linhas do Nyx.
	for (u32 i = 0; i < rh.n_ocultos; i++)
		lv_obj_set_hidden(rh.ocultos[i], false);
	rh.n_ocultos = 0;

	rh.ativo = false;
}

static lv_res_t _nyx_original(lv_obj_t *btn)
{
	_fechar_tela();
	return LV_RES_INV;
}

static lv_res_t _avancado_voltar(lv_obj_t *btn)
{
	_fechar_popup();
	return LV_RES_INV;
}

static void _avancado()
{
	lv_obj_t *painel;
	_criar_popup(560, 380, &painel);
	rh.tela = TELA_AVANCADO;

	lv_obj_t *l = _label(painel, &st_titulo, "Avançado");
	lv_obj_set_pos(l, 40, 30);

	// Lista (por enquanto só "Nyx original").
	lv_obj_t *item = lv_btn_create(painel, NULL);
	lv_btn_set_style(item, LV_BTN_STYLE_REL, &st_item_sel);
	lv_btn_set_style(item, LV_BTN_STYLE_PR, &st_item_toque);
	lv_btn_set_layout(item, LV_LAYOUT_OFF);
	lv_obj_set_size(item, 480, 100);
	lv_obj_set_pos(item, 40, 90);
	lv_btn_set_action(item, LV_BTN_ACTION_CLICK, _nyx_original);
	l = _label(item, &st_titulo, "Nyx original");
	lv_obj_set_pos(l, 24, 16);
	l = _label(item, &st_sub, "Menu completo do hekate (em inglês)");
	lv_obj_set_pos(l, 24, 58);

	lv_obj_t *b = lv_btn_create(painel, NULL);
	lv_btn_set_style(b, LV_BTN_STYLE_REL, &st_botao);
	lv_btn_set_style(b, LV_BTN_STYLE_PR, &st_botao_toque);
	lv_obj_set_size(b, 180, 56);
	lv_obj_set_pos(b, 340, 220);
	lv_btn_set_action(b, LV_BTN_ACTION_CLICK, _avancado_voltar);
	_label(b, &st_botao_txt, "Voltar");

	lv_coord_t x = _chip(painel, 40, 316, "A", "Abrir");
	_chip(painel, x, 316, "B", "Voltar");
}

static lv_res_t _avancado_acao(lv_obj_t *btn)
{
	_avancado();
	return LV_RES_OK;
}

/* --------------------------------------------------------- status (topo) */

static void _atualizar_status(void *param)
{
	rtc_time_t hora;
	int bateria = 0, carregando = 0;
	char txt[64];

	max77620_rtc_get_time_adjusted(&hora);
	max17050_get_property(MAX17050_RepSOC, &bateria);
	bq24193_get_property(BQ24193_ChargeStatus, &carregando);

	s_printf(txt, "%02d:%02d", hora.hour, hora.min);
	lv_label_set_text(rh.lbl_hora, txt);

	u32 pct = (bateria >> 8) & 0xFF;
	const char *simbolo = pct > 80 ? SYMBOL_BATTERY_FULL : pct > 60 ? SYMBOL_BATTERY_3 :
		pct > 40 ? SYMBOL_BATTERY_2 : pct > 15 ? SYMBOL_BATTERY_1 : "#FF3C28 "SYMBOL_BATTERY_EMPTY"#";
	s_printf(txt, "%d%% %s%s", pct, simbolo, carregando ? " #FFDD00 "SYMBOL_CHARGE"#" : "");
	lv_label_set_text(rh.lbl_bateria, txt);

	lv_obj_align(rh.lbl_bateria, NULL, LV_ALIGN_IN_TOP_RIGHT, -48, 32);
	lv_obj_align(rh.lbl_hora, rh.lbl_bateria, LV_ALIGN_OUT_LEFT_MID, -28, 0);
}

/* --------------------------------------------------------------- tela */

static lv_obj_t *_criar_cartao(lv_obj_t *pai, lv_coord_t x, const char *icone, const char *titulo, const char *linha)
{
	lv_obj_t *c = lv_btn_create(pai, NULL);
	lv_btn_set_style(c, LV_BTN_STYLE_REL, &st_cartao);
	lv_btn_set_style(c, LV_BTN_STYLE_PR, &st_cartao_toque);
	lv_btn_set_layout(c, LV_LAYOUT_OFF);
	lv_obj_set_size(c, 540, 330);
	lv_obj_set_pos(c, x, 126);
	lv_btn_set_action(c, LV_BTN_ACTION_CLICK, _cartao_acao);

	lv_obj_t *l = _label(c, &st_icone, icone);
	lv_obj_align(l, NULL, LV_ALIGN_IN_TOP_MID, 0, 34);

	l = _label(c, &st_titulo, titulo);
	lv_obj_align(l, NULL, LV_ALIGN_IN_TOP_MID, 0, 196);

	l = _label(c, &st_sub, linha);
	lv_obj_align(l, NULL, LV_ALIGN_IN_TOP_MID, 0, 246);

	return c;
}

void rhboot_create_screen(lv_theme_t *th)
{
	static bool fontes_ok = false;
	if (!fontes_ok)
	{
		// Letras acentuadas depois das páginas do hekate (interui -> símbolos -> rhboot_pt).
		lv_font_add(&rhboot_pt_20, &interui_20);
		lv_font_add(&rhboot_pt_30, &interui_30);
		fontes_ok = true;
	}

	memset(&rh, 0, sizeof(rh));
	_estilos();

	sd_mount();
	_ler_ini();
	rh.tem_emummc = _tem_emummc();
	_ler_versao();
	sd_unmount();

	// Esconde a barra de status e as linhas do Nyx (ficam na camada de cima).
	lv_obj_t *o = NULL;
	while ((o = lv_obj_get_child(lv_layer_top(), o)) && rh.n_ocultos < 16)
	{
		if (!lv_obj_get_hidden(o))
		{
			lv_obj_set_hidden(o, true);
			rh.ocultos[rh.n_ocultos++] = o;
		}
	}

	rh.raiz = lv_obj_create(lv_scr_act(), NULL);
	lv_obj_set_style(rh.raiz, &st_fundo);
	lv_obj_set_size(rh.raiz, LV_HOR_RES, LV_VER_RES);

	// Topo.
	lv_obj_t *logo = _retangulo(rh.raiz, &st_logo, 48, 22, RH_LOGO_TAMANHO, RH_LOGO_TAMANHO);
	lv_obj_t *l = _label(logo, &st_logo_txt, RH_LOGO_TEXTO);
	lv_obj_align(l, NULL, LV_ALIGN_CENTER, 0, 0);
	l = _label(rh.raiz, &st_nome, RH_NOME);
	lv_obj_align(l, logo, LV_ALIGN_OUT_RIGHT_MID, 16, 0);

	rh.lbl_bateria = _label(rh.raiz, &st_sub, "");
	lv_obj_set_style(rh.lbl_bateria, &st_botao_txt);
	rh.lbl_hora = _label(rh.raiz, &st_botao_txt, "");
	_atualizar_status(NULL);

	_retangulo(rh.raiz, &st_linha, 48, 88, LV_HOR_RES - 96, 1);

	// Cartões.
	rh.cartao[CARTAO_NAND] = _criar_cartao(rh.raiz, 80, RH_ICONE_NAND,
		"NAND original", "Sem CFW, online liberado");
	if (rh.tem_emummc)
		rh.cartao[CARTAO_EMU] = _criar_cartao(rh.raiz, 660, RH_ICONE_EMUNAND,
			"Entrar na emuNAND", "Atmosphère, servidores bloqueados");
	else
		rh.cartao[CARTAO_EMU] = _criar_cartao(rh.raiz, 660, RH_ICONE_EMUNAND,
			"Criar emuNAND", "Cópia da NAND no microSD, para usar a Atmosphère");
	rh.sel = CARTAO_EMU;
	_atualizar_selecao();

	// Caixa "Usar padrão" e botão "Avançado".
	// (O Nyx não compila o lv_cb: a caixa é um botão com um quadrado e o texto.)
	rh.cb_padrao = lv_btn_create(rh.raiz, NULL);
	lv_btn_set_style(rh.cb_padrao, LV_BTN_STYLE_REL, &st_cb_bg);
	lv_btn_set_style(rh.cb_padrao, LV_BTN_STYLE_PR, &st_cb_bg);
	lv_btn_set_layout(rh.cb_padrao, LV_LAYOUT_OFF);
	lv_obj_set_size(rh.cb_padrao, 300, 56);
	lv_obj_set_pos(rh.cb_padrao, 80, 496);
	lv_btn_set_action(rh.cb_padrao, LV_BTN_ACTION_CLICK, _cb_acao);
	rh.cb_caixa = _retangulo(rh.cb_padrao, &st_cb_box, 4, 10, 36, 36);
	l = _label(rh.cb_padrao, &st_titulo, "Usar padrão");
	lv_obj_align(l, rh.cb_caixa, LV_ALIGN_OUT_RIGHT_MID, 16, 0);

	lv_obj_t *b = lv_btn_create(rh.raiz, NULL);
	lv_btn_set_style(b, LV_BTN_STYLE_REL, &st_botao);
	lv_btn_set_style(b, LV_BTN_STYLE_PR, &st_botao_toque);
	lv_obj_set_size(b, 200, 56);
	lv_obj_set_pos(b, 1200 - 200, 496);
	lv_btn_set_action(b, LV_BTN_ACTION_CLICK, _avancado_acao);
	_label(b, &st_botao_txt, "Avançado");

	// Rodapé.
	_retangulo(rh.raiz, &st_linha, 48, 628, LV_HOR_RES - 96, 1);
	lv_coord_t x = _chip(rh.raiz, 80, 658, "A", "Iniciar");
	x = _chip(rh.raiz, x, 658, "X", "Usar padrão");
	_chip(rh.raiz, x, 658, "+", "Avançado");

	char txt[48];
	s_printf(txt, "RH Pack v%s", rh.versao);
	l = _label(rh.raiz, &st_rodape, txt);
	lv_obj_align(l, NULL, LV_ALIGN_IN_TOP_RIGHT, -80, 662);

	rh.task_status = lv_task_create(_atualizar_status, 5000, LV_TASK_PRIO_LOW, NULL);

	rh.tela = TELA_INICIAL;
	rh.primeira_leitura = true;
	rh.ativo = true;
}

/* ------------------------------------------------------------ Joy-Con */

static u32 _direcoes(jc_gamepad_rpt_t *jc)
{
	u32 d = 0;
	if (jc->left)  d |= DIR_ESQ;
	if (jc->right) d |= DIR_DIR;
	if (jc->up)    d |= DIR_CIMA;
	if (jc->down)  d |= DIR_BAIXO;

	// Analógicos (centro ~0x800). Só os que estão ligados.
	u16 xs[2] = { jc->conn_l ? jc->lstick_x : 0, jc->conn_r ? jc->rstick_x : 0 };
	u16 ys[2] = { jc->conn_l ? jc->lstick_y : 0, jc->conn_r ? jc->rstick_y : 0 };
	for (int i = 0; i < 2; i++)
	{
		if (!xs[i] && !ys[i])
			continue;
		if (xs[i] < 0x500) d |= DIR_ESQ;
		if (xs[i] > 0xB00) d |= DIR_DIR;
		bool cima = ys[i] > 0xB00, baixo = ys[i] < 0x500;
		if (jc->sio_mode) // Lite: eixo Y invertido.
		{
			bool t = cima; cima = baixo; baixo = t;
		}
		if (cima)  d |= DIR_CIMA;
		if (baixo) d |= DIR_BAIXO;
	}

	return d;
}

bool rhboot_jc_input(jc_gamepad_rpt_t *jc, lv_obj_t *cursor)
{
	if (!rh.ativo)
		return false;

	// Só quando a tela do RH Boot (ou uma janela dela) está por cima de tudo.
	// Outras janelas do Nyx (relógio, avisos do microSD) usam o cursor normal.
	lv_obj_t *topo = lv_obj_get_child(lv_scr_act(), NULL);
	if (topo && topo == cursor)
		topo = lv_obj_get_child(lv_scr_act(), topo);
	if (!topo || (topo != rh.raiz && topo != rh.popup))
	{
		rh.primeira_leitura = true;
		return false;
	}

	u32 atual = (jc->buttons & 0xFFFFFF) | _direcoes(jc);
	if (rh.primeira_leitura)
	{
		// Ignora botões que já estavam apertados quando a tela abriu.
		rh.botoes_ant = atual;
		rh.primeira_leitura = false;
		return true;
	}
	u32 novos = atual & ~rh.botoes_ant;
	rh.botoes_ant = atual;

	if (!novos)
		return true;

	switch (rh.tela)
	{
	case TELA_INICIAL:
		if (novos & DIR_ESQ)
		{
			rh.sel = CARTAO_NAND;
			_atualizar_selecao();
		}
		else if (novos & DIR_DIR)
		{
			rh.sel = CARTAO_EMU;
			_atualizar_selecao();
		}
		else if (novos & BTN_A)
			_iniciar(rh.sel);
		else if (novos & BTN_X)
			_usar_padrao();
		else if (novos & BTN_MAIS)
			_avancado();
		break;

	case TELA_AVANCADO:
		if (novos & BTN_A)
			_fechar_tela();
		else if (novos & (BTN_B | BTN_MAIS))
			_fechar_popup();
		break;

	case TELA_AVISO:
		if (novos & (BTN_A | BTN_B))
			_fechar_popup();
		break;
	}

	return true;
}
