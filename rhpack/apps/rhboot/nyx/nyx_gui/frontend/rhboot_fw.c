/*
 * RH Boot - Avançado > Atualizar firmware da emuNAND (etapa 2.6).
 *
 * Copia o firmware da NAND original (SYSTEM:/Contents/registered) para o microSD, como o
 * "Dump Firmware" do TegraExplorer: uma pasta só com os NCAs, os de meta com o nome
 * <id>.cnmt.nca (é o que o Daybreak e o sysupdater do Atmosphère procuram). As chaves ficam só
 * nos keyslots do SE e são apagadas no fim. A NAND original só é lida: o FatFS do "bis:" fica
 * com a escrita desligada (diskio.c) e os arquivos são abertos só para leitura.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 */

#include <stdlib.h>
#include <string.h>

#include <bdk.h>
#include <libs/fatfs/ff.h>
#include <libs/fatfs/diskio.h>

#include "../config.h"
#include "../gfx/gfx.h"
#include "../hos/hos.h"
#include "../hos/pkg1.h"
#include "fe_emummc_tools.h"
#include "rhboot_fw.h"

#define KS_HDR_CRYPT   8         // chave do cabeçalho dos NCAs (keyslots livres depois do BIS)
#define KS_HDR_TWEAK   9
#define KS_APAGAR      11        // apaga 0..10 no fim (BIS, master key, cabeçalho, chave 4x)
#define BUF_TAM        SZ_4M
#define FOLGA          (32ULL << 20)
#define MAX_NCAS       1024
#define SAVE_NCM       "bis:/save/8000000000000120"
#define REGISTRADOS    "bis:/Contents/registered"
#define SAVE_MAX       (64u << 20)

typedef struct _rh_nca_t
{
	char nome[40];   // <id>.nca
	bool pasta;      // NCA guardado como pasta (00, 01, ...)
	u8   partes;
	bool meta;
	u64  tam;
} rh_nca_t;

static FATFS *bis_fs = NULL;
static bool   bis_montado = false;
static bool   bis_iniciado = false;

/* ---------------------------------------------------------------- texto */

static void _dec(char *out, u64 v)
{
	char t[24];
	int n = 0;
	do { t[n++] = '0' + v % 10; v /= 10; } while (v);
	while (n)
		*out++ = t[--n];
	*out = 0;
}

void rh_fw_versao_txt(char *out, u32 v)
{
	char a[12], b[12], c[12];
	_dec(a, (v >> 26) & 0x3F);
	_dec(b, (v >> 20) & 0x3F);
	_dec(c, (v >> 16) & 0xF);
	s_printf(out, "%s.%s.%s", a, b, c);
}

static void _mib(char *out, u64 bytes)
{
	_dec(out, (bytes + (1 << 20) - 1) >> 20);
	strcat(out, " MB");
}

/* -------------------------------------------- emuNAND em arquivo (leitura) */

// Mapa dos clusters de <emuMMC>/eMMC/00 no microSD (fast seek do FatFS). Lido direto do cartão,
// sem passar pelo FatFS durante a leitura do "bis:".
static DWORD *emu_tbl = NULL;
static u32    emu_setores = 0;

static int _emu_ler(u32 setor, u32 n, void *buf)
{
	u8 *p = (u8 *)buf;
	u32 csize = sd_fs.csize;

	while (n)
	{
		if (setor >= emu_setores || n > emu_setores - setor)
			return 1;

		u32 clu = setor / csize;
		u32 dentro = setor % csize;
		DWORD *t = emu_tbl + 1;
		u32 acc = 0;
		DWORD inicio = 0, resto = 0;
		while (t[0])
		{
			if (clu < acc + t[0])
			{
				inicio = t[1] + (clu - acc);
				resto = t[0] - (clu - acc);
				break;
			}
			acc += t[0];
			t += 2;
		}
		if (!inicio)
			return 1;

		u32 k = MIN(n, resto * csize - dentro);
		u32 bruto = sd_fs.database + (inicio - 2) * csize + dentro;
		if (sdmmc_storage_read(&sd_storage, bruto, k, p))
			return 1;

		setor += k;
		n -= k;
		p += k * EMMC_BLOCKSIZE;
	}

	return 0;
}

