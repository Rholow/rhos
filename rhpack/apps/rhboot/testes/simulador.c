/*
 * Simulador do menu do RH Boot no PC (Linux), sem o console. Compilado pelo menu-pc.sh.
 *
 * É de verdade: gui_rhboot.c, rhboot_uv.c, config.c, ini.c, o fe_emummc_tools.c inteiro do hekate (a cópia da NAND
 * com o dump_emummc_file(), a leitura e a gravação do emummc.ini), a leitura do pedido de firmware e o LVGL do hekate.
 * Também são de verdade o bdk/storage/sdmmc.c e o emmc.c (com a trava de escrita na NAND original, D3-37): a eMMC falsa
 * reprova o caso em qualquer escrita que chegue ao sdmmc_execute_cmd(), e o menu-pc.sh confere que, sem a trava, o caso
 * "trava" falha. A pasta Nintendo/ da raiz do microSD falso só pode ser lida (o menu-pc.sh compara o hash dela).
 * É de mentira: a eMMC (BOOT0/BOOT1 de 4 MiB e GPP de 4160 MiB, que lê só zeros), o backup, a cópia do firmware, a
 * bateria, o relógio e os botões. O microSD é uma pasta, com os códigos de erro do FatFs (FR_NO_PATH quando falta
 * uma pasta do caminho, FR_NO_FILE quando só falta o último nome). O f_write_fast() pula os blocos zerados com um
 * lseek, então as partes 00 e 01 da emuNAND ficam esparsas e a cópia leva segundos. nyx_launch_entry() só anota a
 * entrada que seria iniciada e power_set_state() (o "Desligar") só anota o pedido.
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
FATFS sd_fs;   // emmc_storage e emmc_sdmmc: os do bdk/storage/emmc.c de verdade

static const char *g_sd, *g_img, *g_caso;
static u32 g_ms, g_livre_mib = 64 * 1024, g_lancou;
static int g_desligou = -1;   // power_state_t pedido ao power_set_state(), -1 = nenhum
static int g_bateria = 80, g_carregando, g_falhas, g_n_img;
static u8 g_botoes;
static bool g_sem_sd, g_cancelar, g_fw_falha, g_gravacao_falha;
static u32 g_lidos_mib, g_escritos_mib, g_falha_escrita_mib, g_falha_leitura_mib;   // eMMC lida e microSD escrito pela cópia da NAND
static u32 g_emmc_escritas;          // escritas que chegaram à eMMC falsa (tem de ser 0 sempre)
static u64 g_jogos_escritos;         // bytes gravados em arquivos .rhcopia (cópia dos jogos)
static bool g_cancelar_jogos;        // VOL+ e VOL- depois do primeiro pedaço da cópia dos jogos
static u32 g_quadro[1280 * 720];

#define EMU_MIB 4160    // GPP da eMMC falsa: pouco mais de 4 GiB, para o Nyx gravar as partes 00 e 01

void *zalloc(size_t n) { return calloc(1, n); }
u32 get_tmr_ms() { return g_ms; }
int sd_mount() { return g_sem_sd; }
void sd_unmount() {}
bool sd_get_card_mounted() { return !g_sem_sd; }
void manual_system_maintenance(bool r) { lv_refr_now(); }
u8 btn_read() { return g_botoes; }
// Cancelar: VOL+ e VOL- juntos depois da BOOT0 e da BOOT1 (o Nyx confere antes de cada pedaço de 4 MiB).
u8 btn_read_vol()
{
	if ((g_cancelar && g_lidos_mib >= 6) || (g_cancelar_jogos && g_jogos_escritos))
		return BTN_VOL_UP | BTN_VOL_DOWN;
	return g_botoes & (BTN_VOL_UP | BTN_VOL_DOWN);
}
u32 get_tmr_s() { return g_ms / 1000; }
void msleep(u32 ms) {}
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

static void falhou(const char *m, const char *x);

// eMMC: só os tamanhos; ninguém lê o conteúdo. É a SDMMC4, como no console (a trava confere as duas coisas).
int emmc_initialize(bool p)
{
	emmc_storage.sec_cnt = (u32)EMU_MIB << 11;
	emmc_storage.ext_csd.boot_mult = 32;   // 4 MiB
	emmc_storage.sdmmc = &emmc_sdmmc;
	emmc_storage.initialized = 1;
	emmc_storage.has_sector_access = 1;
	emmc_sdmmc.id = SDMMC_4;
	return 0;
}
int emmc_init_retry(bool p) { return emmc_initialize(p); }
// O sdmmc.c de verdade chega aqui para gravar: na eMMC isso nunca pode acontecer (a NAND original não muda).
void sdmmc_init_cmd(sdmmc_cmd_t *c, u16 cmd, u32 arg, u32 rsp, u32 busy) { memset(c, 0, sizeof(*c)); c->cmd = cmd; c->arg = arg; }
int sdmmc_execute_cmd(sdmmc_t *s, sdmmc_cmd_t *c, sdmmc_req_t *r, u32 *blkcnt)
{
	if (r && r->is_write)
	{
		g_emmc_escritas++;
		if (s && s->id == SDMMC_4)
			falhou("escrita chegou à eMMC falsa (NAND original)", NULL);
	}
	if (blkcnt && r) *blkcnt = r->num_sectors;
	return 0;
}
int sdmmc_get_cached_rsp(sdmmc_t *s, u32 *rsp, u32 tipo) { if (rsp) *rsp = 0x900; return 0; }
int sdmmc_stop_transmission(sdmmc_t *s, u32 *rsp) { return 0; }
void sdmmc_end(sdmmc_t *s) {}
bool mc_client_has_access(void *a) { return true; }
void sd_error_count_increment(u8 t) {}
int sd_initialize(bool p) { return 0; }
int sd_init_retry(bool p) { return 0; }
int emmc_set_partition(u32 p) { return 0; }
// Leitura da eMMC: só zeros (o buffer do Nyx, MIXD_BUF_ALIGNED, é zerado aqui). ~80 ms a cada 4 MiB no relógio falso.
int sdmmc_storage_read(sdmmc_storage_t *st, u32 setor, u32 n, void *buf)
{
	if (g_falha_leitura_mib && g_lidos_mib >= g_falha_leitura_mib)
		return 1;   // o Nyx tenta 3 vezes e desiste
	memset(buf, 0, (size_t)n * 512);
	g_lidos_mib += n >> 11;
	g_ms += 80;
	return 0;
}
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
// Como o FatFs: FR_NO_PATH quando falta uma pasta no meio do caminho (ou ela é um arquivo), FR_NO_FILE quando só o
// último nome falta.
static FRESULT pai(const char *c)
{
	char t[512];
	strcpy(t, cam(c));
	*strrchr(t, '/') = 0;
	struct stat s;
	return !stat(t, &s) && S_ISDIR(s.st_mode) ? FR_OK : FR_NO_PATH;
}
static FRESULT falta(const char *c) { return pai(c) ? FR_NO_PATH : FR_NO_FILE; }
#define MARCA_RHCOPIA 0x5A   // f->err: arquivo .rhcopia (cópia dos jogos)
static bool da_raiz_nintendo(const char *c);
FRESULT f_open(FIL *f, const char *c, BYTE modo)
{
	memset(f, 0, sizeof(*f));
	struct stat s;
	bool tem = !stat(cam(c), &s);
	if (!tem && pai(c)) return FR_NO_PATH;
	if (tem && S_ISDIR(s.st_mode)) return FR_NO_FILE;
	if ((modo & (FA_WRITE | FA_CREATE_NEW | FA_CREATE_ALWAYS | FA_OPEN_ALWAYS)) && da_raiz_nintendo(c))
		falhou("gravação na pasta Nintendo da raiz:", c);
	if ((modo & (FA_WRITE | FA_CREATE_NEW | FA_CREATE_ALWAYS | FA_OPEN_ALWAYS)) && g_gravacao_falha)
		return FR_DENIED;
	if (tem && (modo & FA_CREATE_NEW)) return FR_EXIST;
	if (!tem && !(modo & (FA_CREATE_NEW | FA_CREATE_ALWAYS | FA_OPEN_ALWAYS))) return FR_NO_FILE;
	const char *m = (modo & FA_CREATE_ALWAYS) || !tem ? "w+b" : modo & FA_WRITE ? "r+b" : "rb";
	FILE *a = fopen(cam(c), m);
	if (!a) return FR_DENIED;
	fstat(fileno(a), &s);
	f->obj.fs = (void *)a;
	f->obj.objsize = s.st_size;
	f->flag = modo;
	if (strlen(c) > 8 && !strcmp(c + strlen(c) - 8, ".rhcopia")) f->err = MARCA_RHCOPIA;
	if ((modo & FA_OPEN_APPEND) == FA_OPEN_APPEND) { fseek(a, 0, SEEK_END); f->fptr = s.st_size; }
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
	if (f->err == MARCA_RHCOPIA) g_jogos_escritos += r;
	f->fptr += r;
	if (f->fptr > f->obj.objsize) f->obj.objsize = f->fptr;
	if (e) *e = r;
	return FR_OK;
}
FRESULT f_lseek(FIL *f, FSIZE_t p) { f->fptr = p; return fseek(ARQ(f), p, SEEK_SET) ? FR_DISK_ERR : FR_OK; }
FRESULT f_sync(FIL *f) { return fflush(ARQ(f)) ? FR_DISK_ERR : FR_OK; }
// Como o do FatFs: aumenta o arquivo até ofs (aqui com ftruncate, sem gravar nada) e devolve a tabela de clusters.
DWORD *f_expand_cltbl(FIL *f, UINT tam, FSIZE_t ofs)
{
	if ((f->flag & FA_WRITE) && ofs > f->obj.objsize)
	{
		fflush(ARQ(f));
		if (ftruncate(fileno(ARQ(f)), ofs)) return NULL;
		f->obj.objsize = ofs;
	}
	if (!f->cltbl) f->cltbl = calloc(1, tam);
	f_lseek(f, 0);
	return f->cltbl;
}
// Gravação rápida da cópia da NAND: os pedaços zerados viram um lseek (o arquivo fica esparso).
FRESULT f_write_fast(FIL *f, const void *b, UINT n)
{
	static const u8 zeros[65536];
	g_escritos_mib += n >> 20;
	if (g_falha_escrita_mib && g_escritos_mib >= g_falha_escrita_mib)
		return FR_DISK_ERR;
	bool zerado = true;
	for (UINT i = 0; i < n && zerado; i += sizeof(zeros))
		zerado = !memcmp((const u8 *)b + i, zeros, MIN(sizeof(zeros), n - i));
	if (zerado ? fseek(ARQ(f), n, SEEK_CUR) : fwrite(b, 1, n, ARQ(f)) != n)
		return FR_DISK_ERR;
	f->fptr += n;
	if (f->fptr > f->obj.objsize) f->obj.objsize = f->fptr;
	return FR_OK;
}
int f_puts(const char *s, FIL *f) { UINT e; f_write(f, s, strlen(s), &e); return e; }
char *f_gets(char *b, int n, FIL *f) { char *r = fgets(b, n, ARQ(f)); f->fptr = ftell(ARQ(f)); return r; }
// Atributo de arquivo (AM_ARC) das pastas: no FAT32 os NCAs grandes são pastas com ele. Na Nintendo/ da raiz falsa
// vem das pastas terminadas em .nca; nas outras, do f_chmod().
static char g_arc[64][256];
static u32 g_n_arc;
static bool tem_arc(const char *c)
{
	for (u32 i = 0; i < g_n_arc; i++)
		if (!strcmp(g_arc[i], c)) return true;
	size_t n = strlen(c);
	return !strncmp(c, "Nintendo/", 9) && n > 4 && !strcmp(c + n - 4, ".nca");
}
static BYTE atributos(const char *c, const struct stat *s)
{
	return S_ISDIR(s->st_mode) ? AM_DIR | (tem_arc(c) ? AM_ARC : 0) : AM_ARC;
}
FRESULT f_stat(const char *c, FILINFO *fi)
{
	struct stat s;
	if (stat(cam(c), &s)) return falta(c);
	if (fi) { memset(fi, 0, sizeof(*fi)); fi->fsize = S_ISDIR(s.st_mode) ? 0 : s.st_size; fi->fattrib = atributos(c, &s); }
	return FR_OK;
}
FRESULT f_chmod(const char *c, BYTE attr, BYTE mask)
{
	struct stat s;
	if (stat(cam(c), &s)) return falta(c);
	if (!strncmp(c, "Nintendo", 8) && (!c[8] || c[8] == '/'))
		falhou("f_chmod na pasta Nintendo da raiz:", c);
	if ((mask & AM_ARC) && (attr & AM_ARC) && !tem_arc(c) && g_n_arc < 64)
		strcpy(g_arc[g_n_arc++], c);
	return FR_OK;
}
// Pastas: f_opendir guarda o caminho e f_readdir pede o próximo item ao pasta.c (o <dirent.h> não cabe aqui).
int pasta_item(const char *pasta, unsigned i, char *nome, unsigned tam, int *eh_pasta, unsigned long long *bytes);
FRESULT f_opendir(DIR *d, const char *c)
{
	struct stat s;
	memset(d, 0, sizeof(*d));
	if (stat(cam(c), &s)) return falta(c);
	if (!S_ISDIR(s.st_mode)) return FR_NO_PATH;
	d->obj.fs = (void *)strdup(c);
	return FR_OK;
}
FRESULT f_readdir(DIR *d, FILINFO *fi)
{
	char *c = (char *)d->obj.fs, rel[600];
	int eh_pasta;
	unsigned long long bytes;
	memset(fi, 0, sizeof(*fi));
	if (pasta_item(cam(c), d->dptr, fi->fname, sizeof(fi->fname), &eh_pasta, &bytes))
	{
		fi->fname[0] = 0;
		return FR_OK;
	}
	d->dptr++;
	snprintf(rel, sizeof rel, "%s/%s", c, fi->fname);
	fi->fsize = bytes;
	fi->fattrib = eh_pasta ? AM_DIR | (tem_arc(rel) ? AM_ARC : 0) : AM_ARC;
	return FR_OK;
}
FRESULT f_closedir(DIR *d) { free(d->obj.fs); d->obj.fs = NULL; return FR_OK; }
static bool da_raiz_nintendo(const char *c) { return !strncasecmp(c, "Nintendo", 8) && (!c[8] || c[8] == '/'); }
FRESULT f_unlink(const char *c)
{
	struct stat s;
	if (da_raiz_nintendo(c)) falhou("f_unlink na pasta Nintendo da raiz:", c);
	if (stat(cam(c), &s)) return falta(c);
	return remove(cam(c)) ? FR_DENIED : FR_OK;   // pasta com arquivos: FR_DENIED, como o FatFs
}
FRESULT f_mkdir(const char *c)
{
	struct stat s;
	if (da_raiz_nintendo(c)) falhou("f_mkdir na pasta Nintendo da raiz:", c);
	if (!stat(cam(c), &s)) return FR_EXIST;
	if (pai(c)) return FR_NO_PATH;
	return mkdir(cam(c), 0755) ? FR_DENIED : FR_OK;
}
FRESULT f_rename(const char *a, const char *b)
{
	struct stat s;
	if (da_raiz_nintendo(a) || da_raiz_nintendo(b)) falhou("f_rename na pasta Nintendo da raiz:", a);
	if (stat(cam(a), &s)) return falta(a);
	if (!stat(cam(b), &s)) return FR_EXIST;   // o FatFs não substitui
	if (pai(b)) return FR_NO_PATH;
	return rename(cam(a), cam(b)) ? FR_DENIED : FR_OK;
}
FRESULT f_getfree(const char *c, DWORD *n, FATFS **fs) { sd_fs.csize = 64; sd_fs.fs_type = FS_EXFAT; *n = g_livre_mib * 32; return FR_OK; }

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
	if (!g_caso) return;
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
#define NAO_TEM(t) do { if (tem(t)) falhou("não devia estar na tela:", t); } while (0)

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
		// Nem por cima de um botão da mesma janela (ex.: os "Detalhes" de um aviso em cima do OK).
		for (lv_obj_t *b = NULL; *t && (b = lv_obj_get_child(lv_obj_get_parent(o), b));)
		{
			lv_area_t c;
			if (b == o || lv_obj_get_hidden(b) || !e_tipo(b, "lv_btn")) continue;
			lv_obj_get_coords(b, &c);
			if (a.x1 <= c.x2 && c.x1 <= a.x2 && a.y1 <= c.y2 && c.y1 <= a.y2)
				falhou("texto em cima de um botão:", t);
		}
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
static u64 tamanho(const char *c) { FILINFO fi; return f_stat(c, &fi) ? 0 : fi.fsize; }

// Pasta emuMMC/SDxx de uma tentativa antiga, esparsa. completa: as partes 00 e 01 do tamanho da GPP falsa.
static void pasta_emu(const char *p, bool file_based, bool completa)
{
	char c[96];
	sprintf(c, "%s/eMMC", p); criar_pastas(c);
	sprintf(c, "%s/eMMC/BOOT0", p); criar_arq(c, 4 << 20);
	sprintf(c, "%s/eMMC/BOOT1", p); criar_arq(c, 4 << 20);
	sprintf(c, "%s/eMMC/00", p); criar_arq(c, completa ? 0xFE000000ull : 1ull << 30);
	if (completa) { sprintf(c, "%s/eMMC/01", p); criar_arq(c, ((u64)EMU_MIB << 20) - 0xFE000000ull); }
	if (file_based) { sprintf(c, "%s/file_based", p); criar_arq(c, 0); }
}
// emummc.ini como o save_emummc_cfg() do Nyx grava.
static void ini_emu(const char *p, int ligado)
{
	FILE *f = fopen(cam("emuMMC/emummc.ini"), "w");
	fprintf(f, "[emummc]\nenabled=%d\nsector=0x0\npath=%s\nid=0x3030\nnintendo_path=%s/Nintendo\n", ligado, p, p);
	fclose(f);
}
static bool ini_aponta(const char *p)
{
	emummc_cfg_t e;
	load_emummc_cfg(&e);
	bool ok = e.enabled == 1 && !e.sector && e.path && !strcmp(e.path, p);
	free(e.path); free(e.nintendo_path);
	return ok;
}

/* --------------------------------------------------------------------- casos */

