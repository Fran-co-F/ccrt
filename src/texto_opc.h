// Extra de ccrt: las dos opciones del dibujo del texto que cambia la página de opciones (propias.c).
// RELLENO: acá solo están las funciones que llama la página; el dibujo lo hace otra rama, que reemplaza
// texto_opc.c por el suyo. La página guarda las claves en ccrt.ini; leerlas al arrancar es del dibujo.
#pragma once

void texto_nitido_poner(int si);        // «texto_nitido»: 1 de fábrica
void texto_tam_poner(int porciento);    // «tam_texto»: 100 (de fábrica) a 150