// Abre <path>/eMMC/00, monta o mapa e acha a partição SYSTEM na GPT da emuNAND.
static int _emu_preparar(const char *path, emmc_part_t *sys, char *erro)
{
	char caminho[128];
	s_printf(caminho, "%s/eMMC/00", path);

	FIL f;
	if (f_open(&f, caminho, FA_READ))
	{
		s_printf(erro, "Não achei a emuNAND em %s.", caminho);
		return 1;
	}

	emu_setores = f_size(&f) / EMMC_BLOCKSIZE;
	u32 tam_tbl = 4096;
	int res = 1;
	for (int tent = 0; tent < 2; tent++)
	{
		free(emu_tbl);
		emu_tbl = (DWORD *)malloc(tam_tbl * sizeof(DWORD));
		emu_tbl[0] = tam_tbl;
		f.cltbl = emu_tbl;
		FRESULT r = f_lseek(&f, CREATE_LINKMAP);
		if (r == FR_OK)
		{
			res = 0;
			break;
		}
		if (r != FR_NOT_ENOUGH_CORE)
			break;
		tam_tbl = emu_tbl[0] + 16;
	}
	f.cltbl = NULL;

	// GPT: cabeçalho no setor 1, entradas de 128 bytes.
	u8 *gpt = (u8 *)malloc(SZ_16K + EMMC_BLOCKSIZE);
	UINT lidos = 0;
	if (!res)
		res = f_lseek(&f, EMMC_BLOCKSIZE) || f_read(&f, gpt, EMMC_BLOCKSIZE, &lidos) || lidos != EMMC_BLOCKSIZE ||
			memcmp(gpt, "EFI PART", 8);

	u32 n_ent = 0, tam_ent = 0;
	u64 lba_ent = 0;
	if (!res)
	{
		lba_ent = *(u64 *)(gpt + 0x48);
		n_ent   = *(u32 *)(gpt + 0x50);
		tam_ent = *(u32 *)(gpt + 0x54);
		if (tam_ent != 128 || !n_ent || n_ent > 128 || !lba_ent)
			res = 1;
	}
	if (!res)
		res = f_lseek(&f, lba_ent * EMMC_BLOCKSIZE) || f_read(&f, gpt, n_ent * tam_ent, &lidos) ||
			lidos != n_ent * tam_ent;
	f_close(&f);

	if (res)
	{
		free(gpt);
		s_printf(erro, "Não consegui ler a tabela de partições da emuNAND (%s).", caminho);
		return 1;
	}

	res = 1;
	for (u32 i = 0; i < n_ent; i++)
	{
		u8 *e = gpt + i * tam_ent;
		char nome[37];
		for (u32 j = 0; j < 36; j++)
			nome[j] = e[0x38 + j * 2];
		nome[36] = 0;
		if (!strcmp(nome, "SYSTEM"))
		{
			u64 ini = *(u64 *)(e + 0x20), fim = *(u64 *)(e + 0x28);
			if (fim >= ini && fim < emu_setores)
			{
				memset(sys, 0, sizeof(*sys));
				sys->lba_start = ini;
				sys->lba_end   = fim;
				strcpy(sys->name, "SYSTEM");
				res = 0;
			}
			break;
		}
	}
	free(gpt);

	if (res)
		s_printf(erro, "Não achei a partição SYSTEM da emuNAND em %s.", caminho);
	return res;
}

/* ------------------------------------------------------- SYSTEM (bis:) */

static void _desmontar()
{
	if (bis_montado)
		f_mount(NULL, "bis:", 1);
	bis_montado = false;
	if (bis_iniciado)
		nx_emmc_bis_end();
	bis_iniciado = false;
	nx_emmc_bis_rh_read = NULL;
}

// Monta a SYSTEM só para leitura. emu = leitura pela emuNAND em arquivo.
static int _montar(emmc_part_t *sys, bool emu)
{
	_desmontar();

	nx_emmc_bis_rh_read = emu ? _emu_ler : NULL;
	nx_emmc_bis_init(sys, false, 0);
	bis_iniciado = true;

	u32 setores = sys->lba_end - sys->lba_start + 1;
	disk_set_info(DRIVE_BIS, SET_SECTOR_COUNT, &setores);
	bool escrita = false; // proteção contra escrita do diskio.c do Nyx
	disk_set_info(DRIVE_BIS, SET_WRITE_PROTECT, &escrita);

	if (!bis_fs)
		bis_fs = (FATFS *)malloc(sizeof(FATFS));
	if (f_mount(bis_fs, "bis:", 1) != FR_OK)
	{
		_desmontar();
		return 1;
	}
	bis_montado = true;
	return 0;
}

