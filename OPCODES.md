# Opcodes ccrt was missing (historical)

**Resolved**: since 2026-12-22 all of them are implemented (`tools/cobertura.sh`: 0 unimplemented
opcodes, 353 of 353 scenes). This page stays as a reference for what each one does.

Inventory from 2026-12-22: the opcodes `sn.bin` uses that `step()` in `src/vm.c` didn't implement.
Addresses are from `cc.exe`, with the tables `0x4c7bc0` (game) and `0x4c8078` (load / replay); use counts
come from `cc-tools/salida/guion.txt`. Whatever couldn't be confirmed in the code says **unconfirmed**.

Already covered then: the other 66 opcodes, the op 2d transitions (0–4, 37 and 41–49, every one the
script uses) and the op 39 subcommands the script uses.

## Important (visible while playing)

### 51: opacity fade of a layer (47 uses), FUN_0042a040
Operands: `layer, ms, alpha`. The layer is the 0x30-byte one at 0x69827f8 (`Slot`); alpha is byte +0x28
(`rgba[0]` in ccrt).
- `ms == 0`: `rgba[0] = alpha` right away.
- Otherwise: stores source = `rgba[0]`, target = alpha, `n = |ms| * 60 / 1000` frames, counter 0, active.
- Each frame (FUN_00437240): `cnt++; rgba[0] = source + (target - source) * cnt / n` (integers); once
  `cnt >= n`, inactive.
- On load (replay table, FUN_0042a0c0): `rgba[0] = alpha` directly, no animation.

### 6c: position, scale and opacity animation of a layer (47 uses), FUN_0042a130
Operands: `layer, ms, x, y, rot, scale, alpha, curve`.
- Source: x (+0x0c), y (+0x0e), `rot[2]` (+0x0a), sx (+0x10), alpha (+0x28).
- `ms == 0`: x, y; `rot[2] = rot & 0xfff`; `sx = sy = scale`; `rgba[0] = alpha`.
- Otherwise: active, counter 0. Each frame (FUN_004373c0):
  - `cnt++`; `t = (cnt * 1000 / 60.0) / ms`.
  - If `t >= 1`: `f = 1` and inactive. Otherwise, by curve:
    - `curve < 0`: `f = 1 - (1 - t)^(-curve)` (eases out);
    - `curve > 0`: `f = t^curve` (eases in);
    - `curve == 0`: `f = t`.
  - `rot[2] = (int)(o + (d - o) * f) & 0xfff`, `sx = sy = (int)(...)`, `x`, `y = (int)(...)` (truncated),
    `rgba[0] = round(...)`.
- In the script `rot` is always 0 and the curve is ±2.
- Replay: FUN_0042a290.

### 43: wait for the layer animation (existed; needed extending), 0x42a3e0
It only looked at the op 42 movement. The original checks three flags: movement (42), opacity (51) and
full animation (6c).
- None active: continue.
- Some active and the second operand ≠ 0: repeat the instruction (wait).
- Some active and the operand = 0: turn **all three** off without applying the target.

### 2f: wait N frames that skipping doesn't cut (78 uses), FUN_00426000
`DAT_06982a1c = n`, yields. Like 3c (0x426020), but 3c doesn't wait while skipping (DAT_06981b24 ≠ 0)
and 2f does. Each frame (FUN_0042f5c0): `n--`; if more than 2 remain and accept is pressed (bit 0x1000;
the original's input bits are 0 = pressed), `n = 0`.

### Effects 3, 10, 11 and 14 of op 34 (78 + 17 + 1 + 1 uses)
In the FUN_004276b0 table.

## Minor

- **5f: save point (8 uses, scenes 1, 41, 160–162, 228, 285)**, 0x42e080. Takes `DAT_06982a24 = pc - 1`
  and jumps to FUN_0043b780, which fills the 900-byte block (`slot900`) like op 3b. Without it, a save in
  those scenes loads from the previous save point.
- **86: voiced line in the backlog (31 uses, scene 23 and others)**, 0x42efb0. Operands: `type (102),
  voice, SJIS text`. Adds a backlog entry (ring of 0x400 entries of 0x584 bytes at 0x681b880) with a copy
  of `slot900`, like `log_push`.
- **33: wait 1 frame (1 use, scene 53)**, 0x427680: `a1c = 1`, `DAT_06982980 = 0`, yields.
- **3a (14 uses, scenes 0 and 11)**, FUN_00429880. Stores a script address in DAT_067cf428 when not
  skipping and `DAT_06981af8 == 1`. **Unconfirmed** what it's for.
- **4b (2 uses, scene 0)**, FUN_0042d890: scale 1 / 0.92 / 2 / 0.25 / 1.33 / 0.67 / 0.67 of a text window
  (0xd, 0x46, 0x47 or another).
- **57 (scene 352, 1 use)**, 0x42dd20: pops one level off the call stack. Scene 352 looks like a debug
  scene.
