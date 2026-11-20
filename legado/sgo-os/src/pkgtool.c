/* sgo-pkg: command line front-end of the SGO package manager. */
#include "sgo_pkg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    char err[200] = "";
    const char *root = getenv("SGO_ROOT") ? getenv("SGO_ROOT") : "/sgo/data";
    if (argc == 3 && !strcmp(argv[1], "validate")) {
        SgoPkg p;
        if (sgo_pkg_load(argv[2], &p, err, sizeof err)) { printf("INVALIDO: %s\n", err); return 1; }
        printf("OK id=%s version=%s files=%d sha256=%s\n", p.id, p.version, p.nfiles, p.sha);
        sgo_pkg_free(&p);
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "install")) {
        SgoPkg p;
        if (sgo_pkg_load(argv[2], &p, err, sizeof err)) { printf("INVALIDO: %s\n", err); return 1; }
        if (sgo_pkg_install(&p, root, err, sizeof err)) { printf("FALHA: %s\n", err); sgo_pkg_free(&p); return 2; }
        printf("INSTALADO %s %s\n", p.id, p.version);
        sgo_pkg_free(&p);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "list")) {
        static SgoApp apps[64];
        int n = sgo_app_list(root, apps, 64);
        for (int i = 0; i < n; ++i) printf("%s\t%s\t%s\t%ld\t%s\n", apps[i].id, apps[i].version, apps[i].name, apps[i].bytes, apps[i].entry);
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "remove")) {
        if (sgo_app_remove(root, argv[2], err, sizeof err)) { printf("FALHA: %s\n", err); return 2; }
        printf("REMOVIDO %s\n", argv[2]);
        return 0;
    }
    fprintf(stderr, "uso: sgo-pkg validate|install ARQ.sgo | list | remove ID   (raiz: $SGO_ROOT)\n");
    return 64;
}
