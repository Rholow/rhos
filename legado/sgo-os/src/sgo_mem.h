#ifndef SGO_MEM_H
#define SGO_MEM_H
/* zram_mib / swap_mib: -1 = automatic, 0 = off */
void sgo_mem_setup(const char *data_dir, int persistent, long zram_mib, long swap_mib, void (*log)(const char *, ...));
/* applies the Nintendo GPU limit for the current dock state now; 1 = devfreq found and set */
int sgo_gpu_cap_now(void);
#endif
