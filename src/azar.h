// Números al azar como el original: el rand() del CRT de MSVC (0x4899c5), con la semilla de srand
// (0x4899b3). Igual en todas las plataformas, a diferencia del rand() de cada libc.
#pragma once
#include <stdint.h>

void azar_semilla(uint32_t s);
int azar(void);   // 0..0x7fff
