// RH-Emu — a FPU do 68040 que o Musashi inclui e o 68000 não tem (D-374; ver softfloat/softfloat.h).
#include "softfloat/softfloat.h"
int8_t float_rounding_mode = 0;
floatx80 rhemu_sem_fpu(void) { floatx80 z = {0, 0}; return z; }
flag floatx80_is_nan(floatx80 a) { (void)a; return 0; }
