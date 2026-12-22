# Opcodes que faltaban en ccrt (histórico)

**Resuelto**: desde el 2026-12-22 están todos implementados (`tools/cobertura.sh`: 0 opcodes sin
implementar, 353 de 353 escenas). Queda como referencia de la semántica de cada uno.

Inventario del 2026-12-22: los opcodes que usa `sn.bin` y `step()` en `src/vm.c` no implementa. Las
direcciones son de `cc.exe`, con las tablas `0x4c7bc0` (juego) y `0x4c8078` (carga / replay); los
números de usos salen de `cc-tools/salida/guion.txt`. Lo que no se pudo confirmar en el código dice
**sin confirmar**.

Ya cubiertos: los 66 opcodes restantes, las transiciones del op 2d (0–4, 37 y 41–49, todas las que usa
el guion) y los subcomandos del op 39 que usa el guion.

## Importantes (se ven al jugar)

### 51: fundido de opacidad de una capa (47 usos), FUN_0042a040
Operandos: `capa, ms, alfa`. La capa es la de 0x30 bytes en 0x69827f8 (`Slot`); alfa es el byte +0x28
(`rgba[0]` en ccrt).
- `ms == 0`: `rgba[0] = alfa` ya.
- Si no: guarda origen = `rgba[0]`, destino = alfa, `n = |ms| * 60 / 1000` cuadros, contador 0, activo.
- Cada cuadro (FUN_00437240): `cont++; rgba[0] = origen + (destino - origen) * cont / n` (enteros);
  con `cont >= n`, inactivo.
- En la carga (tabla de replay, FUN_0042a0c0): `rgba[0] = alfa` directo, sin animar.

### 6c: animación de posición, escala y opacidad de una capa (47 usos), FUN_0042a130
Operandos: `capa, ms, x, y, rot, escala, alfa, curva`.
- Origen: x (+0x0c), y (+0x0e), `rot[2]` (+0x0a), sx (+0x10), alfa (+0x28).
- `ms == 0`: x, y; `rot[2] = rot & 0xfff`; `sx = sy = escala`; `rgba[0] = alfa`.
- Si no: activo, contador 0. Cada cuadro (FUN_004373c0):
  - `cont++`; `t = (cont * 1000 / 60.0) / ms`.
  - Si `t >= 1`: `f = 1` e inactivo. Si no, según la curva:
    - `curva < 0`: `f = 1 - (1 - t)^(-curva)` (frena al final);
    - `curva > 0`: `f = t^curva` (arranca lento);
    - `curva == 0`: `f = t`.
  - `rot[2] = (int)(o + (d - o) * f) & 0xfff`, `sx = sy = (int)(...)`, `x`, `y = (int)(...)` (trunca),
    `rgba[0] = redondeo(...)`.
- En el guion `rot` siempre es 0 y la curva es ±2.
- Replay: FUN_0042a290.

### 43: esperar la animación de la capa (ya existe; hay que ampliarlo), 0x42a3e0
Hoy solo mira el movimiento del op 42. El original mira tres banderas: movimiento (42), opacidad (51) y
animación completa (6c).
- Ninguna activa: sigue.
- Alguna activa y el segundo operando ≠ 0: repite la instrucción (espera).
- Alguna activa y el operando = 0: apaga **las tres** sin aplicar el destino.

### 2f: espera de N cuadros que el salto no corta (78 usos), FUN_00426000
`DAT_06982a1c = n`, cede. Es como el 3c (0x426020), pero el 3c no espera si hay salto (DAT_06981b24 ≠ 0)
y el 2f sí. Cada cuadro (FUN_0042f5c0): `n--`; si quedan más de 2 y se aprieta aceptar (bit 0x1000; los
bits de entrada del original son 0 = apretado), `n = 0`.

### Efectos 3, 10, 11 y 14 del op 34 (78 + 17 + 1 + 1 usos)
Están en la tabla de FUN_004276b0. Hay trabajo a medias en `~/src/ccrt-efectos` (fx.c / fx.h).

## Menores

- **5f: punto de guardado (8 usos, escenas 1, 41, 160–162, 228, 285)**, 0x42e080. Toma `DAT_06982a24 =
  pc - 1` y salta a FUN_0043b780, que llena el bloque de 900 bytes (`slot900`) como el op 3b. Sin esto,
  un guardado en esas escenas carga desde el punto de guardado anterior.
- **86: línea con voz en el historial (31 usos, escena 23 y otras)**, 0x42efb0. Operandos: `tipo (102),
  voz, texto SJIS`. Agrega una entrada al historial (anillo de 0x400 entradas de 0x584 bytes en 0x681b880)
  con copia del `slot900`, como `log_push`.
- **33: esperar 1 cuadro (1 uso, escena 53)**, 0x427680: `a1c = 1`, `DAT_06982980 = 0`, cede.
- **3a (14 usos, escenas 0 y 11)**, FUN_00429880. Guarda una dirección del guion en DAT_067cf428 si no
  hay salto y `DAT_06981af8 == 1`. **Sin confirmar** para qué se usa.
- **4b (2 usos, escena 0)**, FUN_0042d890: escala 1 / 0.92 / 2 / 0.25 / 1.33 / 0.67 / 0.67 de una
  ventana de texto (0xd, 0x46, 0x47 u otra).
- **57 (escena 352, 1 uso)**, 0x42dd20: saca un nivel de la pila de llamadas. La escena 352 parece de
  depuración.
