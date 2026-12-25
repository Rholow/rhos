/*
 * RH Boot: undervolt da CPU do Switch OLED/Lite (Mariko) no Horizon OC.
 *
 * Grava só marikoCpuUVLow = marikoCpuUVHigh = nível (0..5, tabela aprovada em
 * rhpack/docs/decisoes-v0.1.md, D2/D4). Nenhum outro campo muda.
 *
 * Onde o Horizon OC 2.6.2 guarda o nível (conferido no código, commit 2381f857):
 * - atmosphere/kips/hoc.kip, tabela CUST: o loader aplica no boot da emuNAND
 *   (pcv_mariko.cpp CpuVoltDfll). Layout = tools/patch_hoc_kip.py.
 * - config/horizon-oc/config.ini, seção [values]: cópia que o sysmodule mantém
 *   (mariko_cpu_uv_low, mariko_cpu_uv_high, crc32 = CRC32 do hoc.kip em decimal;
 *   valor igual ao padrão do código não é escrito). No boot, kip.cpp GetKipData():
 *   crc32 igual -> relê o kip para o config; crc32 diferente -> grava o config no kip
 *   (desfaria o nível). Por isso o RH Boot grava os dois e atualiza o crc32.
 *
 * O hoc.kip só entra na entrada [emuNAND]: a NAND original nunca recebe undervolt.
 *
 * Licença: GPLv2, como o hekate.
 */

#include <stdlib.h>
#include <string.h>

#include <bdk.h>
#include <libs/fatfs/ff.h>

#include "rhboot_uv.h"

#define ARQ_KIP     "atmosphere/kips/hoc.kip"
#define ARQ_HOC_CFG "config/horizon-oc/config.ini"
#define ARQ_HOC_TMP "config/horizon-oc/config.ini.rhboot"
#define PASTA_RH    "rhpack"
#define PASTA_UV    "rhpack/undervolt"
#define ARQ_BAK     "rhpack/undervolt/hoc.kip.bak"
#define ARQ_ESTADO  "rhpack/undervolt.ini"

#define KIP_MAX     (1024 * 1024)
#define CFG_MAX     (64 * 1024)

#define CUST_REV    7
#define KIP_VERSION 262 // Horizon OC 2.6.2

// Posições relativas ao "CUST" (struct CustomizeTable; iguais às do tools/patch_hoc_kip.py).
#define OFS_CUST_REV      4
#define OFS_KIP_VERSION   8
#define OFS_UV_LOW        160
#define OFS_UV_HIGH       164
#define OFS_FIM           212 // depois de marikoGpuVmax
#define UV_MAX_HOC        12  // topo da escala do loader (casos 1..12)

typedef struct { u32 ofs; u32 valor; } campo_t;

// Campos que não mudam e confirmam o layout (mesma SANIDADE do patch_hoc_kip.py) e a GPU
// da tabela (HiOPT, vmin 610).
static const campo_t _conferir[] = {
	{  16, 1175000 }, // commonEmcMemVolt
	{  20, 1600000 }, // eristaEmcMaxClock
	{ 148,     825 }, // eristaCpuVmin
	{ 152,    1200 }, // eristaCpuMaxVolt
	{ 188, 1785000 }, // eristaCpuBoostClock
	{ 200,     810 }, // eristaGpuVmin
	{ 204,       2 }, // marikoGpuUV = HiOPT
	{ 208,     610 }, // marikoGpuVmin
};

static u32 _u32(const u8 *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32)p[3] << 24);
}

static void _dec(char *out, u32 v)
{
	char t[12];
	int n = 0;
	do { t[n++] = '0' + v % 10; v /= 10; } while (v);
	while (n)
		*out++ = t[--n];
	*out = 0;
}

static bool _ler_arquivo(const char *caminho, u8 **buf, u32 *tam, u32 max)
{
	FIL f;
	*buf = NULL;
	if (f_open(&f, caminho, FA_READ))
		return false;

	u32 n = f_size(&f);
	if (!n || n > max)
	{
		f_close(&f);
		return false;
	}

	u8 *b = malloc(n + 1);
	UINT lidos = 0;
	bool ok = !f_read(&f, b, n, &lidos) && lidos == n;
	f_close(&f);

	if (!ok)
	{
		free(b);
		return false;
	}

	b[n] = 0;
	*buf = b;
	*tam = n;
	return true;
}

