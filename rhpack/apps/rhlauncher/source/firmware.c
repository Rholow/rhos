// RH Updater — Parte B: firmware da emuNAND sem refazer a emuNAND.
//
// O RH Boot copia o firmware da própria NAND original (nunca baixado) para
// switch/rh-launcher/firmware/ e grava firmware.ini; aqui ele é instalado na emuNAND pelo
// serviço ams:su do Atmosphère, com a mesma sequência do Daybreak (GPLv2, Atmosphère-NX):
// GetUpdateInformation -> ValidateUpdate -> SetupUpdate -> RequestPrepareUpdate ->
// (progresso) -> HasPreparedUpdate -> ApplyPreparedUpdate. Sem reset: é o "Preserve settings".
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef RHL_TESTE_PC
#include <switch.h>
#include "amssu.h"
#else
#include <unistd.h>
#endif

#include "config.h"
#include "firmware.h"
#include "registro.h"
#include "regras.h"
#include "util.h"

#define TAREFA_BUFFER 0x100000   // UpdateTaskBufferSize do Daybreak (1 MiB)

static void ler_ini(const char *rel, const char *secao_quer, void (*cada)(void *, const char *, const char *), void *ctx)
{
    char p[512];
    util_sd(p, sizeof p, rel);
    char *t = util_ler(p, NULL, 64 * 1024);
    if (!t)
        return;
    char secao[64] = "";
    char *salvo = NULL;
    for (char *l = strtok_r(t, "\n", &salvo); l; l = strtok_r(NULL, "\n", &salvo)) {
        char *k, *v;
        if (util_ini_linha(l, &k, &v, secao, sizeof secao) && !strcmp(secao, secao_quer))
            cada(ctx, k, v);
    }
    free(t);
}

static void cada_sysnand(void *ctx, const char *k, const char *v)
{
    SysNand *s = ctx;
    s->existe = true;
    if (!strcmp(k, "versao"))
        snprintf(s->versao, sizeof s->versao, "%s", v);
    else if (!strcmp(k, "pkg1"))
        snprintf(s->pkg1, sizeof s->pkg1, "%s", v);
    else if (!strcmp(k, "rhboot_suporta"))
        s->rhboot_suporta = !strcmp(v, "1");
    else if (!strcmp(k, "rhboot_pkg1_max"))
        snprintf(s->pkg1_max, sizeof s->pkg1_max, "%s", v);
    else if (!strcmp(k, "erro"))
        snprintf(s->erro, sizeof s->erro, "%s", v);
}

void fw_ler_sysnand(SysNand *s)
{
    memset(s, 0, sizeof *s);
    ler_ini(RHL_SYSNAND, "nand_original", cada_sysnand, s);
    s->num = util_fw_num(s->versao);
    if (!s->num)
        s->versao[0] = '\0';
}

static void cada_copiado(void *ctx, const char *k, const char *v)
{
    FwCopiado *f = ctx;
    f->existe = true;
    if (!strcmp(k, "versao"))
        snprintf(f->versao, sizeof f->versao, "%s", v);
    else if (!strcmp(k, "emunand_antes"))
        snprintf(f->emunand_antes, sizeof f->emunand_antes, "%s", v);
    else if (!strcmp(k, "bytes"))
        f->bytes = strtoull(v, NULL, 10);
    else if (!strcmp(k, "arquivos"))
        f->arquivos = atoi(v);
}

void fw_ler_copiado(FwCopiado *f)
{
    memset(f, 0, sizeof *f);
    ler_ini(RHL_FW_INI, "firmware", cada_copiado, f);
    f->num = util_fw_num(f->versao);
    if (!f->num)
        f->existe = false;
    char p[512];
    util_sd(p, sizeof p, RHL_FW_PASTA);
    DIR *d = opendir(p);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)))
            if (regras_casa("*.cnmt.nca", e->d_name))
                f->pasta_ok = true;
        closedir(d);
    }
}

