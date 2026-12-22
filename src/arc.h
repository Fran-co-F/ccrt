// Archivos de datos de CROSS†CHANNEL FINAL COMPLETE: CPK de CRI (por ID), CRILAYLA y LZSS.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    uint64_t off;
    uint32_t size;    // bytes guardados en el CPK
    uint32_t usize;   // bytes después de descomprimir
} CpkFile;

struct PlatArchivo;

typedef struct {
    char path[1024];
    struct PlatArchivo *fp;
    CpkFile *files;   // indexado por ID
    int nfiles;
} Cpk;

int cpk_open(Cpk *c, const char *path);
void cpk_close(Cpk *c);
// Devuelve el archivo `id` ya descomprimido (malloc; liberar con free). NULL si no existe.
uint8_t *cpk_read(const Cpk *c, int id, size_t *len);

uint8_t *crilayla_decompress(const uint8_t *src, size_t n, size_t *out_len);
// LZSS clásico (N=4096, r=0xFEE, buffer en 0) precedido por u32 con el tamaño final.
uint8_t *lzss_decompress(const uint8_t *src, size_t n, size_t *out_len);
uint8_t *read_file(const char *path, size_t *len);
