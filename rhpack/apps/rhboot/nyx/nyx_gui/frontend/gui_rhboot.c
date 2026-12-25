/*
 * RH Boot: tela inicial do RH Boot, por cima do Nyx do hekate.
 *
 * Topo: logo e nome à esquerda, hora e bateria à direita.
 * Meio: cartões "NAND original" e "Entrar na emuNAND" (ou "Criar emuNAND").
 * Embaixo: caixa "Usar padrão" e os botões "Avançado" e "Desligar". Rodapé: botões do Joy-Con e versão.
 *
 * "Desligar" (v0.2): última opção do menu (direcional para a direita/baixo, VOL-, ou toque). Desliga o console
 * direto com power_set_state(POWER_OFF_RESET), a mesma chamada do botão "Power Off" do Nyx, sem abrir o Nyx.
 * Não grava nada no microSD.
 *
 * As entradas são achadas pelo nome no bootloader/hekate_ipl.ini e iniciadas como o botão
 * "Launch" do Nyx faz (nyx_launch_entry -> _launch_hos).
 *
 * "Criar emuNAND": backup de BOOT0/BOOT1/PRODINFO com o _dump_emmc_part() do Nyx, conferência
 * de espaço livre e emuMMC em arquivo com o dump_emummc_file() do Nyx. Só leitura na eMMC;
 * no microSD só cria arquivos novos (nunca formata).
 *
 * "Avançado > Undervolt" (etapa 2.5): níveis da tabela aprovada, um por vez, só na emuNAND.
 * O hoc.kip e o config.ini do Horizon OC são gravados por rhboot_uv.c.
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
#include "fe_emmc_tools.h"
#include "rhboot_tema.h"
#include "rhboot_uv.h"
#include "rhboot_fw.h"
#include "rhboot_nand.h"
#include "../../../bootloader/hos/rh_nintendo.h"
#include "../config.h"

extern char *emmcsn_path_impl(char *path, char *sub_dir, char *filename, sdmmc_storage_t *storage);

extern lv_font_t rhboot_pt_20;
extern lv_font_t rhboot_pt_30;

#define COR(x) LV_COLOR_HEX(x)

// Nomes das entradas no bootloader/hekate_ipl.ini (rhpack/sd-overlay).
#define ENTRADA_NAND     "NAND original"
#define ENTRADA_EMUNAND  "emuNAND"
#define ARQ_INI          "bootloader/hekate_ipl.ini"
#define ARQ_VERSAO       "rhpack/version.json"
#define ARQ_HOC_KIP      "atmosphere/kips/hoc.kip"
#define ARQ_EMUMMC_INI   "emuMMC/emummc.ini"
#define ARQ_EMUMMC_INI_ANT "emuMMC/emummc-anterior.ini"

// Criar emuNAND.
#define FOLGA_MIB        1024   // folga além do tamanho exato da emuNAND
#define BATERIA_MIN      20     // % mínima para começar sem carregador
#define ESPERA_PADRAO    3      // segundos da contagem do "Usar padrão" (bootwait)
#define VERIFICA_BACKUP  2      // n_cfg.verification durante o backup: "Full" (sem .sha256sums)

enum { CARTAO_NAND = 0, CARTAO_EMU = 1, SEL_DESLIGAR = 2 };
enum { ITEM_USAR = 0, ITEM_APAGAR, ITEM_INICIAR };   // opções da janela Criar emuNAND
enum { TELA_INICIAL = 0, TELA_AVANCADO, TELA_AVISO, TELA_CRIAR, TELA_TRABALHO,
       TELA_UV, TELA_UV_TESTE, TELA_UV_AVISO, TELA_PERGUNTA, TELA_FW, TELA_FW_FIM, TELA_JOGOS };
#define AV_ITENS 4   // Avançado: Nyx original, Undervolt, Atualizar firmware, Copiar jogos

// Direções do direcional/analógico, juntas com os botões (bits 0..23).
#define DIR_ESQ   BIT(24)
#define DIR_DIR   BIT(25)
#define DIR_CIMA  BIT(26)
#define DIR_BAIXO BIT(27)

#define BTN_Y     BIT(0)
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
	bool nand_ok;         // [NAND original] em stock, sem nada do pack (D3-36)
	char nand_msg[200];   // por que o cartão NAND original não inicia
	u32  idx_nand;      // posição da entrada no ini (1..), 0 = não achada
	u32  idx_emu;
	lv_obj_t *raiz;
	lv_obj_t *cartao[2];
	lv_obj_t *cartao_tit[2];
	lv_obj_t *cartao_lin[2];
	lv_obj_t *btn_desligar;
	lv_obj_t *cb_padrao;
	lv_obj_t *cb_caixa;
	lv_obj_t *cb_check;
	lv_obj_t *lbl_padrao;
	bool padrao;          // caixa "Usar padrão" marcada
	lv_obj_t *popup;
	lv_obj_t *lbl_hora;
	lv_obj_t *lbl_bateria;
	lv_task_t *task_status;
	lv_obj_t *ocultos[16];
	u32  n_ocultos;
	u32  botoes_ant;
	bool primeira_leitura;
	lv_task_t *task_botoes; // VOL+/VOL-/POWER (2.7)
	u8   fisicos_ant;
	bool fisicos_primeira;
	char versao[24];
	// Criar emuNAND.
	bool backup;          // caixa "backup antes" (começa marcada)
	lv_obj_t *bk_caixa;
	lv_obj_t *bk_check;
	lv_obj_t *lbl_passo;
	int  criar_n;           // opções da janela que o direcional escolhe (Usar, Apagar, Iniciar)
	int  criar_sel;
	int  criar_tipo[3];
	lv_obj_t *criar_btn[3];
	char usar_pasta[16];    // emuNAND completa que já está no microSD e não está ligada ("" = nenhuma)
	bool reabrir_criar;     // o OK do aviso volta para a janela Criar emuNAND
	// Copiar os jogos do microSD para a emuNAND (D3-40).
	bool jogos;             // caixa "Copiar também os jogos instalados no microSD"
	bool jogos_cabe;        // só marca quando cabe
	lv_obj_t *jg_caixa;
	lv_obj_t *jg_check;
	char jogos_dest[0x80];  // <path da emuNAND>/Nintendo
	char jogos_motivo[120]; // por que a caixa ficou desmarcada ("" = cabe)
	u32  jogos_mib;         // o que os jogos ocupam no microSD (medido ao abrir a janela)
	u32  jogos_arq;
	int  passos;            // "Passo i de n" do Criar emuNAND: backup, cópia da NAND e jogos
	// Avançado e Undervolt.
	int  av_sel;
	lv_obj_t *av_item[4];
	rh_uv_estado_t uv;    // rhpack/undervolt.ini
	int  uv_atual;        // nível no hoc.kip (0..5, -1 = fora da tabela)
	int  uv_sel;
	int  uv_teste;        // nível escolhido para testar (janela de confirmação)
	int  uv_escolha;      // nível não testado esperando o aviso (D3-60)
	bool uv_y;            // tela inicial com "Y Voltar o undervolt para Padrão" (D3-63)
	int  aviso_sel;       // aviso do nível não testado: 0 = Continuar, 1 = Voltar
	lv_obj_t *aviso_btn[2];
	lv_obj_t *uv_item[RH_UV_NIVEIS + 1];
	lv_obj_t *uv_msg;
	int  perg_sel;        // 0 = Sim, 1 = Não
	lv_obj_t *perg_btn[2];
	// Atualizar firmware da emuNAND (2.6).
	bool fw_auto;          // pedido do RH Updater (switch/rh-launcher/pedido-firmware.ini)
	bool fw_auto_pendente; // pedido esperando a pergunta do undervolt
	int  fw_etapa;
	int  fw_pct;
	int  fw_conta;         // segundos até iniciar a emuNAND
	lv_obj_t *fw_lbl_conta;
	lv_task_t *fw_task;
	rh_fw_info_t fw_info;
} rhboot_ctx_t;

static rhboot_ctx_t rh;

static lv_style_t st_fundo, st_linha, st_logo, st_logo_txt, st_nome;
static lv_style_t st_cartao, st_cartao_sel, st_cartao_toque;
static lv_style_t st_icone, st_titulo, st_sub;
static lv_style_t st_botao, st_botao_sel, st_botao_toque, st_botao_txt;
static lv_style_t st_chip, st_chip_txt, st_rodape;
static lv_style_t st_cb_bg, st_cb_box;
static lv_style_t st_painel, st_item, st_item_sel, st_item_toque;
static lv_style_t st_cb_box_on, st_check, st_atencao, st_erro, st_uso;
static lv_style_t st_barra_bg, st_barra, st_barra_verifica;

/* ------------------------------------------------------------------ texto */

// Ordem igual a LETRAS de rhboot_fonte.py: código 0x80 + índice.
static const u8 rh_pt_letras[] = {
	0xE1, 0xE0, 0xE2, 0xE3, 0xE9, 0xEA, 0xED, 0xF3, 0xF4, 0xF5, 0xFA, 0xE7, // áàâãéêíóôõúç
	0xC1, 0xC0, 0xC2, 0xC3, 0xC9, 0xCA, 0xCD, 0xD3, 0xD4, 0xD5, 0xDA, 0xC7, // ÁÀÂÃÉÊÍÓÔÕÚÇ
	0xE8                                                                    // è
};

const char *rh_pt(const char *txt)
{
	static char buf[4][768];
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
		// O tipo primeiro: linha em branco e comentário vazio não têm nome (NULL).
		if (sec->type != INI_CHOICE || !strcmp(sec->name, "config"))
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

	lv_style_copy(&st_botao_sel, &st_botao);
	st_botao_sel.body.main_color = COR(RH_COR_CARTAO_SEL);
	st_botao_sel.body.grad_color = st_botao_sel.body.main_color;
	st_botao_sel.body.border.color = COR(RH_COR_DESTAQUE);
	st_botao_sel.body.border.width = 4;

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

	lv_style_copy(&st_item, &st_cartao);
	st_item.body.radius = 12;

	lv_style_copy(&st_item_sel, &st_cartao_sel);
	st_item_sel.body.radius = 12;

	lv_style_copy(&st_item_toque, &st_cartao_toque);
	st_item_toque.body.radius = 12;

	// Caixa marcada, avisos e barra de progresso (Criar emuNAND).
	lv_style_copy(&st_cb_box_on, &st_cb_box);
	st_cb_box_on.body.main_color = COR(RH_COR_DESTAQUE);
	st_cb_box_on.body.grad_color = st_cb_box_on.body.main_color;
	st_cb_box_on.body.border.color = COR(RH_COR_DESTAQUE);

	lv_style_copy(&st_check, &st_chip_txt);

	lv_style_copy(&st_atencao, &st_sub);
	st_atencao.text.color = COR(RH_COR_ATENCAO);

	lv_style_copy(&st_uso, &st_sub);
	st_uso.text.color = COR(RH_COR_DESTAQUE);

	lv_style_copy(&st_erro, &st_sub);
	st_erro.text.color = COR(RH_COR_ERRO);

	lv_style_copy(&st_barra_bg, &lv_style_plain);
	st_barra_bg.body.main_color = COR(RH_COR_BARRA_FUNDO);
	st_barra_bg.body.grad_color = st_barra_bg.body.main_color;
	st_barra_bg.body.radius = LV_RADIUS_CIRCLE;
	st_barra_bg.body.padding.hor = 0;
	st_barra_bg.body.padding.ver = 0;

	lv_style_copy(&st_barra, &st_barra_bg);
	st_barra.body.main_color = COR(RH_COR_BARRA);
	st_barra.body.grad_color = st_barra.body.main_color;

	lv_style_copy(&st_barra_verifica, &st_barra);
	st_barra_verifica.body.main_color = COR(RH_COR_BARRA_VERIFICA);
	st_barra_verifica.body.grad_color = st_barra_verifica.body.main_color;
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
	if (rh.btn_desligar)
		lv_btn_set_style(rh.btn_desligar, LV_BTN_STYLE_REL, rh.sel == SEL_DESLIGAR ? &st_botao_sel : &st_botao);
}