bool fw_gravar_pedido(void)
{
    static const char txt[] =
        "# Pedido de cópia do firmware para a emuNAND (criado pelo RH Updater).\n"
        "# O RH Boot lê no próximo boot, copia o firmware da NAND original e apaga este arquivo.\n"
        "[pedido]\n"
        "acao=copiar-firmware\n"
        "origem=rh-updater\n";
    char p[512];
    util_sd(p, sizeof p, RHL_FW_PEDIDO);
    bool ok = util_gravar(p, txt, sizeof txt - 1);
    registro("pedido de cópia do firmware %s", ok ? "gravado" : "NÃO gravado");
    return ok;
}

bool fw_apagar_copiado(void)
{
    char p[512], q[512];
    util_sd(p, sizeof p, RHL_FW_PASTA);
    util_sd(q, sizeof q, RHL_FW_INI);
    bool ok = util_apagar_tudo(p);
    remove(q);
    registro("firmware copiado apagado%s", ok ? "" : " (com erro)");
    return ok;
}

#ifdef RHL_TESTE_PC
// No PC: confere a pasta e simula o progresso (o ams:su só existe no console).
bool fw_instalar(const FwCopiado *f, FwProgresso cb, void *ctx, char *erro, size_t tam_erro)
{
    if (!f->existe || !f->pasta_ok) {
        snprintf(erro, tam_erro, "O firmware copiado não está completo no microSD");
        return false;
    }
    for (int i = 0; i <= 10; i++) {
        cb(ctx, "Instalando o firmware na emuNAND", (uint64_t)i * f->bytes / 10, f->bytes);
        usleep(20000);
    }
    const char *marca = getenv("RHL_FW_INSTALADO");
    if (marca) {
        FILE *m = fopen(marca, "w");
        if (m) {
            fprintf(m, "%s\n", f->versao);
            fclose(m);
        }
    }
    registro("firmware %s instalado (teste no PC)", f->versao);
    return true;
}
#else
// O driver exFAT é o título de sistema 010000000000081B (instalado na NAND do sistema).
static bool emunand_tem_exfat(void)
{
    bool tem = false;
    if (R_FAILED(ncmInitialize()))
        return false;
    NcmContentMetaDatabase db;
    if (R_SUCCEEDED(ncmOpenContentMetaDatabase(&db, NcmStorageId_BuiltInSystem))) {
        NcmContentMetaKey k;
        tem = R_SUCCEEDED(ncmContentMetaDatabaseGetLatestContentMetaKey(&db, &k, 0x010000000000081BULL));
        ncmContentMetaDatabaseClose(&db);
    }
    ncmExit();
    registro("emuNAND %s o driver exFAT", tem ? "tem" : "não tem");
    return tem;
}

