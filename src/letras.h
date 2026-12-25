// Opciones de las letras que el original no tiene (docs/options.md). Valen desde el cuadro siguiente, sin
// reiniciar. letras_aplicar_* no toca ccrt.ini (la página de opciones: probar y cancelar); letras_poner_*, además,
// lo guarda. Volver al valor de antes deja la pantalla como estaba.
#pragma once

void letras_init(void);          // lee ccrt.ini (después de conf_load)

// texto_nitido: las letras a la resolución de la ventana, sin pasar por el filtro de escalado. De fábrica, 1.
int letras_nitido(void);
void letras_aplicar_nitido(int si);
void letras_poner_nitido(int si);

// tam_texto: el tamaño del diálogo y de las opciones de una elección, en % del original (100 a 150; en el menú,
// 100, 115, 130 y 150). La página abierta se vuelve a componer. De fábrica, 100.
#define LETRAS_TAM_MIN 100
#define LETRAS_TAM_MAX 150
int letras_tam(void);
void letras_aplicar_tam(int por_ciento);
void letras_poner_tam(int por_ciento);
