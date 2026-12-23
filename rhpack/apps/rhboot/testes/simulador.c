/*
 * Simulador do menu do RH Boot no PC (Linux), sem o console. Compilado pelo menu-pc.sh.
 *
 * É de verdade: gui_rhboot.c, rhboot_uv.c, config.c, ini.c, a leitura e a gravação do emummc.ini, a leitura do
 * pedido de firmware e o LVGL do hekate. É de mentira: a eMMC, a cópia da NAND, a cópia do firmware, a bateria, o
 * relógio e os botões. O microSD é uma pasta. nyx_launch_entry() só anota a entrada que seria iniciada e
 * power_set_state() (o "Desligar") só anota o pedido.
 *
 *   simulador <caso> <pasta do microSD> [pasta das imagens]
 *
 * Cada caso é um "boot": lê o microSD como o console faria. Em toda tela confere se nenhum texto sai da janela dele.
 *
 * Licença: GPLv2, como o hekate.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/stat.h>
#define usleep usleep_da_libc
#include <unistd.h>
#undef usleep

#include "../nyx/nyx_gui/frontend/gui_rhboot.c"

/* ------------------------------------------------------------- hardware falso */

hekate_config h_cfg;
nyx_config n_cfg;
lv_style_t mbox_darken;
sdmmc_storage_t emmc_storage;
FATFS sd_fs;

static const char *g_sd, *g_img, *g_caso;
static u32 g_ms, g_livre_mib = 64 * 1024, g_lancou;
static int g_desligou = -1;   // power_state_t pedido ao power_set_state(), -1 = nenhum
static int g_bateria = 80, g_carregando, g_falhas, g_n_img;
static u8 g_botoes;
static bool g_sem_sd, g_cancelar, g_fw_falha, g_gravacao_falha;
static u32 g_quadro[1280 * 720];

#define EMU_MIB 29820   // GPP do Switch Lite (32 GB), sem os 8 MiB de BOOT0/BOOT1

void *zalloc(size_t n) { return calloc(1, n); }
u32 get_tmr_ms() { return g_ms; }
int sd_mount() { return g_sem_sd; }
void sd_unmount() {}
bool sd_get_card_mounted() { return !g_sem_sd; }
void manual_system_maintenance(bool r) { lv_refr_now(); }
u8 btn_read() { return g_botoes; }
u8 btn_read_vol() { return g_botoes & (BTN_VOL_UP | BTN_VOL_DOWN); }
dirlist_t *dirlist(const char *d, const char *p, u32 f) { return NULL; }
void nyx_launch_entry(u8 idx) { g_lancou = idx; }
void power_set_state(power_state_t s) { if (g_desligou < 0) g_desligou = s; }

int max17050_get_property(enum MAX17050_reg r, int *v) { *v = g_bateria << 8; return 0; }
int bq24193_get_property(enum BQ24193_reg_prop r, int *v) { *v = g_carregando; return 0; }
void max77620_rtc_get_time_adjusted(rtc_time_t *t) { memset(t, 0, sizeof(*t)); t->hour = 12; t->min = 34; }

// O config.c do hekate compara nome NULL (linha em branco do ini); no console ler o endereço 0 não trava.
int strcmp_nulo(const char *a, const char *b) { return a && b ? strcmp(a, b) : 1; }

char *itoa(int v, char *s, int base)
{
	sprintf(s, base == 16 ? "%x" : "%d", v);
	return s;
}

// eMMC: só os tamanhos; ninguém lê o conteúdo.
int emmc_initialize(bool p)
{
	emmc_storage.sec_cnt = (u32)EMU_MIB << 11;
	emmc_storage.ext_csd.boot_mult = 32;   // 4 MiB
	return 0;
}
int emmc_set_partition(u32 p) { return 0; }
void emmc_end() {}
void emmc_gpt_parse(link_t *gpt)
{
	emmc_part_t *p = calloc(1, sizeof(*p));
	p->lba_start = 34;
	p->lba_end = 34 + 8159;
	strcpy(p->name, "PRODINFO");
	list_append(gpt, &p->link);
}
emmc_part_t *emmc_part_find(link_t *gpt, const char *nome)
{
	LIST_FOREACH_ENTRY(emmc_part_t, p, gpt, link)
		if (!strcmp(p->name, nome))
			return p;
	return NULL;
}
void emmc_gpt_free(link_t *gpt) {}

