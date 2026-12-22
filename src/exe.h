// Datos que sólo están en cc.exe (tablas de nombres y hitboxes), leídos del PE del juego.
#pragma once
#include <stddef.h>
#include <stdint.h>

int exe_open(const char *path);
// Puntero dentro del PE para una VA con al menos `need` bytes disponibles; NULL si no existe.
const uint8_t *exe_ptr(uint32_t va, size_t need);
// Cadena C en una VA fija de cc.exe; NULL si no existe.
const char *exe_str(uint32_t va);
// Entrada i de una tabla de punteros a strings (VA de cc.exe); NULL si no existe.
const char *exe_str_table(uint32_t table_va, int i);
// Tabla de rectángulos del mouse (FUN_00410970, entradas de 0x18 bytes: +8 x, +12 y, +16 w, +20 h).
// Devuelve el índice que contiene (mx, my) o -1.
int exe_hitbox(uint32_t table_va, int count, float mx, float my);
int exe_hitbox_at(uint32_t table_va, int idx, float mx, float my);