static bool _gravar_arquivo(const char *caminho, const void *buf, u32 tam)
{
	FIL f;
	if (f_open(&f, caminho, FA_WRITE | FA_CREATE_ALWAYS))
		return false;

	UINT escritos = 0;
	bool ok = !f_write(&f, buf, tam, &escritos) && escritos == tam;
	ok = !f_close(&f) && ok;

	return ok;
}

// Lê o hoc.kip e confere a tabela. Devolve a posição do CUST ou -1 (erro preenchido).
static int _abrir_kip(u8 **buf, u32 *tam, char *erro)
{
	if (!_ler_arquivo(ARQ_KIP, buf, tam, KIP_MAX))
	{
		strcpy(erro, "Não consegui ler o atmosphere/kips/hoc.kip.");
		return -1;
	}

	u8 *b = *buf;
	int cust = -1;
	for (u32 i = 0; i + 4 <= *tam; i++)
	{
		if (b[i] == 'C' && !memcmp(b + i, "CUST", 4))
		{
			if (cust >= 0)
			{
				cust = -2;
				break;
			}
			cust = i;
		}
	}

	const char *motivo = NULL;
	if (cust == -1)
		motivo = "não achei a tabela CUST";
	else if (cust == -2)
		motivo = "há mais de uma tabela CUST";
	else if ((u32)cust + OFS_FIM > *tam)
		motivo = "a tabela CUST está cortada";
	else if (_u32(b + cust + OFS_CUST_REV) != CUST_REV || _u32(b + cust + OFS_KIP_VERSION) != KIP_VERSION)
		motivo = "a versão do Horizon OC não é a do RH Pack";
	else
	{
		for (u32 i = 0; i < ARRAY_SIZE(_conferir); i++)
			if (_u32(b + cust + _conferir[i].ofs) != _conferir[i].valor)
				motivo = "os valores do Horizon OC foram mudados fora do RH Boot";

		if (_u32(b + cust + OFS_UV_LOW) > UV_MAX_HOC || _u32(b + cust + OFS_UV_HIGH) > UV_MAX_HOC)
			motivo = "o undervolt gravado está fora da escala do Horizon OC";
	}

	if (motivo)
	{
		s_printf(erro, "O hoc.kip não é o esperado: %s.\nNada foi mudado. Veja rhpack/recuperar-oc/LEIA-ME.txt.", motivo);
		free(*buf);
		*buf = NULL;
		return -1;
	}

	return cust;
}

int rh_uv_ler_kip(int *nivel, char *erro)
{
	u8 *buf;
	u32 tam;
	int cust = _abrir_kip(&buf, &tam, erro);
	if (cust < 0)
		return 1;

	u32 low = _u32(buf + cust + OFS_UV_LOW), high = _u32(buf + cust + OFS_UV_HIGH);
	*nivel = (low == high && low <= RH_UV_NIVEIS) ? (int)low : -1;

	free(buf);
	return 0;
}

static bool _chave(const char *linha, u32 n, const char *chave)
{
	while (n && (*linha == ' ' || *linha == '\t'))
	{
		linha++;
		n--;
	}
	u32 k = strlen(chave);
	if (n < k || memcmp(linha, chave, k))
		return false;
	linha += k;
	n -= k;
	while (n && (*linha == ' ' || *linha == '\t'))
	{
		linha++;
		n--;
	}
	return n && *linha == '=';
}

