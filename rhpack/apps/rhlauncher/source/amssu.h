// Cliente do serviço ams:su (atualizador do sistema do Atmosphère), o mesmo que o Daybreak usa.
// Adaptado de Atmosphere-NX/Atmosphere, troposphere/daybreak/source/ams_su.h (GPLv2).
// Só no console (no PC os testes usam uma simulação em firmware.c).
#pragma once
#ifndef RHL_TESTE_PC
#include <switch.h>

typedef struct {
    u32  version;
    bool exfat_supported;
    u32  num_firmware_variations;
    u32  firmware_variation_ids[16];
} AmsSuUpdateInformation;

typedef struct {
    Result             result;
    Result             exfat_result;
    NcmContentMetaKey  invalid_key;
    NcmContentId       invalid_content_id;
} AmsSuUpdateValidationInfo;

Result amssuInitialize(void);
void   amssuExit(void);
Result amssuGetUpdateInformation(AmsSuUpdateInformation *out, const char *path);
Result amssuValidateUpdate(AmsSuUpdateValidationInfo *out, const char *path);
Result amssuSetupUpdate(void *buffer, size_t size, const char *path, bool exfat);
Result amssuRequestPrepareUpdate(AsyncResult *a);
Result amssuGetPrepareUpdateProgress(NsSystemUpdateProgress *out);
Result amssuHasPreparedUpdate(bool *out);
Result amssuApplyPreparedUpdate(void);
#endif