/* ------------------------------------------------------------- FatFs numa pasta */

static char *cam(const char *c)
{
	static char b[4][512];
	static int v;
	char *o = b[v++ & 3];
	snprintf(o, 512, "%s/%s", g_sd, c);
	return o;
}
FRESULT f_open(FIL *f, const char *c, BYTE modo)
{
	memset(f, 0, sizeof(*f));
	if ((modo & FA_WRITE) && g_gravacao_falha)
		return FR_DENIED;
	FILE *a = fopen(cam(c), modo & FA_CREATE_ALWAYS ? "w+b" : modo & FA_WRITE ? "r+b" : "rb");
	if (!a)
		return FR_NO_FILE;
	struct stat s;
	if (fstat(fileno(a), &s) || S_ISDIR(s.st_mode)) { fclose(a); return FR_NO_FILE; }
	f->obj.fs = (void *)a;
	f->obj.objsize = s.st_size;
	return FR_OK;
}
#define ARQ(f) ((FILE *)(f)->obj.fs)
FRESULT f_close(FIL *f) { return fclose(ARQ(f)) ? FR_DISK_ERR : FR_OK; }
FRESULT f_read(FIL *f, void *b, UINT n, UINT *l)
{
	UINT r = fread(b, 1, n, ARQ(f));
	f->fptr += r;
	if (l) *l = r;
	return FR_OK;
}
FRESULT f_write(FIL *f, const void *b, UINT n, UINT *e)
{
	UINT r = fwrite(b, 1, n, ARQ(f));
	f->fptr += r;
	if (f->fptr > f->obj.objsize) f->obj.objsize = f->fptr;
	if (e) *e = r;
	return FR_OK;
}
FRESULT f_lseek(FIL *f, FSIZE_t p) { f->fptr = p; return fseek(ARQ(f), p, SEEK_SET) ? FR_DISK_ERR : FR_OK; }
int f_puts(const char *s, FIL *f) { UINT e; f_write(f, s, strlen(s), &e); return e; }
char *f_gets(char *b, int n, FIL *f) { char *r = fgets(b, n, ARQ(f)); f->fptr = ftell(ARQ(f)); return r; }
FRESULT f_stat(const char *c, FILINFO *fi)
{
	struct stat s;
	if (stat(cam(c), &s)) return FR_NO_FILE;
	if (fi) { memset(fi, 0, sizeof(*fi)); fi->fsize = S_ISDIR(s.st_mode) ? 0 : s.st_size; }
	return FR_OK;
}
FRESULT f_unlink(const char *c) { return remove(cam(c)) ? FR_NO_FILE : FR_OK; }
FRESULT f_mkdir(const char *c) { return mkdir(cam(c), 0755) ? FR_EXIST : FR_OK; }
FRESULT f_rename(const char *a, const char *b)
{
	struct stat s;
	if (!stat(cam(b), &s)) return FR_EXIST;   // o FatFs não substitui
	return rename(cam(a), cam(b)) ? FR_NO_FILE : FR_OK;
}
FRESULT f_getfree(const char *c, DWORD *n, FATFS **fs) { sd_fs.csize = 64; *n = g_livre_mib * 32; return FR_OK; }

static void criar_arq(const char *c, u64 tam)
{
	int d = open(cam(c), O_CREAT | O_WRONLY | O_TRUNC, 0644);
	if (d < 0 || ftruncate(d, tam)) { printf("não criei %s\n", c); exit(2); }
	close(d);
}
static void criar_pastas(const char *c)
{
	char t[256];
	strcpy(t, c);
	for (char *p = t; (p = strchr(p, '/')); p++) { *p = 0; f_mkdir(t); *p = '/'; }
	f_mkdir(t);
}

/* ------------------------------------------------------- o que copia a NAND */