// Atualiza a seção [values] do config.ini do Horizon OC: tira crc32 e mariko_cpu_uv_low/high e
// põe os novos logo depois de [values]. O resto do arquivo fica igual.
static bool _ajustar_cfg(int nivel, u32 crc)
{
	u8 *ori;
	u32 tam;
	FILINFO fi;
	if (f_stat(ARQ_HOC_CFG, &fi))
		return true; // sem config.ini: o sysmodule faz a primeira carga lendo o hoc.kip.
	if (!_ler_arquivo(ARQ_HOC_CFG, &ori, &tam, CFG_MAX))
		return false;

	const char *nl = strstr((char *)ori, "\r\n") ? "\r\n" : "\n";
	char novas[128], num[12];
	strcpy(novas, "crc32=");
	_dec(num, crc);
	strcat(novas, num);
	strcat(novas, nl);
	if (nivel)
	{
		_dec(num, nivel);
		strcat(novas, "mariko_cpu_uv_low=");
		strcat(novas, num);
		strcat(novas, nl);
		strcat(novas, "mariko_cpu_uv_high=");
		strcat(novas, num);
		strcat(novas, nl);
	}

	char *out = malloc(tam + 256);
	u32 o = 0;
	bool achou = false, em_values = false;

	for (u32 i = 0; i < tam;)
	{
		u32 ini = i;
		while (i < tam && ori[i] != '\n')
			i++;
		if (i < tam)
			i++; // inclui o '\n'
		const char *linha = (char *)ori + ini;
		u32 n = i - ini;

		const char *p = linha;
		while (p < linha + n && (*p == ' ' || *p == '\t'))
			p++;
		if (p < linha + n && *p == '[')
		{
			em_values = !strncmp(p, "[values]", 8);
			memcpy(out + o, linha, n);
			o += n;
			if (em_values && !achou)
			{
				if (linha[n - 1] != '\n') // "[values]" na última linha, sem quebra
				{
					strcpy(out + o, nl);
					o += strlen(nl);
				}
				strcpy(out + o, novas);
				o += strlen(novas);
				achou = true;
			}
			continue;
		}

		if (em_values && (_chave(linha, n, "crc32") || _chave(linha, n, "mariko_cpu_uv_low") ||
			_chave(linha, n, "mariko_cpu_uv_high")))
			continue;

		memcpy(out + o, linha, n);
		o += n;
	}

	if (!achou)
	{
		// Sem [values]: cria no começo.
		char cab[160];
		strcpy(cab, "[values]");
		strcat(cab, nl);
		strcat(cab, novas);
		u32 c = strlen(cab);
		memmove(out + c, out, o);
		memcpy(out, cab, c);
		o += c;
	}

	free(ori);

	// Grava num arquivo novo, confere e só então troca.
	bool ok = _gravar_arquivo(ARQ_HOC_TMP, out, o);
	if (ok)
	{
		u8 *rel;
		u32 rtam;
		ok = _ler_arquivo(ARQ_HOC_TMP, &rel, &rtam, CFG_MAX) && rtam == o && !memcmp(rel, out, o);
		free(rel);
	}
	if (ok)
		ok = !f_unlink(ARQ_HOC_CFG) && !f_rename(ARQ_HOC_TMP, ARQ_HOC_CFG);
	else
		f_unlink(ARQ_HOC_TMP);

	free(out);
	return ok;
}

int rh_uv_gravar(int nivel, char *erro)
{
	if (nivel < 0 || nivel > RH_UV_NIVEIS)
	{
		strcpy(erro, "Nível fora da tabela do RH Pack.");
		return 1;
	}

	u8 *buf;
	u32 tam;
	int cust = _abrir_kip(&buf, &tam, erro);
	if (cust < 0)
		return 1;

	// Cópia do hoc.kip antes de mexer.
	f_mkdir(PASTA_RH);
	f_mkdir(PASTA_UV);
	if (!_gravar_arquivo(ARQ_BAK, buf, tam))
	{
		strcpy(erro, "Não consegui gravar a cópia rhpack/undervolt/hoc.kip.bak.\nNada foi mudado.");
		free(buf);
		return 1;
	}

	// Só os 8 bytes de marikoCpuUVLow/High.
	u8 novo[8];
	for (int i = 0; i < 2; i++)
	{
		novo[i * 4 + 0] = nivel;
		novo[i * 4 + 1] = 0;
		novo[i * 4 + 2] = 0;
		novo[i * 4 + 3] = 0;
	}
	u32 pos = cust + OFS_UV_LOW;

	FIL f;
	UINT escritos = 0;
	bool ok = !f_open(&f, ARQ_KIP, FA_READ | FA_WRITE | FA_OPEN_EXISTING);
	if (ok)
	{
		ok = !f_lseek(&f, pos) && !f_write(&f, novo, 8, &escritos) && escritos == 8;
		ok = !f_close(&f) && ok;
	}

	// Relê tudo: os 8 bytes novos e o resto igual ao de antes.
	u8 *rel = NULL;
	u32 rtam = 0;
	if (ok)
		ok = _ler_arquivo(ARQ_KIP, &rel, &rtam, KIP_MAX) && rtam == tam &&
			!memcmp(rel, buf, pos) && !memcmp(rel + pos, novo, 8) &&
			!memcmp(rel + pos + 8, buf + pos + 8, tam - pos - 8);

	if (!ok)
	{
		// Devolve o arquivo inteiro como estava.
		_gravar_arquivo(ARQ_KIP, buf, tam);
		strcpy(erro, "Não consegui gravar o hoc.kip (a conferência falhou).\n"
			"Ele foi devolvido como estava. Confira o microSD.");
		free(rel);
		free(buf);
		return 1;
	}

	u32 crc = crc32_calc(0, rel, rtam);
	free(rel);

	if (!_ajustar_cfg(nivel, crc))
	{
		// Sem o config.ini certo o Horizon OC desfaria o nível: volta o kip.
		_gravar_arquivo(ARQ_KIP, buf, tam);
		strcpy(erro, "Não consegui gravar o config/horizon-oc/config.ini.\n"
			"O hoc.kip foi devolvido como estava. Confira o microSD.");
		free(buf);
		return 1;
	}

	free(buf);
	return 0;
}