// Versão do sistema como o TegraExplorer: no banco do ncm (save 8000000000000120), a chave
// do título 0100000000000809 (SystemVersion) traz a versão. Procura no arquivo do save e fica
// com a maior (o save guarda cópias antigas do banco).
static int _versao(u8 *buf, u32 *versao)
{
	static const u8 chave[8] = { 0x09, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 };

	FIL f;
	*versao = 0;
	if (f_open(&f, SAVE_NCM, FA_READ))
		return 1;
	if (f_size(&f) > SAVE_MAX)
	{
		f_close(&f);
		return 1;
	}

	u32 guardado = 0;
	while (true)
	{
		UINT lidos = 0;
		if (f_read(&f, buf + guardado, BUF_TAM - guardado, &lidos))
		{
			f_close(&f);
			return 1;
		}
		u32 total = guardado + lidos;
		for (u32 i = 0; i + 16 <= total; i++)
		{
			if (buf[i] != 0x09 || memcmp(buf + i, chave, 8))
				continue;
			u32 v = buf[i + 8] | (buf[i + 9] << 8) | (buf[i + 10] << 16) | ((u32)buf[i + 11] << 24);
			if (buf[i + 12] == 0x02 && v > *versao) // tipo 2 = SystemData
				*versao = v;
		}
		if (!lidos || total < 16)
			break;
		memmove(buf, buf + total - 15, 15);
		guardado = 15;
	}
	f_close(&f);

	return *versao ? 0 : 1;
}

static bool _nome_nca(const char *n)
{
	if (strlen(n) != 36 || strcmp(n + 32, ".nca"))
		return false;
	for (int i = 0; i < 32; i++)
	{
		char c = n[i];
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
			return false;
	}
	return true;
}

static void _origem(char *out, rh_nca_t *e, u32 parte)
{
	if (e->pasta)
		s_printf(out, "%s/%s/%02d", REGISTRADOS, e->nome, parte);
	else
		s_printf(out, "%s/%s", REGISTRADOS, e->nome);
}

static void _destino(char *out, const char *pasta, rh_nca_t *e)
{
	char id[33];
	memcpy(id, e->nome, 32);
	id[32] = 0;
	s_printf(out, "%s/%s%s", pasta, id, e->meta ? ".cnmt.nca" : ".nca");
}

// Lista os NCAs da SYSTEM montada e lê o tipo no cabeçalho (meta = 1).
static int _listar(rh_nca_t *lista, u32 *n, u64 *total, u8 *buf, char *erro)
{
	DIR d;
	FILINFO fi;
	char caminho[128];
	*n = 0;
	*total = 0;

	if (f_opendir(&d, REGISTRADOS))
	{
		strcpy(erro, "Não consegui abrir a pasta Contents/registered da NAND original.");
		return 1;
	}

	int res = 0;
	while (!f_readdir(&d, &fi) && fi.fname[0])
	{
		if (!_nome_nca(fi.fname))
			continue;
		if (*n >= MAX_NCAS)
		{
			strcpy(erro, "A NAND original tem NCAs demais em Contents/registered.");
			res = 1;
			break;
		}

		rh_nca_t *e = &lista[*n];
		memset(e, 0, sizeof(*e));
		strcpy(e->nome, fi.fname);
		e->pasta = (fi.fattrib & AM_DIR) != 0;

		if (e->pasta)
		{
			// NCA guardado como pasta com arquivo de "archive bit": partes 00, 01, ...
			FILINFO p;
			for (u32 k = 0; k < 100; k++)
			{
				_origem(caminho, e, k);
				if (f_stat(caminho, &p))
					break;
				e->tam += p.fsize;
				e->partes++;
			}
		}
		else
		{
			e->tam = fi.fsize;
			e->partes = 1;
		}

		if (!e->partes || e->tam < 0x400)
		{
			s_printf(erro, "O NCA %s da NAND original está vazio ou incompleto.", e->nome);
			res = 1;
			break;
		}

		// Cabeçalho: setores de 0x200 em AES-XTS com o tweak "Nintendo" (número do setor em
		// big-endian). Magic e tipo ficam no setor 1 (0x200 e 0x205). Usa o XTS do BIS
		// (se_aes_crypt_xts_sec_nx, XTS padrão); o se_aes_crypt_xts() do bdk multiplica o tweak
		// em big-endian e só acertaria o 1º bloco.
		u8 tweak[SE_KEY_128_SIZE] __attribute__((aligned(4)));
		FIL f;
		UINT lidos = 0;
		_origem(caminho, e, 0);
		if (f_open(&f, caminho, FA_READ) || f_read(&f, buf, 0x400, &lidos) || lidos != 0x400)
		{
			f_close(&f);
			s_printf(erro, "Não consegui ler o NCA %s da NAND original.", e->nome);
			res = 1;
			break;
		}
		f_close(&f);
		se_aes_crypt_xts_sec_nx(KS_HDR_TWEAK, KS_HDR_CRYPT, DECRYPT, 1, tweak, true, 0, buf + 0x200, buf + 0x200, 0x200);
		if (memcmp(buf + 0x200, "NCA3", 4))
		{
			s_printf(erro, "O cabeçalho do NCA %s não abriu (chave não confere).", e->nome);
			res = 1;
			break;
		}
		e->meta = buf[0x205] == 1;

		*total += e->tam;
		(*n)++;
	}
	f_closedir(&d);
	memset(buf, 0, 0x400);

	if (!res && !*n)
	{
		strcpy(erro, "Não achei NCAs na NAND original.");
		res = 1;
	}

	return res;
}

