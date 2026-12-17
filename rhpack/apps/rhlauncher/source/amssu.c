/*
 * Cliente do serviço ams:su (atualizador do sistema do Atmosphère).
 *
 * Adaptado de Atmosphere-NX/Atmosphere, troposphere/daybreak/source/ams_su.c
 * Copyright (c) Atmosphère-NX. Licença GPLv2 (rhpack/licencas/GPL-2.0.txt).
 * Mudanças do RH Pack: nomes de inicialização sem o service guard; mesmos comandos (0 a 7),
 * mesmos buffers e o mesmo tamanho de memória de transferência.
 */
#ifndef RHL_TESTE_PC
#include <string.h>

#include "amssu.h"

static Service g_amssuSrv;
static TransferMemory g_tmem;

Result amssuInitialize(void)
{
    return smGetService(&g_amssuSrv, "ams:su");
}

void amssuExit(void)
{
    serviceClose(&g_amssuSrv);
    tmemClose(&g_tmem);
}

static void copiar_caminho(char *send_path, const char *path)
{
    memset(send_path, 0, FS_MAX_PATH);
    strncpy(send_path, path, FS_MAX_PATH - 1);
    send_path[FS_MAX_PATH - 1] = 0;
}

Result amssuGetUpdateInformation(AmsSuUpdateInformation *out, const char *path)
{
    char send_path[FS_MAX_PATH];
    copiar_caminho(send_path, path);
    return serviceDispatchOut(&g_amssuSrv, 0, *out,
        .buffer_attrs = { SfBufferAttr_In | SfBufferAttr_HipcPointer | SfBufferAttr_FixedSize },
        .buffers = { { send_path, FS_MAX_PATH } },
    );
}

Result amssuValidateUpdate(AmsSuUpdateValidationInfo *out, const char *path)
{
    char send_path[FS_MAX_PATH];
    copiar_caminho(send_path, path);
    return serviceDispatchOut(&g_amssuSrv, 1, *out,
        .buffer_attrs = { SfBufferAttr_In | SfBufferAttr_HipcPointer | SfBufferAttr_FixedSize },
        .buffers = { { send_path, FS_MAX_PATH } },
    );
}

Result amssuSetupUpdate(void *buffer, size_t size, const char *path, bool exfat)
{
    Result rc = 0;
    if (buffer == NULL)
        rc = tmemCreate(&g_tmem, size, Perm_None);
    else
        rc = tmemCreateFromMemory(&g_tmem, buffer, size, Perm_None);
    if (R_FAILED(rc))
        return rc;

    char send_path[FS_MAX_PATH];
    copiar_caminho(send_path, path);

    const struct {
        u8  exfat;
        u64 size;
    } in = { exfat, g_tmem.size };

    rc = serviceDispatchIn(&g_amssuSrv, 2, in,
        .in_num_handles = 1,
        .in_handles = { g_tmem.handle },
        .buffer_attrs = { SfBufferAttr_In | SfBufferAttr_HipcPointer | SfBufferAttr_FixedSize },
        .buffers = { { send_path, FS_MAX_PATH } },
    );
    if (R_FAILED(rc))
        tmemClose(&g_tmem);
    return rc;
}

Result amssuRequestPrepareUpdate(AsyncResult *a)
{
    memset(a, 0, sizeof(*a));
    Handle event = INVALID_HANDLE;
    Result rc = serviceDispatch(&g_amssuSrv, 4,
        .out_num_objects = 1,
        .out_objects = &a->s,
        .out_handle_attrs = { SfOutHandleAttr_HipcCopy },
        .out_handles = &event,
    );
    if (R_SUCCEEDED(rc))
        eventLoadRemote(&a->event, event, false);
    return rc;
}

Result amssuGetPrepareUpdateProgress(NsSystemUpdateProgress *out)
{
    return serviceDispatchOut(&g_amssuSrv, 5, *out);
}

Result amssuHasPreparedUpdate(bool *out)
{
    u8 outval = 0;
    Result rc = serviceDispatchOut(&g_amssuSrv, 6, outval);
    if (R_SUCCEEDED(rc) && out)
        *out = outval & 1;
    return rc;
}

Result amssuApplyPreparedUpdate(void)
{
    return serviceDispatch(&g_amssuSrv, 7);
}
#endif
