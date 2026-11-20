#ifndef SGO_CLOCK_H
#define SGO_CLOCK_H
long sgo_clock_pmic(void);
void sgo_clock_restore(const char *data_dir, void (*log)(const char *, ...));
void sgo_clock_keeper(void);
void sgo_clock_save(void);
#endif