/* ---------------------------------------------------------- microSD */

// Apaga uma pasta de arquivos (sem subpastas) criada pelo RH Boot. 0 = não existe mais.
static int _apagar_pasta(const char *pasta)
{
	DIR d;
	FILINFO fi;
	char caminho[128];

	if (f_stat(pasta, NULL))
		return 0;

	if (!f_opendir(&d, pasta))
	{
		while (!f_readdir(&d, &fi) && fi.fname[0])
		{
			s_printf(caminho, "%s/%s", pasta, fi.fname);
			f_unlink(caminho);
		}
		f_closedir(&d);
	}

	return f_unlink(pasta) != FR_OK;
}

static u64 _tam_pasta(const char *pasta)
{
	DIR d;
	FILINFO fi;
	u64 t = 0;
	if (f_opendir(&d, pasta))
		return 0;
	while (!f_readdir(&d, &fi) && fi.fname[0])
		t += fi.fsize;
	f_closedir(&d);
	return t;
}

static int _copiar(rh_nca_t *lista, u32 n, u64 total, u8 *buf, rh_fw_progresso_t progresso, char *erro)
{
	char orig[128], dest[128];
	u64 feito = 0;

	for (u32 i = 0; i < n; i++)
	{
		rh_nca_t *e = &lista[i];
		_destino(dest, RH_FW_TMP, e);

		FIL fd;
		if (f_open(&fd, dest, FA_WRITE | FA_CREATE_ALWAYS))
		{
			s_printf(erro, "Não consegui criar %s no microSD.", dest);
			return 1;
		}

		for (u32 k = 0; k < e->partes; k++)
		{
			FIL fo;
			_origem(orig, e, k);
			if (f_open(&fo, orig, FA_READ))
			{
				f_close(&fd);
				s_printf(erro, "Não consegui abrir o NCA %s da NAND original.", e->nome);
				return 1;
			}

			while (true)
			{
				UINT lidos = 0, gravados = 0;
				if (f_read(&fo, buf, BUF_TAM, &lidos))
				{
					f_close(&fo);
					f_close(&fd);
					s_printf(erro, "Erro ao ler o NCA %s da NAND original.", e->nome);
					return 1;
				}
				if (!lidos)
					break;
				if (f_write(&fd, buf, lidos, &gravados) || gravados != lidos)
				{
					f_close(&fo);
					f_close(&fd);
					s_printf(erro, "Erro ao gravar %s no microSD (cheio ou com defeito?).", dest);
					return 1;
				}
				feito += lidos;
				if (progresso && progresso(0, feito, total))
				{
					f_close(&fo);
					f_close(&fd);
					strcpy(erro, "Cópia cancelada (VOL+ e VOL-).");
					return 2;
				}
			}
			f_close(&fo);
		}

		if (f_close(&fd) || f_stat(dest, NULL))
		{
			s_printf(erro, "Erro ao fechar %s no microSD.", dest);
			return 1;
		}
	}

	return 0;
}

static u8 _hex(char c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	return c - 'A' + 10;
}

