#ifndef ASTEROID_FPU_H
#define ASTEROID_FPU_H

#include <stdbool.h>

/* Enable x87/SSE state and configure the processor for explicit FXSAVE
   / FXRSTOR context management. AVX/XSAVE remains disabled. */
bool asteroid_fpu_init(void);

#endif