/* ----------------------------------------------- estado (rhpack/undervolt.ini) */

void rh_uv_ler_estado(rh_uv_estado_t *e)
{
	memset(e, 0, sizeof(*e));
	e->bootwait = 3;

	LIST_INIT(secoes);
	if (ini_parse(&secoes, ARQ_ESTADO, false))
		return;

	LIST_FOREACH_ENTRY(ini_sec_t, sec, &secoes, link)
	{
		if (sec->type != INI_CHOICE || strcmp(sec->name, "undervolt"))
			continue;

		LIST_FOREACH_ENTRY(ini_kv_t, kv, &sec->kvs, link)
		{
			int v = atoi(kv->val);
			if (!strcmp(kv->key, "estavel"))            e->estavel = v;
			else if (!strcmp(kv->key, "teste"))         e->teste = v;
			else if (!strcmp(kv->key, "anterior"))      e->anterior = v;
			else if (!strcmp(kv->key, "travou"))        e->travou = v;
			else if (!strcmp(kv->key, "novo"))          e->novo = v;
			else if (!strcmp(kv->key, "tentativas"))    e->tentativas = v;
			else if (!strcmp(kv->key, "autoboot_on"))   e->autoboot_on = v != 0;
			else if (!strcmp(kv->key, "autoboot"))      e->autoboot = v;
			else if (!strcmp(kv->key, "autoboot_list")) e->autoboot_list = v;
			else if (!strcmp(kv->key, "bootwait"))      e->bootwait = v;
		}
	}

	ini_free(&secoes);

	// Arquivo mexido à mão: tudo volta para dentro da tabela.
	if (e->estavel < 0 || e->estavel > RH_UV_NIVEIS)    e->estavel = 0;
	if (e->teste < 0 || e->teste > RH_UV_NIVEIS)        e->teste = 0;
	if (e->anterior < 0 || e->anterior > RH_UV_NIVEIS)  e->anterior = 0;
	if (e->travou < 0 || e->travou > RH_UV_NIVEIS)      e->travou = 0;
	if (e->novo < 0 || e->novo > RH_UV_NIVEIS)          e->novo = 0;
	if (e->tentativas < 0 || e->tentativas > RH_UV_TENTATIVAS) e->tentativas = RH_UV_TENTATIVAS;
}

bool rh_uv_gravar_estado(const rh_uv_estado_t *e)
{
	char txt[512];
	s_printf(txt,
		"# RH Boot - undervolt da emuNAND. Gravado pelo RH Boot, não edite.\n"
		"[undervolt]\n"
		"estavel=%d\n"
		"teste=%d\n"
		"anterior=%d\n"
		"travou=%d\n"
		"novo=%d\n"
		"tentativas=%d\n"
		"autoboot_on=%d\n"
		"autoboot=%d\n"
		"autoboot_list=%d\n"
		"bootwait=%d\n",
		e->estavel, e->teste, e->anterior, e->travou, e->novo, e->tentativas, e->autoboot_on ? 1 : 0,
		e->autoboot, e->autoboot_list, e->bootwait);

	f_mkdir(PASTA_RH);
	return _gravar_arquivo(ARQ_ESTADO, txt, strlen(txt));
}
