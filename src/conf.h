// Opciones propias de ccrt que el original no tiene (filtro de escalado, salida a texthooker...).
// Se guardan aparte de savedata.bin, en $XDG_CONFIG_HOME/ccrt/ccrt.ini (o CCRT_CONF), como «clave=valor».
#pragma once

void conf_load(void);
const char *conf_get(const char *key, const char *def);
int conf_get_int(const char *key, int def);
void conf_set(const char *key, const char *val);   // guarda el archivo enseguida