char *emmcsn_path_impl(char *out, char *sub, char *nome, sdmmc_storage_t *s)
{
	static char sn[] = "0a1b2c3d";
	if (!out) return sn;
	sprintf(out, "backup/%s%s", sn, sub);
	criar_pastas(out);
	sprintf(out + strlen(out), "/%s", nome);
	return out;
}
int rhboot_dump_emmc_part(emmc_tool_gui_t *g, char *c, sdmmc_storage_t *s, emmc_part_t *p)
{
	criar_arq(c, (u64)(p->lba_end - p->lba_start + 1) * 512);
	return 0;
}
void save_emummc_cfg(u32 part, u32 setor, const char *path);
void dump_emummc_file(emmc_tool_gui_t *g)
{
	char p[64], q[96];
	strcpy(p, "emuMMC/SD");
	for (int j = 0; j < 100; j++) { update_emummc_base_folder(p, 9, j); if (f_stat(p, NULL)) break; }
	sprintf(q, "%s/eMMC", p); criar_pastas(q);
	sprintf(q, "%s/eMMC/BOOT0", p); criar_arq(q, 4 << 20);
	lv_bar_set_value(g->bar, 45);
	if (g_cancelar) { lv_label_set_text(g->label_log, "#FFDD00 The emuMMC was cancelled!#"); return; }
	sprintf(q, "%s/eMMC/BOOT1", p); criar_arq(q, 4 << 20);
	sprintf(q, "%s/eMMC/00", p); criar_arq(q, (u64)emmc_storage.sec_cnt << 9);
	sprintf(q, "%s/file_based", p); criar_arq(q, 0);
	lv_label_set_text(g->label_finish, "Time taken: 0m 0s.\nFinished!");
	save_emummc_cfg(0, 0, p);
}
int rh_fw_copiar(rh_fw_info_t *i, rh_fw_progresso_t prog, char *erro)
{
	if (g_fw_falha) { strcpy(erro, "A emuNAND (22.1.0) já é mais nova que a NAND original (22.0.0).\nNada foi copiado."); return 1; }
	prog(0, 1 << 20, 4 << 20);
	prog(1, 4 << 20, 4 << 20);
	i->versao_nand = 22u << 26 | 1 << 20; i->versao_emu = 21u << 26; i->arquivos = 246;
	return 0;
}
int rh_fw_ler_nand(rh_fw_info_t *i, char *erro)
{
	criar_pastas("switch/rh-launcher");
	criar_arq(RH_FW_SYSNAND, 8);
	f_unlink(RH_FW_SINAL);
	return 0;
}

/* ------------------------------------------------------------- conferências */

static void falhou(const char *m, const char *x)
{
	printf("FALHA %s: %s %s\n", g_caso, m, x ? x : "");
	g_falhas++;
}
#define EXIGIR(c) do { if (!(c)) falhou(#c, NULL); } while (0)

static bool e_tipo(lv_obj_t *o, const char *t) { lv_obj_type_t x; lv_obj_get_type(o, &x); return !strcmp(x.type[0], t); }

// Procura um texto (em UTF-8, como no código) nas etiquetas visíveis.
static bool na_tela_em(lv_obj_t *o, const char *txt)
{
	if (lv_obj_get_hidden(o)) return false;
	if (e_tipo(o, "lv_label") && strstr(lv_label_get_text(o), rh_pt(txt))) return true;
	for (lv_obj_t *f = NULL; (f = lv_obj_get_child(o, f));)
		if (na_tela_em(f, txt)) return true;
	return false;
}
static bool tem(const char *txt) { return na_tela_em(rh.popup ? rh.popup : lv_scr_act(), txt); }
#define TEM(t) do { if (!tem(t)) falhou("não está na tela:", t); } while (0)

// Nenhum texto visível pode sair da janela/botão dele, nem da tela, nem usar letra que a fonte não tem.
static void conferir_textos(lv_obj_t *o)
{
	if (lv_obj_get_hidden(o)) return;
	if (e_tipo(o, "lv_label"))
	{
		lv_area_t a, p;
		lv_obj_get_coords(o, &a);
		lv_obj_get_coords(lv_obj_get_parent(o), &p);
		const char *t = lv_label_get_text(o);
		if (*t && (a.x1 < p.x1 || a.x2 > p.x2 || a.y1 < p.y1 || a.y2 > p.y2 || a.x1 < 0 || a.x2 >= 1280 || a.y1 < 0 || a.y2 >= 720))
			falhou("texto fora da janela:", t);
		if (strstr(t, "??")) falhou("letra sem desenho:", t);
	}
	for (lv_obj_t *f = NULL; (f = lv_obj_get_child(o, f));)
		conferir_textos(f);
}

static void ao_quadro(s32 x1, s32 y1, s32 x2, s32 y2, const lv_color_t *c)
{
	for (s32 y = y1; y <= y2; y++)
		for (s32 x = x1; x <= x2; x++, c++)
			g_quadro[y * 1280 + x] = c->full;
	lv_flush_ready();
}

