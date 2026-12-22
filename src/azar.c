#include "azar.h"

static uint32_t estado = 1;   // sin srand, el CRT de MSVC arranca en 1

void azar_semilla(uint32_t s) { estado = s; }

// 0x4899cf..0x4899e0: x = x * 0x343fd + 0x269ec3; devuelve (x >> 16) & 0x7fff
int azar(void)
{
    estado = estado * 0x343fdu + 0x269ec3u;
    return (int)((estado >> 16) & 0x7fff);
}
