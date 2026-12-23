// Incluído antes de cada arquivo do simulador: usa a libc do PC no lugar do bdk/mem/heap.h.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#define _HEAP_H_
typedef struct _heap { void *a, *b, *c; } heap_t;
void *zalloc(size_t tam);