static void caso_primeira()   // cartão novo, sem emuNAND
{
	ligar();
	TEM("NAND original"); TEM("Criar emuNAND"); TEM("Usar padrão"); TEM("Avançado"); TEM("Desligar"); TEM("RH Pack v0.3"); TEM("12:34");
	EXIGIR(!tem("Entrar na emuNAND") && existe(RH_FW_SYSNAND));
	foto("inicial");
	joy(BTN_A);
	EXIGIR(rh.tela == TELA_CRIAR && rh.backup);
	TEM("4,1 GB"); TEM("BOOT0, BOOT1 e PRODINFO");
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
	g_livre_mib = 4500;   // a emuNAND precisa de 4168 MiB + 1 GB de folga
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
static void caso_sd_novo()   // microSD saído do sd-overlay, sem a pasta emuMMC (o caso do Rholow na v0.2)
{
	EXIGIR(!existe("emuMMC"));
	ligar();
	TEM("Criar emuNAND");
	joy(BTN_A);
	EXIGIR(rh.tela == TELA_CRIAR && rh.criar_n == 1);
	TEM("Iniciar");
	joy(BTN_A); passar(500);
	TEM("emuNAND criada"); TEM("emuMMC/SD00");
	foto("criada");
	EXIGIR(rh.tem_emummc && ini_aponta("emuMMC/SD00") && existe("emuMMC/SD00/file_based") && !existe("emuMMC/SD99"));
	EXIGIR(tamanho("emuMMC/SD00/eMMC/00") == 0xFE000000ull && tamanho("emuMMC/SD00/eMMC/01") == ((u64)EMU_MIB << 20) - 0xFE000000ull);
	EXIGIR(tamanho("emuMMC/SD00/eMMC/BOOT0") == 4 << 20 && tamanho("emuMMC/SD00/eMMC/BOOT1") == 4 << 20);
	joy(BTN_A);
	TEM("Entrar na emuNAND");
	joy(BTN_A);
	EXIGIR(g_lancou == 2);
}
static void caso_sd01()   // SD00 completa com o emummc.ini desligado: "Criar nova" vai para a SD01 e a SD00 fica
{
	pasta_emu("emuMMC/SD00", true, true);
	ini_emu("emuMMC/SD00", 0);
	ligar();
	TEM("Criar emuNAND");
	joy(BTN_A);
	TEM("Usar a emuNAND que já está no microSD (emuMMC/SD00)"); TEM("Criar nova");
	EXIGIR(rh.criar_n == 2 && rh.criar_sel == 0);
	joy(DIR_BAIXO);
	EXIGIR(rh.criar_sel == 1);
	foto("janela");
	joy(BTN_A); passar(500);
	TEM("emuNAND criada"); TEM("emuMMC/SD01");
	foto("criada");
	EXIGIR(ini_aponta("emuMMC/SD01") && existe("emuMMC/SD01/file_based") && existe("emuMMC/SD00/file_based"));
	EXIGIR(tamanho("emuMMC/SD00/eMMC/00") == 0xFE000000ull && existe("emuMMC/SD00/eMMC/01"));
}
static void caso_usar()   // SD00 completa sem emummc.ini: "Usar a emuNAND que já está no microSD" só grava o ini
{
	pasta_emu("emuMMC/SD00", true, true);
	ligar();
	TEM("Criar emuNAND");
	joy(BTN_A);
	TEM("Usar a emuNAND que já está no microSD (emuMMC/SD00)"); TEM("Já há uma emuNAND completa no microSD");
	EXIGIR(rh.criar_n == 2 && rh.criar_sel == 0 && !tem("Apagar cópias incompletas"));
	foto("janela");
	joy(BTN_A);
	TEM("emuNAND ligada"); TEM("nada foi copiado");
	foto("ligada");
	EXIGIR(rh.tem_emummc && ini_aponta("emuMMC/SD00") && !g_lidos_mib && !existe("emuMMC/SD01"));
	EXIGIR(!existe("emuMMC/emummc-anterior.ini"));
	joy(BTN_A);
	TEM("Entrar na emuNAND");
	joy(BTN_A);
	EXIGIR(g_lancou == 2);
}
static void caso_antiga_ligada()   // como ficou o microSD do Rholow: SD00 completa e o emummc.ini ligado nela
{
	pasta_emu("emuMMC/SD00", true, true);
	ini_emu("emuMMC/SD00", 1);
	ligar();
	TEM("Entrar na emuNAND");
	EXIGIR(rh.tem_emummc && !tem("Criar emuNAND"));
	foto("inicial");
	joy(BTN_A);
	EXIGIR(g_lancou == 2);
}
static void caso_apagar()   // SD00 incompleta, SD01 completa, SD02 com file_based de outro tamanho, sem emummc.ini
{
	pasta_emu("emuMMC/SD00", false, false);
	pasta_emu("emuMMC/SD01", true, true);
	pasta_emu("emuMMC/SD02", true, false);
	ligar();
	joy(BTN_A);
	TEM("Usar a emuNAND que já está no microSD (emuMMC/SD01)"); TEM("Apagar cópias incompletas (SD00: 1,0 GB)");
	EXIGIR(rh.criar_n == 3);
	foto("janela");
	fisico(BTN_VOL_DOWN);   // VOL- desce, como o direcional
	EXIGIR(rh.criar_sel == 1);
	fisico(BTN_POWER);
	TEM("Cópias incompletas apagadas"); TEM("Apaguei a pasta emuMMC/SD00 (1,0 GB).");
	foto("apagadas");
	EXIGIR(!existe("emuMMC/SD00") && existe("emuMMC/SD01/file_based") && existe("emuMMC/SD01/eMMC/00"));
	EXIGIR(existe("emuMMC/SD02/file_based") && existe("emuMMC/SD02/eMMC/00") && !existe("emuMMC/emummc.ini"));
	joy(BTN_A);   // volta para a janela, já sem cópias incompletas
	EXIGIR(rh.tela == TELA_CRIAR && rh.criar_n == 2);
	TEM("Usar a emuNAND que já está no microSD (emuMMC/SD01)");
	EXIGIR(!tem("Apagar cópias incompletas"));
}
static void caso_falha_escrita()   // o microSD para de gravar na parte 01: a tela diz a etapa e o log
{
	g_falha_escrita_mib = 4100;   // BOOT0 + BOOT1 + 00 = 4072 MiB
	ligar();
	joy(BTN_A); joy(BTN_A); passar(500);
	TEM("Não deu certo"); TEM("Parou na etapa: cópia da NAND (eMMC/01)."); TEM("Detalhes:");
	TEM("A pasta incompleta emuMMC/SD00 foi apagada."); TEM("Log: rhpack/logs/rhboot-emunand.txt");
	foto("falha");
	EXIGIR(!existe("emuMMC/SD00") && !existe("emuMMC/emummc.ini") && !rh.tem_emummc);
	joy(BTN_A);
	TEM("Criar emuNAND");
}
static void caso_falha_leitura()   // a eMMC para de responder no meio da parte 00 (sem backup)
{
	g_falha_leitura_mib = 2000;
	ligar();
	joy(BTN_A); joy(BTN_X); joy(BTN_A); passar(500);
	TEM("Não deu certo"); TEM("Parou na etapa: cópia da NAND (eMMC/00)."); TEM("from eMMC (try 3)");
	TEM("Log: rhpack/logs/rhboot-emunand.txt");
	foto("falha");
	EXIGIR(!existe("emuMMC/SD00") && !existe("emuMMC/emummc.ini") && !existe("backup/0a1b2c3d/BOOT0"));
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
static void caso_uv_testar()   // autoboot ligado antes; testa o nível 1 pelo "Testar estabilidade" (Y)
{
	ligar();
	joy(BTN_MAIS); joy(DIR_BAIXO); joy(BTN_A);
	EXIGIR(rh.tela == TELA_UV && rh.uv_atual == 0);
	TEM("Não testado"); TEM("Testar estabilidade"); NAO_TEM("Bloqueado");
	foto("lista");
	joy(BTN_Y);
	TEM("O Padrão não usa undervolt");
	EXIGIR(rh.tela == TELA_UV && uv_no_kip() == 0 && !g_lancou);
	joy(DIR_BAIXO); joy(BTN_Y);
	EXIGIR(rh.tela == TELA_UV_TESTE);
	foto("testar");
	joy(BTN_A);
	EXIGIR(g_lancou == 2 && uv_no_kip() == 1 && existe("rhpack/undervolt/hoc.kip.bak") && h_cfg.autoboot == 0);
}
// D3-60 e D3-61: escolha direta do nível 3 (nunca testado), com o aviso; B volta, A grava e inicia.
static void caso_uv_direto()
{
	ligar();
	joy(BTN_MAIS); joy(DIR_BAIXO); joy(BTN_A);
	joy(DIR_BAIXO); joy(DIR_BAIXO); joy(DIR_BAIXO); joy(BTN_A);
	EXIGIR(rh.tela == TELA_UV_AVISO);
	TEM("Nível 3 não testado");
	TEM("Este nível não foi testado neste console. Se ele travar, o RH Boot volta");
	TEM("sozinho para o último nível que funcionou.");
	foto("aviso");
	joy(BTN_B);
	EXIGIR(rh.tela == TELA_UV && rh.uv_sel == 3 && uv_no_kip() == 0 && !g_lancou);   // volta com o nível 3 selecionado
	joy(BTN_A);
	EXIGIR(rh.tela == TELA_UV_AVISO);
	joy(BTN_A);
	EXIGIR(g_lancou == 2 && uv_no_kip() == 3 && h_cfg.autoboot == 0);
	EXIGIR(rh.uv.novo == 3 && rh.uv.tentativas == 1 && rh.uv.anterior == 0 && rh.uv.autoboot_on && !existe(RH_UV_OK));
}
// Primeiro boot sem o sinal: ainda não desfaz; a tela inicial oferece o Y; iniciar a emuNAND conta o segundo.
static void caso_uv_falha1()
{
	ligar();
	EXIGIR(rh.tela == TELA_INICIAL && rh.uv.novo == 3 && uv_no_kip() == 3 && rh.padrao);
	TEM("Voltar o undervolt para Padrão");
	foto("inicial");
	joy(BTN_MAIS); joy(DIR_BAIXO); joy(BTN_A);
	TEM("Em uso, conferindo (1 de 2)");
	joy(BTN_B); joy(BTN_B);
	EXIGIR(rh.tela == TELA_INICIAL);
	joy(BTN_A);   // "Usar padrão" marcado: fica guardado no undervolt.ini, o hekate_ipl.ini continua sem autoboot
	EXIGIR(g_lancou == 2 && rh.uv.tentativas == 2 && h_cfg.autoboot == 0);
}
// Segundo boot sem o sinal: volta sozinho para o Padrão e avisa; o autoboot volta.
static void caso_uv_desfeito()
{
	ligar();
	TEM("O nível 3 não ficou estável e foi desfeito."); TEM("A emuNAND voltou para o Padrão."); TEM("O autoboot foi religado");
	foto("desfeito");
	EXIGIR(uv_no_kip() == 0 && !rh.uv.novo && rh.uv.travou == 3 && h_cfg.autoboot == 2 && !g_lancou);
}
// Com o sinal do sysmodule: o nível novo fica gravado sem perguntar e o contador zera.
static void caso_uv_sinal()
{
	ligar();
	EXIGIR(rh.tela == TELA_INICIAL && !rh.uv.novo && !rh.uv.tentativas && uv_no_kip() == 3 && h_cfg.autoboot == 2);
	EXIGIR(!existe(RH_UV_OK));
	joy(BTN_MAIS); joy(DIR_BAIXO); joy(BTN_A);
	TEM("Em uso"); NAO_TEM("conferindo");
	foto("lista");
}
// O RH Updater trocou o hoc.kip (Padrão) com um nível novo esperando: a espera acaba sem mexer no hoc.kip.
static void caso_uv_trocado()
{
	ligar();
	EXIGIR(rh.tela == TELA_INICIAL && !rh.uv.novo && !rh.uv.travou && uv_no_kip() == 0 && h_cfg.autoboot == 2);
	NAO_TEM("foi desfeito");
}
// Segurando VOL- ao ligar, a tela inicial oferece "Voltar o undervolt para Padrão" (Y).
static void caso_uv_padrao_y()
{
	ligar();
	TEM("Voltar o undervolt para Padrão");
	joy(BTN_Y);
	TEM("voltou para o Padrão");
	foto("padrao");
	EXIGIR(uv_no_kip() == 0 && !rh.uv.novo && !g_lancou);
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
	TEM("Nível estável"); TEM("O próximo para testar é o nível 2");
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

/* ---------------------------------------------------- Correção sysNAND (D3-36 a D3-40) */

static bool log_tem(const char *txt)
{
	FILE *f = fopen(cam(LOG_ARQ), "rb");
	if (!f) return false;
	static char b[1 << 16];
	size_t n = fread(b, 1, sizeof b - 1, f);
	fclose(f);
	b[n] = 0;
	return strstr(b, txt) != NULL;
}
#define LOG_TEM(t) do { if (!log_tem(t)) falhou("não está no log:", t); } while (0)

static void caso_trava()   // D3-37: toda escrita na eMMC é recusada antes do controlador e anotada no log
{
	ligar();
	EXIGIR(sdmmc_rh_trava_emmc && sdmmc_rh_trava_aviso);
	emmc_initialize(false);
	static u8 buf[4096] __attribute__((aligned(64)));
	EXIGIR(sdmmc_storage_write(&emmc_storage, 0, 1, buf) == 1);
	emmc_part_t p = { .lba_start = 34, .lba_end = 34 + 8159 };
	EXIGIR(emmc_part_write(&p, 0, 1, buf) == 1);
	sdmmc_storage_t outra = emmc_storage;   // outro storage no mesmo controlador SDMMC4: também recusa
	EXIGIR(sdmmc_storage_write(&outra, 16, 8, buf) == 1);
	EXIGIR(!g_emmc_escritas);
	LOG_TEM("(Nyx) escrita na NAND original bloqueada (setor 0x0, 1 setores)");
	LOG_TEM("(Nyx) escrita na NAND original bloqueada (setor 0x22, 1 setores)");
	// O microSD (SDMMC1) grava normalmente: a trava é só da eMMC.
	sdmmc_t sdm = { .id = SDMMC_1 };
	sdmmc_storage_t sd = { .sdmmc = &sdm, .initialized = 1, .sec_cnt = 1 << 20, .has_sector_access = 1 };
	EXIGIR(sdmmc_storage_write(&sd, 0, 1, buf) == 0 && g_emmc_escritas == 1);
	// A leitura da eMMC continua (o falso dá zeros).
	EXIGIR(emmc_part_read(&p, 0, 1, buf) == 0);
	// Avançado > Nyx original: a trava desliga (as ferramentas do hekate original ficam como são).
	joy(BTN_MAIS);
	EXIGIR(rh.tela == TELA_AVANCADO && rh.av_sel == 0);
	joy(BTN_A);
	EXIGIR(!sdmmc_rh_trava_emmc && !rh.ativo);
	LOG_TEM("Avançado > Nyx original: trava de escrita na NAND original desligada");
	g_emmc_escritas = 0;
}

static void caso_nand_original_alterada()   // D3-36: a [NAND original] com kip1 e sem stock é regravada ao abrir
{
	ligar();
	EXIGIR(rh.nand_ok && existe(ARQ_INI_ANT) && !existe(ARQ_INI_NOVO));
	LOG_TEM("[NAND original]: estava diferente");
	LOG_TEM("regravada só essa seção");
	LIST_INIT(s);
	bool certa = false;
	if (!ini_parse(&s, ARQ_INI, false))
		LIST_FOREACH_ENTRY(ini_sec_t, sec, &s, link)
			if (sec->type == INI_CHOICE && !strcmp(sec->name, RH_NAND_ENTRADA))
				certa = rh_nand_original_ok(sec);
	EXIGIR(certa);
	TEM("NAND original");
	foto("inicial");
	joy(DIR_ESQ); joy(BTN_A);
	EXIGIR(g_lancou == 1);
}

static void caso_nand_original_sem_gravar()   // não dá para regravar: o cartão NAND original não inicia e diz por quê
{
	g_gravacao_falha = true;
	ligar();
	EXIGIR(!rh.nand_ok);
	joy(DIR_ESQ); joy(BTN_A);
	TEM("NAND original não iniciada"); TEM("não está em stock");
	foto("aviso");
	EXIGIR(!g_lancou);
}

static void caso_ini_sem_nintendo_path()   // D3-38: nintendo_path=Nintendo vira <path>/Nintendo antes de entrar
{
	ligar();
	joy(BTN_A);
	EXIGIR(g_lancou == 2);
	emummc_cfg_t e;
	load_emummc_cfg(&e);
	EXIGIR(e.enabled == 1 && e.path && !strcmp(e.path, "emuMMC/SD00") && e.nintendo_path && !strcmp(e.nintendo_path, "emuMMC/SD00/Nintendo"));
	free(e.path); free(e.nintendo_path);
	EXIGIR(existe("emuMMC/emummc-anterior.ini"));
	LOG_TEM("emummc.ini: nintendo_path era \"Nintendo\"; regravado com");
	LOG_TEM("emummc.ini: nintendo_path=emuMMC/SD00/Nintendo");
}

static void caso_ini_sem_path()   // D3-38/D3-39: emummc.ini ligado sem path: a emuNAND não inicia
{
	ligar();
	joy(BTN_A);
	TEM("emuNAND não iniciada"); TEM("emummc.ini sem pasta");
	foto("aviso");
	EXIGIR(!g_lancou);
}

static void caso_pasta_nintendo()   // D3-39: a conta do secmon_exo.c (rh_pasta_nintendo) e a lista branca da [NAND original]
{
	static const struct { const char *path, *np, *certo; } c[] = {
		{ "emuMMC/SD00", "Nintendo", "emuMMC/SD00/Nintendo" }, { "emuMMC/SD00", "/Nintendo", "emuMMC/SD00/Nintendo" },
		{ "emuMMC/SD00", "nintendo/", "emuMMC/SD00/Nintendo" }, { "emuMMC/SD00", NULL, "emuMMC/SD00/Nintendo" },
		{ "emuMMC/SD00", "", "emuMMC/SD00/Nintendo" }, { "emuMMC/SD00", "emuMMC/SD01/Nintendo", "emuMMC/SD00/Nintendo" },
		{ "emuMMC/SD00", "emuMMC/SD00/../../Nintendo", "emuMMC/SD00/Nintendo" },
		{ "emuMMC/SD00", "emuMMC/SD00/Nintendo", "emuMMC/SD00/Nintendo" },
		{ "emuMMC/RAW1", "emuMMC/RAW1/Nintendo", "emuMMC/RAW1/Nintendo" },
	};
	char o[0x80];
	for (u32 i = 0; i < ARRAY_SIZE(c); i++)
	{
		memset(o, 0, sizeof o);
		if (rh_pasta_nintendo(c[i].path, c[i].np, o, sizeof o) || strcmp(o, c[i].certo))
			falhou("rh_pasta_nintendo:", c[i].np ? c[i].np : "(NULL)");
	}
	static const char *sem[] = { NULL, "", "Nintendo", "/nintendo/", "Nintendo/emu", "NINTENDO" };
	for (u32 i = 0; i < ARRAY_SIZE(sem); i++)
		if (!rh_pasta_nintendo(sem[i], "Nintendo", o, sizeof o))
			falhou("rh_pasta_nintendo aceitou o path", sem[i] ? sem[i] : "(NULL)");

	// [NAND original]: lista branca (a certa passa; qualquer chave a mais, a menos ou outro valor não).
	static const char *corpos[] = {
		"pkg3=atmosphere/package3\nstock=1\nemummc_force_disable=1\n",
		"pkg3=atmosphere/package3\nstock=1\n",
		"pkg3=atmosphere/package3\nstock=0\nemummc_force_disable=1\n",
		"pkg3=atmosphere/package3\nstock=1\nemummc_force_disable=1\nkip1=atmosphere/kips/hoc.kip\n",
		"pkg3=atmosphere/package3\nstock=1\nemummc_force_disable=1\nsecmon=atmosphere/exosphere.bin\n",
		"pkg3=atmosphere/package3\nstock=1\nemummc_force_disable=1\nemummcforce=1\n",
		"pkg3=atmosphere/package3\nstock=1\nemummc_force_disable=1\ncal0blank=1\n",
		"pkg3=atmosphere/package3\nstock=1\nstock=1\nemummc_force_disable=1\n",
	};
	for (u32 i = 0; i < ARRAY_SIZE(corpos); i++)
	{
		FILE *f = fopen(cam("teste.ini"), "w");
		fprintf(f, "[NAND original]\n%s", corpos[i]);
		fclose(f);
		LIST_INIT(s);
		bool ok = false;
		if (!ini_parse(&s, "teste.ini", false))
			LIST_FOREACH_ENTRY(ini_sec_t, sec, &s, link)
				if (sec->type == INI_CHOICE)
					ok = rh_nand_original_ok(sec);
		if (ok != (i == 0))
			falhou("rh_nand_original_ok errou:", corpos[i]);
	}
	remove(cam("teste.ini"));
}

static void avancado_jogos() { joy(BTN_MAIS); joy(DIR_BAIXO); joy(DIR_BAIXO); joy(DIR_BAIXO); }

static void caso_copiar_jogos()   // D3-40: Avançado > Copiar jogos; um arquivo já está no destino e é pulado
{
	ligar();
	avancado_jogos();
	EXIGIR(rh.av_sel == 3);
	TEM("Copiar jogos do microSD para a emuNAND");
	foto("avancado");
	joy(BTN_A);
	EXIGIR(rh.tela == TELA_JOGOS);
	TEM("A cópia é uma foto de agora."); TEM("emuMMC/SD00/Nintendo");
	foto("janela");
	joy(BTN_A); passar(300);
	TEM("Jogos copiados"); TEM("1 já estavam na emuNAND");
	foto("copiados");
	EXIGIR(tem_arc("emuMMC/SD00/Nintendo/Contents/registered/000000/a1b2c3d4.nca"));
	EXIGIR(!g_lancou);
	LOG_TEM("Cópia dos jogos: copiados 5 arquivos"); LOG_TEM("pulados 1");
	LOG_TEM("Conferência: cópia dos jogos: todos os arquivos da origem estão no destino: passou");
	LOG_TEM("A pasta Nintendo da raiz só foi lida");
}

static void caso_copiar_sem_espaco()   // a caixa fica desmarcada (com o motivo) e o Avançado não copia
{
	g_livre_mib = 4168 + 12 + 1024 + 2;   // a emuNAND e o backup cabem; os jogos (~6 MiB) não
	ligar();
	joy(BTN_A);
	EXIGIR(rh.tela == TELA_CRIAR && !rh.jogos && !rh.jogos_cabe);
	TEM("Desmarcada: não cabe");
	foto("criar");
	joy(BTN_Y);
	EXIGIR(!rh.jogos);   // não marca
	joy(BTN_B);
	// Com uma emuNAND pronta e pouco espaço, o Avançado também não copia.
	g_livre_mib = 1024 + 2;
	pasta_emu("emuMMC/SD00", true, true);
	ini_emu("emuMMC/SD00", 1);
	rh.tem_emummc = true;
	avancado_jogos(); joy(BTN_A); joy(BTN_A); passar(300);
	TEM("Cópia dos jogos não terminou"); TEM("Nada foi copiado");
	foto("falta");
	EXIGIR(!existe("emuMMC/SD00/Nintendo/Contents"));
}

static void caso_copiar_cancelar()   // VOL+ e VOL- no meio: o arquivo pela metade sai do destino
{
	g_cancelar_jogos = true;
	ligar();
	avancado_jogos(); joy(BTN_A); joy(BTN_A); passar(300);
	TEM("Cópia cancelada"); TEM("foi apagado");
	foto("cancelada");
	EXIGIR(g_jogos_escritos);
	LOG_TEM("Cópia dos jogos: cancelada (VOL+ e VOL-)");
}

int main(int n, char **a)
{
	if (n < 3) { fprintf(stderr, "uso: simulador <caso> <microSD> [imagens]\n"); return 2; }
	g_caso = a[1]; g_sd = a[2]; g_img = n > 3 ? a[3] : NULL;
	// Endereços fixos da RAM do console: a tela e a memória do LVGL, e o res.pak (desenho das letras). Sem o res.pak
	// (RHBOOT_RES), as letras saem em branco nas imagens; as medidas estão no código e as conferências valem igual.
	static const struct { size_t onde, tam; } ram[] = {
		{ NYX_LV_VDB_ADR, 0x400000 }, { NYX_LV_MEM_ADR, NYX_LV_MEM_SZ }, { NYX_RES_ADDR, 0x100000 },
		{ MIXD_BUF_ALIGNED, 0x400000 } };   // buffer da cópia da NAND do Nyx (4 MiB)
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
		C(sd_novo), C(sd01), C(usar), C(antiga_ligada), C(apagar), C(falha_escrita), C(falha_leitura),
		C(uv_testar), C(uv_nao), C(uv_sim), C(uv_erista), C(uv_direto), C(uv_falha1), C(uv_desfeito), C(uv_sinal),
		C(uv_padrao_y), C(uv_trocado), C(fw_pedido), C(fw_recusado), C(nand_lida), C(nand_lida_vol),
		C(trava), C(nand_original_alterada), C(nand_original_sem_gravar), C(ini_sem_nintendo_path), C(ini_sem_path),
		C(pasta_nintendo), C(copiar_jogos), C(copiar_sem_espaco), C(copiar_cancelar),
	};
	for (u32 i = 0; i < ARRAY_SIZE(casos); i++)
		if (!strcmp(casos[i].nome, g_caso))
		{
			casos[i].f();
			EXIGIR(!g_emmc_escritas);   // nenhuma escrita chegou à eMMC falsa
			if (!g_falhas) printf("ok    %s (%d telas)\n", g_caso, g_n_img);
			return g_falhas ? 1 : 0;
		}
	fprintf(stderr, "caso desconhecido: %s\n", g_caso);
	return 2;
}
