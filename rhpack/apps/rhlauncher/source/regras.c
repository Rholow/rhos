// RH Updater — regras do que nunca entra no microSD (espelho da lista NUNCA do rhpack/build.py).
#include <ctype.h>
#include <string.h>

#include "regras.h"

static bool casa_de(const char *p, const char *t)
{
    for (; *p; p++, t++) {
        if (*p == '*') {
            while (p[1] == '*')
                p++;
            if (!p[1])
                return true;
            for (; *t; t++)
                if (casa_de(p + 1, t))
                    return true;
            return casa_de(p + 1, t);
        }
        if (!*t)
            return false;
        if (*p != '?' && tolower((unsigned char)*p) != tolower((unsigned char)*t))
            return false;
    }
    return *t == '\0';
}

bool regras_casa(const char *padrao, const char *texto)
{
    return casa_de(padrao, texto);
}

// Caminhos em minúsculas, relativos à raiz do microSD (como no build.py).
static const char *PERMITIDOS[] = { "atmosphere/hbl.nsp", "atmosphere/contents/*/exefs.nsp", NULL };

typedef struct {
    const char *categoria;
    const char *padroes[40];
} Nunca;

static const Nunca NUNCA[] = {
    { "chaves", { "*.keys", "*prod.keys*", "*title.keys*", "*dev.keys*", NULL } },
    { "firmware", { "*firmware*", "*.nca", "*boot0*", "*boot1*", "*prodinfo*.bin", "*.ncz", NULL } },
    { "BIOS", { "*.bios", "*bios*.bin", "*bios*.rom", "*scph*.bin", "*gba_bios*", "*syscard*.pce", NULL } },
    { "jogos/ROMs", { "*.nsp", "*.xci", "*.nsz", "*.xcz", "*.iso", "*.cia", "*.3ds", "*.nds", "*.gba",
                      "*.gbc", "*.gb", "*.nes", "*.sfc", "*.smc", "*.n64", "*.z64", "*.v64", "*.gcm",
                      "*.rvz", "*.wbfs", "*.cso", "*.chd", "*.cue", "*.md", "*.gen", "*.sms", "*.gg",
                      "*.pce", "*.ws", "*.wsc", "*.ngp", NULL } },
    { "Lockpick_RCM", { "*lockpick*", NULL } },
    { "temas .szs", { "*.szs", NULL } },
    { "sigpatches/sys-patch", { "*sigpatch*", "*sys-patch*", "*sys_patch*",
                                "atmosphere/exefs_patches/es_patches/*",
                                "atmosphere/exefs_patches/nifm_ctest/*",
                                "atmosphere/kip_patches/fs_patches/*",
                                "atmosphere/kip_patches/loader_patches/*",
                                "bootloader/patches.ini",
                                "atmosphere/contents/420000000000000b/*", NULL } },
};

static const char *nome_de(const char *rel)
{
    const char *b = strrchr(rel, '/');
    return b ? b + 1 : rel;
}

const char *regras_proibido(const char *rel)
{
    while (*rel == '/')
        rel++;
    for (int i = 0; PERMITIDOS[i]; i++)
        if (regras_casa(PERMITIDOS[i], rel))
            return NULL;
    const char *nome = nome_de(rel);
    for (size_t c = 0; c < sizeof NUNCA / sizeof NUNCA[0]; c++)
        for (int k = 0; NUNCA[c].padroes[k]; k++)
            if (regras_casa(NUNCA[c].padroes[k], rel) || regras_casa(NUNCA[c].padroes[k], nome))
                return NUNCA[c].categoria;
    return NULL;
}

const char *regras_item_proibido(const char *texto)
{
    static const char *palavras[] = { "keys", "firmware", "sigpatch", "sys-patch", "sys_patch",
                                      "lockpick", "nx_firmware", "darthsternie", NULL };
    for (int i = 0; palavras[i]; i++) {
        char p[40];
        size_t n = strlen(palavras[i]);
        p[0] = '*';
        memcpy(p + 1, palavras[i], n);
        p[n + 1] = '*';
        p[n + 2] = '\0';
        if (regras_casa(p, texto))
            return "aponta para chaves, firmware ou sigpatches";
    }
    const char *cat = regras_proibido(texto);
    if (cat)
        return cat;
    return NULL;
}

bool regras_protegido_rh(const char *rel)
{
    static const char *prot[] = { "payload.bin", "bootloader/update.bin", "atmosphere/reboot_payload.bin",
                                  "bootloader/sys/nyx.bin", "bootloader/sys/*.bso", "hbmenu.nro",
                                  "atmosphere/kips/hoc.kip", NULL };
    while (*rel == '/')
        rel++;
    for (int i = 0; prot[i]; i++)
        if (regras_casa(prot[i], rel))
            return true;
    return false;
}

bool regras_do_dono(const char *rel)
{
    static const char *dono[] = { "switch/rhemu/nuvem.ini", "switch/rhemu/nuvem.ini.*", "switch/rhemu/nuvem/*",
                                  "switch/rhemu/conquistas/*", "*/nuvem.ini", "nuvem.ini",
                                  "switch/rhemu/capas/*",           // Prompt V (D42-3): as capas do dono
                                  "switch/rhemu/cheats/*", "switch/rhemu/patches/*", NULL };   // Prompt 4 (D42-11)
    while (*rel == '/')
        rel++;
    for (int i = 0; dono[i]; i++)
        if (regras_casa(dono[i], rel))
            return true;
    return false;
}

bool regras_precisa_rhbt(const char *rel)
{
    while (*rel == '/')
        rel++;
    return regras_casa("payload.bin", rel) || regras_casa("bootloader/update.bin", rel) ||
           regras_casa("atmosphere/reboot_payload.bin", rel);
}

bool regras_tem_rhbt(const void *dados, size_t tam)
{
    return dados && tam >= 0x11C && memcmp((const char *)dados + 0x118, "RHBT", 4) == 0;
}

bool regras_caminho_seguro(const char *rel)
{
    if (!rel || !*rel || rel[0] == '/' || strchr(rel, '\\') || strchr(rel, ':'))
        return false;
    const char *p = rel;
    while (*p) {
        const char *fim = strchr(p, '/');
        size_t n = fim ? (size_t)(fim - p) : strlen(p);
        if ((n == 2 && p[0] == '.' && p[1] == '.') || (n == 1 && p[0] == '.') || n == 0)
            return false;
        if (!fim)
            break;
        p = fim + 1;
    }
    return true;
}
