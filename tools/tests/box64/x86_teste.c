/* Programa x86_64 para testar o Box64 no Cortex-A57: aritmética, ponto flutuante,
 * memória e atômicos (lock xadd/cmpxchg do x86), com 4 threads. Imprime um checksum. */
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
static _Atomic long total;
static void *w(void *a) {
	(void)a;
	for (int i = 0; i < 100000; i++) atomic_fetch_add(&total, 1);
	return NULL;
}
int main(void) {
	double s = 0; unsigned long h = 1469598103934665603UL;
	for (int i = 1; i <= 200000; i++) { s += sqrt((double)i) / i; h = (h ^ (unsigned)i) * 1099511628211UL; }
	int *v = malloc(1 << 20); long acc = 0;
	for (int i = 0; i < (1 << 18); i++) { v[i] = i * 7; acc += v[i] % 13; }
	pthread_t t[4]; for (int i = 0; i < 4; i++) pthread_create(&t[i], 0, w, 0); for (int i = 0; i < 4; i++) pthread_join(t[i], 0);
	printf("s=%.6f h=%016lx acc=%ld total=%ld\n", s, h, acc, (long)total);
	free(v);
	return total == 400000 ? 0 : 1;
}