static void foto(const char *nome)
{
	lv_refr_now();
	conferir_textos(lv_scr_act());
	g_n_img++;
	if (!g_img) return;
	char c[512];
	snprintf(c, sizeof c, "%s/%s-%s.bmp", g_img, g_caso, nome);
	FILE *f = fopen(c, "wb");
	u8 h[54] = { 'B', 'M' };
	*(u32 *)(h + 2) = 54 + sizeof g_quadro; *(u32 *)(h + 10) = 54; *(u32 *)(h + 14) = 40;
	*(s32 *)(h + 18) = 1280; *(s32 *)(h + 22) = -720; *(u16 *)(h + 26) = 1; *(u16 *)(h + 28) = 32;
	fwrite(h, 1, 54, f);
	fwrite(g_quadro, 1, sizeof g_quadro, f);
	fclose(f);
}

static void passar(u32 ms) { for (u32 t = 0; t < ms; t += 10) { g_ms += 10; lv_task_handler(); } }

static void joy(u32 b)
{
	jc_gamepad_rpt_t j;
	memset(&j, 0, sizeof j);
	rhboot_jc_input(&j, NULL);   // solto
	j.buttons = b & 0xFFFFFF;
	j.left = !!(b & DIR_ESQ); j.right = !!(b & DIR_DIR); j.up = !!(b & DIR_CIMA); j.down = !!(b & DIR_BAIXO);
	rhboot_jc_input(&j, NULL);
	passar(100);
}
static void fisico(u8 b) { g_botoes = 0; passar(120); g_botoes = b; passar(120); g_botoes = 0; passar(120); }
static void toque(lv_obj_t *b) { lv_btn_get_action(b, LV_BTN_ACTION_CLICK)(b); passar(100); }

static void ligar()
{
	// O [config] do hekate_ipl.ini, como o _load_saved_configuration() do nyx.c.
	h_cfg.bootwait = 3; h_cfg.backlight = 100; h_cfg.t210b01 = true;
	LIST_INIT(s);
	if (!ini_parse(&s, "bootloader/hekate_ipl.ini", false))
		LIST_FOREACH_ENTRY(ini_sec_t, sec, &s, link)
			if (sec->type == INI_CHOICE && !strcmp(sec->name, "config"))
				LIST_FOREACH_ENTRY(ini_kv_t, kv, &sec->kvs, link)
				{
					u32 v = atoi(kv->val);
					if (!strcmp(kv->key, "autoboot")) h_cfg.autoboot = v;
					else if (!strcmp(kv->key, "autoboot_list")) h_cfg.autoboot_list = v;
					else if (!strcmp(kv->key, "bootwait")) h_cfg.bootwait = v;
					else if (!strcmp(kv->key, "backlight")) h_cfg.backlight = v;
					else if (!strcmp(kv->key, "autohosoff")) h_cfg.autohosoff = v;
					else if (!strcmp(kv->key, "autonogc")) h_cfg.autonogc = v;
					else if (!strcmp(kv->key, "updater2p")) h_cfg.updater2p = v;
				}
	rhboot_create_screen(lv_theme_get_current());
	passar(100);
}

static u8 uv_no_kip()
{
	FILE *f = fopen(cam(ARQ_HOC_KIP), "rb");
	fseek(f, 64 + 160, SEEK_SET);   // o menu-pc.sh põe o CUST em 64
	int v = fgetc(f);
	fclose(f);
	return v;
}
static bool existe(const char *c) { return !f_stat(c, NULL); }

/* --------------------------------------------------------------------- casos */

