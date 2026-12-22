// Genera src/cp932_tabla.h: la tabla CP932 (Shift-JIS de Microsoft) <-> Unicode tal como la convierte el
// iconv de glibc, que es lo que ccrt usaba antes. Es el estándar de Microsoft, no datos del juego.
//   cc -O2 -o /tmp/cp932_tabla tools/cp932_tabla.c && /tmp/cp932_tabla > src/cp932_tabla.h
#include <iconv.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static long a_unicode(iconv_t cd, const unsigned char *in, size_t n)
{
    uint8_t out[16];
    char *ib = (char *)in, *ob = (char *)out;
    size_t il = n, ol = sizeof out;
    iconv(cd, NULL, NULL, NULL, NULL);
    if (iconv(cd, &ib, &il, &ob, &ol) == (size_t)-1 || il || sizeof out - ol != 4) return -1;
    return out[0] | out[1] << 8 | out[2] << 16 | (long)out[3] << 24;
}

int main(void)
{
    iconv_t de = iconv_open("UTF-32LE", "CP932"), a = iconv_open("CP932", "UTF-32LE");
    if (de == (iconv_t)-1 || a == (iconv_t)-1) return 1;
    printf("// Generado por tools/cp932_tabla.c (iconv de glibc). No editar a mano.\n");
    printf("// 0xffff = sin carácter. Un byte: cp932_1[b]; dos bytes: cp932_2[lead][trail - 0x40], con lead\n");
    printf("// 0x81-0x9f -> 0..30 y 0xe0-0xfc -> 31..59. Al revés: cp932_rev, pares (Unicode, código) ordenados.\n");
    printf("#include <stdint.h>\n\nstatic const uint16_t cp932_1[256] = {");
    for (int b = 0; b < 256; b++) {
        unsigned char c = (unsigned char)b;
        long u = a_unicode(de, &c, 1);
        if (u > 0xffff) return 2;
        printf("%s0x%04lx,", b % 12 ? " " : "\n    ", u < 0 ? 0xffffL : u);
    }
    printf("\n};\n\nstatic const uint16_t cp932_2[60][189] = {\n");
    for (int l = 0; l < 60; l++) {
        int lead = l < 31 ? 0x81 + l : 0xe0 + l - 31;
        printf("    {");
        for (int t = 0x40; t <= 0xfc; t++) {
            unsigned char c[2] = {(unsigned char)lead, (unsigned char)t};
            long u = a_unicode(de, c, 2);
            if (u > 0xffff) return 3;
            printf("%s0x%04lx,", (t - 0x40) % 12 ? " " : "\n     ", u < 0 ? 0xffffL : u);
        }
        printf("},\n");
    }
    printf("};\n\nstatic const uint16_t cp932_rev[][2] = {");
    int n = 0;
    for (uint32_t cp = 1; cp <= 0xffff; cp++) {
        if (cp >= 0xd800 && cp < 0xe000) continue;
        uint8_t in[4] = {cp, cp >> 8, 0, 0}, out[8];
        char *ib = (char *)in, *ob = (char *)out;
        size_t il = 4, ol = sizeof out;
        iconv(a, NULL, NULL, NULL, NULL);
        if (iconv(a, &ib, &il, &ob, &ol) == (size_t)-1 || sizeof out - ol != 2) continue;
        printf("%s{0x%04x, 0x%02x%02x},", n % 6 ? " " : "\n    ", cp, out[0], out[1]);
        n++;
    }
    printf("\n};\n#define CP932_REV_N %d\n", n);
    return 0;
}