// Confere cada arquivo copiado: o nome do NCA é o começo do SHA-256 dele (id do conteúdo).
static int _conferir(rh_nca_t *lista, u32 n, u64 total, u8 *buf, rh_fw_progresso_t progresso, char *erro)
{
	char dest[128];
	u32 hash[SE_SHA_256_SIZE / sizeof(u32)];
	u64 feito = 0;

	for (u32 i = 0; i < n; i++)
	{
		rh_nca_t *e = &lista[i];
		_destino(dest, RH_FW_TMP, e);

		FIL f;
		if (f_open(&f, dest, FA_READ) || f_size(&f) != e->tam)
		{
			f_close(&f);
			s_printf(erro, "O tamanho de %s não confere com o da NAND original.", dest);
			return 1;
		}

		u64 resta = e->tam;
		bool primeiro = true;
		int res = 0;
		while (resta && !res)
		{
			u32 k = MIN(resta, (u64)BUF_TAM);
			UINT lidos = 0;
			if (f_read(&f, buf, k, &lidos) || lidos != k)
			{
				res = 1;
				break;
			}
			resta -= k;
			if (!resta)
				res = se_sha_hash_256_partial_end(hash, e->tam, buf, k, true);
			else if (primeiro)
				res = se_sha_hash_256_partial_start(hash, buf, k, true);
			else
				res = se_sha_hash_256_partial_update(hash, buf, k, true);
			primeiro = false;

			feito += k;
			if (progresso && progresso(1, feito, total))
			{
				f_close(&f);
				strcpy(erro, "Cópia cancelada (VOL+ e VOL-).");
				return 2;
			}
		}
		f_close(&f);

		u8 *h = (u8 *)hash;
		bool ok = !res;
		for (u32 j = 0; ok && j < 16; j++)
			ok = h[j] == ((_hex(e->nome[j * 2]) << 4) | _hex(e->nome[j * 2 + 1]));
		if (!ok)
		{
			s_printf(erro, "A cópia de %s não confere (SHA-256).", e->nome);
			return 1;
		}
	}

	return 0;
}

static int _gravar_info(rh_fw_info_t *info)
{
	char txt[512], v[16], ve[16], num[24], arq[12], met[12], bytes[24];
	rh_fw_versao_txt(v, info->versao_nand);
	rh_fw_versao_txt(ve, info->versao_emu);
	_dec(num, info->versao_nand);
	_dec(arq, info->arquivos);
	_dec(met, info->metas);
	_dec(bytes, info->bytes);
	s_printf(txt,
		"# Firmware copiado da NAND original pelo RH Boot. O RH Launcher instala na emuNAND.\n"
		"[firmware]\n"
		"versao=%s\n"
		"versao_num=%s\n"
		"emunand_antes=%s\n"
		"pkg1=%s\n"
		"pasta=%s\n"
		"arquivos=%s\n"
		"cnmt=%s\n"
		"bytes=%s\n",
		v, num, ve, info->pkg1, RH_FW_PASTA, arq, met, bytes);

	FIL f;
	UINT n = 0;
	if (f_open(&f, RH_FW_INFO, FA_WRITE | FA_CREATE_ALWAYS))
		return 1;
	int res = f_write(&f, txt, strlen(txt), &n) || n != strlen(txt);
	res |= f_close(&f) != FR_OK;
	return res;
}

/* ------------------------------------------- versão da NAND original (E5-9) */

static void _criar_pasta_rhl()
{
	f_mkdir("switch");
	f_mkdir(RH_FW_DIR);
}

// Package1 do BOOT0 da NAND original (eMMC já iniciada). data recebe a data (8 dígitos).
// 1 = firmware que o RH Boot conhece, 0 = mais novo que o RH Boot, -1 = erro de leitura.
static int _ler_pkg1(u8 *buf, char *data)
{
	strcpy(data, "?");
	emmc_set_partition(EMMC_BOOT0);
	if (sdmmc_storage_read(&emmc_storage, PKG1_BOOTLOADER_MAIN_OFFSET, PKG1_BOOTLOADER_SIZE / EMMC_BLOCKSIZE, buf))
		return -1;

	char id[16];
	u32 pk1_off = h_cfg.t210b01 ? sizeof(bl_hdr_t210b01_t) : 0;
	const pkg1_id_t *pkg1 = pkg1_identify(buf + pk1_off, id);
	id[8] = 0;
	for (u32 i = 0; i < 8; i++)
		if (id[i] < '0' || id[i] > '9')
			id[i] = '?';
	strcpy(data, id);

	u32 keygen = fuse_read_odm_keygen_rev();
	return (!pkg1 || keygen > HOS_MKEY_VER_MAX + 1) ? 0 : 1;
}