static void _fechar_popup()
{
	if (rh.fw_task) // contagem do "Firmware copiado" (2.6)
	{
		lv_task_del(rh.fw_task);
		rh.fw_task = NULL;
	}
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

static bool _fw_auto();
static void _task_botoes(void *param);

static void _criar_emunand();
static void _jogos_comecar();
static lv_res_t _criar_jogos_acao(lv_obj_t *btn);

static lv_res_t _aviso_ok(lv_obj_t *btn)
{
	_fechar_popup();
	if (rh.reabrir_criar)
	{
		rh.reabrir_criar = false;
		_criar_emunand();
		return LV_RES_INV;
	}
	// Pedido do RH Updater que esperou a pergunta do undervolt (2.6).
	if (rh.fw_auto_pendente)
	{
		rh.fw_auto_pendente = false;
		_fw_auto();
	}
	return LV_RES_INV;
}

static void _aviso_tam(const char *titulo, const char *texto, lv_coord_t w, lv_coord_t h)
{
	lv_obj_t *painel;
	_criar_popup(w, h, &painel);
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

static void _aviso(const char *titulo, const char *texto)
{
	_aviso_tam(titulo, texto, 640, 300);
}

/* ------------------------------------------------------- Criar emuNAND */

static void _textos_cartao_emu();
static bool _gravar_padrao(u32 idx);

typedef struct _rh_medida_t
{
	bool sd_ok;
	bool emmc_ok;
	u32  livre_mib;     // livre no microSD
	u32  emu_mib;       // tamanho exato da emuNAND: BOOT0 + BOOT1 (4 MiB cada) + GPP
	u32  gpp_sec;       // setores da GPP (o dump_emummc_file() copia todos para eMMC/00, 01...)
	u32  boot_mib;      // BOOT0 e BOOT1 de verdade (o dump_emummc_file() grava sempre 4 MiB de cada)
	u32  backup_mib;    // backup que ainda falta fazer
	bool backup_estranho; // há um arquivo de backup com tamanho diferente do esperado
} rh_medida_t;

static emmc_tool_gui_t rh_gui;

static u32 _bateria(bool *carregando)
{
	int bateria = 0, carga = 0;
	max17050_get_property(MAX17050_RepSOC, &bateria);
	bq24193_get_property(BQ24193_ChargeStatus, &carga);
	*carregando = carga != 0;
	return (bateria >> 8) & 0xFF;
}

// "29,1 GB" (1 GB = 1024 MiB, como o Windows mostra).
static void _gb(char *out, u32 mib)
{
	u32 d = (u32)(((u64)mib * 10 + 512) / 1024);
	s_printf(out, "%d,%d GB", d / 10, d % 10);
}

// Como o _gb, mas abaixo de 1 GB em MB (os jogos podem ser poucos megas).
static void _tam(char *out, u32 mib)
{
	if (mib < 1024)
		s_printf(out, "%d MB", mib);
	else
		_gb(out, mib);
}

// Partes do backup: 0 = BOOT0, 1 = BOOT1, 2 = PRODINFO (da GPT). Precisa da eMMC iniciada.
static bool _parte_backup(int n, emmc_part_t *p)
{
	memset(p, 0, sizeof(*p));
	if (n < 2)
	{
		// Mesmo tamanho que o dump_emmc_selected(PART_BOOT) do Nyx usa.
		p->lba_end = ((emmc_storage.ext_csd.boot_mult << 17) / EMMC_BLOCKSIZE) - 1;
		s_printf(p->name, "BOOT%d", n);
		return true;
	}

	emmc_set_partition(EMMC_GPP);
	LIST_INIT(gpt);
	emmc_gpt_parse(&gpt);
	emmc_part_t *prod = emmc_part_find(&gpt, "PRODINFO");
	bool ok = prod != NULL;
	if (ok)
	{
		p->lba_start = prod->lba_start;
		p->lba_end = prod->lba_end;
		strcpy(p->name, "PRODINFO");
	}
	emmc_gpt_free(&gpt);

	return ok;
}

// Mesmo lugar do backup do Nyx: backup/<sn>/BOOT0, BOOT1 e backup/<sn>/partitions/PRODINFO.
// Com criar=false não cria pastas (só para conferir).
static void _caminho_backup(char *out, int n, char *nome, bool criar)
{
	if (criar)
		emmcsn_path_impl(out, n < 2 ? "" : "/partitions", nome, &emmc_storage);
	else
		s_printf(out, "backup/%s%s/%s", emmcsn_path_impl(NULL, "", "", &emmc_storage),
			n < 2 ? "" : "/partitions", nome);
}

// 0 = não existe, 1 = existe com o tamanho certo, -1 = existe com outro tamanho.
static int _backup_existe(const char *caminho, u64 tamanho)
{
	FILINFO fi;
	if (f_stat(caminho, &fi))
		return 0;
	return fi.fsize == tamanho ? 1 : -1;
}

// Mede o microSD e a eMMC. Só lê; deixa o microSD montado.
static void _medir(rh_medida_t *m)
{
	memset(m, 0, sizeof(*m));

	if (sd_mount())
		return;
	m->sd_ok = true;

	f_getfree("", &sd_fs.free_clst, NULL);
	m->livre_mib = (u32)(((u64)sd_fs.free_clst * sd_fs.csize) >> 11);

	if (emmc_initialize(false))
		return;
	m->emmc_ok = true;

	emmc_set_partition(EMMC_GPP);
	m->gpp_sec = emmc_storage.sec_cnt;
	m->boot_mib = emmc_storage.ext_csd.boot_mult / 8; // boot_mult << 17 bytes
	m->emu_mib = (emmc_storage.sec_cnt >> 11) + 8; // + BOOT0/BOOT1 de 4 MiB (dump_emummc_file)

	char caminho[128];
	emmc_part_t p;
	for (int n = 0; n < 3; n++)
	{
		if (!_parte_backup(n, &p))
			continue;
		u64 tam = (u64)(p.lba_end - p.lba_start + 1) * EMMC_BLOCKSIZE;
		_caminho_backup(caminho, n, p.name, false);
		int e = _backup_existe(caminho, tam);
		if (e == 0)
			m->backup_mib += (u32)((tam + SZ_1M - 1) >> 20);
		else if (e < 0)
			m->backup_estranho = true;
	}

	emmc_end();
}

// O FatFs diz "não existe" de dois jeitos: FR_NO_FILE (só o último nome falta) e FR_NO_PATH (falta uma pasta no
// meio do caminho, como emuMMC/SD00 num microSD sem a pasta emuMMC). Correção emuNAND, CE-1.
static bool _nao_existe(FRESULT r)
{
	return r == FR_NO_FILE || r == FR_NO_PATH;
}

static bool _existe(const char *caminho)
{
	return f_stat(caminho, NULL) == FR_OK;
}

// emuMMC/SDxx -> xx (0..99); qualquer outro caminho -> -1.
static int _num_pasta(const char *pasta)
{
	if (strlen(pasta) != 11 || memcmp(pasta, "emuMMC/SD", 9))
		return -1;
	char a = pasta[9], b = pasta[10];
	if (a < '0' || a > '9' || b < '0' || b > '9')
		return -1;
	return (a - '0') * 10 + (b - '0');
}

static void _nome_pasta(char *out, int n)
{
	s_printf(out, "emuMMC/SD%c%c", '0' + n / 10, '0' + n % 10);
}

// Próxima pasta emuMMC/SDxx livre, com a mesma conta do dump_emummc_file(): ele cria a pasta emuMMC antes de
// procurar. false = SD00 a SD99 já existem (o Nyx usaria a SD99 por cima).
static bool _pasta_nova(char *pasta)
{
	f_mkdir("emuMMC");
	for (int j = 0; j < 100; j++)
	{
		_nome_pasta(pasta, j);
		if (_nao_existe(f_stat(pasta, NULL)))
			return true;
	}
	return false;
}

// Soma do tamanho de BOOT0, BOOT1 e das partes 00..99 (para de contar na primeira parte que falta), em MiB.
static u32 _tam_pasta_mib(const char *pasta)
{
	char c[48];
	FILINFO fi;
	u64 tam = 0;
	for (int i = 0; i < 102; i++)
	{
		if (i < 2)
			s_printf(c, "%s/eMMC/BOOT%d", pasta, i);
		else
			s_printf(c, "%s/eMMC/%c%c", pasta, '0' + (i - 2) / 10, '0' + (i - 2) % 10);
		if (f_stat(c, &fi))
		{
			if (i < 2)
				continue;
			break;
		}
		tam += fi.fsize;
	}
	return (u32)((tam + SZ_1M - 1) >> 20);
}

// Apaga só o que uma cópia que não terminou deixou numa pasta emuMMC/SDxx (BOOT0, BOOT1, 00..99), e as pastas se
// ficarem vazias. Nunca mexe numa pasta com o marcador file_based (emuNAND completa).
// 0 = a pasta não existia, 1 = foi apagada, -1 = ficou (tem file_based ou outros arquivos).
static int _limpar_pasta(const char *pasta)
{
	char c[48];
	if (_nao_existe(f_stat(pasta, NULL)))
		return 0;

	s_printf(c, "%s/file_based", pasta);
	if (_existe(c))
		return -1;

	s_printf(c, "%s/eMMC/BOOT0", pasta);
	f_unlink(c);
	s_printf(c, "%s/eMMC/BOOT1", pasta);
	f_unlink(c);
	for (int i = 0; i < 100; i++)
	{
		s_printf(c, "%s/eMMC/%c%c", pasta, '0' + i / 10, '0' + i % 10);
		f_unlink(c);
	}
	s_printf(c, "%s/eMMC", pasta);
	f_unlink(c); // só apaga pasta vazia
	f_unlink(pasta);

	return _nao_existe(f_stat(pasta, NULL)) ? 1 : -1;
}

/* Pastas emuMMC/SDxx no microSD. Completa = tem file_based, eMMC/BOOT0 e BOOT1 de 4 MiB, eMMC/00 e as partes somam
   a GPP deste console. Incompleta = sem file_based (sobra de uma cópia que não terminou). */
enum { PASTA_NAO = 0, PASTA_INCOMPLETA, PASTA_COMPLETA, PASTA_ESTRANHA /* file_based, mas não confere */ };

typedef struct _rh_pastas_t
{
	u8  estado[100];
	u32 mib[100];
} rh_pastas_t;

static rh_pastas_t rh_antes;   // como estavam antes da cópia

// Conferências: a primeira que falha fica em rh_conf_falha.
static const char *rh_conf_falha;
static void _rlf(const char *fmt, ...);
static bool rh_conf_quieto;
static bool _conf(const char *nome, bool ok)
{
	if (!ok && !rh_conf_falha)
		rh_conf_falha = nome;
	if (!rh_conf_quieto)
		_rlf("Conferência: %s: %s", nome, ok ? "passou" : "FALHOU");
	return ok;
}

static bool _tam_igual(const char *caminho, u64 tam)
{
	FILINFO fi;
	return !f_stat(caminho, &fi) && fi.fsize == tam;
}

// Conferência "nintendo_path é <path>/Nintendo" do emummc.ini (D3-38): a emuNAND nunca usa a Nintendo/ da raiz.
static bool _conf_nintendo(const emummc_cfg_t *emu, const char *pasta)
{
	static char nome[0x60];
	char certo[0x80];
	s_printf(nome, "nintendo_path é %s/Nintendo", pasta);
	s_printf(certo, "%s/Nintendo", pasta);
	return _conf(nome, emu->nintendo_path && !strcmp(emu->nintendo_path, certo));
}

// Confere uma pasta emuMMC/SDxx como emuNAND em arquivo completa (gpp_sec = 0: não confere o tamanho da GPP).
// true = passou; senão rh_conf_falha diz qual falhou.
static bool _conferir_pasta(const char *pasta, u32 gpp_sec)
{
	char c[48];
	bool ok = true;

	s_printf(c, "%s/file_based", pasta);
	ok &= _conf("marcador file_based", _existe(c));
	s_printf(c, "%s/eMMC/BOOT0", pasta);
	ok &= _conf("eMMC/BOOT0 com 4 MiB", _tam_igual(c, SZ_4M));
	s_printf(c, "%s/eMMC/BOOT1", pasta);
	ok &= _conf("eMMC/BOOT1 com 4 MiB", _tam_igual(c, SZ_4M));
	s_printf(c, "%s/eMMC/00", pasta);
	ok &= _conf("eMMC/00", _existe(c));

	if (gpp_sec)
	{
		u64 tam = 0;
		FILINFO fi;
		for (int i = 0; i < 100; i++)
		{
			s_printf(c, "%s/eMMC/%c%c", pasta, '0' + i / 10, '0' + i % 10);
			if (f_stat(c, &fi))
				break;
			tam += fi.fsize;
		}
		ok &= _conf("partes 00, 01... do tamanho da NAND", tam == (u64)gpp_sec * EMMC_BLOCKSIZE);
	}

	return ok;
}

static void _ver_pastas(rh_pastas_t *p, u32 gpp_sec)
{
	char pasta[16], c[48];
	memset(p, 0, sizeof(*p));
	for (int j = 0; j < 100; j++)
	{
		_nome_pasta(pasta, j);
		if (f_stat(pasta, NULL))
			continue;
		s_printf(c, "%s/file_based", pasta);
		if (!_existe(c))
			p->estado[j] = PASTA_INCOMPLETA;
		else
		{
			const char *ant = rh_conf_falha;
			rh_conf_quieto = true;
			p->estado[j] = _conferir_pasta(pasta, gpp_sec) ? PASTA_COMPLETA : PASTA_ESTRANHA;
			rh_conf_quieto = false;
			rh_conf_falha = ant;
		}
		p->mib[j] = _tam_pasta_mib(pasta);
	}
}

// Tira as cores do Nyx ("#RRGGBB " abre uma cor, "#" fecha).
static void _sem_cores(const char *p, char *out, u32 tam)
{
	u32 j = 0;
	while (*p && j < tam - 1)
	{
		if (*p == '#')
		{
			const char *q = p + 1;
			u32 k = 0;
			while (k < 6 && ((q[k] >= '0' && q[k] <= '9') || (q[k] >= 'A' && q[k] <= 'F') || (q[k] >= 'a' && q[k] <= 'f')))
				k++;
			p += (k == 6 && q[6] == ' ') ? 8 : 1;
			continue;
		}
		out[j++] = *p++;
	}
	out[j] = 0;
}

#define DETALHE_MAX 76   // letras por linha dos "Detalhes" (cabem na janela de 1100 px)

// Últimas linhas do registro do Nyx (em inglês), sem as cores, para "Detalhes": 3 linhas, cortadas em DETALHE_MAX.
static void _resumo_log(char *out, u32 tam)
{
	out[0] = 0;
	if (!rh_gui.label_log)
		return;

	const char *log = lv_label_get_text(rh_gui.label_log);
	char limpo[512];
	u32 n = strlen(log);
	_sem_cores(n > 400 ? log + n - 400 : log, limpo, sizeof(limpo));

	// Fica com as 3 últimas linhas que têm texto.
	char *linhas[3] = { NULL, NULL, NULL };
	char *t = limpo;
	while (*t)
	{
		char *fim = strchr(t, '\n');
		if (fim)
			*fim = 0;
		while (*t == ' ')
			t++;
		if (*t)
		{
			linhas[0] = linhas[1];
			linhas[1] = linhas[2];
			linhas[2] = t;
		}
		if (!fim)
			break;
		t = fim + 1;
	}

	for (int i = 0; i < 3; i++)
	{
		if (!linhas[i])
			continue;
		if (strlen(linhas[i]) > DETALHE_MAX)
			strcpy(linhas[i] + DETALHE_MAX - 3, "...");
		if (out[0] && strlen(out) + 1 < tam)
			strcat(out, "\n");
		if (strlen(out) + strlen(linhas[i]) < tam)
			strcat(out, linhas[i]);
	}
}

/* ------------------------------------- log no microSD (Correção emuNAND, CE-5)

   sdmc:/rhpack/logs/rhboot-emunand.txt, uma linha por etapa com o tempo desde o início. Cada linha abre, grava e
   fecha o arquivo (nada se perde se o console desligar). O anterior fica como rhboot-emunand-anterior.txt. Nunca
   grava o número de série da eMMC (vira "<sn>"), nem conteúdo de BOOT0/BOOT1/PRODINFO, nem chaves. */
#define LOG_PASTA   "rhpack/logs"
#define LOG_ARQ     "rhpack/logs/rhboot-emunand.txt"
#define LOG_ANT     "rhpack/logs/rhboot-emunand-anterior.txt"
#define LOG_MAX     SZ_256K
#define LOG_TELA    "Log: rhpack/logs/rhboot-emunand.txt"

static struct _rh_log_t
{
	bool ativo;
	bool cheio;
	u32  inicio;          // get_tmr_ms() do começo
	u32  tam;
	char sn[16];          // número de série da eMMC, só para trocar por "<sn>"
	bool quieto;          // conferências sem log (olhando as pastas antigas)
	// Acompanhamento do dump_emummc_file() pelo desenho da barra de progresso.
	bool copiando;
	char parte[12];       // BOOT0, BOOT1, 00, 01...
	u32  parte_ms;
	u32  nyx_pos;         // quanto do registro do Nyx já foi para o log
	int  pct10;
	char etapa[96];       // onde parou, em português (tela de falha)
} rl;
static lv_design_func_t rl_barra_design;   // o desenho original da barra (fora do rl, que é zerado a cada log)

static void _rl_gravar(const char *txt, u32 n)
{
	if (rl.cheio || sd_mount())
		return;
	FIL f;
	if (f_open(&f, LOG_ARQ, FA_WRITE | FA_OPEN_APPEND))
		return;
	UINT e;
	if (rl.tam + n > LOG_MAX)
	{
		txt = "(log cortado: passou de 256 KiB)\n";
		n = strlen(txt);
		rl.cheio = true;
	}
	f_write(&f, txt, n, &e);
	f_close(&f);
	rl.tam += n;
}

// Troca o número de série da eMMC por "<sn>" (maiúsculas ou minúsculas).
static void _rl_sem_sn(char *t)
{
	u32 n = strlen(rl.sn);
	if (n < 4)
		return;
	for (char *p = t; *p; p++)
	{
		u32 k = 0;
		while (k < n && p[k] && (p[k] | 0x20) == (rl.sn[k] | 0x20))
			k++;
		if (k == n)
		{
			memmove(p + 4, p + n, strlen(p + n) + 1);
			memcpy(p, "<sn>", 4);
			p += 3;
		}
	}
}

// Uma linha (ou várias, separadas por \n) com o tempo desde o início.
static void _rl(const char *txt)
{
	if (!rl.ativo)
		return;
	char linha[600];
	u32 s = (get_tmr_ms() - rl.inicio) / 1000;
	const char *p = txt;
	bool primeira = true;
	do
	{
		const char *fim = strchr(p, '\n');
		u32 n = fim ? (u32)(fim - p) : strlen(p);
		if (n > 500)
			n = 500;
		if (primeira)
			s_printf(linha, "[%02d:%02d:%02d] ", s / 3600, (s / 60) % 60, s % 60);
		else
			strcpy(linha, "           ");
		u32 j = strlen(linha);
		memcpy(linha + j, p, n);
		linha[j + n] = 0;
		_rl_sem_sn(linha);
		strcat(linha, "\n");
		_rl_gravar(linha, strlen(linha));
		primeira = false;
		p = fim ? fim + 1 : NULL;
	} while (p && *p);
}

static void _rlf(const char *fmt, ...)
{
	char b[1024];
	va_list ap;
	va_start(ap, fmt);
	s_vprintf(b, fmt, ap);
	va_end(ap);
	_rl(b);
}

static void _rl_etapa(const char *etapa)
{
	strcpy(rl.etapa, etapa);
	_rlf("Etapa: %s", etapa);
}

// Uma linha no log mesmo fora de uma operação (sem o tempo): acrescenta ao log que está lá.
static void _rl_anotar(const char *txt)
{
	if (rl.ativo)
	{
		_rl(txt);
		return;
	}
	if (sd_mount())
		return;
	f_mkdir("rhpack");
	f_mkdir(LOG_PASTA);
	FIL f;
	if (f_open(&f, LOG_ARQ, FA_WRITE | FA_OPEN_APPEND))
		return;
	char linha[600];
	strcpy(linha, "[--:--:--] ");
	strncpy(linha + 11, txt, sizeof(linha) - 14);
	linha[sizeof(linha) - 3] = 0;
	_rl_sem_sn(linha);
	strcat(linha, "\n");
	UINT e;
	f_write(&f, linha, strlen(linha), &e);
	f_close(&f);
}

static void _rl_anotarf(const char *fmt, ...)
{
	char b[600];
	va_list ap;
	va_start(ap, fmt);
	s_vprintf(b, fmt, ap);
	va_end(ap);
	_rl_anotar(b);
}

/* ------------------------- trava de escrita na NAND original (Correção sysNAND, D3-37)

   A trava é do bdk (sdmmc_rh_trava_recusa, em sdmmc_storage_write e emmc_part_write): ligada, toda escrita na eMMC
   é recusada. Aqui só o aviso, que anota cada escrita recusada no log (até 20 por boot). */
static void _trava_aviso(u32 setor, u32 n)
{
	static u32 linhas = 0;
	if (linhas > 20)
		return;
	if (linhas++ == 20)
		_rl_anotar("(Nyx) mais escritas na NAND original bloqueadas: o log parou de anotar");
	else
		_rl_anotarf("(Nyx) escrita na NAND original bloqueada (setor 0x%x, %d setores)", setor, n);
}

void rhboot_trava_iniciar()
{
	sdmmc_rh_trava_emmc = true;
	sdmmc_rh_trava_aviso = _trava_aviso;
}

// Começa um log novo (o anterior vira rhboot-emunand-anterior.txt).
static void _rl_abrir(const char *operacao)
{
	memset(&rl, 0, sizeof(rl));
	if (sd_mount())
		return;
	f_mkdir("rhpack");
	f_mkdir(LOG_PASTA);
	if (_existe(LOG_ARQ))
	{
		f_unlink(LOG_ANT);
		f_rename(LOG_ARQ, LOG_ANT);
	}
	FIL f;
	if (f_open(&f, LOG_ARQ, FA_WRITE | FA_CREATE_ALWAYS))
		return;
	f_close(&f);
	rl.ativo = true;
	rl.inicio = get_tmr_ms();
	strcpy(rl.etapa, "início");
	_rlf("RH Boot (RH Pack v%s, Nyx %d.%d.%d): %s", rh.versao, NYX_VER_MJ, NYX_VER_MN, NYX_VER_HF, operacao);
}

// Registro do Nyx que ainda não foi para o log, sem as cores. tudo=false: só as linhas completas.
static void _rl_nyx(bool tudo)
{
	if (!rh_gui.label_log)
		return;
	const char *log = lv_label_get_text(rh_gui.label_log);
	u32 n = strlen(log);
	if (n < rl.nyx_pos)
		rl.nyx_pos = 0; // o Nyx recomeçou o registro
	u32 fim = n;
	if (!tudo)
	{
		while (fim > rl.nyx_pos && log[fim - 1] != '\n')
			fim--;
	}
	while (rl.nyx_pos < fim)
	{
		char pedaco[480], limpo[480];
		u32 k = fim - rl.nyx_pos;
		if (k > sizeof(pedaco) - 1)
			k = sizeof(pedaco) - 1;
		memcpy(pedaco, log + rl.nyx_pos, k);
		pedaco[k] = 0;
		rl.nyx_pos += k;
		_sem_cores(pedaco, limpo, sizeof(limpo));
		for (char *t = limpo; *t;)
		{
			char *q = strchr(t, '\n');
			if (q)
				*q = 0;
			while (*t == ' ')
				t++;
			if (*t)
				_rlf("Nyx: %s", t);
			if (!q)
				break;
			t = q + 1;
		}
	}
}

// Parte que o Nyx está copiando: o nome depois do último "#FF8000 " do label_info (BOOT0, BOOT1, 00, 01...).
static void _rl_acompanhar()
{
	if (!rh_gui.label_info)
		return;
	const char *info = lv_label_get_text(rh_gui.label_info);
	const char *p = NULL;
	for (const char *q = info; (q = strstr(q, "#FF8000 ")); q++)
		p = q + 8;
	if (p)
	{
		char nome[12];
		u32 k = 0;
		while (p[k] && p[k] != '#' && p[k] != '\n' && k < sizeof(nome) - 1)
		{
			nome[k] = p[k];
			k++;
		}
		nome[k] = 0;
		if (k && strcmp(nome, rl.parte))
		{
			u32 agora = get_tmr_ms();
			if (rl.parte[0])
				_rlf("Parte eMMC/%s copiada (%d s)", rl.parte, (agora - rl.parte_ms) / 1000);
			strcpy(rl.parte, nome);
			rl.parte_ms = agora;
			char e[48];
			s_printf(e, "cópia da NAND (eMMC/%s)", nome);
			_rl_etapa(e);
			if (nome[0] == 'B')
				rl.pct10 = -1;
		}
		// A barra da GPP vai de 0 a 100% por todas as partes (00, 01...): uma linha a cada 10%.
		if (rl.parte[0] >= '0' && rl.parte[0] <= '9' && rh_gui.bar)
		{
			int pct = lv_bar_get_value(rh_gui.bar);
			if (pct / 10 > rl.pct10)
			{
				rl.pct10 = pct / 10;
				if (pct)
					_rlf("Cópia da GPP: %d%%", rl.pct10 * 10);
			}
		}
	}
	_rl_nyx(false);
}

// A barra de progresso é redesenhada a cada passo do Nyx (manual_system_maintenance): é ali que o RH Boot olha o
// que o dump_emummc_file() está fazendo, sem mudar o código do hekate.
static bool _barra_design(lv_obj_t *bar, const lv_area_t *mask, lv_design_mode_t mode)
{
	bool r = rl_barra_design(bar, mask, mode);
	if (mode == LV_DESIGN_DRAW_MAIN && rl.copiando)
		_rl_acompanhar();
	return r;
}

static void _rl_ini()
{
	emummc_cfg_t emu;
	load_emummc_cfg(&emu);
	if (!_existe(ARQ_EMUMMC_INI))
		_rl("emummc.ini: não existe");
	else
		_rlf("emummc.ini: enabled=%d, sector=0x%x, path=%s", emu.enabled, emu.sector, emu.path ? emu.path : "(nenhum)");
	free(emu.path);
	free(emu.nintendo_path);
}

static void _caixa_backup(bool marcada)
{
	rh.backup = marcada;
	lv_obj_set_style(rh.bk_caixa, marcada ? &st_cb_box_on : &st_cb_box);
	lv_obj_set_hidden(rh.bk_check, !marcada);
}

// Caixa "Copiar também os jogos instalados no microSD" (D3-40): só marca quando cabe.
static void _caixa_jogos(bool marcada)
{
	rh.jogos = marcada && rh.jogos_cabe;
	if (!rh.jg_caixa)
		return;
	lv_obj_set_style(rh.jg_caixa, rh.jogos ? &st_cb_box_on : &st_cb_box);
	lv_obj_set_hidden(rh.jg_check, !rh.jogos);
}

/* Janela de progresso. As etiquetas do Nyx (label_info/log/finish, em inglês) ficam
   escondidas; a barra e a porcentagem são as que o código do Nyx atualiza. */
static void _janela_trabalho(const char *titulo, const char *nota)
{
	lv_obj_t *painel;
	_criar_popup(1040, 400, &painel);
	rh.tela = TELA_TRABALHO;

	lv_obj_t *l = _label(painel, &st_titulo, titulo);
	lv_obj_set_pos(l, 60, 40);

	rh.lbl_passo = _label(painel, &st_botao_txt, "");
	lv_obj_set_pos(rh.lbl_passo, 60, 110);

	memset(&rh_gui, 0, sizeof(rh_gui));

	rh_gui.bar = lv_bar_create(painel, NULL);
	lv_bar_set_style(rh_gui.bar, LV_BAR_STYLE_BG, &st_barra_bg);
	lv_bar_set_style(rh_gui.bar, LV_BAR_STYLE_INDIC, &st_barra);
	lv_obj_set_size(rh_gui.bar, 800, 28);
	lv_obj_set_pos(rh_gui.bar, 60, 170);
	lv_bar_set_range(rh_gui.bar, 0, 100);
	lv_bar_set_value(rh_gui.bar, 0);
	rl_barra_design = lv_obj_get_design_func(rh_gui.bar);
	lv_obj_set_design_func(rh_gui.bar, _barra_design);

	rh_gui.label_pct = lv_label_create(painel, NULL);
	lv_obj_set_style(rh_gui.label_pct, &st_botao_txt);
	lv_label_set_recolor(rh_gui.label_pct, true);
	lv_label_set_text(rh_gui.label_pct, " "SYMBOL_DOT" 0%");
	lv_obj_set_pos(rh_gui.label_pct, 880, 170);

	// Cores da barra: copiando (Nyx: branco) e conferindo o backup (Nyx: verde-água).
	rh_gui.bar_white_bg   = &st_barra_bg;
	rh_gui.bar_white_ind  = &st_barra;
	rh_gui.bar_teal_bg    = &st_barra_bg;
	rh_gui.bar_teal_ind   = &st_barra_verifica;
	rh_gui.bar_orange_bg  = &st_barra_bg;
	rh_gui.bar_orange_ind = &st_barra;

	l = _label(painel, &st_atencao,
		SYMBOL_WARNING"  Não desligue o console nem tire o microSD até terminar.");
	lv_obj_set_pos(l, 60, 250);
	l = _label(painel, &st_sub, nota);
	lv_obj_set_pos(l, 60, 296);

	rh_gui.label_info = lv_label_create(painel, NULL);
	rh_gui.label_log = lv_label_create(painel, NULL);
	rh_gui.label_finish = lv_label_create(painel, NULL);
	lv_label_set_text(rh_gui.label_info, "");
	lv_label_set_text(rh_gui.label_log, "");
	lv_label_set_text(rh_gui.label_finish, "");
	lv_obj_set_hidden(rh_gui.label_info, true);
	lv_obj_set_hidden(rh_gui.label_log, true);
	lv_obj_set_hidden(rh_gui.label_finish, true);
}

static void _passo(const char *txt)
{
	lv_label_set_text(rh.lbl_passo, rh_pt(txt));
	lv_bar_set_style(rh_gui.bar, LV_BAR_STYLE_INDIC, &st_barra);
	lv_bar_set_value(rh_gui.bar, 0);
	lv_label_set_text(rh_gui.label_pct, " "SYMBOL_DOT" 0%");
	manual_system_maintenance(true);
}

// Backup de BOOT0, BOOT1 e PRODINFO. Devolve 0 se tudo ficou no microSD; senão escreve a
// mensagem em erro.
static int _fazer_backup(char *erro)
{
	int res = 0;
	char caminho[128];

	if (emmc_initialize(false))
	{
		_rl("Backup: não consegui ler a NAND do console");
		strcpy(erro, "Não consegui ler a NAND do console.");
		return 1;
	}

	rh_gui.txt_buf = (char *)malloc(SZ_16K);
	rh_gui.base_path = (char *)malloc(128);
	rh_gui.raw_emummc = false;
	f_getfree("", &sd_fs.free_clst, NULL);

	// Conferência "Full" do Nyx durante o backup (são só ~12 MiB). Volta ao valor do usuário.
	u32 verificacao = n_cfg.verification;
	if (n_cfg.verification < VERIFICA_BACKUP)
		n_cfg.verification = VERIFICA_BACKUP;

	for (int n = 0; n < 3 && !res; n++)
	{
		emmc_part_t p;
		char txt[96];
		if (!_parte_backup(n, &p))
		{
			strcpy(erro, "Não achei a partição PRODINFO na NAND.");
			res = 1;
			break;
		}

		s_printf(txt, "Passo 1 de %d: backup de %s (%d de 3)", rh.passos, p.name, n + 1);
		_passo(txt);
		s_printf(txt, "backup de %s (%d de 3)", p.name, n + 1);
		_rl_etapa(txt);

		u64 tam = (u64)(p.lba_end - p.lba_start + 1) * EMMC_BLOCKSIZE;
		_caminho_backup(caminho, n, p.name, false);
		char log_cam[48]; // sem o número de série
		s_printf(log_cam, "backup/<sn>%s/%s", n < 2 ? "" : "/partitions", p.name);
		int e = _backup_existe(caminho, tam);
		if (e > 0)
		{
			_rlf("Backup de %s: já existe com o tamanho certo (%s, %d KiB); fica como está", p.name, log_cam, (u32)(tam >> 10));
			continue; // já existe com o tamanho certo: fica como está.
		}
		if (e < 0)
		{
			_rlf("Backup de %s: já existe com outro tamanho (%s); parou", p.name, log_cam);
			s_printf(erro, "Já existe um backup de %s com outro tamanho:\n%s\n"
				"Confira pelo PC, ou desmarque o backup.", p.name, caminho);
			res = 1;
			break;
		}

		// Pastas do backup do Nyx: backup/<sn>[/partitions].
		_caminho_backup(caminho, n, p.name, true);
		strcpy(rh_gui.base_path, caminho);
		*strrchr(rh_gui.base_path, '/') = 0;

		emmc_set_partition(n < 2 ? (u32)(n + 1) : EMMC_GPP);
		if (rhboot_dump_emmc_part(&rh_gui, caminho, &emmc_storage, &p))
		{
			_rlf("Backup de %s: FALHOU (%s)", p.name, log_cam);
			s_printf(erro, "O backup de %s não terminou.", p.name);
			res = 1;
		}
		else
			_rlf("Backup de %s: copiado e conferido (%s, %d KiB)", p.name, log_cam, (u32)(tam >> 10));
	}

	n_cfg.verification = verificacao;
	emmc_end();
	free(rh_gui.txt_buf);
	free(rh_gui.base_path);
	rh_gui.txt_buf = NULL;
	rh_gui.base_path = NULL;

	return res;
}

// Lê um arquivo pequeno (até 4 KiB) inteiro. NULL se não existe.
static char *_ler_pequeno(const char *caminho, u32 *tam)
{
	FIL f;
	*tam = 0;
	if (f_open(&f, caminho, FA_READ))
		return NULL;
	char *buf = (char *)malloc(SZ_4K + 1);
	UINT lidos = 0;
	f_read(&f, buf, SZ_4K, &lidos);
	f_close(&f);
	buf[lidos] = 0;
	*tam = lidos;
	return buf;
}

// Põe de volta o emummc.ini de antes da cópia (ou apaga o novo, se antes não havia).
static void _restaurar_ini(const char *antes, u32 tam)
{
	if (!antes)
	{
		f_unlink(ARQ_EMUMMC_INI);
		return;
	}
	FIL f;
	if (f_open(&f, ARQ_EMUMMC_INI, FA_WRITE | FA_CREATE_ALWAYS))
		return;
	UINT escritos;
	f_write(&f, antes, tam, &escritos);
	f_close(&f);
}

// Confere o que o dump_emummc_file() deixou. Vale a pasta do emummc.ini se ela é uma emuMMC/SDxx que não existia
// antes da cópia, está completa e o Nyx terminou com "Finished!". A pasta prevista é só a conta do RH Boot: se o
// Nyx usou outra, vale a do emummc.ini (CE-2). true = passou (usada = a pasta).
static bool _conferir_resultado(const char *prevista, u32 gpp_sec, char *usada)
{
	rh_conf_falha = NULL;
	usada[0] = 0;

	const char *fim = rh_gui.label_finish ? lv_label_get_text(rh_gui.label_finish) : "";
	bool ok = _conf("o Nyx terminou com \"Finished!\"", strstr(fim, "Finished!") != NULL);

	emummc_cfg_t emu;
	load_emummc_cfg(&emu);
	ok &= _conf("emummc.ini ligado (enabled=1, sector=0x0, path)", emu.enabled && !emu.sector && emu.path);
	int n = emu.path ? _num_pasta(emu.path) : -1;
	ok &= _conf("path do emummc.ini é uma pasta emuMMC/SDxx", n >= 0);
	if (n >= 0)
	{
		ok &= _conf("a pasta não existia antes da cópia", !rh_antes.estado[n]);
		strcpy(usada, emu.path);
		ok &= _conferir_pasta(usada, gpp_sec);
		ok &= _conf_nintendo(&emu, usada);
	}
	free(emu.path);
	free(emu.nintendo_path);

	ok &= _conf("o Nyx acha a emuNAND (emummc.ini + eMMC/00)", _tem_emummc());

	if (usada[0] && strcmp(usada, prevista))
		_rlf("A pasta do emummc.ini (%s) é diferente da prevista (%s): vale a do emummc.ini", usada, prevista);
	return ok;
}

// Aviso do fim de uma operação: vai para o log (a frase da tela) e fecha o log. Com falha=true acrescenta a linha
// "Log: rhpack/logs/rhboot-emunand.txt". A janela cresce com o número de linhas (os "Detalhes" já vêm cortados).
static void _fim_aviso(const char *titulo, const char *texto, bool falha)
{
	char t[1400];
	strcpy(t, texto);
	if (falha && rl.ativo)
		strcat(t, "\n\n" LOG_TELA);
	_rlf("Na tela: %s", titulo); // o texto vai à parte: pode passar do tamanho do _rlf
	_rl(t);
	rl.ativo = false;

	u32 linhas = 1;
	for (const char *p = t; *p; p++)
		linhas += *p == '\n';
	lv_coord_t h = 100 + linhas * 30 + 110;
	if (h < 360)
		h = 360;
	if (h > 700)
		h = 700;
	// Botões apertados durante a cópia não fecham o aviso sozinhos.
	rh.primeira_leitura = true;
	_aviso_tam(titulo, t, 1100, h);
}

static void _fim_trabalho_ex(const char *titulo, const char *texto, bool falha)
{
	if (rh_gui.label_log)
		_rl_nyx(true);
	// A janela de progresso (com as etiquetas do Nyx) é apagada aqui.
	rh_gui.label_log = NULL;
	rh_gui.label_info = NULL;
	rh_gui.label_finish = NULL;
	rh_gui.bar = NULL;
	rl.copiando = false;
	_fim_aviso(titulo, texto, falha);
}

static void _fim_trabalho(const char *titulo, const char *texto)
{
	_fim_trabalho_ex(titulo, texto, strcmp(titulo, "emuNAND criada") != 0);
}

// Uma linha com as pastas emuMMC/SDxx que existiam antes da cópia.
static void _rl_pastas(const char *titulo, const rh_pastas_t *p)
{
	static const char *nomes[] = { "", "incompleta", "completa", "com file_based, mas não confere" };
	char t[520];
	strcpy(t, titulo);
	u32 n = 0;
	for (int j = 0; j < 100 && strlen(t) < 440; j++)
	{
		if (!p->estado[j])
			continue;
		s_printf(t + strlen(t), "%s SD%c%c (%s, %d MiB)", n++ ? "," : "", '0' + j / 10, '0' + j % 10,
			nomes[p->estado[j]], p->mib[j]);
	}
	if (!n)
		strcat(t, " nenhuma");
	_rl(t);
}

/* ------------------- Copiar os jogos do microSD para a emuNAND (Correção sysNAND, D3-40)

   Copia a pasta Nintendo/ da raiz do microSD (os jogos que a NAND original instalou no cartão) para
   <path da emuNAND>/Nintendo. A origem só é lida: nada nela é apagado, movido, renomeado nem mudado. Arquivo que já
   está no destino fica como está (pula e conta). Cada arquivo é gravado como <nome>.rhcopia e só ganha o nome certo
   depois de conferido o tamanho: uma cópia que parou no meio nunca fica com o nome de um arquivo do jogo. As pastas com
   o atributo de arquivo (os NCAs grandes no FAT32 são pastas com o "archive bit") saem com ele também. */
#define JOGOS_ORIGEM "Nintendo"
#define JOGOS_TMP    ".rhcopia"
#define JOGOS_BUF    SZ_4M
#define JOGOS_CAM    512
#define JOGOS_FOTO1  "A cópia é uma foto de agora. Jogos instalados depois na NAND original"
#define JOGOS_FOTO2  "não aparecem na emuNAND."

static struct _rh_jogos_t
{
	u32 arquivos, pastas;        // na origem
	u64 bytes;
	u32 a_copiar;                // os que ainda não estão no destino
	u64 a_copiar_bytes;
	u64 ocupa;                   // a_copiar_bytes arredondado aos clusters do microSD
	u32 copiados, pulados;
	u64 copiados_bytes, pulados_bytes, feito;
	bool cancelado;
	char erro[300];
	u8  *buf;
	int  pct;
} rj;

static u32 _mib(u64 b)
{
	return (u32)((b + SZ_1M - 1) >> 20);
}

// Soma a origem; dest = NULL: nada está no destino ainda. Não muda nada.
static void _jogos_medir(const char *orig, const char *dest)
{
	DIR d;
	FILINFO *fi = (FILINFO *)malloc(sizeof(FILINFO));
	char *o = (char *)malloc(JOGOS_CAM), *de = (char *)malloc(JOGOS_CAM);
	u64 cl = (u64)(sd_fs.csize ? sd_fs.csize : 64) * 512;
	if (!f_opendir(&d, orig))
	{
		while (!f_readdir(&d, fi) && fi->fname[0])
		{
			if (strlen(orig) + strlen(fi->fname) + 2 > JOGOS_CAM - 16 ||
				(dest && strlen(dest) + strlen(fi->fname) + 2 > JOGOS_CAM - 16))
				continue; // não cabe no caminho (não acontece na pasta Nintendo)
			s_printf(o, "%s/%s", orig, fi->fname);
			if (dest)
				s_printf(de, "%s/%s", dest, fi->fname);
			if (fi->fattrib & AM_DIR)
			{
				rj.pastas++;
				_jogos_medir(o, dest ? de : NULL);
				continue;
			}
			rj.arquivos++;
			rj.bytes += fi->fsize;
			if (!dest || !_existe(de))
			{
				rj.a_copiar++;
				rj.a_copiar_bytes += fi->fsize;
				rj.ocupa += (fi->fsize + cl - 1) / cl * cl;
			}
		}
		f_closedir(&d);
	}
	free(fi);
	free(o);
	free(de);
}

static void _jogos_barra()
{
	u32 t = (u32)(rj.a_copiar_bytes >> 16) + 1;
	int pct = MIN((u32)(rj.feito >> 16) * 100 / t, 100);
	if (pct == rj.pct || !rh_gui.bar)
		return;
	if (pct / 10 != rj.pct / 10 && pct)
		_rlf("Cópia dos jogos: %d%%", pct / 10 * 10);
	rj.pct = pct;
	char txt[24];
	lv_bar_set_value(rh_gui.bar, pct);
	s_printf(txt, " "SYMBOL_DOT" %d%%", pct);
	lv_label_set_text(rh_gui.label_pct, txt);
	manual_system_maintenance(true);
}

// 0 = copiado ou pulado; 1 = parou (rj.erro, ou rj.cancelado).
static int _jogos_arquivo(const char *o, const char *d, u64 tam)
{
	if (_existe(d))
	{
		rj.pulados++;
		rj.pulados_bytes += tam;
		return 0;
	}

	char tmp[JOGOS_CAM + 16];
	s_printf(tmp, "%s" JOGOS_TMP, d);
	FIL fo, fd;
	if (f_open(&fo, o, FA_READ))
	{
		s_printf(rj.erro, "Não consegui ler %s.", o);
		return 1;
	}
	if (f_open(&fd, tmp, FA_WRITE | FA_CREATE_ALWAYS))
	{
		f_close(&fo);
		s_printf(rj.erro, "Não consegui criar %s no microSD.", tmp);
		return 1;
	}

	int r = 0;
	u64 feito = 0;
	while (true)
	{
		// Cancelar: VOL+ e VOL- juntos, como nas cópias do Nyx.
		if (btn_read_vol() == (BTN_VOL_UP | BTN_VOL_DOWN))
		{
			rj.cancelado = true;
			r = 1;
			break;
		}
		UINT l = 0, e = 0;
		if (f_read(&fo, rj.buf, JOGOS_BUF, &l))
		{
			s_printf(rj.erro, "Não consegui ler %s.", o);
			r = 1;
			break;
		}
		if (!l)
			break;
		if (f_write(&fd, rj.buf, l, &e) || e != l)
		{
			s_printf(rj.erro, "O microSD encheu ou parou de gravar em %s.", d);
			r = 1;
			break;
		}
		feito += l;
		rj.feito += l;
		_jogos_barra();
	}
	f_close(&fo);
	if (f_close(&fd) && !r)
	{
		s_printf(rj.erro, "O microSD parou de gravar em %s.", d);
		r = 1;
	}
	if (!r && (feito != tam || !_tam_igual(tmp, tam)))
	{
		s_printf(rj.erro, "Conferência de tamanho: %s ficou diferente da origem.", d);
		r = 1;
	}
	if (!r && f_rename(tmp, d))
	{
		s_printf(rj.erro, "Não consegui dar o nome final a %s.", d);
		r = 1;
	}
	if (r)
	{
		f_unlink(tmp); // só a cópia pela metade, no destino
		return 1;
	}
	rj.copiados++;
	rj.copiados_bytes += tam;
	return 0;
}

static int _jogos_pasta(const char *orig, const char *dest, BYTE attr)
{
	FRESULT fr = f_mkdir(dest);
	if (fr == FR_OK)
	{
		if (attr & AM_ARC)
			f_chmod(dest, AM_ARC, AM_ARC);
	}
	else if (fr != FR_EXIST)
	{
		s_printf(rj.erro, "Não consegui criar a pasta %s.", dest);
		return 1;
	}

	DIR d;
	if (f_opendir(&d, orig))
	{
		s_printf(rj.erro, "Não consegui ler a pasta %s.", orig);
		return 1;
	}
	FILINFO *fi = (FILINFO *)malloc(sizeof(FILINFO));
	char *o = (char *)malloc(JOGOS_CAM), *de = (char *)malloc(JOGOS_CAM);
	int r = 0;
	while (!r && !f_readdir(&d, fi) && fi->fname[0])
	{
		if (strlen(orig) + strlen(fi->fname) + 2 > JOGOS_CAM - 16 || strlen(dest) + strlen(fi->fname) + 2 > JOGOS_CAM - 16)
		{
			s_printf(rj.erro, "Caminho grande demais em %s.", orig);
			r = 1;
			break;
		}
		s_printf(o, "%s/%s", orig, fi->fname);
		s_printf(de, "%s/%s", dest, fi->fname);
		r = fi->fattrib & AM_DIR ? _jogos_pasta(o, de, fi->fattrib) : _jogos_arquivo(o, de, fi->fsize);
	}
	f_closedir(&d);
	free(fi);
	free(o);
	free(de);
	return r;
}

// A cópia inteira, com o log (a janela de trabalho já está aberta; SD montado). resumo = o texto da tela.
// 0 = copiou; 1 = parou num erro; 2 = cancelada (VOL+ e VOL-).
static int _jogos_fazer(const char *dest, char *resumo)
{
	char a[16], b[16], c[16];
	memset(&rj, 0, sizeof(rj));
	rj.pct = -1;
	resumo[0] = 0;

	_rlf("Copiar jogos: origem %s (a pasta da raiz, só leitura), destino %s", JOGOS_ORIGEM, dest);
	f_getfree("", &sd_fs.free_clst, NULL);
	u32 livre = (u32)(((u64)sd_fs.free_clst * sd_fs.csize) >> 11);
	_jogos_medir(JOGOS_ORIGEM, dest);
	_rlf("Origem: %d arquivos em %d pastas (%d MiB); faltam no destino %d arquivos (%d MiB, ocupam %d MiB); "
		"livres %d MiB", rj.arquivos, rj.pastas, _mib(rj.bytes), rj.a_copiar, _mib(rj.a_copiar_bytes), _mib(rj.ocupa), livre);
	u32 precisa = _mib(rj.ocupa) + FOLGA_MIB;
	if (livre < precisa)
	{
		_tam(a, precisa - livre);
		s_printf(rj.erro, "Faltam %s no microSD para os jogos (com a folga de 1 GB).", a);
		_rlf("Cópia dos jogos: FALHOU (%s)", rj.erro);
		s_printf(resumo, "%s\nNada foi copiado.", rj.erro);
		return 1;
	}

	FILINFO fi;
	BYTE attr = !f_stat(JOGOS_ORIGEM, &fi) ? fi.fattrib : 0;
	rj.buf = (u8 *)malloc(JOGOS_BUF);
	int r = _jogos_pasta(JOGOS_ORIGEM, dest, attr);
	free(rj.buf);
	rj.buf = NULL;

	_tam(a, _mib(rj.copiados_bytes));
	_tam(b, _mib(rj.pulados_bytes));
	_tam(c, _mib(rj.copiados_bytes + rj.pulados_bytes));
	_rlf("Cópia dos jogos: copiados %d arquivos (%s), pulados %d (já estavam na emuNAND, %s), total %s",
		rj.copiados, a, rj.pulados, b, c);
	if (rj.cancelado)
	{
		_rl("Cópia dos jogos: cancelada (VOL+ e VOL-); a cópia pela metade foi apagada do destino");
		s_printf(resumo, "A cópia dos jogos foi cancelada (VOL+ e VOL-).\n"
			"Ficaram %d arquivos copiados (%s); o que estava pela metade foi apagado.", rj.copiados, a);
		return 2;
	}
	if (r)
	{
		_rlf("Cópia dos jogos: FALHOU (%s)", rj.erro);
		s_printf(resumo, "A cópia dos jogos parou: %s\nFicaram %d arquivos copiados (%s).", rj.erro, rj.copiados, a);
		return 1;
	}

	bool ok = _conf("cópia dos jogos: todos os arquivos da origem estão no destino",
		rj.copiados + rj.pulados == rj.arquivos);
	ok &= _conf("cópia dos jogos: tamanho igual ao da origem", rj.copiados_bytes + rj.pulados_bytes == rj.bytes);
	_rl("A pasta Nintendo da raiz só foi lida: nada nela foi apagado, movido nem mudado");
	if (!ok)
	{
		s_printf(resumo, "A conferência da cópia dos jogos falhou (%d copiados, %d pulados de %d).",
			rj.copiados, rj.pulados, rj.arquivos);
		return 1;
	}
	s_printf(resumo, "Jogos: %d arquivos copiados (%s); %d já estavam na emuNAND e ficaram.", rj.copiados, a, rj.pulados);
	return 0;
}

static void _trabalho(void *param)
{
	char erro[256];
	char det[300];
	char txt[1200];
	char a[16], b[16], c[16];
	char pasta[32];
	rh_medida_t m;

	erro[0] = 0;
	manual_system_maintenance(true);

	if (sd_mount())
	{
		_fim_trabalho("Erro", "Não consegui ler o microSD. Nada foi feito.");
		return;
	}

	// 0. Log (CE-5): versão, bateria, microSD e NAND.
	_rl_abrir("Criar emuNAND");
	_medir(&m);
	if (m.emmc_ok)
		strncpy(rl.sn, emmcsn_path_impl(NULL, "", "", &emmc_storage), sizeof(rl.sn) - 1);
	bool carregando;
	u32 bateria = _bateria(&carregando);
	_rlf("Bateria: %d%% (carregador: %s)", bateria, carregando ? "sim" : "não");
	_gb(a, m.livre_mib);
	_rlf("microSD: %s livres (%d MiB), cluster de %d KiB, %s", a, m.livre_mib, sd_fs.csize / 2,
		sd_fs.fs_type == FS_EXFAT ? "exFAT" : sd_fs.fs_type == FS_FAT32 ? "FAT32" : "FAT");
	if (m.emmc_ok)
		_rlf("NAND: BOOT0 %d MiB, BOOT1 %d MiB, GPP %d MiB; a emuNAND ocupa %d MiB (BOOT0 e BOOT1 com 4 MiB)",
			m.boot_mib, m.boot_mib, m.gpp_sec >> 11, m.emu_mib);
	else
		_rl("NAND: não consegui ler");
	_rlf("Backup de BOOT0, BOOT1 e PRODINFO: %s", rh.backup ? "marcado" : "desmarcado");
	if (rh.jogos)
		_rlf("Copiar também os jogos instalados no microSD: marcado (%d arquivos, ocupam %d MiB)",
			rh.jogos_arq, rh.jogos_mib);
	else
		_rlf("Copiar também os jogos instalados no microSD: desmarcado%s%s%s", rh.jogos_motivo[0] ? " (" : "",
			rh.jogos_motivo, rh.jogos_motivo[0] ? ")" : "");
	_rl_ini();
	rh.passos = (rh.backup ? 1 : 0) + 1 + (rh.jogos ? 1 : 0);

	// 1. Backup (marcado por padrão).
	bool backup_feito = false;
	if (rh.backup)
	{
		if (_fazer_backup(erro))
		{
			_resumo_log(det, sizeof(det));
			s_printf(txt, "%s\nA emuNAND não foi criada.\nParou na etapa: %s.%s%s", erro, rl.etapa,
				det[0] ? "\n\nDetalhes:\n" : "", det);
			_fim_trabalho("Backup não terminou", txt);
			sd_unmount();
			return;
		}
		backup_feito = true;
	}

	// 2. Espaço livre: tamanho exato da emuNAND + folga.
	_passo("Conferindo o espaço livre no microSD");
	_rl_etapa("conferência do espaço livre");
	_medir(&m);
	if (!m.sd_ok || !m.emmc_ok)
	{
		_fim_trabalho("Erro", !m.sd_ok ? "Não consegui ler o microSD." : "Não consegui ler a NAND do console.");
		sd_unmount();
		return;
	}
	u32 precisa = m.emu_mib + FOLGA_MIB;
	_rlf("Espaço: precisa de %d MiB (emuNAND + folga de %d MiB), livres %d MiB", precisa, FOLGA_MIB, m.livre_mib);
	if (m.livre_mib < precisa)
	{
		_gb(a, precisa);
		_gb(b, m.livre_mib);
		_gb(c, precisa - m.livre_mib);
		s_printf(txt, "Faltam %s no microSD.\n"
			"A emuNAND precisa de %s (NAND + folga de 1 GB); livres: %s.\n"
			"Libere espaço ou use um microSD maior. A emuNAND não foi criada.%s",
			c, a, b, backup_feito ? "\nO backup de BOOT0, BOOT1 e PRODINFO ficou no microSD." : "");
		_fim_trabalho("Falta espaço", txt);
		sd_unmount();
		return;
	}

	// 3. emuMMC em arquivo, com o código do Nyx (cria emuMMC/SDxx e grava o emummc.ini no fim).
	_rl_etapa("escolha da pasta emuMMC/SDxx");
	if (!_pasta_nova(pasta))
	{
		_fim_trabalho("Não deu certo", "Já há 100 pastas em emuMMC (SD00 a SD99).\n"
			"Apague as que não usa pelo PC. A emuNAND não foi criada.");
		sd_unmount();
		return;
	}
	_ver_pastas(&rh_antes, m.gpp_sec);
	_rl_pastas("Pastas emuMMC/SDxx antes da cópia:", &rh_antes);
	_rlf("Pasta prevista: %s", pasta);
	u32 ini_tam = 0;
	char *ini_antes = _ler_pequeno(ARQ_EMUMMC_INI, &ini_tam);

	if (rh.passos > 1)
	{
		s_printf(txt, "Passo %d de %d: copiando a NAND para o microSD", rh.backup ? 2 : 1, rh.passos);
		_passo(txt);
	}
	else
		_passo("Copiando a NAND para o microSD");
	_rl_etapa("cópia da NAND (começo)");
	rl.copiando = true;
	rl.nyx_pos = 0;
	rl.parte[0] = 0;
	dump_emummc_file(&rh_gui);
	_rl_acompanhar();
	rl.copiando = false;
	_rl_nyx(true);
	{
		char fim[160];
		_sem_cores(lv_label_get_text(rh_gui.label_finish), fim, sizeof(fim));
		bool terminou = strstr(fim, "Finished!") != NULL;
		if (rl.parte[0] && terminou)
			_rlf("Parte eMMC/%s copiada (%d s)", rl.parte, (get_tmr_ms() - rl.parte_ms) / 1000);
		if (fim[0])
			_rlf("Nyx (fim): %s", fim);
		if (terminou)
			_rl_etapa("conferência do resultado");
	}

	// 4. Resultado: a pasta que vale é a do emummc.ini, se for uma emuMMC/SDxx nova e completa e o Nyx terminou.
	sd_mount();
	_rl_ini();
	char usada[32];
	bool ok = _conferir_resultado(pasta, m.gpp_sec, usada);

	if (ok)
	{
		rh.tem_emummc = true;
		_textos_cartao_emu();
		s_printf(txt, "A cópia da NAND está no microSD, em %s.\n"
			"A NAND original não foi alterada e liga sem nada do pack.\n"
			"A emuNAND usa %s/Nintendo e não fala com a Nintendo:\n"
			"nada de eShop nem login da conta Nintendo nela.\n", usada, usada);

		// 5. Jogos do microSD (D3-40): só depois da emuNAND conferida; a origem só é lida.
		int rj_r = 0;
		if (rh.jogos)
		{
			char p[64], resumo[400];
			s_printf(p, "Passo %d de %d: copiando os jogos do microSD", rh.passos, rh.passos);
			_passo(p);
			_rl_etapa("cópia dos jogos");
			s_printf(rh.jogos_dest, "%s/Nintendo", usada);
			rj_r = _jogos_fazer(rh.jogos_dest, resumo);
			s_printf(txt + strlen(txt), "%s\n", resumo);
			if (rj_r)
				strcat(txt, "A emuNAND está pronta; para terminar os jogos, use\n"
					"Avançado > Copiar jogos do microSD para a emuNAND.\n");
			else
				strcat(txt, JOGOS_FOTO1 "\n" JOGOS_FOTO2 "\n");
		}
		strcat(txt, "Em Configurações > Sistema, a versão da emuNAND tem \"AMS\" e \"E\".\n"
			"Desligue \"Arquivar software automaticamente\" em Gerenciamento de dados.\n\n"
			"Aperte A ou toque em \"Entrar na emuNAND\" para iniciar\n"
			"a Atmosphère com o Horizon OC.");
		_fim_trabalho_ex(rj_r ? "emuNAND criada (jogos: não terminou)" : "emuNAND criada", txt, rj_r != 0);
	}
	else
	{
		_resumo_log(det, sizeof(det));
		bool cancelada = strstr(lv_label_get_text(rh_gui.label_log), "cancelled") != NULL;
		char etapa[160];
		if (!strcmp(rl.etapa, "conferência do resultado") && rh_conf_falha)
			s_printf(etapa, "conferência do resultado (%s)", rh_conf_falha);
		else
			strcpy(etapa, rl.etapa);

		// O emummc.ini volta a ser o de antes: nada fica ativado.
		emummc_cfg_t emu;
		load_emummc_cfg(&emu);
		int n = emu.path ? _num_pasta(emu.path) : -1;
		bool ini_novo = n >= 0 && !rh_antes.estado[n];
		free(emu.path);
		free(emu.nintendo_path);
		if (ini_novo)
		{
			_restaurar_ini(ini_antes, ini_tam);
			_rl(ini_antes ? "emummc.ini: voltou a ser o de antes da cópia" : "emummc.ini: o novo foi apagado (antes não havia)");
		}

		// Pastas que esta cópia criou: só sai o que é de uma cópia incompleta (nunca uma com file_based).
		char pasta_txt[160];
		pasta_txt[0] = 0;
		for (int j = 0; j < 100; j++)
		{
			char p[16];
			_nome_pasta(p, j);
			if (rh_antes.estado[j] || f_stat(p, NULL))
				continue;
			int r = _limpar_pasta(p);
			_rlf("Limpeza de %s: %s", p, r > 0 ? "apagada" : "ficou (tem file_based ou outros arquivos)");
			if (strlen(pasta_txt) < sizeof(pasta_txt) - 64)
				s_printf(pasta_txt + strlen(pasta_txt), r > 0 ? "%sA pasta incompleta %s foi apagada." :
					"%sA pasta %s ficou no microSD.", pasta_txt[0] ? "\n" : "", p);
		}
		if (!pasta_txt[0])
			strcpy(pasta_txt, "Nenhuma pasta nova ficou no microSD.");

		if (cancelada)
		{
			s_printf(txt, "A cópia foi cancelada (VOL+ e VOL-) e nada foi ativado.\n%s", pasta_txt);
			_fim_trabalho("Cópia cancelada", txt);
		}
		else
		{
			s_printf(txt, "A emuNAND não foi criada e nada foi ativado.\nParou na etapa: %s.\n%s%s%s",
				etapa, pasta_txt, det[0] ? "\n\nDetalhes:\n" : "", det);
			_fim_trabalho("Não deu certo", txt);
		}
	}
	free(ini_antes);

	sd_unmount();
}

static void _comecar_criar()
{
	bool carregando;
	u32 bateria = _bateria(&carregando);
	if (bateria < BATERIA_MIN && !carregando)
	{
		char txt[160];
		s_printf(txt, "A bateria está em %d%%. Ligue o carregador\nou carregue até %d%% antes de criar a emuNAND.",
			bateria, BATERIA_MIN);
		_aviso("Bateria fraca", txt);
		return;
	}

	_janela_trabalho("Criando a emuNAND",
		"Pode levar de 20 a 40 minutos. Deixe o console no carregador.\n"
		"Para cancelar, segure VOL+ e VOL- juntos.");
	// Roda fora da leitura do toque/Joy-Con, como o Nyx faz com tarefas longas.
	lv_task_t *t = lv_task_create(_trabalho, LV_TASK_ONESHOT, LV_TASK_PRIO_MID, NULL);
	lv_task_once(t);
}

static rh_pastas_t rh_agora;   // pastas emuMMC/SDxx vistas ao abrir a janela Criar emuNAND

static void _usar_existente();
static void _apagar_incompletas();

static void _criar_selecao()
{
	for (int i = 0; i < rh.criar_n; i++)
		lv_btn_set_style(rh.criar_btn[i], LV_BTN_STYLE_REL, i == rh.criar_sel ? &st_item_sel : &st_item);
}

static void _criar_escolher(int i)
{
	switch (rh.criar_tipo[i])
	{
	case ITEM_USAR:
		_usar_existente();
		break;
	case ITEM_APAGAR:
		_apagar_incompletas();
		break;
	default:
		_comecar_criar();
		break;
	}
}

static lv_res_t _criar_item_acao(lv_obj_t *btn)
{
	for (int i = 0; i < rh.criar_n; i++)
	{
		if (rh.criar_btn[i] == btn)
		{
			rh.criar_sel = i;
			_criar_escolher(i);
			break;
		}
	}
	return LV_RES_INV;
}

static lv_res_t _criar_voltar_acao(lv_obj_t *btn)
{
	_fechar_popup();
	return LV_RES_INV;
}

static lv_res_t _criar_caixa_acao(lv_obj_t *btn)
{
	_caixa_backup(!rh.backup);
	return LV_RES_OK;
}

static lv_res_t _criar_jogos_acao(lv_obj_t *btn)
{
	_caixa_jogos(!rh.jogos);
	return LV_RES_OK;
}

static lv_obj_t *_criar_item(lv_obj_t *painel, int tipo, lv_coord_t x, lv_coord_t y, lv_coord_t w, const char *txt)
{
	lv_obj_t *b = lv_btn_create(painel, NULL);
	lv_btn_set_style(b, LV_BTN_STYLE_REL, &st_item);
	lv_btn_set_style(b, LV_BTN_STYLE_PR, &st_item_toque);
	lv_obj_set_size(b, w, 56);
	lv_obj_set_pos(b, x, y);
	lv_btn_set_action(b, LV_BTN_ACTION_CLICK, _criar_item_acao);
	_label(b, &st_botao_txt, txt);
	rh.criar_tipo[rh.criar_n] = tipo;
	rh.criar_btn[rh.criar_n++] = b;
	return b;
}

/* Janela de confirmação: tamanhos, caixa do backup (marcada) e botões. Com uma emuNAND completa que não está ligada,
   oferece primeiro "Usar a emuNAND que já está no microSD" (só grava o emummc.ini); com cópias incompletas de
   tentativas antigas, "Apagar cópias incompletas" (Correção emuNAND, CE-3). */
static void _criar_emunand()
{
	rh_medida_t m;
	_medir(&m);
	if (m.sd_ok && m.emmc_ok)
		_ver_pastas(&rh_agora, m.gpp_sec);
	// Jogos na pasta Nintendo da raiz (D3-40): só leitura. A emuNAND nova ainda não tem nenhum.
	memset(&rj, 0, sizeof(rj));
	FILINFO fi_n;
	bool tem_jogos = m.sd_ok && !f_stat(JOGOS_ORIGEM, &fi_n) && (fi_n.fattrib & AM_DIR);
	if (tem_jogos)
		_jogos_medir(JOGOS_ORIGEM, NULL);
	rh.jogos_mib = _mib(rj.ocupa);
	rh.jogos_arq = rj.arquivos;
	sd_unmount();
	if (!m.sd_ok || !m.emmc_ok)
	{
		_aviso("Erro", !m.sd_ok ? "Não consegui ler o microSD." : "Não consegui ler a NAND do console.");
		return;
	}

	// A emuNAND completa mais nova (a de número maior: o Nyx sempre usa a primeira pasta livre) e as incompletas.
	rh.usar_pasta[0] = 0;
	u32 n_inc = 0, mib_inc = 0;
	int ult_inc = -1;
	for (int j = 0; j < 100; j++)
	{
		if (rh_agora.estado[j] == PASTA_COMPLETA)
			_nome_pasta(rh.usar_pasta, j);
		else if (rh_agora.estado[j] == PASTA_INCOMPLETA)
		{
			n_inc++;
			mib_inc += rh_agora.mib[j];
			ult_inc = j;
		}
	}
	bool usar = rh.usar_pasta[0] != 0;
	bool extra = usar || n_inc;

	lv_obj_t *painel;
	char a[16], b[16], c[16], txt[200];
	u32 precisa = m.emu_mib + FOLGA_MIB + m.backup_mib;

	// Cabe se sobra espaço para a emuNAND, o backup, os jogos e a folga (D3-40).
	rh.jogos_cabe = false;
	if (!tem_jogos || !rj.arquivos)
		strcpy(rh.jogos_motivo, "não há jogos na pasta Nintendo da raiz do microSD");
	else if (m.livre_mib < precisa + rh.jogos_mib)
	{
		_tam(a, precisa + rh.jogos_mib - m.livre_mib);
		s_printf(rh.jogos_motivo, "não cabe: faltam %s para a emuNAND e os jogos", a);
	}
	else
	{
		rh.jogos_motivo[0] = 0;
		rh.jogos_cabe = true;
	}

	// Sem as opções, a janela é a de sempre (s = linha dos tamanhos). Altura: s + 410 (no máximo 676).
	lv_coord_t s = 142;
	if (extra)
		s = 104 + (usar ? 62 : 0) + (n_inc ? 62 : 0) + 38;
	lv_coord_t h = s + 410;
	_criar_popup(1040, h, &painel);
	rh.tela = TELA_CRIAR;
	rh.criar_n = 0;

	lv_obj_t *l = _label(painel, &st_titulo, "Criar emuNAND");
	lv_obj_set_pos(l, 60, extra ? 20 : 30);

	if (extra)
	{
		l = _label(painel, &st_sub, usar ? "Já há uma emuNAND completa no microSD: dá para usar sem copiar de novo." :
			"Há cópias incompletas de tentativas antigas no microSD.");
		lv_obj_set_pos(l, 60, 72);
		lv_coord_t y = 104;
		if (usar)
		{
			s_printf(txt, "Usar a emuNAND que já está no microSD (%s)", rh.usar_pasta);
			_criar_item(painel, ITEM_USAR, 56, y, 928, txt);
			y += 62;
		}
		if (n_inc)
		{
			_gb(a, mib_inc);
			char p[16];
			_nome_pasta(p, ult_inc);
			if (n_inc == 1)
				s_printf(txt, "Apagar cópias incompletas (%s: %s)", p + 7, a);
			else
				s_printf(txt, "Apagar cópias incompletas (%d pastas: %s)", n_inc, a);
			_criar_item(painel, ITEM_APAGAR, 56, y, 928, txt);
			y += 62;
		}
		l = _label(painel, &st_sub, "Ou crie uma nova: copia a NAND de novo (20 a 40 minutos). Nada é apagado.");
		lv_obj_set_pos(l, 60, y + 2);
	}
	else
	{
		l = _label(painel, &st_sub,
			"Copia a NAND do console para o microSD, em emuMMC/SDxx (a emuNAND usa emuMMC/SDxx/Nintendo).\n"
			"Leva de 20 a 40 minutos. A NAND original só é lida e liga como sempre, sem nada do pack.");
		lv_obj_set_pos(l, 60, 80);
	}

	_gb(a, m.emu_mib);
	_gb(b, m.livre_mib);
	s_printf(txt, "Tamanho da emuNAND: %s      Livre no microSD: %s", a, b);
	l = _label(painel, &st_botao_txt, txt);
	lv_obj_set_pos(l, 60, s);

	if (m.livre_mib < precisa)
	{
		_gb(c, precisa - m.livre_mib);
		s_printf(txt, SYMBOL_WARNING"  Faltam %s (contando uma folga de 1 GB). Libere espaço no microSD.", c);
		l = _label(painel, &st_erro, txt);
	}
	else
		l = _label(painel, &st_sub, "Espaço livre suficiente (com folga de 1 GB).");
	lv_obj_set_pos(l, 60, s + 34);

	// Caixa "backup antes" (começa marcada).
	lv_obj_t *cb = lv_btn_create(painel, NULL);
	lv_btn_set_style(cb, LV_BTN_STYLE_REL, &st_cb_bg);
	lv_btn_set_style(cb, LV_BTN_STYLE_PR, &st_cb_bg);
	lv_btn_set_layout(cb, LV_LAYOUT_OFF);
	lv_obj_set_size(cb, 900, 56);
	lv_obj_set_pos(cb, 56, s + 72);
	lv_btn_set_action(cb, LV_BTN_ACTION_CLICK, _criar_caixa_acao);
	rh.bk_caixa = _retangulo(cb, &st_cb_box, 4, 10, 36, 36);
	rh.bk_check = _label(rh.bk_caixa, &st_check, SYMBOL_OK);
	lv_obj_align(rh.bk_check, NULL, LV_ALIGN_CENTER, 0, 0);
	l = _label(cb, &st_botao_txt, "Antes, fazer backup de BOOT0, BOOT1 e PRODINFO no microSD");
	lv_obj_align(l, rh.bk_caixa, LV_ALIGN_OUT_RIGHT_MID, 16, 0);
	_caixa_backup(true);

	l = _label(painel, &st_sub, m.backup_estranho ?
		"Há um backup antigo com tamanho diferente em backup/. Confira pelo PC." :
		m.backup_mib ? "Fica em backup/<número da NAND>/. Guarde no PC depois." :
		"O backup já está no microSD e será mantido como está.");
	lv_obj_set_pos(l, 116, s + 128);

	// Caixa "Copiar também os jogos instalados no microSD" (D3-40).
	cb = lv_btn_create(painel, NULL);
	lv_btn_set_style(cb, LV_BTN_STYLE_REL, &st_cb_bg);
	lv_btn_set_style(cb, LV_BTN_STYLE_PR, &st_cb_bg);
	lv_btn_set_layout(cb, LV_LAYOUT_OFF);
	lv_obj_set_size(cb, 900, 56);
	lv_obj_set_pos(cb, 56, s + 160);
	lv_btn_set_action(cb, LV_BTN_ACTION_CLICK, _criar_jogos_acao);
	rh.jg_caixa = _retangulo(cb, &st_cb_box, 4, 10, 36, 36);
	rh.jg_check = _label(rh.jg_caixa, &st_check, SYMBOL_OK);
	lv_obj_align(rh.jg_check, NULL, LV_ALIGN_CENTER, 0, 0);
	if (rh.jogos_cabe)
	{
		_tam(a, rh.jogos_mib);
		s_printf(txt, "Copiar também os jogos instalados no microSD (%s)", a);
	}
	else
		strcpy(txt, "Copiar também os jogos instalados no microSD");
	l = _label(cb, &st_botao_txt, txt);
	lv_obj_align(l, rh.jg_caixa, LV_ALIGN_OUT_RIGHT_MID, 16, 0);
	_caixa_jogos(true);

	if (rh.jogos_cabe)
		l = _label(painel, &st_sub, "A cópia é uma foto de agora: jogos instalados depois na NAND original não aparecem.");
	else
	{
		s_printf(txt, "Desmarcada: %s.", rh.jogos_motivo);
		l = _label(painel, &st_sub, txt);
	}
	lv_obj_set_pos(l, 116, s + 216);

	// Botões.
	lv_obj_t *bt = lv_btn_create(painel, NULL);
	lv_btn_set_style(bt, LV_BTN_STYLE_REL, &st_botao);
	lv_btn_set_style(bt, LV_BTN_STYLE_PR, &st_botao_toque);
	lv_obj_set_size(bt, 200, 60);
	lv_obj_set_pos(bt, 1040 - 60 - 220 - 200 - 20, s + 278);
	lv_btn_set_action(bt, LV_BTN_ACTION_CLICK, _criar_voltar_acao);
	_label(bt, &st_botao_txt, "Voltar");

	bt = lv_btn_create(painel, NULL);
	lv_btn_set_style(bt, LV_BTN_STYLE_PR, &st_item_toque);
	lv_obj_set_size(bt, 220, 60);
	lv_obj_set_pos(bt, 1040 - 60 - 220, s + 278);
	lv_btn_set_action(bt, LV_BTN_ACTION_CLICK, _criar_item_acao);
	_label(bt, &st_botao_txt, extra ? "Criar nova" : "Iniciar");
	rh.criar_tipo[rh.criar_n] = ITEM_INICIAR;
	rh.criar_btn[rh.criar_n++] = bt;

	// Começa na primeira opção ("Usar", se houver); sem opções, o A inicia, como antes.
	rh.criar_sel = 0;
	_criar_selecao();

	lv_coord_t x = _chip(painel, 60, s + 352, "A", extra ? "Escolher" : "Iniciar");
	x = _chip(painel, x, s + 352, "X", "Backup");
	x = _chip(painel, x, s + 352, "Y", "Jogos");
	_chip(painel, x, s + 352, "B", "Voltar");
}

// "Usar a emuNAND que já está no microSD": confere a pasta de novo e só grava o emummc.ini (o save_emummc_cfg() do
// Nyx, o mesmo do fim da cópia). O emummc.ini anterior, se havia, fica como emuMMC/emummc-anterior.ini.
static void _usar_existente()
{
	char pasta[16], txt[400];
	strcpy(pasta, rh.usar_pasta);

	_rl_abrir("Usar a emuNAND que já está no microSD");
	rh_medida_t m;
	_medir(&m);
	_rlf("Pasta: %s; NAND: GPP %d MiB", pasta, m.gpp_sec >> 11);
	_rl_pastas("Pastas emuMMC/SDxx:", &rh_agora);
	_rl_ini();
	rh_conf_falha = NULL;
	bool ok = m.sd_ok && m.emmc_ok && _conferir_pasta(pasta, m.gpp_sec);
	if (!m.sd_ok || !m.emmc_ok)
		rh_conf_falha = !m.sd_ok ? "leitura do microSD" : "leitura da NAND do console";

	if (ok)
	{
		if (_existe(ARQ_EMUMMC_INI))
		{
			f_unlink(ARQ_EMUMMC_INI_ANT);
			f_rename(ARQ_EMUMMC_INI, ARQ_EMUMMC_INI_ANT);
		}
		save_emummc_cfg(0, 0, pasta);
		sd_mount();
		_rl_ini();

		emummc_cfg_t emu;
		load_emummc_cfg(&emu);
		ok &= _conf("emummc.ini gravado (enabled=1, sector=0x0, path)",
			emu.enabled && !emu.sector && emu.path && !strcmp(emu.path, pasta));
		ok &= _conf_nintendo(&emu, pasta);
		free(emu.path);
		free(emu.nintendo_path);
		ok &= _conf("o Nyx acha a emuNAND (emummc.ini + eMMC/00)", _tem_emummc());
	}

	if (ok)
	{
		rh.tem_emummc = true;
		_textos_cartao_emu();
		s_printf(txt, "A emuNAND de %s foi ligada: só o emuMMC/emummc.ini foi gravado,\n"
			"nada foi copiado. Aperte A ou toque em \"Entrar na emuNAND\" para iniciar\n"
			"a Atmosphère com o Horizon OC.", pasta);
		_fim_aviso("emuNAND ligada", txt, false);
	}
	else
	{
		s_printf(txt, "A emuNAND de %s não foi ligada.\nParou na conferência: %s.", pasta, rh_conf_falha);
		_fim_aviso("Não deu certo", txt, true);
	}
	sd_unmount();
}

// "Apagar cópias incompletas": só pastas sem file_based (o _limpar_pasta() nunca apaga uma com file_based).
static void _apagar_incompletas()
{
	char txt[400], lista[200], ficou[160], a[16];
	u32 n = 0, mib = 0;
	lista[0] = ficou[0] = 0;

	if (sd_mount())
	{
		_aviso("Erro", "Não consegui ler o microSD. Nada foi apagado.");
		return;
	}
	_rl_abrir("Apagar cópias incompletas");
	_rl_pastas("Pastas emuMMC/SDxx:", &rh_agora);
	for (int j = 0; j < 100; j++)
	{
		if (rh_agora.estado[j] != PASTA_INCOMPLETA)
			continue;
		char p[16];
		_nome_pasta(p, j);
		int r = _limpar_pasta(p);
		_rlf("Limpeza de %s (%d MiB): %s", p, rh_agora.mib[j], r > 0 ? "apagada" : r < 0 ? "ficou (tem outros arquivos)" : "já não existia");
		char *dest = r > 0 ? lista : ficou;
		if (strlen(dest) < 140)
			s_printf(dest + strlen(dest), "%s%s", dest[0] ? ", " : "", p + 7);
		if (r > 0)
		{
			n++;
			mib += rh_agora.mib[j];
		}
	}

	_gb(a, mib);
	if (n == 1)
		s_printf(txt, "Apaguei a pasta emuMMC/%s (%s).", lista, a);
	else if (n)
		s_printf(txt, "Apaguei %d pastas em emuMMC (%s): %s.", n, a, lista);
	else
		strcpy(txt, "Nenhuma pasta foi apagada.");
	if (ficou[0])
		s_printf(txt + strlen(txt), "\nFicaram (têm outros arquivos; confira pelo PC): %s.", ficou);
	strcat(txt, "\nUma emuNAND completa (com file_based) nunca é apagada.");
	rh.reabrir_criar = true;
	_fim_aviso(ficou[0] ? "Nem tudo foi apagado" : "Cópias incompletas apagadas", txt, ficou[0] != 0);
	sd_unmount();
}

/* --------------------------- [NAND original] sempre em stock (Correção sysNAND, D3-36) */

#define ARQ_INI_ANT  "bootloader/hekate_ipl-anterior.ini"
#define ARQ_INI_NOVO "bootloader/hekate_ipl.rhnovo"
#define INI_MAX      SZ_64K

// Lê um arquivo inteiro de até max bytes. NULL se não existe, não lê ou é maior.
static char *_ler_tudo(const char *caminho, u32 max, u32 *tam)
{
	FIL f;
	*tam = 0;
	if (f_open(&f, caminho, FA_READ))
		return NULL;
	u32 n = f_size(&f);
	char *buf = n <= max ? (char *)malloc(n + 1) : NULL;
	UINT lidos = 0;
	if (buf && (f_read(&f, buf, n, &lidos) || lidos != n))
	{
		free(buf);
		buf = NULL;
	}
	f_close(&f);
	if (buf)
	{
		buf[n] = 0;
		*tam = n;
	}
	return buf;
}

// Grava um arquivo inteiro (cria ou substitui). 0 = gravou e conferiu o tamanho.
static int _gravar_tudo(const char *caminho, const char *buf, u32 tam)
{
	FIL f;
	if (f_open(&f, caminho, FA_WRITE | FA_CREATE_ALWAYS))
		return 1;
	UINT e = 0;
	int r = f_write(&f, buf, tam, &e) || e != tam;
	r |= f_close(&f) != FR_OK;
	FILINFO fi;
	return r || f_stat(caminho, &fi) || fi.fsize != tam;
}

// Como está a primeira [NAND original] do ini: 0 = certa; 1 = diferente (como = as chaves dela); 2 = não existe;
// 3 = não li o ini.
static int _nand_estado(char *como, u32 tam)
{
	como[0] = 0;
	LIST_INIT(secoes);
	if (ini_parse(&secoes, ARQ_INI, false))
		return 3;
	int r = 2;
	LIST_FOREACH_ENTRY(ini_sec_t, sec, &secoes, link)
	{
		if (sec->type != INI_CHOICE || !sec->name || strcmp(sec->name, RH_NAND_ENTRADA))
			continue;
		r = rh_nand_original_ok(sec) ? 0 : 1;
		LIST_FOREACH_ENTRY(ini_kv_t, kv, &sec->kvs, link)
		{
			if (strlen(como) + strlen(kv->key) + strlen(kv->val) + 4 >= tam)
				break;
			s_printf(como + strlen(como), "%s%s=%s", como[0] ? ", " : "", kv->key, kv->val);
		}
		if (!como[0])
			strcpy(como, "vazia");
		break;
	}
	ini_free(&secoes);
	return r;
}

// O ini com o corpo da primeira [NAND original] trocado pelo RH_NAND_CORPO; o resto fica igual, byte a byte. Sem a
// seção, ela vai no fim (as posições das outras entradas, que o autoboot usa, não mudam).
static char *_ini_com_nand(const char *a, u32 tam, u32 *novo)
{
	char *n = (char *)malloc(tam + 256);
	const char *p = a, *fim = a + tam;
	const char *cab = NULL;
	while (p < fim)
	{
		if (!strncmp(p, "[" RH_NAND_ENTRADA "]", sizeof(RH_NAND_ENTRADA) + 1))
		{
			cab = p;
			break;
		}
		const char *q = memchr(p, '\n', fim - p);
		p = q ? q + 1 : fim;
	}

	u32 j = 0;
	if (!cab)
	{
		memcpy(n, a, tam);
		j = tam;
		if (j && n[j - 1] != '\n')
			n[j++] = '\n';
		strcpy(n + j, "\n[" RH_NAND_ENTRADA "]\n" RH_NAND_CORPO);
		*novo = strlen(n);
		return n;
	}

	// Fim da linha do cabeçalho; o corpo vai até a linha vazia, [ ], { } ou # seguinte (como o ini_parse).
	const char *q = memchr(cab, '\n', fim - cab);
	const char *corpo = q ? q + 1 : fim;
	bool crlf = q && q > cab && q[-1] == '\r';
	p = corpo;
	while (p < fim && *p != '\n' && *p != '\r' && *p != '[' && *p != '{' && *p != '#')
	{
		q = memchr(p, '\n', fim - p);
		p = q ? q + 1 : fim;
	}

	memcpy(n, a, corpo - a);
	j = corpo - a;
	if (corpo == fim && (!j || n[j - 1] != '\n'))
		n[j++] = '\n';
	for (const char *c = RH_NAND_CORPO; *c; c++)
	{
		if (*c == '\n' && crlf)
			n[j++] = '\r';
		n[j++] = *c;
	}
	memcpy(n + j, p, fim - p);
	j += fim - p;
	n[j] = 0;
	*novo = j;
	return n;
}

// Ao abrir o RH Boot: confere a [NAND original]. Diferente: o ini antigo fica em bootloader/hekate_ipl-anterior.ini e
// só essa seção é regravada (pkg3=atmosphere/package3, stock=1, emummc_force_disable=1). SD montado.
static void _conferir_nand()
{
	char como[200];
	rh.nand_ok = false;
	rh.nand_msg[0] = 0;
	if (!rh.ini_ok)
		return; // sem ini: o cartão já diz "Não achei o bootloader/hekate_ipl.ini"

	int e = _nand_estado(como, sizeof(como));
	if (!e)
	{
		rh.nand_ok = true;
		return;
	}

	u32 tam = 0, novo_tam = 0;
	char *antes = _ler_tudo(ARQ_INI, INI_MAX, &tam);
	char *novo = antes ? _ini_com_nand(antes, tam, &novo_tam) : NULL;
	bool ok = novo && !_gravar_tudo(ARQ_INI_NOVO, novo, novo_tam);
	if (ok)
	{
		f_unlink(ARQ_INI_ANT);
		ok = !f_rename(ARQ_INI, ARQ_INI_ANT);
		if (ok && f_rename(ARQ_INI_NOVO, ARQ_INI))
		{
			f_rename(ARQ_INI_ANT, ARQ_INI); // volta o de antes
			ok = false;
		}
	}
	f_unlink(ARQ_INI_NOVO);
	free(antes);
	free(novo);

	_ler_ini();
	int depois = _nand_estado(como + 100, 100);
	rh.nand_ok = ok && !depois;
	if (e == 2)
		_rl_anotarf("[NAND original]: não existia no hekate_ipl.ini; %s", rh.nand_ok ?
			"acrescentada no fim (pkg3=atmosphere/package3, stock=1, emummc_force_disable=1); o ini antigo ficou em "
			ARQ_INI_ANT : "NÃO consegui acrescentar");
	else
		_rl_anotarf("[NAND original]: estava diferente (%s); %s", como, rh.nand_ok ?
			"regravada só essa seção (pkg3=atmosphere/package3, stock=1, emummc_force_disable=1); o ini antigo ficou "
			"em " ARQ_INI_ANT : "NÃO consegui regravar");
	if (!rh.nand_ok)
		strcpy(rh.nand_msg, "A entrada [NAND original] do hekate_ipl.ini não está em stock\n"
			"e não consegui regravá-la. A NAND original não foi iniciada,\n"
			"para não ligar nada do pack nela. Copie o RH Pack para o microSD de novo.");
}

/* ------------------------ pasta Nintendo da emuNAND sempre separada (Correção sysNAND, D3-38) */

#define TXT_SEM_PASTA "emummc.ini sem pasta: a emuNAND não foi iniciada para proteger a NAND original."

// Antes de iniciar a emuNAND (e de gravar o "Usar padrão" nela): o emummc.ini tem de ter nintendo_path=<path>/Nintendo.
// Diferente: o antigo fica em emuMMC/emummc-anterior.ini e o ini é regravado com o save_emummc_cfg() do Nyx. Sem path
// não há como separar a pasta: false, com a frase em erro.
static bool _conferir_emummc_ini(char *erro)
{
	erro[0] = 0;
	if (sd_mount())
	{
		strcpy(erro, "Não consegui ler o microSD.");
		return false;
	}

	emummc_cfg_t emu;
	load_emummc_cfg(&emu);
	bool ok = true;
	char certo[0x80];
	if (!emu.enabled)
		; // desligada: nada a iniciar
	else if (rh_pasta_nintendo(emu.path, NULL, certo, sizeof(certo)))
	{
		strcpy(erro, TXT_SEM_PASTA);
		_rl_anotarf("emummc.ini: sem path (ou na pasta Nintendo da raiz): a emuNAND não foi iniciada");
		ok = false;
	}
	else if (!emu.nintendo_path || strcmp(emu.nintendo_path, certo))
	{
		char antes_np[0x80];
		strncpy(antes_np, emu.nintendo_path ? emu.nintendo_path : "", sizeof(antes_np) - 1);
		antes_np[sizeof(antes_np) - 1] = 0;
		u32 tam = 0;
		char *antes = _ler_pequeno(ARQ_EMUMMC_INI, &tam);
		bool guardou = antes && !_gravar_tudo(ARQ_EMUMMC_INI_ANT, antes, tam);
		free(antes);
		if (guardou)
		{
			save_emummc_cfg(emu.sector ? emu.enabled : 0, emu.sector, emu.path);
			sd_mount();
		}
		emummc_cfg_t d;
		load_emummc_cfg(&d);
		ok = guardou && d.enabled == emu.enabled && d.path && !strcmp(d.path, emu.path) && d.nintendo_path &&
			!strcmp(d.nintendo_path, certo);
		free(d.path);
		free(d.nintendo_path);
		_rl_anotarf("emummc.ini: nintendo_path era \"%s\"; %s", antes_np, ok ?
			"regravado com " : "NÃO consegui regravar com ");
		_rl_anotarf("emummc.ini: nintendo_path=%s%s", certo, ok ? " (o antigo ficou em " ARQ_EMUMMC_INI_ANT ")" : "");
		if (!ok)
			strcpy(erro, "O emuMMC/emummc.ini não tem a pasta Nintendo da emuNAND\n"
				"e não consegui regravá-lo. A emuNAND não foi iniciada,\n"
				"para não usar a pasta Nintendo da NAND original.");
	}
	free(emu.path);
	free(emu.nintendo_path);
	return ok;
}

// D3-61: antes de iniciar a emuNAND com um nível de undervolt novo (ainda não confirmado), conta o boot no
// rhpack/undervolt.ini e apaga o sinal rhpack/uv-ok.txt (o sysmodule rh-uv-ok grava de novo se o sistema chegar ao
// menu). false = não gravou (o aviso já está na tela) e a emuNAND não inicia.
static bool _uv_contar()
{
	if (!rh.uv.novo)
		return true;

	rh_uv_estado_t e = rh.uv;
	if (e.tentativas < RH_UV_TENTATIVAS)
		e.tentativas++;
	bool ok = !sd_mount();
	if (ok)
	{
		f_unlink(RH_UV_OK);
		ok = rh_uv_gravar_estado(&e);
	}
	sd_unmount();
	if (!ok)
	{
		_aviso_tam("Erro", "Não consegui gravar o rhpack/undervolt.ini.\nA emuNAND não foi iniciada.", 900, 320);
		return false;
	}
	rh.uv = e;
	return true;
}

// Inicia uma entrada como o "Launch" do Nyx, com as proteções da NAND original. false = não iniciou (o aviso já
// está na tela). No console não volta quando inicia.
static bool _lancar(u32 idx)
{
	char erro[256];
	if (idx && idx == rh.idx_nand && !rh.nand_ok)
	{
		_aviso_tam("NAND original não iniciada", rh.nand_msg, 1000, 360);
		return false;
	}
	if (idx && idx == rh.idx_emu && !_conferir_emummc_ini(erro))
	{
		_aviso_tam("emuNAND não iniciada", erro, 1000, 340);
		return false;
	}
	if (idx && idx == rh.idx_emu && !_uv_contar())
		return false;
	nyx_launch_entry(idx);
	return true;
}

/* ----------------------------------------------------------- ações */

static void _iniciar(int cartao)
{
	if (cartao == CARTAO_EMU && !rh.tem_emummc)
	{
		_criar_emunand();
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

	if (cartao == CARTAO_NAND && !rh.nand_ok)
	{
		_aviso_tam("NAND original não iniciada", rh.nand_msg, 1000, 360);
		return;
	}

	// A entrada [emuNAND] carrega o Horizon OC (kip1=atmosphere/kips/hoc.kip).
	if (cartao == CARTAO_EMU)
	{
		bool kip = !sd_mount() && !f_stat(ARQ_HOC_KIP, NULL);
		sd_unmount();
		if (!kip)
		{
			_aviso("Erro", "Falta o atmosphere/kips/hoc.kip (Horizon OC).\nCopie o RH Pack para o microSD de novo.");
			return;
		}
		// Antes de gravar o "Usar padrão" nela e de iniciar: a pasta Nintendo da emuNAND (D3-38).
		char erro[256];
		if (!_conferir_emummc_ini(erro))
		{
			_aviso_tam("emuNAND não iniciada", erro, 1000, 340);
			return;
		}
	}

	if (!_gravar_padrao(idx))
	{
		_aviso("Erro", "Não consegui gravar o padrão no bootloader/hekate_ipl.ini.\nConfira o microSD e tente de novo.");
		return;
	}

	if (idx == rh.idx_emu && !_uv_contar())
		return;

	nyx_launch_entry(idx); // Não volta: o bootloader inicia a entrada.
}

/* "Usar padrão" (2.4). A caixa só muda na tela; o hekate_ipl.ini é gravado quando uma
   opção é iniciada: marcada -> autoboot=<entrada>, autoboot_list=0, bootwait=3;
   desmarcada -> autoboot=0. Grava com create_config_entry() do Nyx, sem mudá-lo. */
static void _caixa_padrao(bool marcada)
{
	rh.padrao = marcada;
	lv_obj_set_style(rh.cb_caixa, marcada ? &st_cb_box_on : &st_cb_box);
	lv_obj_set_hidden(rh.cb_check, !marcada);
	lv_obj_set_hidden(rh.lbl_padrao, !marcada);
}

static void _usar_padrao()
{
	_caixa_padrao(!rh.padrao);
}

// Grava o padrão no ini. Só reescreve o arquivo quando algo muda. false = não gravou.
static bool _gravar_padrao(u32 idx)
{
	u32 autoboot = rh.padrao ? idx : 0;
	u32 bootwait = rh.padrao ? ESPERA_PADRAO : h_cfg.bootwait;

	// D3-61: com um nível de undervolt novo, o autoboot fica desligado até ele ser confirmado (o bootloader não
	// conta boots). O "Usar padrão" pedido fica no rhpack/undervolt.ini e volta para o hekate_ipl.ini depois.
	if (rh.uv.novo)
	{
		rh_uv_estado_t e = rh.uv;
		e.autoboot_on = autoboot != 0;
		if (autoboot)
		{
			e.autoboot      = autoboot;
			e.autoboot_list = 0;
			e.bootwait      = bootwait;
		}
		bool ok = !sd_mount() && rh_uv_gravar_estado(&e);
		sd_unmount();
		if (!ok)
			return false;
		rh.uv = e;
		autoboot = 0;
		bootwait = h_cfg.bootwait;
	}

	if (h_cfg.autoboot == autoboot && !h_cfg.autoboot_list && h_cfg.bootwait == bootwait)
		return true;

	u32 ant_autoboot = h_cfg.autoboot, ant_list = h_cfg.autoboot_list, ant_wait = h_cfg.bootwait;
	h_cfg.autoboot      = autoboot;
	h_cfg.autoboot_list = 0;
	h_cfg.bootwait      = bootwait;

	bool ok = !sd_mount() && !create_config_entry();
	sd_unmount();

	if (!ok)
	{
		h_cfg.autoboot      = ant_autoboot;
		h_cfg.autoboot_list = ant_list;
		h_cfg.bootwait      = ant_wait;
	}

	return ok;
}

static lv_res_t _cartao_acao(lv_obj_t *btn)
{
	rh.sel = btn == rh.cartao[CARTAO_NAND] ? CARTAO_NAND : CARTAO_EMU;
	_atualizar_selecao();
	_iniciar(rh.sel);
	return LV_RES_OK;
}

// Desligar: o mesmo do "Power Off" do Nyx (gui.c, _poweroff_action). Não volta.
static void _desligar()
{
	power_set_state(POWER_OFF_RESET);
}

static lv_res_t _desligar_acao(lv_obj_t *btn)
{
	rh.sel = SEL_DESLIGAR;
	_atualizar_selecao();
	_desligar();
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
	if (rh.task_botoes)
	{
		lv_task_del(rh.task_botoes);
		rh.task_botoes = NULL;
	}

	lv_obj_del(rh.raiz);
	rh.raiz = NULL;

	// Devolve a barra de status e as linhas do Nyx.
	for (u32 i = 0; i < rh.n_ocultos; i++)
		lv_obj_set_hidden(rh.ocultos[i], false);
	rh.n_ocultos = 0;

	rh.ativo = false;
}

static void _abrir_nyx_original()
{
	// D3-37: as ferramentas do hekate original ficam como são, então a trava de escrita na NAND original desliga.
	sdmmc_rh_trava_emmc = false;
	_rl_anotar("Avançado > Nyx original: trava de escrita na NAND original desligada (ferramentas do hekate original)");
	_fechar_tela();
}

static lv_res_t _nyx_original(lv_obj_t *btn)
{
	_abrir_nyx_original();
	return LV_RES_INV;
}

static lv_res_t _avancado_voltar(lv_obj_t *btn)
{
	_fechar_popup();
	return LV_RES_INV;
}

static void _undervolt();

static lv_res_t _undervolt_acao(lv_obj_t *btn)
{
	_undervolt();
	return LV_RES_INV;
}

static void _firmware();

static lv_res_t _firmware_acao(lv_obj_t *btn)
{
	_firmware();
	return LV_RES_INV;
}

static void _jogos();

static lv_res_t _jogos_acao(lv_obj_t *btn)
{
	_jogos();
	return LV_RES_INV;
}

static void _avancado_selecao()
{
	for (int i = 0; i < AV_ITENS; i++)
		lv_btn_set_style(rh.av_item[i], LV_BTN_STYLE_REL, i == rh.av_sel ? &st_item_sel : &st_item);
}

static lv_obj_t *_item_avancado(lv_obj_t *painel, lv_coord_t y, const char *titulo, const char *linha,
	lv_action_t acao)
{
	lv_obj_t *item = lv_btn_create(painel, NULL);
	lv_btn_set_style(item, LV_BTN_STYLE_REL, &st_item);
	lv_btn_set_style(item, LV_BTN_STYLE_PR, &st_item_toque);
	lv_btn_set_layout(item, LV_LAYOUT_OFF);
	lv_obj_set_size(item, 540, 100);
	lv_obj_set_pos(item, 40, y);
	lv_btn_set_action(item, LV_BTN_ACTION_CLICK, acao);
	lv_obj_t *l = _label(item, &st_titulo, titulo);
	lv_obj_set_pos(l, 24, 16);
	l = _label(item, &st_sub, linha);
	lv_obj_set_pos(l, 24, 58);
	return item;
}

static void _avancado()
{
	lv_obj_t *painel;
	_criar_popup(620, 676, &painel);
	rh.tela = TELA_AVANCADO;

	lv_obj_t *l = _label(painel, &st_titulo, "Avançado");
	lv_obj_set_pos(l, 40, 24);

	rh.av_item[0] = _item_avancado(painel, 80, "Nyx original", "Menu completo do hekate (em inglês)",
		_nyx_original);
	rh.av_item[1] = _item_avancado(painel, 186, "Undervolt", "Só na emuNAND, um nível por vez",
		_undervolt_acao);
	rh.av_item[2] = _item_avancado(painel, 292, "Atualizar firmware da emuNAND",
		"Copia da NAND original para o microSD", _firmware_acao);
	rh.av_item[3] = _item_avancado(painel, 398, "Copiar jogos do microSD para a emuNAND",
		"Da pasta Nintendo da raiz; ela só é lida", _jogos_acao);
	_avancado_selecao();

	lv_obj_t *b = lv_btn_create(painel, NULL);
	lv_btn_set_style(b, LV_BTN_STYLE_REL, &st_botao);
	lv_btn_set_style(b, LV_BTN_STYLE_PR, &st_botao_toque);
	lv_obj_set_size(b, 180, 56);
	lv_obj_set_pos(b, 400, 520);
	lv_btn_set_action(b, LV_BTN_ACTION_CLICK, _avancado_voltar);
	_label(b, &st_botao_txt, "Voltar");

	lv_coord_t x = _chip(painel, 40, 610, "A", "Abrir");
	_chip(painel, x, 610, "B", "Voltar");
}

static lv_res_t _avancado_acao(lv_obj_t *btn)
{
	_avancado();
	return LV_RES_OK;
}

/* ------------------------------------------------------- Undervolt (2.5) */

// D3-60: todos os níveis ficam liberados. "Testado" = o Padrão ou um nível que passou no "Testar estabilidade".
static bool _uv_testado(int n)
{
	return !n || n <= rh.uv.estavel;
}

// Nome na lista ("Nível 2") ou numa frase ("nível 2").
static void _uv_nome_tam(char *out, int n, bool lista)
{
	if (!n)
		strcpy(out, "Padrão");
	else
		s_printf(out, lista ? "Nível %d" : "nível %d", n);
}

static void _uv_nome(char *out, int n)
{
	_uv_nome_tam(out, n, false);
}

static void _uv_lancar()
{
	_lancar(rh.idx_emu); // Não volta se iniciou: o bootloader inicia a emuNAND.
}

// Padrão escolhido, marca a caixa e o cartão como o [config] está agora.
static void _uv_atualizar_padrao()
{
	bool nand = h_cfg.autoboot && !h_cfg.autoboot_list && h_cfg.autoboot == rh.idx_nand;
	bool emu  = h_cfg.autoboot && !h_cfg.autoboot_list && h_cfg.autoboot == rh.idx_emu && rh.tem_emummc;
	if (nand || emu)
	{
		rh.sel = nand ? CARTAO_NAND : CARTAO_EMU;
		_atualizar_selecao();
	}
	_caixa_padrao(nand || emu);
}

// Grava o autoboot do [config] com create_config_entry(), como o _gravar_padrao(). SD montado.
static bool _uv_config(u32 autoboot, u32 lista, u32 espera)
{
	u32 a = h_cfg.autoboot, l = h_cfg.autoboot_list, w = h_cfg.bootwait;
	// O "Usar padrão" volta para a emuNAND: antes, a pasta Nintendo dela (D3-38; o bootloader também confere).
	char erro[256];
	if (autoboot && autoboot == rh.idx_emu)
		_conferir_emummc_ini(erro);
	h_cfg.autoboot      = autoboot;
	h_cfg.autoboot_list = lista;
	h_cfg.bootwait      = espera;

	if (create_config_entry())
	{
		h_cfg.autoboot      = a;
		h_cfg.autoboot_list = l;
		h_cfg.bootwait      = w;
		return false;
	}
	return true;
}

static void _uv_selecao()
{
	for (int i = 0; i <= RH_UV_NIVEIS; i++)
		lv_btn_set_style(rh.uv_item[i], LV_BTN_STYLE_REL, i == rh.uv_sel ? &st_item_sel : &st_item);
}

static void _uv_testar_confirma(int n);
static void _uv_aviso(int n);

// D3-60: grava o nível na hora (sem teste) e inicia a emuNAND. Nível não testado: liga a proteção do D3-61
// (autoboot desligado, boots contados, volta sozinho para o último nível que funcionou).
static void _uv_aplicar(int n)
{
	rh_uv_estado_t e = rh.uv;
	bool novo = !_uv_testado(n);
	bool pendente = e.novo != 0;

	if (novo)
	{
		if (!pendente)
		{
			// O nível de agora funcionou (é o que está no hoc.kip): é para ele que a proteção volta.
			e.anterior      = rh.uv_atual > 0 ? rh.uv_atual : 0;
			e.autoboot_on   = h_cfg.autoboot != 0;
			e.autoboot      = h_cfg.autoboot;
			e.autoboot_list = h_cfg.autoboot_list;
			e.bootwait      = h_cfg.bootwait;
		}
		e.novo = n;
		e.tentativas = 0;
	}
	else
	{
		e.novo = 0;
		e.tentativas = 0;
	}
	bool desligar = novo && h_cfg.autoboot;
	bool religar  = !novo && pendente && e.autoboot_on && !h_cfg.autoboot;

	char erro[512];
	const char *falha = NULL;

	if (sd_mount())
		falha = "Não consegui ler o microSD.";
	else if (!rh_uv_gravar_estado(&e))
		falha = "Não consegui gravar o rhpack/undervolt.ini.\nNada foi mudado.";
	else if (desligar && !_uv_config(0, h_cfg.autoboot_list, h_cfg.bootwait))
	{
		rh_uv_gravar_estado(&rh.uv);
		falha = "Não consegui desligar o autoboot no hekate_ipl.ini.\nNada foi mudado.";
	}
	else if (rh_uv_gravar(n, erro))
	{
		if (desligar)
			_uv_config(e.autoboot, e.autoboot_list, e.bootwait);
		rh_uv_gravar_estado(&rh.uv);
		falha = erro;
	}
	else
	{
		if (novo)
			f_unlink(RH_UV_OK);
		if (religar)
			_uv_config(e.autoboot, e.autoboot_list, e.bootwait);
	}
	sd_unmount();

	if (falha)
	{
		_aviso_tam("Erro", falha, 900, 320);
		return;
	}

	rh.uv = e;
	rh.uv_atual = n;
	_uv_lancar();
}

// Escolha na lista.
static void _uv_escolher(int n)
{
	rh.uv_sel = n;
	_uv_selecao();

	if (n == rh.uv_atual)
	{
		_uv_lancar(); // Já está no hoc.kip: só inicia (com um nível novo, o boot é contado).
		return;
	}

	if (!_uv_testado(n))
	{
		_uv_aviso(n); // D3-60: aviso antes de um nível não testado.
		return;
	}

	_uv_aplicar(n);
}

static lv_res_t _uv_item_acao(lv_obj_t *btn)
{
	for (int i = 0; i <= RH_UV_NIVEIS; i++)
		if (btn == rh.uv_item[i])
			_uv_escolher(i);
	return LV_RES_INV;
}

static lv_res_t _uv_voltar_acao(lv_obj_t *btn)
{
	_avancado();
	return LV_RES_INV;
}

// "Testar estabilidade" (como antes, para quem quiser): o nível selecionado.
static void _uv_testar_sel()
{
	if (!rh.uv_sel)
	{
		lv_label_set_text(rh.uv_msg, rh_pt("O Padrão não usa undervolt: escolha um nível de 1 a 5 para testar."));
		lv_obj_set_style(rh.uv_msg, &st_atencao);
		return;
	}
	_uv_testar_confirma(rh.uv_sel);
}

static lv_res_t _uv_testar_sel_acao(lv_obj_t *btn)
{
	_uv_testar_sel();
	return LV_RES_INV;
}

static void _undervolt()
{
	if (!h_cfg.t210b01)
	{
		_aviso("Undervolt", "O undervolt do RH Pack é só para o Switch OLED e o Switch Lite.");
		return;
	}
	if (!rh.tem_emummc)
	{
		_aviso("Undervolt", "O undervolt vale só na emuNAND.\nCrie a emuNAND primeiro.");
		return;
	}
	if (!rh.ini_ok || !rh.idx_emu)
	{
		_aviso("Erro", "A entrada [emuNAND] não está no hekate_ipl.ini.\nUse Avançado > Nyx original.");
		return;
	}

	char erro[512];
	if (!_conferir_emummc_ini(erro)) // D3-38: ao escolher um nível, a emuNAND liga
	{
		_aviso_tam("emuNAND não iniciada", erro, 1000, 340);
		return;
	}
	int r = 1;
	if (!sd_mount())
	{
		r = rh_uv_ler_kip(&rh.uv_atual, erro);
		rh_uv_ler_estado(&rh.uv);
	}
	else
		strcpy(erro, "Não consegui ler o microSD.");
	sd_unmount();
	if (r)
	{
		_aviso_tam("Erro", erro, 900, 320);
		return;
	}

	lv_obj_t *painel;
	_criar_popup(940, 690, &painel);
	rh.tela = TELA_UV;

	lv_obj_t *l = _label(painel, &st_titulo, "Undervolt da emuNAND");
	lv_obj_set_pos(l, 40, 24);
	l = _label(painel, &st_sub, "Só a CPU. Escolha qualquer nível: ele é gravado na hora e a emuNAND liga com ele.\n"
		"A NAND original nunca usa undervolt.");
	lv_obj_set_pos(l, 40, 68);

	for (int i = 0; i <= RH_UV_NIVEIS; i++)
	{
		lv_obj_t *item = lv_btn_create(painel, NULL);
		lv_btn_set_style(item, LV_BTN_STYLE_PR, &st_item_toque);
		lv_btn_set_layout(item, LV_LAYOUT_OFF);
		lv_obj_set_size(item, 860, 56);
		lv_obj_set_pos(item, 40, 130 + i * 60);
		lv_btn_set_action(item, LV_BTN_ACTION_CLICK, _uv_item_acao);
		rh.uv_item[i] = item;

		char txt[96];
		_uv_nome_tam(txt, i, true);
		l = _label(item, &st_titulo, txt);
		lv_obj_align(l, NULL, LV_ALIGN_IN_LEFT_MID, 24, 0);

		if (!i)
			strcpy(txt, "CPU sem undervolt (0/0), GPU HiOPT");
		else
			s_printf(txt, "CPU Low %d / High %d, GPU HiOPT", i, i);
		l = _label(item, &st_sub, txt);
		lv_obj_align(l, NULL, LV_ALIGN_IN_LEFT_MID, 180, 0);

		// D3-60: marca o ativo e o último que passou no teste.
		lv_style_t *st = &st_sub;
		bool ultimo = i && i == rh.uv.estavel;
		if (i == rh.uv_atual && i && i == rh.uv.novo)
		{
			s_printf(txt, "Em uso, conferindo (%d de %d)", rh.uv.tentativas, RH_UV_TENTATIVAS);
			st = &st_atencao;
		}
		else if (i == rh.uv_atual)
		{
			strcpy(txt, ultimo ? "Em uso, último testado" : "Em uso");
			st = &st_uso;
		}
		else if (ultimo)
			strcpy(txt, "Último testado");
		else if (i && i < rh.uv.estavel)
			strcpy(txt, "Testado");
		else if (i && i == rh.uv.travou)
		{
			strcpy(txt, "Travou");
			st = &st_erro;
		}
		else if (i)
		{
			strcpy(txt, "Não testado");
			st = &st_rodape;
		}
		else
			txt[0] = 0;
		l = _label(item, st, txt);
		lv_obj_align(l, NULL, LV_ALIGN_IN_RIGHT_MID, -24, 0);
	}

	rh.uv_sel = rh.uv_atual >= 0 ? rh.uv_atual : 0;
	_uv_selecao();

	rh.uv_msg = _label(painel, &st_sub, rh.uv_atual < 0 ?
		"O hoc.kip tem um undervolt fora da tabela do RH Pack." : "");
	if (rh.uv_atual < 0)
		lv_obj_set_style(rh.uv_msg, &st_atencao);
	lv_obj_set_pos(rh.uv_msg, 40, 500);

	lv_obj_t *b = lv_btn_create(painel, NULL);
	lv_btn_set_style(b, LV_BTN_STYLE_REL, &st_botao);
	lv_btn_set_style(b, LV_BTN_STYLE_PR, &st_botao_toque);
	lv_obj_set_size(b, 320, 56);
	lv_obj_set_pos(b, 40, 544);
	lv_btn_set_action(b, LV_BTN_ACTION_CLICK, _uv_testar_sel_acao);
	_label(b, &st_botao_txt, "Testar estabilidade");

	b = lv_btn_create(painel, NULL);
	lv_btn_set_style(b, LV_BTN_STYLE_REL, &st_botao);
	lv_btn_set_style(b, LV_BTN_STYLE_PR, &st_botao_toque);
	lv_obj_set_size(b, 180, 56);
	lv_obj_set_pos(b, 940 - 40 - 180, 544);
	lv_btn_set_action(b, LV_BTN_ACTION_CLICK, _uv_voltar_acao);
	_label(b, &st_botao_txt, "Voltar");

	lv_coord_t x = _chip(painel, 40, 630, "A", "Escolher e iniciar");
	x = _chip(painel, x, 630, "Y", "Testar estabilidade");
	_chip(painel, x, 630, "B", "Voltar");
}

/* Aviso antes de um nível não testado (D3-60). */
static void _uv_aviso_selecao()
{
	for (int i = 0; i < 2; i++)
		lv_btn_set_style(rh.aviso_btn[i], LV_BTN_STYLE_REL, i == rh.aviso_sel ? &st_item_sel : &st_botao);
}

static lv_res_t _uv_aviso_sim_acao(lv_obj_t *btn)
{
	_uv_aplicar(rh.uv_escolha);
	return LV_RES_INV;
}

// Voltar do aviso: a lista com o nível escolhido ainda selecionado.
static void _uv_aviso_voltar()
{
	_undervolt();
	if (rh.tela == TELA_UV)
	{
		rh.uv_sel = rh.uv_escolha;
		_uv_selecao();
	}
}

static lv_res_t _uv_aviso_nao_acao(lv_obj_t *btn)
{
	_uv_aviso_voltar();
	return LV_RES_INV;
}

static void _uv_aviso(int n)
{
	rh.uv_escolha = n;

	lv_obj_t *painel;
	_criar_popup(900, 400, &painel);
	rh.tela = TELA_UV_AVISO;

	char txt[64], nome[16];
	_uv_nome_tam(nome, n, true);
	s_printf(txt, "%s não testado", nome);
	lv_obj_t *l = _label(painel, &st_titulo, txt);
	lv_obj_set_pos(l, 40, 30);

	l = _label(painel, &st_sub,
		"Este nível não foi testado neste console. Se ele travar, o RH Boot volta\n"
		"sozinho para o último nível que funcionou.");
	lv_obj_set_pos(l, 40, 90);

	const char *rot[2] = { "Continuar e iniciar", "Voltar" };
	lv_action_t acao[2] = { _uv_aviso_sim_acao, _uv_aviso_nao_acao };
	for (int i = 0; i < 2; i++)
	{
		lv_obj_t *b = lv_btn_create(painel, NULL);
		lv_btn_set_style(b, LV_BTN_STYLE_PR, &st_botao_toque);
		lv_obj_set_size(b, i ? 180 : 320, 60);
		lv_obj_set_pos(b, i ? 900 - 40 - 180 : 40, 220);
		lv_btn_set_action(b, LV_BTN_ACTION_CLICK, acao[i]);
		_label(b, &st_botao_txt, rot[i]);
		rh.aviso_btn[i] = b;
	}
	rh.aviso_sel = 0;
	_uv_aviso_selecao();

	lv_coord_t x = _chip(painel, 40, 330, "A", "Continuar e iniciar");
	_chip(painel, x, 330, "B", "Voltar");
}

/* D3-61: ao abrir o RH Boot com um nível novo esperando confirmação. Com o sinal rhpack/uv-ok.txt, o nível
   funcionou: confirma sem perguntar. Sem o sinal depois de RH_UV_TENTATIVAS boots, volta sozinho para o último
   nível que funcionou (ou o Padrão) e avisa. true = mostrou um aviso. */
static bool _uv_conferir_novo()
{
	if (!rh.uv.novo || rh.uv.teste)
		return false;
	if (sd_mount())
	{
		sd_unmount();
		return false;
	}

	rh_uv_estado_t e = rh.uv;
	int n = e.novo;
	// O hoc.kip já não tem o nível novo (o RH Updater trocou o hoc.kip, ou foi mudado à mão): a espera acabou, sem
	// mexer nele.
	bool trocado = rh.uv_atual != n;
	bool chegou = trocado || !f_stat(RH_UV_OK, NULL);
	if (!chegou && e.tentativas < RH_UV_TENTATIVAS)
	{
		sd_unmount(); // ainda pode tentar de novo
		return false;
	}

	char erro[512], txt[640], nome[16], nome_ant[16];
	_uv_nome(nome, n);
	_uv_nome(nome_ant, e.anterior);
	if (!chegou && rh_uv_gravar(e.anterior, erro))
	{
		sd_unmount();
		s_printf(txt, "O %s não ficou estável, mas não consegui desfazer:\n%s\nTento de novo no próximo boot.",
			nome, erro);
		_aviso_tam("Erro", txt, 900, 380);
		return true;
	}
	if (!chegou)
	{
		e.travou = n;
		rh.uv_atual = e.anterior;
	}
	else if (e.travou == n && !trocado)
		e.travou = 0;
	e.novo = 0;
	e.tentativas = 0;
	f_unlink(RH_UV_OK);

	bool autoboot_ok = true;
	if (e.autoboot_on && !h_cfg.autoboot)
		autoboot_ok = _uv_config(e.autoboot, e.autoboot_list, e.bootwait);
	bool estado_ok = rh_uv_gravar_estado(&e);
	sd_unmount();

	rh.uv = e;
	_uv_atualizar_padrao();

	if (chegou && autoboot_ok && estado_ok)
		return false; // funcionou (ou o hoc.kip foi trocado): nada a dizer

	if (chegou)
		s_printf(txt, "O %s chegou ao menu do console e ficou gravado.", nome);
	else
		s_printf(txt, "O %s não ficou estável e foi desfeito.\nA emuNAND voltou para o %s.", nome, nome_ant);
	if (!autoboot_ok)
		strcat(txt, "\nNão consegui religar o autoboot: marque \"Usar padrão\" de novo.");
	else if (e.autoboot_on)
		strcat(txt, "\nO autoboot foi religado.");
	if (!estado_ok)
		strcat(txt, "\nNão consegui gravar o rhpack/undervolt.ini.");
	_aviso_tam(chegou ? "Undervolt" : "Undervolt desfeito", txt, 900, 340);
	return true;
}

/* "Voltar o undervolt para Padrão" na tela inicial (tecla Y; D3-63): para quem segurou VOL- ao ligar. */
static void _uv_voltar_padrao()
{
	if (!rh.uv_atual && !rh.uv.novo)
	{
		_aviso("Undervolt", "O undervolt da emuNAND já está no Padrão.");
		return;
	}

	rh_uv_estado_t e = rh.uv;
	bool religar = e.novo && e.autoboot_on && !h_cfg.autoboot;
	e.novo = 0;
	e.tentativas = 0;

	char erro[512];
	int r = 1;
	bool autoboot_ok = true;
	if (!sd_mount())
	{
		r = rh_uv_gravar(0, erro);
		if (!r)
		{
			if (religar)
				autoboot_ok = _uv_config(e.autoboot, e.autoboot_list, e.bootwait);
			rh_uv_gravar_estado(&e);
		}
	}
	else
		strcpy(erro, "Não consegui ler o microSD.");
	sd_unmount();
	if (r)
	{
		_aviso_tam("Erro", erro, 900, 320);
		return;
	}

	rh.uv = e;
	rh.uv_atual = 0;
	_uv_atualizar_padrao();
	_aviso("Undervolt", autoboot_ok ? "O undervolt da emuNAND voltou para o Padrão (CPU sem undervolt)." :
		"O undervolt voltou para o Padrão.\nNão consegui religar o autoboot: marque \"Usar padrão\" de novo.");
}

// Começa o teste: guarda o estado, desliga o autoboot, grava o nível e inicia a emuNAND.
static void _uv_testar()
{
	int n = rh.uv_teste;
	rh_uv_estado_t e = rh.uv;
	e.teste = n;
	// Volta para o nível que funcionou (com um nível novo esperando, o de antes dele); o autoboot do [config]
	// fica guardado como estava (com um nível novo esperando, ele já está guardado no estado, D3-61).
	int ant = rh.uv.novo ? rh.uv.anterior : rh.uv_atual;
	if (ant < 0 || ant == n)
		ant = rh.uv.estavel < n ? rh.uv.estavel : 0;
	e.anterior = ant;
	if (!rh.uv.novo)
	{
		e.autoboot_on = h_cfg.autoboot != 0;
		e.autoboot = h_cfg.autoboot;
		e.autoboot_list = h_cfg.autoboot_list;
		e.bootwait = h_cfg.bootwait;
	}
	e.novo = 0;
	e.tentativas = 0;

	char erro[512];
	const char *falha = NULL;

	if (sd_mount())
		falha = "Não consegui ler o microSD.";
	else if (!rh_uv_gravar_estado(&e))
		falha = "Não consegui gravar o rhpack/undervolt.ini.\nNada foi mudado.";
	else if (h_cfg.autoboot && !_uv_config(0, h_cfg.autoboot_list, h_cfg.bootwait))
	{
		rh_uv_gravar_estado(&rh.uv);
		falha = "Não consegui desligar o autoboot no hekate_ipl.ini.\nNada foi mudado.";
	}
	else if (rh_uv_gravar(n, erro))
	{
		// Desfaz: autoboot e estado como antes.
		if (e.autoboot_on && !rh.uv.novo)
			_uv_config(e.autoboot, e.autoboot_list, e.bootwait);
		rh_uv_gravar_estado(&rh.uv);
		falha = erro;
	}

	sd_unmount();

	if (falha)
	{
		_aviso_tam("Erro", falha, 900, 320);
		return;
	}

	rh.uv = e;
	_uv_lancar();
}

static lv_res_t _uv_testar_acao(lv_obj_t *btn)
{
	_uv_testar();
	return LV_RES_INV;
}

static lv_res_t _uv_lista_acao(lv_obj_t *btn)
{
	_undervolt();
	return LV_RES_INV;
}

static void _uv_testar_confirma(int n)
{
	rh.uv_teste = n;

	lv_obj_t *painel;
	_criar_popup(900, 470, &painel);
	rh.tela = TELA_UV_TESTE;

	char txt[400], nome[16];
	_uv_nome(nome, n);
	s_printf(txt, "Testar o %s", nome);
	lv_obj_t *l = _label(painel, &st_titulo, txt);
	lv_obj_set_pos(l, 40, 30);

	s_printf(txt,
		"A emuNAND liga agora com o %s. Use jogos pesados por um tempo.\n"
		"O autoboot fica desligado até você responder se ficou estável.\n\n"
		"Se travar: segure POWER por 12 segundos e ligue o console de novo.\n"
		"O RH Boot abre o menu e pergunta. \"Não\" volta ao nível anterior.", nome);
	l = _label(painel, &st_sub, txt);
	lv_obj_set_pos(l, 40, 90);

	lv_obj_t *b = lv_btn_create(painel, NULL);
	lv_btn_set_style(b, LV_BTN_STYLE_REL, &st_item_sel);
	lv_btn_set_style(b, LV_BTN_STYLE_PR, &st_item_toque);
	lv_obj_set_size(b, 300, 60);
	lv_obj_set_pos(b, 40, 300);
	lv_btn_set_action(b, LV_BTN_ACTION_CLICK, _uv_testar_acao);
	_label(b, &st_botao_txt, "Testar e iniciar");

	b = lv_btn_create(painel, NULL);
	lv_btn_set_style(b, LV_BTN_STYLE_REL, &st_botao);
	lv_btn_set_style(b, LV_BTN_STYLE_PR, &st_botao_toque);
	lv_obj_set_size(b, 180, 60);
	lv_obj_set_pos(b, 900 - 40 - 180, 300);
	lv_btn_set_action(b, LV_BTN_ACTION_CLICK, _uv_lista_acao);
	_label(b, &st_botao_txt, "Voltar");

	lv_coord_t x = _chip(painel, 40, 404, "A", "Testar e iniciar");
	_chip(painel, x, 404, "B", "Voltar");
}

/* Pergunta no boot seguinte ao teste. */
static void _uv_responder(bool sim)
{
	rh_uv_estado_t e = rh.uv;
	int n = e.teste;
	char erro[512], txt[400], nome[16], nome_ant[16];
	_uv_nome(nome, n);
	_uv_nome(nome_ant, e.anterior);

	if (sd_mount())
	{
		sd_unmount();
		_aviso("Erro", "Não consegui ler o microSD.\nA pergunta volta no próximo boot.");
		return;
	}

	if (sim)
	{
		if (n > e.estavel)
			e.estavel = n;
		if (e.travou == n)
			e.travou = 0;
	}
	else
	{
		if (rh_uv_gravar(e.anterior, erro))
		{
			sd_unmount();
			s_printf(txt, "%s\nA pergunta volta no próximo boot.", erro);
			_aviso_tam("Erro", txt, 900, 340);
			return;
		}
		e.travou = n;
	}
	e.teste = 0;

	// Religa o autoboot só se ele estava ligado antes do teste.
	bool autoboot_ok = true;
	if (e.autoboot_on && !h_cfg.autoboot)
		autoboot_ok = _uv_config(e.autoboot, e.autoboot_list, e.bootwait);

	bool estado_ok = rh_uv_gravar_estado(&e);
	sd_unmount();

	rh.uv = e;
	_uv_atualizar_padrao();

	if (sim)
	{
		if (n < RH_UV_NIVEIS)
		{
			char prox[16];
			_uv_nome(prox, n + 1);
			s_printf(txt, "O %s ficou guardado como testado.\nO próximo para testar é o %s.", nome, prox);
		}
		else
			s_printf(txt, "O %s ficou guardado como testado. É o último nível da tabela.", nome);
	}
	else
		s_printf(txt, "A emuNAND voltou para o %s.", nome_ant);

	if (!autoboot_ok)
		strcat(txt, "\nNão consegui religar o autoboot: marque \"Usar padrão\" de novo.");
	else if (e.autoboot_on)
		strcat(txt, "\nO autoboot foi religado.");
	if (!estado_ok)
		strcat(txt, "\nNão consegui gravar o rhpack/undervolt.ini.");

	_aviso_tam(sim ? "Nível estável" : "Nível anterior", txt, 900, 340);
}

static void _uv_pergunta_selecao()
{
	for (int i = 0; i < 2; i++)
		lv_btn_set_style(rh.perg_btn[i], LV_BTN_STYLE_REL, i == rh.perg_sel ? &st_item_sel : &st_botao);
}

static lv_res_t _uv_pergunta_acao(lv_obj_t *btn)
{
	_uv_responder(btn == rh.perg_btn[0]);
	return LV_RES_INV;
}

static void _uv_pergunta()
{
	lv_obj_t *painel;
	_criar_popup(900, 440, &painel);
	rh.tela = TELA_PERGUNTA;

	char txt[300], nome[16], nome_ant[16];
	_uv_nome(nome, rh.uv.teste);
	_uv_nome(nome_ant, rh.uv.anterior);

	s_printf(txt, "O %s ficou estável?", nome);
	lv_obj_t *l = _label(painel, &st_titulo, txt);
	lv_obj_align(l, NULL, LV_ALIGN_IN_TOP_MID, 0, 36);

	s_printf(txt,
		"Sim: a emuNAND funcionou sem travar. O nível fica guardado.\n"
		"Não: travou, reiniciou ou desligou sozinha. Volta para o %s.", nome_ant);
	l = _label(painel, &st_sub, txt);
	lv_label_set_align(l, LV_LABEL_ALIGN_CENTER);
	lv_obj_align(l, NULL, LV_ALIGN_IN_TOP_MID, 0, 110);

	const char *rot[2] = { "Sim, ficou estável", "Não, travou" };
	for (int i = 0; i < 2; i++)
	{
		lv_obj_t *b = lv_btn_create(painel, NULL);
		lv_btn_set_style(b, LV_BTN_STYLE_PR, &st_item_toque);
		lv_obj_set_size(b, 340, 64);
		lv_obj_set_pos(b, i ? 900 - 80 - 340 : 80, 240);
		lv_btn_set_action(b, LV_BTN_ACTION_CLICK, _uv_pergunta_acao);
		_label(b, &st_botao_txt, rot[i]);
		rh.perg_btn[i] = b;
	}
	rh.perg_sel = 1; // começa no "Não": voltar ao nível anterior é sempre seguro.
	_uv_pergunta_selecao();

	lv_coord_t x = _chip(painel, 80, 360, "<", "Sim");
	x = _chip(painel, x, 360, ">", "Não");
	_chip(painel, x, 360, "A", "Responder");
}

/* --------------------------------- Atualizar firmware da emuNAND (2.6) */

// Antes de copiar: tudo o que a emuNAND precisa para ligar depois. false = erro escrito.
static bool _fw_pode(char *erro)
{
	if (!rh.tem_emummc)
	{
		strcpy(erro, "Não achei a emuNAND. Crie a emuNAND primeiro.");
		return false;
	}
	if (!rh.ini_ok || !rh.idx_emu)
	{
		strcpy(erro, "A entrada [emuNAND] não está no hekate_ipl.ini.\nUse Avançado > Nyx original.");
		return false;
	}
	bool kip = !sd_mount() && !f_stat(ARQ_HOC_KIP, NULL);
	sd_unmount();
	if (!kip)
	{
		strcpy(erro, "Falta o atmosphere/kips/hoc.kip (Horizon OC).\nCopie o RH Pack para o microSD de novo.");
		return false;
	}
	if (!_conferir_emummc_ini(erro)) // D3-38: a emuNAND liga sozinha no fim
		return false;

	bool carregando;
	u32 bateria = _bateria(&carregando);
	if (bateria < BATERIA_MIN && !carregando)
	{
		s_printf(erro, "A bateria está em %d%%. Ligue o carregador\nou carregue até %d%% antes de copiar o firmware.",
			bateria, BATERIA_MIN);
		return false;
	}

	return true;
}

static void _fw_iniciar_emu()
{
	if (rh.fw_task)
	{
		lv_task_del(rh.fw_task);
		rh.fw_task = NULL;
	}
	_lancar(rh.idx_emu); // Não volta se iniciou: o bootloader inicia a emuNAND.
}

static void _fw_contagem(void *param)
{
	if (rh.fw_conta <= 1)
	{
		_fw_iniciar_emu();
		return;
	}
	rh.fw_conta--;
	char txt[64];
	s_printf(txt, "Iniciando a emuNAND em %d s...", rh.fw_conta);
	lv_label_set_text(rh.fw_lbl_conta, rh_pt(txt));
}

static lv_res_t _fw_iniciar_acao(lv_obj_t *btn)
{
	_fw_iniciar_emu();
	return LV_RES_INV;
}

// Fim com sucesso: a frase pedida, a versão e a contagem para ligar a emuNAND.
static void _fw_fim_ok()
{
	rh_gui.label_log = NULL;
	rh.primeira_leitura = true;

	lv_obj_t *painel;
	_criar_popup(900, 460, &painel);
	rh.tela = TELA_FW_FIM;

	lv_obj_t *l = _label(painel, &st_titulo, "Firmware copiado");
	lv_obj_align(l, NULL, LV_ALIGN_IN_TOP_MID, 0, 36);

	char txt[400], v[16], ve[16], n[12];
	rh_fw_versao_txt(v, rh.fw_info.versao_nand);
	rh_fw_versao_txt(ve, rh.fw_info.versao_emu);
	s_printf(n, "%d", rh.fw_info.arquivos);
	s_printf(txt, "Firmware copiado. Abra o RH Launcher para instalar.\n\n"
		"Firmware %s da NAND original (a emuNAND está no %s),\n"
		"%s arquivos em %s.", v, ve, n, RH_FW_PASTA);
	l = _label(painel, &st_sub, txt);
	lv_label_set_align(l, LV_LABEL_ALIGN_CENTER);
	lv_obj_align(l, NULL, LV_ALIGN_IN_TOP_MID, 0, 100);

	rh.fw_conta = ESPERA_PADRAO;
	s_printf(txt, "Iniciando a emuNAND em %d s...", rh.fw_conta);
	rh.fw_lbl_conta = _label(painel, &st_uso, txt);
	lv_obj_align(rh.fw_lbl_conta, NULL, LV_ALIGN_IN_TOP_MID, 0, 270);

	lv_obj_t *b = lv_btn_create(painel, NULL);
	lv_btn_set_style(b, LV_BTN_STYLE_REL, &st_item_sel);
	lv_btn_set_style(b, LV_BTN_STYLE_PR, &st_item_toque);
	lv_obj_set_size(b, 320, 60);
	lv_obj_align(b, NULL, LV_ALIGN_IN_BOTTOM_MID, 0, -40);
	lv_btn_set_action(b, LV_BTN_ACTION_CLICK, _fw_iniciar_acao);
	_label(b, &st_botao_txt, "Iniciar agora");

	rh.fw_task = lv_task_create(_fw_contagem, 1000, LV_TASK_PRIO_MID, NULL);
}

static bool _fw_progresso(int etapa, u64 feito, u64 total)
{
	if (etapa != rh.fw_etapa)
	{
		rh.fw_etapa = etapa;
		rh.fw_pct = -1;
		_passo(etapa ? "Passo 2 de 2: conferindo a cópia" : "Passo 1 de 2: copiando o firmware");
		if (etapa)
			lv_bar_set_style(rh_gui.bar, LV_BAR_STYLE_INDIC, &st_barra_verifica);
	}

	// Em blocos de 64 KiB, para a conta caber em 32 bits.
	u32 f = feito >> 16, t = (total >> 16) + 1;
	int pct = MIN(f * 100 / t, 100);
	if (pct != rh.fw_pct)
	{
		char txt[24];
		rh.fw_pct = pct;
		lv_bar_set_value(rh_gui.bar, pct);
		s_printf(txt, " "SYMBOL_DOT" %d%%", pct);
		lv_label_set_text(rh_gui.label_pct, txt);
		manual_system_maintenance(true);
	}

	// Cancelar: VOL+ e VOL- juntos, como nas cópias do Nyx.
	return btn_read_vol() == (BTN_VOL_UP | BTN_VOL_DOWN);
}

static void _fw_trabalho(void *param)
{
	char erro[400], txt[600];
	manual_system_maintenance(true);

	if (sd_mount())
	{
		_fim_trabalho("Firmware não copiado", "Não consegui ler o microSD. Nada foi feito.");
		return;
	}

	_passo("Gerando as chaves e conferindo as versões");
	rh.fw_etapa = -1;
	int r = rh_fw_copiar(&rh.fw_info, _fw_progresso, erro);
	sd_unmount();

	if (!r)
	{
		_fw_fim_ok();
		return;
	}

	s_printf(txt, "%s%s", erro, rh.fw_auto ? "\n\nO pedido do RH Updater foi apagado." : "");
	_fim_trabalho("Firmware não copiado", txt);
}

static void _fw_comecar(bool automatico)
{
	char erro[256], txt[320];
	rh.fw_auto = automatico;

	if (!_fw_pode(erro))
	{
		s_printf(txt, "%s%s", erro, automatico ? "\n\nO pedido do RH Updater foi apagado." : "");
		_aviso_tam("Firmware não copiado", txt, 900, 360);
		return;
	}

	_janela_trabalho(automatico ? "Atualizando o firmware (pedido do RH Updater)" : "Copiando o firmware",
		"Só lê a NAND original. Leva alguns minutos; deixe o console no carregador.\n"
		"Para cancelar, segure VOL+ e VOL- juntos.");
	lv_task_t *t = lv_task_create(_fw_trabalho, LV_TASK_ONESHOT, LV_TASK_PRIO_MID, NULL);
	lv_task_once(t);
}

static lv_res_t _fw_copiar_acao(lv_obj_t *btn)
{
	_fw_comecar(false);
	return LV_RES_INV;
}

static lv_res_t _fw_voltar_acao(lv_obj_t *btn)
{
	_avancado();
	return LV_RES_INV;
}

// Avançado > Atualizar firmware da emuNAND: explica e confirma.
static void _firmware()
{
	char erro[256];
	if (!_fw_pode(erro))
	{
		_aviso_tam("Atualizar firmware", erro, 900, 340);
		return;
	}

	lv_obj_t *painel;
	_criar_popup(940, 520, &painel);
	rh.tela = TELA_FW;

	lv_obj_t *l = _label(painel, &st_titulo, "Atualizar firmware da emuNAND");
	lv_obj_set_pos(l, 60, 40);

	l = _label(painel, &st_sub,
		"Copia o firmware da NAND original para o microSD, em switch/rh-launcher/firmware.\n"
		"A NAND original só é lida: nada é gravado nela.\n"
		"As chaves do console ficam só na memória e são apagadas no fim.\n\n"
		"Depois a emuNAND liga sozinha. Abra o RH Launcher para instalar.\n"
		"Se a emuNAND for mais nova que a NAND original, nada é copiado.");
	lv_obj_set_pos(l, 60, 110);

	lv_obj_t *b = lv_btn_create(painel, NULL);
	lv_btn_set_style(b, LV_BTN_STYLE_REL, &st_item_sel);
	lv_btn_set_style(b, LV_BTN_STYLE_PR, &st_item_toque);
	lv_obj_set_size(b, 360, 60);
	lv_obj_set_pos(b, 60, 360);
	lv_btn_set_action(b, LV_BTN_ACTION_CLICK, _fw_copiar_acao);
	_label(b, &st_botao_txt, "Copiar e iniciar");

	b = lv_btn_create(painel, NULL);
	lv_btn_set_style(b, LV_BTN_STYLE_REL, &st_botao);
	lv_btn_set_style(b, LV_BTN_STYLE_PR, &st_botao_toque);
	lv_obj_set_size(b, 200, 60);
	lv_obj_set_pos(b, 940 - 60 - 200, 360);
	lv_btn_set_action(b, LV_BTN_ACTION_CLICK, _fw_voltar_acao);
	_label(b, &st_botao_txt, "Voltar");

	lv_coord_t x = _chip(painel, 60, 450, "A", "Copiar e iniciar");
	_chip(painel, x, 450, "B", "Voltar");
}

/* ------------------------------- Avançado > Copiar jogos do microSD para a emuNAND (D3-40) */

// Confere a emuNAND e o emummc.ini e põe o destino (<path>/Nintendo) em rh.jogos_dest. SD fica montado.
static bool _jogos_pode(char *erro)
{
	if (!rh.tem_emummc)
	{
		strcpy(erro, "Não achei a emuNAND. Crie a emuNAND primeiro.");
		return false;
	}
	if (!_conferir_emummc_ini(erro)) // D3-38: nintendo_path tem de ser <path>/Nintendo
		return false;
	emummc_cfg_t emu;
	load_emummc_cfg(&emu);
	bool ok = emu.enabled && !rh_pasta_nintendo(emu.path, NULL, rh.jogos_dest, sizeof(rh.jogos_dest));
	free(emu.path);
	free(emu.nintendo_path);
	if (!ok)
	{
		strcpy(erro, "A emuNAND não está ligada no emuMMC/emummc.ini.\n"
			"Use \"Usar a emuNAND que já está no microSD\" em Criar emuNAND.");
		return false;
	}
	FILINFO fi;
	if (f_stat(JOGOS_ORIGEM, &fi) || !(fi.fattrib & AM_DIR))
	{
		strcpy(erro, "Não há pasta Nintendo na raiz do microSD:\nnão há jogos para copiar.");
		return false;
	}
	return true;
}

static void _jogos_trabalho(void *param)
{
	char resumo[400], txt[600];
	manual_system_maintenance(true);

	if (sd_mount())
	{
		_fim_trabalho_ex("Jogos não copiados", "Não consegui ler o microSD. Nada foi feito.", true);
		return;
	}
	_rl_abrir("Copiar jogos do microSD para a emuNAND");
	_rl_ini();
	_passo("Copiando os jogos do microSD para a emuNAND");
	_rl_etapa("cópia dos jogos");
	int r = _jogos_fazer(rh.jogos_dest, resumo);
	if (r)
		s_printf(txt, "%s\nPode tentar de novo: o que já foi copiado fica e é pulado.", resumo);
	else
		s_printf(txt, "%s\n\n" JOGOS_FOTO1 "\n" JOGOS_FOTO2, resumo);
	_fim_trabalho_ex(r == 2 ? "Cópia cancelada" : r ? "Cópia dos jogos não terminou" : "Jogos copiados", txt, r != 0);
	sd_unmount();
}

static void _jogos_comecar()
{
	char erro[256];
	if (!_jogos_pode(erro))
	{
		sd_unmount();
		_aviso_tam("Copiar jogos", erro, 900, 340);
		return;
	}
	sd_unmount();
	bool carregando;
	u32 bateria = _bateria(&carregando);
	if (bateria < BATERIA_MIN && !carregando)
	{
		s_printf(erro, "A bateria está em %d%%. Ligue o carregador\nou carregue até %d%% antes de copiar os jogos.",
			bateria, BATERIA_MIN);
		_aviso("Bateria fraca", erro);
		return;
	}

	_janela_trabalho("Copiando os jogos para a emuNAND",
		"A pasta Nintendo da raiz só é lida. Deixe o console no carregador.\n"
		"Para cancelar, segure VOL+ e VOL- juntos.");
	lv_task_t *t = lv_task_create(_jogos_trabalho, LV_TASK_ONESHOT, LV_TASK_PRIO_MID, NULL);
	lv_task_once(t);
}

static lv_res_t _jogos_copiar_acao(lv_obj_t *btn)
{
	_jogos_comecar();
	return LV_RES_INV;
}

static lv_res_t _jogos_voltar_acao(lv_obj_t *btn)
{
	_avancado();
	return LV_RES_INV;
}

// Explica, mostra os tamanhos e confirma.
static void _jogos()
{
	char erro[256], txt[700], a[16], b[16], c[16];
	if (!_jogos_pode(erro))
	{
		sd_unmount();
		_aviso_tam("Copiar jogos", erro, 900, 340);
		return;
	}
	memset(&rj, 0, sizeof(rj));
	_jogos_medir(JOGOS_ORIGEM, rh.jogos_dest);
	f_getfree("", &sd_fs.free_clst, NULL);
	u32 livre = (u32)(((u64)sd_fs.free_clst * sd_fs.csize) >> 11);
	sd_unmount();

	lv_obj_t *painel;
	_criar_popup(1000, 560, &painel);
	rh.tela = TELA_JOGOS;

	lv_obj_t *l = _label(painel, &st_titulo, "Copiar jogos do microSD para a emuNAND");
	lv_obj_set_pos(l, 60, 36);

	_tam(a, _mib(rj.bytes));
	_tam(b, _mib(rj.ocupa));
	_tam(c, livre);
	s_printf(txt, "Copia a pasta Nintendo da raiz (os jogos da NAND original) para %s.\n"
		"A origem só é lida: nada nela é apagado, movido nem renomeado.\n"
		"Arquivos que já estão na emuNAND ficam como estão (são pulados).\n\n"
		"Na raiz: %d arquivos (%s). Faltam na emuNAND: %d arquivos (%s).\n"
		"Livre no microSD: %s (precisa de mais 1 GB de folga).\n\n"
		JOGOS_FOTO1 "\n" JOGOS_FOTO2, rh.jogos_dest, rj.arquivos, a, rj.a_copiar, b, c);
	l = _label(painel, &st_sub, txt);
	lv_obj_set_pos(l, 60, 100);

	lv_obj_t *bt = lv_btn_create(painel, NULL);
	lv_btn_set_style(bt, LV_BTN_STYLE_REL, &st_item_sel);
	lv_btn_set_style(bt, LV_BTN_STYLE_PR, &st_item_toque);
	lv_obj_set_size(bt, 260, 60);
	lv_obj_set_pos(bt, 60, 410);
	lv_btn_set_action(bt, LV_BTN_ACTION_CLICK, _jogos_copiar_acao);
	_label(bt, &st_botao_txt, "Copiar");

	bt = lv_btn_create(painel, NULL);
	lv_btn_set_style(bt, LV_BTN_STYLE_REL, &st_botao);
	lv_btn_set_style(bt, LV_BTN_STYLE_PR, &st_botao_toque);
	lv_obj_set_size(bt, 200, 60);
	lv_obj_set_pos(bt, 1000 - 60 - 200, 410);
	lv_btn_set_action(bt, LV_BTN_ACTION_CLICK, _jogos_voltar_acao);
	_label(bt, &st_botao_txt, "Voltar");

	lv_coord_t x = _chip(painel, 60, 494, "A", "Copiar");
	_chip(painel, x, 494, "B", "Voltar");
}

// Modo automático: switch/rh-launcher/pedido-firmware.ini do RH Updater. O pedido é apagado
// antes de começar (um travamento no meio não vira um ciclo de boots) e a cópia roda sem o menu.
// Devolve true se havia um pedido (válido ou não).
static bool _fw_auto()
{
	char erro[256];
	if (sd_mount())
		return false;
	int r = rh_fw_ler_pedido(erro);
	if (r)
		f_unlink(RH_FW_PEDIDO);
	sd_unmount();

	if (r < 0)
		_aviso_tam("Pedido do RH Updater", erro, 900, 340);
	else if (r > 0)
		_fw_comecar(true);
	return r != 0;
}

/* ------------------------- versão da NAND original para o RH Updater (E5-9) */

static u32 sysnand_padrao; // entrada do "Usar padrão" a iniciar depois da leitura (0 = nenhuma)

static void _sysnand_trabalho(void *param)
{
	char erro[256];
	rh_fw_info_t info;
	manual_system_maintenance(true);

	int r = 1;
	if (!sd_mount())
	{
		r = rh_fw_ler_nand(&info, erro);
		sd_unmount();
	}

	// Segurando VOL- (ou sem padrão): fica no menu.
	bool ficar = (btn_read_vol() & BTN_VOL_DOWN) != 0;
	if (sysnand_padrao && !ficar)
	{
		_lancar(sysnand_padrao); // Não volta se iniciou: o bootloader inicia a entrada padrão.
		return;                  // se não iniciou, o aviso do _lancar() fica na tela
	}

	_fechar_popup();
	if (r)
		_aviso_tam("Versão da NAND original", "Não consegui gravar a versão da NAND original no microSD.\n"
			"O RH Updater vai pedir para reiniciar o console.", 900, 340);
}

// Ao abrir o RH Boot: com o sinal do bootloader (a NAND original foi usada e pode ter sido
// atualizada) ou sem o switch/rh-launcher/sysnand_fw.txt, lê a versão da NAND original.
// Se o bootloader pulou o autoboot por isso e o "Usar padrão" está ligado, inicia a entrada
// padrão logo depois (o bootloader só pula o autoboot nesse caso, E5-9).
static void _sysnand_auto(u32 padrao)
{
	if (sd_mount())
		return;
	bool precisa = !f_stat(RH_FW_SINAL, NULL) || f_stat(RH_FW_SYSNAND, NULL);
	sd_unmount();
	if (!precisa)
		return;

	sysnand_padrao = padrao;
	lv_obj_t *painel;
	_criar_popup(900, 300, &painel);
	rh.tela = TELA_AVISO;
	lv_obj_t *l = _label(painel, &st_titulo, "Lendo a versão da NAND original");
	lv_obj_set_pos(l, 60, 50);
	l = _label(painel, &st_sub, padrao ?
		"Só leitura, leva poucos segundos. Depois o padrão liga sozinho.\n"
		"Segure VOL- para ficar no menu." :
		"Só leitura, leva poucos segundos (para o RH Updater).");
	lv_obj_set_pos(l, 60, 130);
	lv_task_t *t = lv_task_create(_sysnand_trabalho, LV_TASK_ONESHOT, LV_TASK_PRIO_MID, NULL);
	lv_task_once(t);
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

static void _textos_cartao(int i, const char *titulo, const char *linha)
{
	lv_label_set_text(rh.cartao_tit[i], rh_pt(titulo));
	lv_obj_align(rh.cartao_tit[i], NULL, LV_ALIGN_IN_TOP_MID, 0, 196);
	lv_label_set_text(rh.cartao_lin[i], rh_pt(linha));
	lv_obj_align(rh.cartao_lin[i], NULL, LV_ALIGN_IN_TOP_MID, 0, 246);
}

static void _textos_cartao_emu()
{
	if (rh.tem_emummc)
		_textos_cartao(CARTAO_EMU, "Entrar na emuNAND", "Atmosphère, servidores bloqueados");
	else
		_textos_cartao(CARTAO_EMU, "Criar emuNAND", "Cópia da NAND no microSD, para usar a Atmosphère");
}

static lv_obj_t *_criar_cartao(lv_obj_t *pai, int i, lv_coord_t x, const char *icone)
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

	rh.cartao_tit[i] = _label(c, &st_titulo, "");
	rh.cartao_lin[i] = _label(c, &st_sub, "");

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

	rhboot_trava_iniciar(); // D3-37 (o nyx.c já ligou; aqui de novo, para valer em qualquer caminho)
	sd_mount();
	_ler_ini();
	_conferir_nand(); // D3-36
	rh.tem_emummc = _tem_emummc();
	_ler_versao();
	rh_uv_ler_estado(&rh.uv);
	// D3-63: com undervolt na emuNAND (ou um nível novo esperando), a tela inicial oferece voltar para o Padrão.
	{
		char erro_uv[512];
		int nivel = 0;
		if (h_cfg.t210b01 && rh.tem_emummc && !rh_uv_ler_kip(&nivel, erro_uv))
			rh.uv_atual = nivel;
		rh.uv_y = h_cfg.t210b01 && rh.tem_emummc && (rh.uv_atual != 0 || rh.uv.novo);
	}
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
	rh.cartao[CARTAO_NAND] = _criar_cartao(rh.raiz, CARTAO_NAND, 80, RH_ICONE_NAND);
	_textos_cartao(CARTAO_NAND, "NAND original", "Sem CFW, online liberado");
	rh.cartao[CARTAO_EMU] = _criar_cartao(rh.raiz, CARTAO_EMU, 660, RH_ICONE_EMUNAND);
	_textos_cartao_emu();
	// Com padrão salvo (autoboot numa das duas entradas), o cartão dele começa selecionado.
	bool padrao_nand = h_cfg.autoboot && !h_cfg.autoboot_list && h_cfg.autoboot == rh.idx_nand;
	bool padrao_emu  = h_cfg.autoboot && !h_cfg.autoboot_list && h_cfg.autoboot == rh.idx_emu &&
		rh.tem_emummc;
	// D3-61: com um nível de undervolt novo, o "Usar padrão" pedido está guardado no rhpack/undervolt.ini.
	if (rh.uv.novo && rh.uv.autoboot_on && !h_cfg.autoboot)
	{
		padrao_nand = rh.uv.autoboot == rh.idx_nand;
		padrao_emu  = rh.uv.autoboot == rh.idx_emu && rh.tem_emummc;
	}
	rh.sel = padrao_nand ? CARTAO_NAND : CARTAO_EMU;
	_atualizar_selecao();

	// Caixa "Usar padrão" e os botões "Avançado" e "Desligar".
	// (O Nyx não compila o lv_cb: a caixa é um botão com um quadrado e o texto.)
	rh.cb_padrao = lv_btn_create(rh.raiz, NULL);
	lv_btn_set_style(rh.cb_padrao, LV_BTN_STYLE_REL, &st_cb_bg);
	lv_btn_set_style(rh.cb_padrao, LV_BTN_STYLE_PR, &st_cb_bg);
	lv_btn_set_layout(rh.cb_padrao, LV_LAYOUT_OFF);
	lv_obj_set_size(rh.cb_padrao, 300, 56);
	lv_obj_set_pos(rh.cb_padrao, 80, 496);
	lv_btn_set_action(rh.cb_padrao, LV_BTN_ACTION_CLICK, _cb_acao);
	rh.cb_caixa = _retangulo(rh.cb_padrao, &st_cb_box, 4, 10, 36, 36);
	rh.cb_check = _label(rh.cb_caixa, &st_check, SYMBOL_OK);
	lv_obj_align(rh.cb_check, NULL, LV_ALIGN_CENTER, 0, 0);
	l = _label(rh.cb_padrao, &st_titulo, "Usar padrão");
	lv_obj_align(l, rh.cb_caixa, LV_ALIGN_OUT_RIGHT_MID, 16, 0);
	rh.lbl_padrao = _label(rh.raiz, &st_sub, "Liga sozinho em 3 s. Segure VOL- para voltar aqui.");
	lv_obj_align(rh.lbl_padrao, rh.cb_padrao, LV_ALIGN_OUT_RIGHT_MID, 8, 0);
	_caixa_padrao(padrao_nand || padrao_emu);

	lv_obj_t *b = lv_btn_create(rh.raiz, NULL);
	lv_btn_set_style(b, LV_BTN_STYLE_REL, &st_botao);
	lv_btn_set_style(b, LV_BTN_STYLE_PR, &st_botao_toque);
	lv_obj_set_size(b, 170, 56);
	lv_obj_set_pos(b, 1200 - 170 - 20 - 170, 496);
	lv_btn_set_action(b, LV_BTN_ACTION_CLICK, _avancado_acao);
	_label(b, &st_botao_txt, "Avançado");

	// "Desligar": a última opção, à direita de tudo.
	rh.btn_desligar = lv_btn_create(rh.raiz, NULL);
	lv_btn_set_style(rh.btn_desligar, LV_BTN_STYLE_REL, &st_botao);
	lv_btn_set_style(rh.btn_desligar, LV_BTN_STYLE_PR, &st_botao_toque);
	lv_obj_set_size(rh.btn_desligar, 170, 56);
	lv_obj_set_pos(rh.btn_desligar, 1200 - 170, 496);
	lv_btn_set_action(rh.btn_desligar, LV_BTN_ACTION_CLICK, _desligar_acao);
	_label(rh.btn_desligar, &st_botao_txt, "Desligar");

	// Rodapé.
	_retangulo(rh.raiz, &st_linha, 48, 628, LV_HOR_RES - 96, 1);
	lv_coord_t x = _chip(rh.raiz, 80, 658, "A", "Iniciar");
	x = _chip(rh.raiz, x, 658, "X", "Usar padrão");
	x = _chip(rh.raiz, x, 658, "+", "Avançado");
	if (rh.uv_y)
		_chip(rh.raiz, x, 658, "Y", "Voltar o undervolt para Padrão");

	char txt[48];
	s_printf(txt, "RH Pack v%s", rh.versao);
	l = _label(rh.raiz, &st_rodape, txt);
	lv_obj_align(l, NULL, LV_ALIGN_IN_TOP_RIGHT, -80, 662);

	rh.task_status = lv_task_create(_atualizar_status, 5000, LV_TASK_PRIO_LOW, NULL);
	rh.fisicos_primeira = true;
	rh.task_botoes = lv_task_create(_task_botoes, 50, LV_TASK_PRIO_MID, NULL);

	rh.tela = TELA_INICIAL;
	rh.primeira_leitura = true;
	rh.ativo = true;

	// Undervolt em teste (2.5): o autoboot foi desligado; pergunta antes de tudo.
	// Pedido de cópia do firmware (2.6, RH Updater): logo depois, sem passar pelo menu.
	if (rh.uv.teste || _uv_conferir_novo())
	{
		if (rh.uv.teste)
			_uv_pergunta();
		bool pedido = !sd_mount() && !f_stat(RH_FW_PEDIDO, NULL);
		sd_unmount();
		rh.fw_auto_pendente = pedido;
	}
	else if (!_fw_auto())
	{
		// E5-9: versão da NAND original para o RH Updater (a cópia do firmware já grava).
		u32 padrao = padrao_emu ? rh.idx_emu : padrao_nand ? rh.idx_nand : 0;
		_sysnand_auto(padrao);
	}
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

static void _acao(u32 novos);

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

	if (novos)
		_acao(novos);

	return true;
}

static void _acao(u32 novos)
{
	switch (rh.tela)
	{
	case TELA_INICIAL:
		// Ordem: NAND original, emuNAND, Desligar (a última).
		if (novos & DIR_ESQ)
		{
			rh.sel = rh.sel == SEL_DESLIGAR ? CARTAO_EMU : CARTAO_NAND;
			_atualizar_selecao();
		}
		else if (novos & DIR_DIR)
		{
			rh.sel = rh.sel == CARTAO_NAND ? CARTAO_EMU : SEL_DESLIGAR;
			_atualizar_selecao();
		}
		else if (novos & DIR_BAIXO)
		{
			rh.sel = SEL_DESLIGAR;
			_atualizar_selecao();
		}
		else if (novos & DIR_CIMA && rh.sel == SEL_DESLIGAR)
		{
			rh.sel = CARTAO_EMU;
			_atualizar_selecao();
		}
		else if (novos & BTN_A)
		{
			if (rh.sel == SEL_DESLIGAR)
				_desligar();
			else
				_iniciar(rh.sel);
		}
		else if (novos & BTN_X)
			_usar_padrao();
		else if (novos & BTN_Y && rh.uv_y)
			_uv_voltar_padrao();
		else if (novos & BTN_MAIS)
			_avancado();
		break;

	case TELA_AVANCADO:
		if (novos & DIR_CIMA && rh.av_sel > 0)
		{
			rh.av_sel--;
			_avancado_selecao();
		}
		else if (novos & DIR_BAIXO && rh.av_sel < AV_ITENS - 1)
		{
			rh.av_sel++;
			_avancado_selecao();
		}
		else if (novos & BTN_A)
		{
			if (rh.av_sel == 3)
				_jogos();
			else if (rh.av_sel == 2)
				_firmware();
			else if (rh.av_sel == 1)
				_undervolt();
			else
				_abrir_nyx_original();
		}
		else if (novos & (BTN_B | BTN_MAIS))
			_fechar_popup();
		break;

	case TELA_UV:
		if (novos & DIR_CIMA && rh.uv_sel > 0)
		{
			rh.uv_sel--;
			_uv_selecao();
		}
		else if (novos & DIR_BAIXO && rh.uv_sel < RH_UV_NIVEIS)
		{
			rh.uv_sel++;
			_uv_selecao();
		}
		else if (novos & BTN_A)
			_uv_escolher(rh.uv_sel);
		else if (novos & BTN_Y)
			_uv_testar_sel();
		else if (novos & BTN_B)
			_avancado();
		break;

	case TELA_UV_AVISO:
		if (novos & (DIR_ESQ | DIR_DIR))
		{
			rh.aviso_sel = novos & DIR_ESQ ? 0 : 1;
			_uv_aviso_selecao();
		}
		else if (novos & BTN_A)
		{
			if (rh.aviso_sel)
				_uv_aviso_voltar();
			else
				_uv_aplicar(rh.uv_escolha);
		}
		else if (novos & BTN_B)
			_uv_aviso_voltar();
		break;

	case TELA_UV_TESTE:
		if (novos & BTN_A)
			_uv_testar();
		else if (novos & BTN_B)
			_undervolt();
		break;

	case TELA_PERGUNTA:
		if (novos & (DIR_ESQ | DIR_DIR))
		{
			rh.perg_sel = novos & DIR_ESQ ? 0 : 1;
			_uv_pergunta_selecao();
		}
		else if (novos & BTN_A)
			_uv_responder(rh.perg_sel == 0);
		break; // sem "B": precisa responder.

	case TELA_AVISO:
		if (novos & (BTN_A | BTN_B))
			_aviso_ok(NULL);
		break;

	case TELA_FW:
		if (novos & BTN_A)
			_fw_comecar(false);
		else if (novos & BTN_B)
			_avancado();
		break;

	case TELA_FW_FIM:
		if (novos & BTN_A)
			_fw_iniciar_emu();
		break;

	case TELA_CRIAR:
		if (novos & DIR_CIMA && rh.criar_sel > 0)
		{
			rh.criar_sel--;
			_criar_selecao();
		}
		else if (novos & DIR_BAIXO && rh.criar_sel < rh.criar_n - 1)
		{
			rh.criar_sel++;
			_criar_selecao();
		}
		else if (novos & BTN_A)
			_criar_escolher(rh.criar_sel);
		else if (novos & BTN_X)
			_caixa_backup(!rh.backup);
		else if (novos & BTN_Y)
			_caixa_jogos(!rh.jogos);
		else if (novos & BTN_B)
			_fechar_popup();
		break;

	case TELA_JOGOS:
		if (novos & BTN_A)
			_jogos_comecar();
		else if (novos & BTN_B)
			_avancado();
		break;

	case TELA_TRABALHO:
		break; // nada durante a cópia (cancelar: VOL+ e VOL- juntos, do Nyx)
	}
}

/* ------------------------------------------- botões do console (2.7) */

// VOL+/VOL-/POWER fazem o mesmo que o Joy-Con, para quem usa o OLED sem Joy-Con:
// VOL- = próximo (direita/baixo; na tela inicial vai até o Desligar), VOL+ = anterior (esquerda/cima), POWER = A,
// VOL+ e VOL- juntos = B (voltar; na tela inicial abre o Avançado, como o +). Durante a cópia nada muda (VOL+ e VOL- juntos cancelam,
// como no Nyx). Lidos a cada 50 ms; só conta o apertar (borda).
static void _task_botoes(void *param)
{
	if (!rh.ativo || rh.tela == TELA_TRABALHO)
	{
		rh.fisicos_primeira = true;
		return;
	}

	// Só quando a tela do RH Boot (ou uma janela dela) está por cima de tudo. O cursor do
	// Joy-Con (única imagem solta na tela) não conta.
	lv_obj_t *topo = lv_obj_get_child(lv_scr_act(), NULL);
	if (topo && topo != rh.raiz && topo != rh.popup)
	{
		lv_obj_type_t tipo;
		lv_obj_get_type(topo, &tipo);
		if (tipo.type[0] && !strcmp(tipo.type[0], "lv_img"))
			topo = lv_obj_get_child(lv_scr_act(), topo);
	}
	if (!topo || (topo != rh.raiz && topo != rh.popup))
	{
		rh.fisicos_primeira = true;
		return;
	}

	u8 atual = btn_read() & (BTN_POWER | BTN_VOL_UP | BTN_VOL_DOWN);
	if (rh.fisicos_primeira)
	{
		// Ignora o que já estava apertado (ex.: VOL- da contagem do autoboot).
		rh.fisicos_ant = atual;
		rh.fisicos_primeira = false;
		return;
	}
	u8 novos = atual & ~rh.fisicos_ant;
	rh.fisicos_ant = atual;
	if (!novos)
		return;

	bool horizontal = rh.tela == TELA_INICIAL || rh.tela == TELA_PERGUNTA;
	u32 acao = 0;
	if ((atual & (BTN_VOL_UP | BTN_VOL_DOWN)) == (BTN_VOL_UP | BTN_VOL_DOWN))
		acao = rh.tela == TELA_INICIAL ? BTN_MAIS : BTN_B; // na tela inicial: Avançado
	else if (novos & BTN_POWER)
		acao = BTN_A;
	else if (novos & BTN_VOL_DOWN)
		acao = horizontal ? DIR_DIR : DIR_BAIXO;
	else if (novos & BTN_VOL_UP)
		acao = horizontal ? DIR_ESQ : DIR_CIMA;

	if (acao)
		_acao(acao);
}