static void caso_primeira()   // cartão novo, sem emuNAND
{
	ligar();
	TEM("NAND original"); TEM("Criar emuNAND"); TEM("Usar padrão"); TEM("Avançado"); TEM("Desligar"); TEM("RH Pack v0.2"); TEM("12:34");
	EXIGIR(!tem("Entrar na emuNAND") && existe(RH_FW_SYSNAND));
	foto("inicial");
	joy(BTN_A);
	EXIGIR(rh.tela == TELA_CRIAR && rh.backup);
	TEM("29,1 GB"); TEM("BOOT0, BOOT1 e PRODINFO");
	foto("criar");
	joy(BTN_B);
	joy(DIR_ESQ);
	joy(BTN_A);
	EXIGIR(g_lancou == 1);   // [NAND original]
}
static void caso_criar()
{
	ligar();
	g_bateria = 10;
	joy(BTN_A); joy(BTN_A);
	TEM("A bateria está em 10%");
	foto("bateria");
	joy(BTN_A);
	g_bateria = 80;
	joy(BTN_A); joy(BTN_A); passar(500);
	TEM("emuNAND criada"); TEM("emuMMC/SD00");
	foto("criada");
	EXIGIR(existe("backup/0a1b2c3d/BOOT0") && existe("backup/0a1b2c3d/BOOT1") && existe("backup/0a1b2c3d/partitions/PRODINFO"));
	joy(BTN_A);
	TEM("Entrar na emuNAND");
	foto("depois");
	joy(BTN_A);
	EXIGIR(g_lancou == 2);
}
static void caso_sem_espaco()
{
	g_livre_mib = 20000;
	ligar();
	joy(BTN_A);
	TEM("Faltam ");
	foto("aviso");
	joy(BTN_A); passar(500);
	TEM("Falta espaço"); TEM("A emuNAND não foi criada");
	foto("falta");
	EXIGIR(!existe("emuMMC/SD00") && !existe("emuMMC/emummc.ini") && !g_lancou);
}
static void caso_cancelar()
{
	g_cancelar = true;
	ligar();
	joy(BTN_A); joy(BTN_X);
	EXIGIR(!rh.backup);
	joy(BTN_A); passar(500);
	TEM("Cópia cancelada"); TEM("A pasta incompleta emuMMC/SD00 foi apagada");
	foto("cancelada");
	EXIGIR(!existe("emuMMC/SD00") && !existe("backup/0a1b2c3d/BOOT0") && !rh.tem_emummc);
}
static void caso_padrao()   // com emuNAND: marca "Usar padrão" e entra
{
	ligar();
	TEM("Entrar na emuNAND");
	EXIGIR(!rh.padrao && !tem("Liga sozinho em 3 s"));
	joy(BTN_X);
	TEM("Liga sozinho em 3 s. Segure VOL- para voltar aqui.");
	foto("marcado");
	joy(BTN_A);
	EXIGIR(g_lancou == 2);
}
static void caso_padrao_volta()   // boot seguinte: caixa marcada; desmarca e inicia a NAND
{
	EXIGIR(!f_unlink(RH_FW_SYSNAND) || true);
	criar_arq(RH_FW_SYSNAND, 8);
	ligar();
	EXIGIR(h_cfg.autoboot == 2 && h_cfg.bootwait == 3 && rh.padrao && rh.sel == CARTAO_EMU);
	joy(BTN_X); joy(DIR_ESQ); joy(BTN_A);
	EXIGIR(g_lancou == 1 && h_cfg.autoboot == 0);
}
static void caso_sem_kip()
{
	ligar();
	joy(BTN_A);
	TEM("Falta o atmosphere/kips/hoc.kip");
	foto("aviso");
	EXIGIR(!g_lancou);
}
static void caso_sem_ini()
{
	ligar();
	joy(BTN_A);
	TEM("Não achei o bootloader/hekate_ipl.ini");
	foto("aviso");
	EXIGIR(!g_lancou);
}
static void caso_gravacao()   // microSD que não grava: não inicia com o padrão errado
{
	ligar();
	joy(BTN_X);
	g_gravacao_falha = true;
	joy(BTN_A);
	TEM("Não consegui gravar o padrão");
	EXIGIR(!g_lancou && h_cfg.autoboot == 0);
}
static void caso_botoes()   // só VOL+, VOL- e POWER; e o toque
{
	ligar();
	fisico(BTN_VOL_UP);
	EXIGIR(rh.sel == CARTAO_NAND);
	fisico(BTN_VOL_DOWN);
	EXIGIR(rh.sel == CARTAO_EMU);
	fisico(BTN_VOL_UP | BTN_VOL_DOWN);
	EXIGIR(rh.tela == TELA_AVANCADO);
	TEM("Nyx original"); TEM("Undervolt"); TEM("Atualizar firmware da emuNAND");
	foto("avancado");
	fisico(BTN_VOL_DOWN); fisico(BTN_VOL_DOWN); fisico(BTN_POWER);
	EXIGIR(rh.tela == TELA_FW);
	foto("firmware");
	fisico(BTN_VOL_UP | BTN_VOL_DOWN); fisico(BTN_VOL_UP | BTN_VOL_DOWN);
	EXIGIR(rh.tela == TELA_INICIAL);
	toque(rh.cb_padrao);
	EXIGIR(rh.padrao);
	toque(rh.cb_padrao);
	fisico(BTN_POWER);
	EXIGIR(g_lancou == 2);
	joy(BTN_MAIS); joy(DIR_CIMA); joy(DIR_CIMA); joy(BTN_A);   // o Avançado lembra a última opção; Nyx original
	EXIGIR(!rh.ativo && !rh.raiz);
}
static void caso_desligar()   // Joy-Con: direita até o Desligar (a última opção) e A; desliga e não grava nada
{
	ligar();
	EXIGIR(rh.sel == CARTAO_EMU);
	joy(DIR_ESQ); joy(DIR_DIR); EXIGIR(rh.sel == CARTAO_EMU);
	joy(DIR_DIR); EXIGIR(rh.sel == SEL_DESLIGAR);
	joy(DIR_DIR); EXIGIR(rh.sel == SEL_DESLIGAR);   // não passa da última
	joy(DIR_ESQ); EXIGIR(rh.sel == CARTAO_EMU);
	joy(DIR_BAIXO); EXIGIR(rh.sel == SEL_DESLIGAR);
	joy(DIR_CIMA); EXIGIR(rh.sel == CARTAO_EMU);
	joy(DIR_BAIXO);
	joy(BTN_X); joy(BTN_X);   // mexer na caixa e desmarcar: o ini só é gravado ao iniciar uma opção
	TEM("Desligar");
	foto("selecionado");
	EXIGIR(g_desligou < 0);
	joy(BTN_A);
	EXIGIR(g_desligou == POWER_OFF_RESET && !g_lancou && rh.tela == TELA_INICIAL);
}
static void caso_desligar_botoes()   // sem Joy-Con: VOL- duas vezes e POWER; e o toque
{
	ligar();
	fisico(BTN_VOL_DOWN); EXIGIR(rh.sel == SEL_DESLIGAR);
	fisico(BTN_VOL_UP); EXIGIR(rh.sel == CARTAO_EMU);
	fisico(BTN_VOL_DOWN); fisico(BTN_POWER);
	EXIGIR(g_desligou == POWER_OFF_RESET && !g_lancou);
	g_desligou = -1;
	joy(DIR_ESQ); joy(DIR_ESQ); EXIGIR(rh.sel == CARTAO_NAND);
	toque(rh.btn_desligar);
	EXIGIR(g_desligou == POWER_OFF_RESET && !g_lancou && rh.sel == SEL_DESLIGAR);
}
static void caso_uv_testar()   // autoboot ligado antes; testa o nível 1
{
	ligar();
	joy(BTN_MAIS); joy(DIR_BAIXO); joy(BTN_A);
	EXIGIR(rh.tela == TELA_UV && rh.uv_atual == 0);
	TEM("Bloqueado"); TEM("Testar"); TEM("Em uso");
	foto("lista");
	joy(DIR_BAIXO); joy(DIR_BAIXO); joy(BTN_A);
	TEM("Bloqueado: confirme antes o nível 1 como estável.");
	EXIGIR(uv_no_kip() == 0 && !g_lancou);
	joy(DIR_CIMA); joy(BTN_A);
	EXIGIR(rh.tela == TELA_UV_TESTE);
	foto("testar");
	joy(BTN_A);
	EXIGIR(g_lancou == 2 && uv_no_kip() == 1 && existe("rhpack/undervolt/hoc.kip.bak") && h_cfg.autoboot == 0);
}
static void caso_uv_nao()
{
	ligar();
	EXIGIR(rh.tela == TELA_PERGUNTA && rh.perg_sel == 1);
	TEM("O nível 1 ficou estável?"); TEM("Não, travou");
	foto("pergunta");
	joy(BTN_B);
	EXIGIR(rh.tela == TELA_PERGUNTA);   // precisa responder
	joy(BTN_A);
	TEM("A emuNAND voltou para o Padrão"); TEM("O autoboot foi religado");
	EXIGIR(uv_no_kip() == 0 && h_cfg.autoboot == 2 && rh.uv.travou == 1 && !rh.uv.teste);
}
static void caso_uv_sim()
{
	ligar();
	joy(DIR_ESQ); joy(BTN_A);
	TEM("Nível estável"); TEM("O nível 2 foi liberado");
	foto("sim");
	EXIGIR(uv_no_kip() == 1 && rh.uv.estavel == 1 && h_cfg.autoboot == 2);
}
static void caso_uv_erista()
{
	ligar();
	h_cfg.t210b01 = false;
	joy(BTN_MAIS); joy(DIR_BAIXO); joy(BTN_A);
	TEM("só para o Switch OLED e o Switch Lite");
	foto("aviso");
}
static void caso_fw_pedido()   // pedido do RH Updater: copia sem menu e liga a emuNAND
{
	ligar(); passar(300);
	EXIGIR(!existe(RH_FW_PEDIDO));
	TEM("Firmware copiado"); TEM("Iniciando a emuNAND em ");
	foto("copiado");
	EXIGIR(!g_lancou);
	passar(3500);
	EXIGIR(g_lancou == 2);
}
static void caso_fw_recusado()
{
	g_fw_falha = true;
	ligar(); passar(300);
	TEM("Firmware não copiado"); TEM("O pedido do RH Updater foi apagado");
	foto("erro");
	passar(5000);
	EXIGIR(!g_lancou && !existe(RH_FW_PEDIDO));
}
static void caso_nand_lida()   // sinal do bootloader + padrão: lê a versão e segue; com VOL- fica no menu
{
	ligar(); passar(300);
	EXIGIR(g_lancou == 2 && !existe(RH_FW_SINAL));
}
static void caso_nand_lida_vol()
{
	g_botoes = BTN_VOL_DOWN;
	ligar(); passar(300);
	EXIGIR(!g_lancou && rh.tela == TELA_INICIAL && rh.sel == CARTAO_EMU);
}

