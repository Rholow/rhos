/*
 * rh-uv-ok: sysmodule mínimo do RH Pack, só na emuNAND (atmosphere/contents, que a NAND original não carrega).
 *
 * Espera uns 60 segundos depois de iniciar, grava sdmc:/rhpack/uv-ok.txt e encerra. É o sinal de que o sistema
 * chegou ao menu inicial: o RH Boot apaga o arquivo ao iniciar a emuNAND com um nível de undervolt novo e, se ele
 * não voltar em dois boots seguidos, desfaz o nível (rhpack/docs/decisoes-v0.3.md, D3-61 e D3-62).
 * Não abre nenhum serviço além do microSD e não fica rodando.
 *
 * Licença: GPLv2, como o RH Boot.
 */
#include <stdio.h>
#include <sys/stat.h>
#include <switch.h>

#define ESPERA_NS 60000000000ULL   // 60 s
#define PASTA     "sdmc:/rhpack"
#define SINAL     "sdmc:/rhpack/uv-ok.txt"

u32 __nx_applet_type = AppletType_None;   // sysmodule: sem applet
u32 __nx_fs_num_sessions = 1;

#define HEAP 0x8000
static char heap[HEAP];

void __libnx_initheap(void)
{
	extern char *fake_heap_start;
	extern char *fake_heap_end;
	fake_heap_start = heap;
	fake_heap_end = heap + HEAP;
}

void __appInit(void)
{
	if (R_FAILED(smInitialize()))
		diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_SM));
	if (R_FAILED(fsInitialize()))
		diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_FS));
	smExit();
}

void __appExit(void)
{
	fsdevUnmountAll();
	fsExit();
}

int main(int argc, char **argv)
{
	svcSleepThread(ESPERA_NS);

	// O microSD só é montado depois da espera: até lá o sysmodule não segura nada.
	if (R_FAILED(fsdevMountSdmc()))
		return 0;
	mkdir(PASTA, 0777);
	FILE *f = fopen(SINAL, "w");
	if (f)
	{
		fputs("ok\n", f);
		fclose(f);
	}
	return 0;
}
