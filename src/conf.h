// Opciones propias de ccrt que el original no tiene (filtro de escalado, salida a texthooker...).
// Se guardan aparte de savedata.bin, en $XDG_CONFIG_HOME/ccrt/ccrt.ini (o CCRT_CONF), como «clave=valor»
// (con o sin espacios alrededor del «=»). La página de opciones de ccrt es propias.c.
#pragma once

void conf_load(void);
const char *conf_get(const char *key, const char *def);   // vale hasta el próximo conf_set o conf_load
int conf_get_int(const char *key, int def);
// Guarda el archivo enseguida; solo cambia esa línea (comentarios y claves ajenas quedan). -1 si no pudo.
int conf_set(const char *key, const char *val);
int conf_set_int(const char *key, int val);
