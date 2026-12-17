// RH Updater — zips das releases (minizip). Cada arquivo é conferido pelo CRC do próprio zip.
#include <minizip/unzip.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "registro.h"
#include "util.h"
#include "zipx.h"

#define BUF_TAM (256 * 1024)

bool zipx_listar(const char *zip, ZipCada cb, void *ctx, char *erro, size_t tam_erro)
{
    unzFile z = unzOpen64(zip);
    if (!z) {
        snprintf(erro, tam_erro, "O zip baixado está corrompido");
        return false;
    }
    bool ok = true;
    int r = unzGoToFirstFile(z);
    while (r == UNZ_OK) {
        unz_file_info64 info;
        char nome[1024];
        if (unzGetCurrentFileInfo64(z, &info, nome, sizeof nome, NULL, 0, NULL, 0) != UNZ_OK) {
            snprintf(erro, tam_erro, "O zip baixado está corrompido");
            ok = false;
            break;
        }
        size_t n = strlen(nome);
        bool pasta = n && nome[n - 1] == '/';
        if (!cb(ctx, nome, info.uncompressed_size, pasta)) {
            ok = false;
            break;
        }
        r = unzGoToNextFile(z);
    }
    if (ok && r != UNZ_END_OF_LIST_OF_FILE) {
        snprintf(erro, tam_erro, "O zip baixado está corrompido");
        ok = false;
    }
    unzClose(z);
    return ok;
}

bool zipx_extrair(const char *zip, ZipDestino destino, ZipProgresso prog, void *ctx, uint64_t total,
                  char *erro, size_t tam_erro)
{
    unzFile z = unzOpen64(zip);
    if (!z) {
        snprintf(erro, tam_erro, "O zip baixado está corrompido");
        return false;
    }
    char *buf = malloc(BUF_TAM);
    if (!buf) {
        unzClose(z);
        snprintf(erro, tam_erro, "Sem memória para extrair");
        return false;
    }
    bool ok = true;
    uint64_t feito = 0;
    int r = unzGoToFirstFile(z);
    while (ok && r == UNZ_OK) {
        unz_file_info64 info;
        char nome[1024], dest[1024];
        if (unzGetCurrentFileInfo64(z, &info, nome, sizeof nome, NULL, 0, NULL, 0) != UNZ_OK) {
            snprintf(erro, tam_erro, "O zip baixado está corrompido");
            ok = false;
            break;
        }
        size_t n = strlen(nome);
        if (n && nome[n - 1] != '/' && destino(ctx, nome, dest, sizeof dest)) {
            util_criar_pastas_de(dest);
            FILE *f = fopen(dest, "wb");
            if (!f || unzOpenCurrentFile(z) != UNZ_OK) {
                if (f)
                    fclose(f);
                snprintf(erro, tam_erro, "Não consegui extrair %s", nome);
                ok = false;
                break;
            }
            int lidos;
            while ((lidos = unzReadCurrentFile(z, buf, BUF_TAM)) > 0) {
                if (fwrite(buf, 1, (size_t)lidos, f) != (size_t)lidos) {
                    snprintf(erro, tam_erro, "Erro ao gravar no microSD (cheio?)");
                    ok = false;
                    break;
                }
                feito += (uint64_t)lidos;
                if (prog)
                    prog(ctx, feito, total);
            }
            if (ok && lidos < 0) {
                snprintf(erro, tam_erro, "O zip baixado está corrompido (%s)", nome);
                ok = false;
            }
            if (fclose(f) != 0 && ok) {
                snprintf(erro, tam_erro, "Erro ao gravar no microSD (cheio?)");
                ok = false;
            }
            int crc = unzCloseCurrentFile(z);
            if (ok && crc != UNZ_OK) {
                snprintf(erro, tam_erro, "O zip baixado está corrompido (CRC de %s)", nome);
                ok = false;
            }
            if (!ok)
                remove(dest);
        }
        if (ok)
            r = unzGoToNextFile(z);
    }
    if (ok && r != UNZ_END_OF_LIST_OF_FILE) {
        snprintf(erro, tam_erro, "O zip baixado está corrompido");
        ok = false;
    }
    free(buf);
    unzClose(z);
    if (!ok)
        registro("zip %s: %s", zip, erro);
    return ok;
}
