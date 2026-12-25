#include "letras.h"

#include "conf.h"

static int nitido = 1;

void letras_init(void)
{
    nitido = conf_get_int("texto_nitido", 1) != 0;
}

int letras_nitido(void) { return nitido; }

void letras_poner_nitido(int si)
{
    nitido = si != 0;
    conf_set("texto_nitido", nitido ? "1" : "0");
}
