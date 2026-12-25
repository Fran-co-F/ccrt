// Opciones de las letras que el original no tiene. Se guardan en ccrt.ini y valen desde el cuadro siguiente,
// sin reiniciar (docs/options.md). La página de opciones solo necesita esto.
#pragma once

void letras_init(void);          // lee ccrt.ini (después de conf_load)

// texto_nitido: las letras a la resolución de la ventana, sin pasar por el filtro de escalado. De fábrica, 1.
int letras_nitido(void);
void letras_poner_nitido(int si);
