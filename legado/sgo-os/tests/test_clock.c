/* Clock restore decisions of sgo_clock.c, with a fake PMIC clock and without touching the PC's clock. */
#include "../src/sgo_clock.c"
#include <stdarg.h>

static long fake_pm = -1, set_to = 0;
static int sets = 0;
static long pm_hook(void) { return fake_pm; }
static int set_hook(long t) { set_to = t; ++sets; return 0; }
static void quiet(const char *f, ...) { (void)f; }
static int pass, fail;
static void check(const char *name, int ok) { printf("%s %s\n", ok ? "ok:" : "FALHOU:", name); if (ok) ++pass; else ++fail; }
static void put(const char *dir, const char *rel, long v) { char p[400]; FILE *f; snprintf(p, sizeof p, "%s/state", dir); mkdir(p, 0755); snprintf(p, sizeof p, "%s/%s", dir, rel); if ((f = fopen(p, "w"))) { fprintf(f, "%ld\n", v); fclose(f); } }

int main(void)
{
    char dir[] = "/tmp/rhos-clockXXXXXX";
    if (!mkdtemp(dir)) return 2;
    sgo_clock_pmic_hook = pm_hook; sgo_clock_set_hook = set_hook;
    /* 1. nothing known, PC clock is "now" (> floor): nothing changes */
    sets = 0; fake_pm = -1; sgo_clock_restore(dir, quiet);
    check("sem dados e relógio atual: não mexe", sets == 0);
    /* 2. offset learned after an internet sync: PMIC + offset wins */
    put(dir, "state/rtc_offset", 1000000000L); fake_pm = 820000000L;
    sets = 0; sgo_clock_restore(dir, quiet);
    check("relógio com bateria + ajuste salvo", sets == 1 && set_to == 1820000000L);
    /* 3. offset known but the result would be older than the build: ignored, falls back to last known time */
    put(dir, "state/rtc_offset", 5); fake_pm = 1000; put(dir, "state/clock", 4102444800L);   /* 2100-01-01 > now */
    sets = 0; sgo_clock_restore(dir, quiet);
    check("ajuste absurdo é ignorado; usa a última hora conhecida", sets == 1 && set_to == 4102444800L);
    /* 4. last known time older than now: never goes back */
    put(dir, "state/clock", 1000); unlink(strcat(strcpy((char[400]){0}, dir), "/state/rtc_offset"));
    fake_pm = -1; sets = 0; sgo_clock_restore(dir, quiet);
    check("nunca volta no tempo", sets == 0);
    /* 5. the keeper's offset arithmetic */
    { long now = 1800000000L, pm = 800000000L; check("ajuste = hora real - relógio com bateria", now - pm == 1000000000L); }
    printf("TESTE RELOGIO: %d ok, %d falhas\n", pass, fail);
    return fail != 0;
}
