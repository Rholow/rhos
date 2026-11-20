#ifndef SGO_QR_H
#define SGO_QR_H
#include <stdint.h>
#define QR_MAX 37
/* Encodes text (byte mode, level L, versions 1-5). out: size*size modules, 1 = dark. Returns 0 or -1 if too long. */
int qr_encode(const char *text, uint8_t *out, int *size);
#endif