int main(int n, char **a)
{
	if (n < 3) { fprintf(stderr, "uso: simulador <caso> <microSD> [imagens]\n"); return 2; }
	g_caso = a[1]; g_sd = a[2]; g_img = n > 3 ? a[3] : NULL;
	// Endereços fixos da RAM do console: a tela e a memória do LVGL, e o res.pak (desenho das letras). Sem o res.pak
	// (RHBOOT_RES), as letras saem em branco nas imagens; as medidas estão no código e as conferências valem igual.
	static const struct { size_t onde, tam; } ram[] = {
		{ NYX_LV_VDB_ADR, 0x400000 }, { NYX_LV_MEM_ADR, NYX_LV_MEM_SZ }, { NYX_RES_ADDR, 0x100000 } };
	for (u32 i = 0; i < ARRAY_SIZE(ram); i++)
		if (mmap((void *)ram[i].onde, ram[i].tam, PROT_READ | PROT_WRITE,
			MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == MAP_FAILED)
		{ perror("mmap"); return 2; }
	FILE *res = getenv("RHBOOT_RES") ? fopen(getenv("RHBOOT_RES"), "rb") : NULL;
	if (res) { fread((void *)NYX_RES_ADDR, 1, 0x100000, res); fclose(res); }
	lv_init();
	lv_disp_drv_t d;
	lv_disp_drv_init(&d);
	d.disp_flush = ao_quadro;
	lv_disp_drv_register(&d);
	lv_theme_set_current(lv_theme_hekate_init(0x2D2D2D, 167, NULL));
	lv_style_copy(&mbox_darken, &lv_style_plain);
	mbox_darken.body.main_color = mbox_darken.body.grad_color = LV_COLOR_BLACK;
	mbox_darken.body.opa = LV_OPA_30;

	static const struct { const char *nome; void (*f)(); } casos[] = {
#define C(x) { #x, caso_##x }
		C(primeira), C(desligar), C(desligar_botoes), C(criar), C(sem_espaco), C(cancelar), C(padrao), C(padrao_volta), C(sem_kip), C(sem_ini), C(gravacao), C(botoes),
		C(uv_testar), C(uv_nao), C(uv_sim), C(uv_erista), C(fw_pedido), C(fw_recusado), C(nand_lida), C(nand_lida_vol),
	};
	for (u32 i = 0; i < ARRAY_SIZE(casos); i++)
		if (!strcmp(casos[i].nome, g_caso))
		{
			casos[i].f();
			if (!g_falhas) printf("ok    %s (%d telas)\n", g_caso, g_n_img);
			return g_falhas ? 1 : 0;
		}
	fprintf(stderr, "caso desconhecido: %s\n", g_caso);
	return 2;
}
