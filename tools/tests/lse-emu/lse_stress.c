/*
 * RhOS: teste de estresse do LSE-Emu (atômicos ARMv8.1 emulados num ARMv8.0 / Cortex-A57).
 *
 * Compilado com -march=armv8.1-a -mno-outline-atomics, então o compilador emite LSE
 * direto (ldaddal, casal, swpal, ldset, ldclr, ldeor). Num A57 de verdade isso é SIGILL;
 * com LSE-Emu precisa dar o MESMO resultado que atômicos de hardware, inclusive com
 * várias threads disputando a mesma linha de cache.
 *
 * Saída: "OK ..." e código 0; "FALHA ..." e código 1.
 */
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef THREADS
#define THREADS 4
#endif
static long ITER = 200000;

static _Atomic uint64_t c_add;      /* ldaddal */
static _Atomic uint64_t c_cas;      /* casal (laço de CAS) */
static _Atomic uint32_t c_add32;    /* ldaddal w */
static _Atomic uint64_t bits_or;    /* ldsetal */
static _Atomic uint64_t bits_and;   /* ldclral */
static _Atomic uint64_t x_xor;      /* ldeoral */
static _Atomic uint64_t token;      /* swpal: troca exclusiva */
static _Atomic uint64_t swaps_ok;

static void *worker(void *arg)
{
	long id = (long)arg;
	for (long i = 0; i < ITER; i++) {
		atomic_fetch_add(&c_add, 1);
		atomic_fetch_add(&c_add32, 1);
		uint64_t old = atomic_load(&c_cas);
		while (!atomic_compare_exchange_weak(&c_cas, &old, old + 1))
			;
		atomic_fetch_xor(&x_xor, (uint64_t)1 << (id * 8));
		/* troca: cada thread põe seu id e conta quando pegou de volta um valor válido */
		uint64_t prev = atomic_exchange(&token, (uint64_t)id + 1);
		if (prev <= THREADS)
			atomic_fetch_add(&swaps_ok, 1);
	}
	atomic_fetch_or(&bits_or, (uint64_t)1 << id);
	atomic_fetch_and(&bits_and, ~((uint64_t)1 << id));
	return NULL;
}

int main(int argc, char **argv)
{
	if (argc > 1) ITER = atol(argv[1]);
	pthread_t t[THREADS];
	bits_and = (1u << THREADS) - 1;
	for (long i = 0; i < THREADS; i++) pthread_create(&t[i], NULL, worker, (void *)i);
	for (int i = 0; i < THREADS; i++) pthread_join(t[i], NULL);

	uint64_t want = (uint64_t)THREADS * ITER;
	/* cada thread inverte seu byte ITER vezes: par -> 0, ímpar -> 1 em cada bit */
	uint64_t want_xor = 0;
	if (ITER % 2) for (int i = 0; i < THREADS; i++) want_xor |= (uint64_t)1 << (i * 8);
	int ok = c_add == want && c_cas == want && c_add32 == (uint32_t)want &&
		 bits_or == (1u << THREADS) - 1 && bits_and == 0 && x_xor == want_xor &&
		 swaps_ok == want;
	printf("%s add=%llu cas=%llu add32=%u or=%llx and=%llx xor=%llx swp=%llu (esperado %llu)\n",
	       ok ? "OK" : "FALHA",
	       (unsigned long long)c_add, (unsigned long long)c_cas, (unsigned)c_add32,
	       (unsigned long long)bits_or, (unsigned long long)bits_and,
	       (unsigned long long)x_xor, (unsigned long long)swaps_ok,
	       (unsigned long long)want);
	return ok ? 0 : 1;
}
