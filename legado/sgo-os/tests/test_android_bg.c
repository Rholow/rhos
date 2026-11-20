/* Test harness for src/sgo_android_bg.h (tests/test_android_bg.sh):
 *   test_android_bg veth <pid>                 veth pair into the netns of <pid>
 *   test_android_bg freeze <base> <pid> 1|0    join <pid> to <base>/sgo-android and freeze/thaw it */
#include <stdlib.h>
#include "sgo_android_bg.h"

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "veth")) {
        if (rhos_veth((pid_t)atoi(argv[2]))) { perror("rhos_veth"); return 1; }
        return 0;
    }
    if (argc == 5 && !strcmp(argv[1], "freeze")) {
        rhos_freezer_base = argv[2];
        if (rhos_freezer_join((pid_t)atoi(argv[3]))) { perror("rhos_freezer_join"); return 1; }
        if (rhos_freezer(atoi(argv[4]))) { perror("rhos_freezer"); return 1; }
        return 0;
    }
    fprintf(stderr, "uso: veth <pid> | freeze <base> <pid> 1|0\n");
    return 64;
}