// Grava RH_FW_SYSNAND (lido pelo RH Updater) e apaga o sinal do bootloader. 0 = gravado.
static int _gravar_sysnand(const char *pkg1, u32 versao, bool suporta, const char *falha)
{
	char txt[900], v[16], num[24], motivo[300];
	v[0] = 0;
	if (versao)
		rh_fw_versao_txt(v, versao);
	_dec(num, versao);

	// O motivo vai numa linha só.
	u32 j = 0;
	for (u32 i = 0; falha && falha[i] && j < sizeof(motivo) - 1; i++)
		motivo[j++] = falha[i] == '\n' ? ' ' : falha[i];
	motivo[j] = 0;

	s_printf(txt,
		"# Firmware da NAND original, lido pelo RH Boot (ao abrir o menu sem o .txt e no boot\n"
		"# seguinte a um uso da NAND original). O RH Updater compara com o firmware da emuNAND.\n"
		"[nand_original]\n"
		"versao=%s\n"
		"versao_num=%s\n"
		"pkg1=%s\n"
		"rhboot_suporta=%s\n"
		"rhboot_pkg1_max=%s\n"
		"erro=%s\n",
		v, num, pkg1, suporta ? "1" : "0", RH_FW_PKG1_MAX, motivo);

	_criar_pasta_rhl();
	FIL f;
	UINT n = 0;
	if (f_open(&f, RH_FW_SYSNAND, FA_WRITE | FA_CREATE_ALWAYS))
		return 1;
	int res = f_write(&f, txt, strlen(txt), &n) || n != strlen(txt);
	res |= f_close(&f) != FR_OK;
	if (!res)
		f_unlink(RH_FW_SINAL);
	return res;
}

int rh_fw_ler_nand(rh_fw_info_t *info, char *erro)
{
	bool emmc_ok = false, chaves = false, suporta = true;
	const char *falha = NULL;
	u8 *buf = (u8 *)malloc(BUF_TAM);
	LIST_INIT(gpt);

	memset(info, 0, sizeof(*info));
	strcpy(info->pkg1, "?");
	erro[0] = 0;

	if (emmc_initialize(false))
	{
		falha = "Não consegui ler a NAND do console.";
		goto gravar;
	}
	emmc_ok = true;

	int pk = _ler_pkg1(buf, info->pkg1);
	if (pk < 0)
	{
		falha = "Não consegui ler o BOOT0 da NAND original.";
		goto gravar;
	}
	if (!pk)
	{
		suporta = false;
		falha = "O firmware da NAND original é mais novo do que o RH Boot conhece.";
		goto gravar;
	}

	// Só as chaves BIS (o cabeçalho dos NCAs não é lido aqui), sem aparecer na tela.
	bool mudo = gfx_con.mute;
	gfx_con.mute = true;
	chaves = true;
	int kg = hos_bis_keygen();
	gfx_con.mute = mudo;
	if (kg)
	{
		falha = "Não consegui gerar as chaves do console.";
		goto gravar;
	}

	emmc_set_partition(EMMC_GPP);
	emmc_gpt_parse(&gpt);
	emmc_part_t *sys = emmc_part_find(&gpt, "SYSTEM");
	if (!sys || _montar(sys, false))
	{
		falha = "Não consegui abrir a partição SYSTEM da NAND original.";
		goto gravar;
	}
	if (_versao(buf, &info->versao_nand))
		falha = "Não consegui ler a versão do firmware da NAND original.";

gravar:
	_desmontar();
	if (chaves)
	{
		hos_bis_keys_clear();
		for (u32 ks = 0; ks < KS_APAGAR; ks++)
			se_aes_key_clear(ks);
	}
	if (emmc_ok)
	{
		emmc_gpt_free(&gpt);
		emmc_end();
	}
	free(buf);

	int res = _gravar_sysnand(info->pkg1, info->versao_nand, suporta, falha);
	if (res)
		s_printf(erro, "Não consegui gravar o %s no microSD.", RH_FW_SYSNAND);
	else if (falha)
		strcpy(erro, falha);
	return res;
}