bool fw_instalar(const FwCopiado *f, FwProgresso cb, void *ctx, char *erro, size_t tam_erro)
{
    const char *caminho = RHL_FW_PASTA "/";   // ams:su lê do microSD: "/switch/rh-launcher/firmware/"
    if (!f->existe || !f->pasta_ok) {
        snprintf(erro, tam_erro, "O firmware copiado não está completo no microSD");
        return false;
    }
    Result rc = amssuInitialize();
    if (R_FAILED(rc)) {
        registro_erro("amssuInitialize", rc);
        snprintf(erro, tam_erro, "O Atmosphère não respondeu (ams:su, 0x%X)", rc);
        return false;
    }
    bool ok = false;
    AsyncResult tarefa;
    bool tem_tarefa = false;

    cb(ctx, "Conferindo o firmware copiado", 0, 0);
    AmsSuUpdateInformation info;
    memset(&info, 0, sizeof info);
    rc = amssuGetUpdateInformation(&info, caminho);
    if (R_FAILED(rc)) {
        registro_erro("amssuGetUpdateInformation", rc);
        snprintf(erro, tam_erro, "Não consegui ler o firmware copiado (0x%X)", rc);
        goto fim;
    }
    if ((info.version & 0xFFFF0000u) != (f->num & 0xFFFF0000u)) {
        char v[16];
        util_fw_txt(info.version, v, sizeof v);
        snprintf(erro, tam_erro, "A pasta tem o firmware %s, não o %s do firmware.ini", v, f->versao);
        goto fim;
    }
    AmsSuUpdateValidationInfo val;
    memset(&val, 0, sizeof val);
    rc = amssuValidateUpdate(&val, caminho);
    if (R_FAILED(rc) || R_FAILED(val.result)) {
        registro("ERRO amssuValidateUpdate: rc 0x%X, result 0x%X", rc, val.result);
        snprintf(erro, tam_erro, "O firmware copiado não passou na conferência (0x%X)",
                 R_FAILED(rc) ? rc : val.result);
        goto fim;
    }
    // exFAT (E5-10): instala com o driver exFAT quando a cópia tem. Se a emuNAND já tem o driver
    // (o microSD pode ser exFAT) e a cópia não, recusa: sem ele o microSD exFAT pararia de abrir.
    bool exfat = info.exfat_supported && R_SUCCEEDED(val.exfat_result);
    if (!exfat && emunand_tem_exfat()) {
        registro("ERRO firmware sem exFAT (suporte %d, result 0x%X) e a emuNAND tem exFAT",
                 info.exfat_supported, val.exfat_result);
        snprintf(erro, tam_erro, "A emuNAND usa exFAT e o firmware copiado não tem o driver exFAT: "
                 "nada foi instalado");
        goto fim;
    }
    cb(ctx, "Preparando a instalação", 0, 0);
    rc = amssuSetupUpdate(NULL, TAREFA_BUFFER, caminho, exfat);
    if (R_FAILED(rc)) {
        registro_erro("amssuSetupUpdate", rc);
        snprintf(erro, tam_erro, "Não consegui preparar a instalação (0x%X)", rc);
        goto fim;
    }
    rc = amssuRequestPrepareUpdate(&tarefa);
    if (R_FAILED(rc)) {
        registro_erro("amssuRequestPrepareUpdate", rc);
        snprintf(erro, tam_erro, "Não consegui começar a instalação (0x%X)", rc);
        goto fim;
    }
    tem_tarefa = true;
    while (true) {
        NsSystemUpdateProgress pr;
        memset(&pr, 0, sizeof pr);
        if (R_SUCCEEDED(amssuGetPrepareUpdateProgress(&pr)) && pr.total_size > 0)
            cb(ctx, "Instalando o firmware na emuNAND", (uint64_t)pr.current_size, (uint64_t)pr.total_size);
        bool pronto = false;
        rc = amssuHasPreparedUpdate(&pronto);
        if (R_FAILED(rc)) {
            registro_erro("amssuHasPreparedUpdate", rc);
            snprintf(erro, tam_erro, "Erro durante a instalação (0x%X)", rc);
            goto fim;
        }
        if (pronto)
            break;
        // A tarefa terminou sem preparar = erro.
        if (R_SUCCEEDED(asyncResultWait(&tarefa, 0))) {
            rc = asyncResultGet(&tarefa);
            if (R_FAILED(rc)) {
                registro_erro("preparo do firmware", rc);
                snprintf(erro, tam_erro, "A instalação falhou (0x%X): nada foi trocado", rc);
                goto fim;
            }
        }
        svcSleepThread(100000000ULL);
    }
    rc = asyncResultGet(&tarefa);
    if (R_FAILED(rc)) {
        registro_erro("preparo do firmware (fim)", rc);
        snprintf(erro, tam_erro, "A instalação falhou (0x%X): nada foi trocado", rc);
        goto fim;
    }
    cb(ctx, "Aplicando o firmware", 1, 1);
    rc = amssuApplyPreparedUpdate();
    if (R_FAILED(rc)) {
        registro_erro("amssuApplyPreparedUpdate", rc);
        snprintf(erro, tam_erro, "Não consegui aplicar o firmware (0x%X)", rc);
        goto fim;
    }
    registro("firmware %s instalado na emuNAND (exFAT %d)", f->versao, exfat);
    ok = true;
fim:
    if (tem_tarefa)
        asyncResultClose(&tarefa);
    amssuExit();
    return ok;
}
#endif
