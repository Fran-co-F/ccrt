#include "letras.h"

#include <stdio.h>

#include "conf.h"

static int nitido = 1, tam = LETRAS_TAM_MIN;

static int acotar(int v) { return v < LETRAS_TAM_MIN ? LETRAS_TAM_MIN : v > LETRAS_TAM_MAX ? LETRAS_TAM_MAX : v; }

void letras_init(void)
{
    nitido = conf_get_int("texto_nitido", 1) != 0;
    tam = acotar(conf_get_int("tam_texto", LETRAS_TAM_MIN));
}

int letras_nitido(void) { return nitido; }

void letras_aplicar_nitido(int si) { nitido = si != 0; }

void letras_poner_nitido(int si)
{
    letras_aplicar_nitido(si);
    conf_set("texto_nitido", nitido ? "1" : "0");
}

int letras_tam(void) { return tam; }

void letras_aplicar_tam(int por_ciento) { tam = acotar(por_ciento); }

void letras_poner_tam(int por_ciento)
{
    char v[16];
    letras_aplicar_tam(por_ciento);
    snprintf(v, sizeof v, "%d", tam);
    conf_set("tam_texto", v);
}