/* ------------------------------------------------------------ geral */

int rh_fw_copiar(rh_fw_info_t *info, rh_fw_progresso_t progresso, char *erro)
{
	int res = 1;
	bool emmc_ok = false, chaves = false, tmp_criada = false;
	char a[16], b[16];
	emmc_part_t sys_emu;
	rh_nca_t *lista = NULL;
	u8 *buf = NULL;
	LIST_INIT(gpt);

	memset(info, 0, sizeof(*info));
	erro[0] = 0;

	// 1. emuNAND em arquivo (a única que o RH Boot cria e reconhece).
	emummc_cfg_t emu;
	load_emummc_cfg(&emu);
	if (!emu.enabled || emu.sector || !emu.path)
	{
		strcpy(erro, emu.enabled && emu.sector ?
			"A emuNAND em partição não é aceita: só a emuNAND em arquivo do RH Boot." :
			"Não achei a emuNAND. Crie a emuNAND primeiro.");
		goto sair;
	}

	buf = (u8 *)malloc(BUF_TAM);
	lista = (rh_nca_t *)malloc(sizeof(rh_nca_t) * MAX_NCAS);

	// 2. Package1 da NAND original: firmware que o hekate conhece?
	if (emmc_initialize(false))
	{
		strcpy(erro, "Não consegui ler a NAND do console.");
		goto sair;
	}
	emmc_ok = true;

	int pk = _ler_pkg1(buf, info->pkg1);
	if (pk < 0)
	{
		strcpy(erro, "Não consegui ler o BOOT0 da NAND original.");
		goto sair;
	}
	if (!pk)
	{
		_gravar_sysnand(info->pkg1, 0, false, NULL); // E5-9: o RH Updater fica sabendo
		s_printf(erro, "O firmware da NAND original (package1 de %s) é mais novo do que\n"
			"o RH Boot conhece (hekate 6.5.6, até o 23.x). Nada foi copiado.\n"
			"Espere uma versão nova do RH Pack.", info->pkg1);
		goto sair;
	}

	// 3. Chaves BIS e do cabeçalho dos NCAs, só nos keyslots do SE (RAM).
	// O hos_bis_keygen() escreve as chaves no console de texto do Nyx: fica mudo.
	bool mudo = gfx_con.mute;
	gfx_con.mute = true;
	chaves = true;
	int kg = hos_bis_keygen();
	gfx_con.mute = mudo;
	if (kg || hos_rh_nca_header_keys(KS_HDR_CRYPT, KS_HDR_TWEAK))
	{
		strcpy(erro, "Não consegui gerar as chaves do console. Nada foi copiado.");
		goto sair;
	}

	// 4. Versão da NAND original.
	emmc_set_partition(EMMC_GPP);
	emmc_gpt_parse(&gpt);
	emmc_part_t *sys = emmc_part_find(&gpt, "SYSTEM");
	if (!sys || _montar(sys, false))
	{
		strcpy(erro, "Não consegui abrir a partição SYSTEM da NAND original\n(chaves erradas?). Nada foi copiado.");
		goto sair;
	}
	if (_versao(buf, &info->versao_nand))
	{
		strcpy(erro, "Não consegui ler a versão do firmware da NAND original.");
		goto sair;
	}
	_gravar_sysnand(info->pkg1, info->versao_nand, true, NULL); // E5-9

	// 5. Versão da emuNAND.
	if (_emu_preparar(emu.path, &sys_emu, erro))
		goto sair;
	if (_montar(&sys_emu, true))
	{
		strcpy(erro, "Não consegui abrir a partição SYSTEM da emuNAND.");
		goto sair;
	}
	if (_versao(buf, &info->versao_emu))
	{
		strcpy(erro, "Não consegui ler a versão do firmware da emuNAND.");
		goto sair;
	}
	_desmontar();

	rh_fw_versao_txt(a, info->versao_nand);
	rh_fw_versao_txt(b, info->versao_emu);
	if (info->versao_emu > info->versao_nand)
	{
		s_printf(erro, "A emuNAND (%s) é mais nova que a NAND original (%s).\n"
			"Copiar seria voltar a versão (downgrade): nada foi copiado.\n"
			"Atualize a NAND original primeiro (online, sem CFW).", b, a);
		goto sair;
	}
	if (info->versao_emu == info->versao_nand)
	{
		s_printf(erro, "A emuNAND já está no firmware %s, o mesmo da NAND original.\nNada a copiar.", a);
		goto sair;
	}

	// 6. Lista e espaço livre (a cópia anterior em switch/rh-launcher/firmware é trocada).
	if (_montar(sys, false))
	{
		strcpy(erro, "Não consegui abrir a partição SYSTEM da NAND original.");
		goto sair;
	}
	u64 total;
	if (_listar(lista, &info->arquivos, &total, buf, erro))
		goto sair;
	for (u32 i = 0; i < info->arquivos; i++)
		info->metas += lista[i].meta;
	info->bytes = total;
	if (!info->metas)
	{
		strcpy(erro, "Não achei o NCA de meta (.cnmt.nca) na NAND original.");
		goto sair;
	}

	DWORD livres = 0;
	FATFS *fs = NULL;
	if (f_getfree("sd:", &livres, &fs))
	{
		strcpy(erro, "Não consegui ler o espaço livre do microSD.");
		goto sair;
	}
	u64 livre = (u64)livres * fs->csize * EMMC_BLOCKSIZE + _tam_pasta(RH_FW_PASTA) + _tam_pasta(RH_FW_TMP);
	if (livre < total + FOLGA)
	{
		char p[24], l[24];
		_mib(p, total + FOLGA);
		_mib(l, livre);
		s_printf(erro, "Falta espaço no microSD: o firmware precisa de %s, livres %s.\nNada foi copiado.", p, l);
		goto sair;
	}

	// 7. Cópia para a pasta temporária, conferência e troca.
	_criar_pasta_rhl();
	if (_apagar_pasta(RH_FW_TMP) || _apagar_pasta(RH_FW_PASTA) || (f_unlink(RH_FW_INFO), f_mkdir(RH_FW_TMP)))
	{
		s_printf(erro, "Não consegui preparar a pasta %s no microSD.", RH_FW_TMP);
		goto sair;
	}
	tmp_criada = true;

	if (_copiar(lista, info->arquivos, total, buf, progresso, erro))
		goto sair;

	// Daqui em diante a NAND original não é mais lida: desmonta e apaga as chaves.
	_desmontar();
	hos_bis_keys_clear();
	for (u32 ks = 0; ks < KS_APAGAR; ks++)
		se_aes_key_clear(ks);
	chaves = false;

	if (_conferir(lista, info->arquivos, total, buf, progresso, erro))
		goto sair;

	if (f_rename(RH_FW_TMP, RH_FW_PASTA))
	{
		s_printf(erro, "Não consegui renomear %s para %s.", RH_FW_TMP, RH_FW_PASTA);
		goto sair;
	}
	tmp_criada = false;

	if (_gravar_info(info))
	{
		s_printf(erro, "O firmware foi copiado, mas não consegui gravar o %s.", RH_FW_INFO);
		_apagar_pasta(RH_FW_PASTA);
		goto sair;
	}

	res = 0;

sair:
	_desmontar();
	if (tmp_criada)
		_apagar_pasta(RH_FW_TMP);
	if (chaves)
	{
		hos_bis_keys_clear();
		for (u32 ks = 0; ks < KS_APAGAR; ks++)
			se_aes_key_clear(ks);
	}
	if (emmc_ok)
	{
		emmc_gpt_free(&gpt);
		emmc_end();
	}
	free(emu_tbl);
	emu_tbl = NULL;
	free(lista);
	free(buf);
	free(emu.path);
	free(emu.nintendo_path);

	return res;
}

int rh_fw_ler_pedido(char *erro)
{
	if (f_stat(RH_FW_PEDIDO, NULL))
		return 0;

	int res = -1;
	LIST_INIT(secoes);
	if (!ini_parse(&secoes, RH_FW_PEDIDO, false))
	{
		LIST_FOREACH_ENTRY(ini_sec_t, sec, &secoes, link)
		{
			if (sec->type != INI_CHOICE || strcmp(sec->name, "pedido"))
				continue;
			LIST_FOREACH_ENTRY(ini_kv_t, kv, &sec->kvs, link)
				if (!strcmp(kv->key, "acao") && !strcmp(kv->val, "copiar-firmware"))
					res = 1;
		}
		ini_free(&secoes);
	}

	if (res < 0)
		s_printf(erro, "O %s não é um pedido de cópia do firmware\n([pedido] com acao=copiar-firmware). Foi apagado.", RH_FW_PEDIDO);
	return res;
}
