# CROSS†CHANNEL opcodes

The script instructions of **CROSS†CHANNEL ～FINAL COMPLETE～** (WillPlus engine), as understood from `cc.exe` and compared with the
running game. Addresses are those of the original functions, so every statement here can be looked up. Operands are written the way
[`tools/ccscript.py`](mods.md#editing-the-script) writes them. For worked examples, see
[Changing more than the text](mods.md#changing-more-than-the-text).

- [The script file](#the-script-file)
- [Operands and variables](#operands-and-variables)
- [How instructions run](#how-instructions-run)
- [All opcodes](#all-opcodes)
- Reference: [flow](#flow), [variables](#variables), [layers](#layers), [animation](#animation), [transitions](#transitions),
  [screen effects](#screen-effects), [text](#text), [choices](#choices), [sound](#sound), [waits](#waits), [system](#system)
- [Not implemented](#not-implemented)

**Status.** The table in `cc.exe` has 145 entries, `00` to `90`. 11 are empty, so there are 134 opcodes. The script uses 73 of
them in 734,085 instructions, and all 73 are implemented in ccrt (`step` in `src/vm.c`), with 9 more it never uses. ccrt skips the
other 52 and says so with `-v`. What is not known is marked *unknown*.

The empty entries are `0f 3f 40 67 76 84 87 88 89 8e 8f`. In the original they do nothing (`0x425fe0`); in ccrt and in ccscript they
are an error. `ff` is not an instruction but one byte of filler: the interpreter steps over it.

## The script file

The whole script is `data/sn.bin`: a `u32` with the uncompressed size and an LZSS stream (4096-byte window that starts at `0xfee`,
matches of 3 to 18 bytes). All numbers are little-endian. Uncompressed, it is 5,702,000 bytes:

| Part | Content |
|---|---|
| header | 353 entries of 16 bytes: `u32` offset, `u32` size, 0, 0. The first 352 are the scenes, 0 to 351; the last one is the line table |
| scenes | one after another |
| line table | 354 rows of four `i32`: one per scene, then the totals, then `-1, 0, 0, 0` |

**A scene** starts with a table of `u32` entry points; code and data follow, mixed. Every address inside a scene (entries, jumps,
tables) counts from the start of the scene. 338 scenes have a single entry; the most is 8, in scene 0. The disassembler follows the code from
the entries, and writes what nothing reaches as `.bytes`.

**A row of the line table** is `lineas.txt` in ccscript:

| Field | Content |
|---|---|
| 1 | how many line numbers the scene uses (the last one + 1). The total is 53,812 |
| 2 | how many choice numbers it uses. The total is 127 |
| 3 | always 0, except in the closing rows. *Unknown* |
| 4 | the title number of the scene's [`3b`](#system), or -1. Nothing that reads it was found |

Line and choice numbers are local to the scene. The engine adds the counts of all the scenes before it (`0x423070`, `0x4230d0`)
to find the bit that says "already read" or "already chosen". There is room for 60,000 lines and 512 choices.

## Operands and variables

An instruction is one opcode byte and its operands, unaligned.

| In ccscript | Bytes | Meaning |
|---|---|---|
| `5`, `-1`, `0x10` | 2 | a number, signed 16-bit. `65535` and `-1` are the same bytes |
| `$E0` | 2 | a variable: the number in the low byte, `80` in the high byte |
| `@label` | 4 | an address in the scene |
| `"text"` | n + 1 | CP932 text and a 0 |
| `b55` | 1 | a single byte |
| `h65535` | 2 | a raw 16-bit value, only inside choices |

**Any number operand can be a variable** (`0x423920`), so `1d 7, $E0, 0` works. For the same reason the numbers from -32768 to -32513
(`8000` to `80ff`) can't be written directly. When an instruction *stores* something, the operand must be a variable; it is written
`$dest` below.

There are 256 variables:

| Variables | Kind |
|---|---|
| `$00`-`$7F` | flags. Storing anything but 0 leaves a 1 |
| `$80`-`$FF` | signed 16-bit numbers |

They all start at 0 and are shared by every scene (there are no local ones). The game's script never uses the flags `$20`-`$59` and `$5C`-`$7D`,
nor the numbers `$DC`-`$FE`; for a mod, `$40`-`$59` and `$E0`-`$FE` are a safe choice. Some have a fixed use:

| Variable | Use |
|---|---|
| `$5A` | not 0 opens a debug menu in several places |
| `$7E` | result of `39 4` |
| `$A8` | set by the frame tables of [`24`](#layers) |
| `$CE`-`$DB` | which character is in which layer: scene 0's entry 7 fills them in |
| `$FF` | start mode, read by scene 45 at the start of a new game |

## How instructions run

The original has no `switch`: it calls the function at `0x4c7bc0 + opcode * 4` (`0x42f5c0`). In each frame, instructions run one
after another until one **yields**; the screen is then drawn, and the script goes on in the next frame. In ccrt, `step` returns 1 to yield.

- **Yields** below means that the rest runs in the next frame.
- **Waits** means that it goes on when something finishes: a click, some frames, a transition.
- The others run at once: a whole picture change happens between two frames.
- A loop with nothing that yields hangs the original. ccrt cuts it off after 200,000 instructions and goes on in the next frame.

Three more terms:

- **Frame**: 1/60 of a second. Times in ms become `ms * 60 / 1000` frames.
- **Skip**: the SKIP mode, or Ctrl held.
- **Seen-only skip**: the option that makes skip stop at lines not read yet.

### Saving and loading

The interpreter counts the instructions it completes. A save does not hold the variables or the picture as such: it holds
**that count** (offset `0x1d0` of the slot), the choices made and the values that `83` returned. Loading (`0x42f6d0`) starts from scene 0, entry 0,
and runs the script again without waiting, until the count is the same.

- The save is always of the last **save point**, not of the exact moment. `45`, `46` and `47` make one when the page is
  still empty; `3b` and `5f` always do (`0x43b780`).
- There is room for 128 choices, 4 bits each, and 16 uses of `83`.
- `82 1` stops the count and `82 0` starts it again. `82 1` itself is not counted; `82 0` is.
- An instruction that repeats itself while it waits counts once. `ff` doesn't count.
- Adding or removing an instruction that runs before the save point moves every later save. See
  [Line numbers and saves](mods.md#line-numbers-and-saves).

Loading has its own table of functions (`0x4c8078`), and so does the jump to the next scene or unread line (`0x4c7e08`). Most
entries are the same as in the game. In the ones that change, nothing waits, animations and volumes get their final value at once, and
choices and `83` take what the save says.

## All opcodes

Operands in quotes are text and `@` are addresses. `[line,]` is only there when the window is `10` or `65535`. Uses are counted in the
original script. "ccrt" says whether it is implemented.

| Op | Name | Operands | Uses | Original | ccrt | Section |
|---|---|---|---:|---|---|---|
| `00` | end of game |  | 14 | `0x423980` | yes | [Flow](#flow) |
| `01` | jump | `@to` | 396 | `0x4239b0` | yes | [Flow](#flow) |
| `02` | go to scene | `scene, entry` | 396 | `0x4239f0` | yes | [Flow](#flow) |
| `03` | call | `@to` | 14 | `0x423a30` | yes | [Flow](#flow) |
| `04` | call scene | `scene, entry` | 8,619 | `0x423aa0` | yes | [Flow](#flow) |
| `05` | return |  | 448 | `0x423b00` | yes | [Flow](#flow) |
| `06` | jump if == | `a, b, @to` | 15,762 | `0x423b60` | yes | [Flow](#flow) |
| `07` | jump if != | `a, b, @to` | 18,011 | `0x423bc0` | yes | [Flow](#flow) |
| `08` | jump if > | `a, b, @to` | 6 | `0x423c20` | yes | [Flow](#flow) |
| `09` | jump if >= | `a, b, @to` | 0 | `0x423c80` | yes | [Flow](#flow) |
| `0a` | jump if < | `a, b, @to` | 14 | `0x423ce0` | yes | [Flow](#flow) |
| `0b` | jump if <= | `a, b, @to` | 478 | `0x423d40` | yes | [Flow](#flow) |
| `0c` | jump if zero | `value, @to` | 50 | `0x423da0` | yes | [Flow](#flow) |
| `0d` | jump if not zero | `value, @to` | 758 | `0x423df0` | yes | [Flow](#flow) |
| `0e` | switch | `value` + `= case, @to` lines | 4 | `0x423e40` | yes | [Flow](#flow) |
| `10` | set | `$dest, value` | 74,583 | `0x423f20` | yes | [Variables](#variables) |
| `11` | add | `$dest, value` | 2,606 | `0x423f40` | yes | [Variables](#variables) |
| `12` | subtract | `$dest, value` | 547 | `0x423f70` | yes | [Variables](#variables) |
| `13` | multiply | `$dest, value` | 2,310 | `0x423fa0` | yes | [Variables](#variables) |
| `14` | divide | `$dest, value` | 462 | `0x423fd0` | yes | [Variables](#variables) |
| `15` | remainder | `$dest, value` | 0 | `0x424000` | yes | [Variables](#variables) |
| `16` | and | `$dest, value` | 0 | `0x424030` | yes | [Variables](#variables) |
| `17` | or | `$dest, value` | 0 | `0x424060` | yes | [Variables](#variables) |
| `18` | random | `$dest, limit` | 0 | `0x424090` | yes | [Variables](#variables) |
| `19` | read table | `$dest, @table, index` | 0 | `0x4240c0` | yes | [Variables](#variables) |
| `1a` | layer image | `layer, image` | 12,661 | `0x424210` | yes | [Layers](#layers) |
| `1b` | wait for image |  | 12,661 | `0x424370` | yes | [Layers](#layers) |
| `1c` | show image |  | 12,661 | `0x4243e0` | yes | [Layers](#layers) |
| `1d` | position | `layer, x, y` | 14,627 | `0x424420` | yes | [Layers](#layers) |
| `1e` | opacity and tint | `layer, alpha, r, g, b` | 12,714 | `0x4244a0` | yes | [Layers](#layers) |
| `1f` | rotation and scale | `layer, rx, ry, rz, sx, sy` | 12,329 | `0x4245b0` | yes | [Layers](#layers) |
| `20` | origin | `layer, ox, oy` | 12,008 | `0x424680` | yes | [Layers](#layers) |
| `21` | parallax | `layer, px, py` | 11,977 | `0x424700` | yes | [Layers](#layers) |
| `22` | depth | `layer, z` | 14,347 | `0x424780` | yes | [Layers](#layers) |
| `23` | mouth and blink | `layer, part, anim, stop` | 26,783 | `0x4247e0` | yes | [Layers](#layers) |
| `24` | frame table | `layer, @table` | 61 | `0x4249d0` | yes | [Layers](#layers) |
| `25` | layer mode | `layer, mode` | 38,616 | `0x424c20` | yes | [Layers](#layers) |
| `26` | old text + save point | `line, "text"` | 0 | `0x424f80` | no | [Not implemented](#not-implemented) |
| `27` | old voiced text + save point | `line, voice, "text"` | 0 | `0x4251c0` | no | [Not implemented](#not-implemented) |
| `28` | old text | `line, "text"` | 0 | `0x424e00` | no | [Not implemented](#not-implemented) |
| `29` | old voiced text | `line, voice, "text"` | 0 | `0x424fd0` | no | [Not implemented](#not-implemented) |
| `2a` | old text: play voice |  | 0 | `0x425210` | no | [Not implemented](#not-implemented) |
| `2b` | old text: type |  | 0 | `0x425410` | no | [Not implemented](#not-implemented) |
| `2c` | old text: mode | `mode` | 0 | `0x425e60` | no | [Not implemented](#not-implemented) |
| `2d` | transition | `command, value` | 36,440 | `0x425f10` | yes | [Transitions](#transitions) |
| `2e` | wait for transition |  | 18,094 | `0x425fa0` | yes | [Transitions](#transitions) |
| `2f` | wait, not skippable | `frames` | 78 | `0x426000` | yes | [Waits](#waits) |
| `30` | interpolate | `$dest, a, b, n, t` | 203 | `0x426040` | yes | [Variables](#variables) |
| `31` | choice | `$dest, flags` + `-` lines | 55 | `0x4260a0` | yes | [Choices](#choices) |
| `32` | plain choice | `$dest, flags` + `-` lines | 45 | `0x426ac0` | yes | [Choices](#choices) |
| `33` | wait one frame |  | 1 | `0x427680` | yes | [Waits](#waits) |
| `34` | screen effect | `channel, type, depth, param, amount` | 208 | `0x4276b0` | yes | [Screen effects](#screen-effects) |
| `35` | scene offset | `x, y` | 0 | `0x427af0` | no | [Not implemented](#not-implemented) |
| `36` | music | `track, b55` | 1,720 | `0x427b10` | yes | [Sound](#sound) |
| `37` | halt |  | 0 | `0x427c60` | no | [Not implemented](#not-implemented) |
| `38` | sound effect, any channel | `sound, bNN` | 0 | `0x427c80` | no | [Not implemented](#not-implemented) |
| `39` | system | `sub, value` | 142 | `0x4280a0` | yes | [System](#system) |
| `3a` | vibration | `@table` | 14 | `0x429880` | yes | [System](#system) |
| `3b` | scene title | `title` | 39 | `0x429920` | yes | [System](#system) |
| `3c` | wait | `frames` | 1,965 | `0x426020` | yes | [Waits](#waits) |
| `3d` | wait one frame |  | 0 | `0x427650` | no | [Not implemented](#not-implemented) |
| `3e` | save point | `value, value2` | 0 | `0x425170` | no | [Not implemented](#not-implemented) |
| `41` | old name | `"text"` | 0 | `0x429cd0` | no | [Not implemented](#not-implemented) |
| `42` | move | `layer, ms, x, y` | 8 | `0x429ef0` | yes | [Animation](#animation) |
| `43` | wait for animation | `layer, wait` | 93 | `0x42a3e0` | yes | [Animation](#animation) |
| `44` | voice | `10, voice` | 16,349 | `0x42a4c0` | yes | [Sound](#sound) |
| `45` | text | `window, [line,] "text"` | 53,429 | `0x42a7a0` | yes | [Text](#text) |
| `46` | text without typing | `window, [line,] "text"` | 0 | `0x42b380` | yes | [Text](#text) |
| `47` | centred text | `window, [line,] "text"` | 29,385 | `0x42bcc0` | yes | [Text](#text) |
| `48` | line break | `window` | 1,827 | `0x42ced0` | yes | [Text](#text) |
| `49` | clear page | `window, window2` | 52,529 | `0x42cfc0` | yes | [Text](#text) |
| `4a` | wait for click | `window` | 53,796 | `0x42d800` | yes | [Text](#text) |
| `4b` | font size | `window, size` | 2 | `0x42d890` | yes | [Text](#text) |
| `4c` | window position | `window, x, y` | 359 | `0x42d9a0` | yes | [Text](#text) |
| `4d` | window colour | `window, alpha, r, g, b` | 0 | `0x42da20` | no | [Not implemented](#not-implemented) |
| `4e` | window depth | `window, z` | 0 | `0x42da70` | no | [Not implemented](#not-implemented) |
| `4f` | show window | `window, on` | 76,129 | `0x42db20` | yes | [Text](#text) |
| `50` | old transition | `mode, value` | 0 | `0x42dbc0` | no | [Not implemented](#not-implemented) |
| `51` | fade | `layer, ms, alpha` | 47 | `0x42a040` | yes | [Animation](#animation) |
| `52` | store five values | `a, b, c, d, e` | 0 | `0x42dc10` | no | [Not implemented](#not-implemented) |
| `53` | store a value | `a` | 0 | `0x42dc60` | no | [Not implemented](#not-implemented) |
| `54` | choice, other state | `$dest, flags` + `-` lines | 0 | `0x426ea0` | yes | [Choices](#choices) |
| `55` | store an address | `@to` | 0 | `0x42dc70` | no | [Not implemented](#not-implemented) |
| `56` | old choice | `value` | 0 | `0x427250` | no | [Not implemented](#not-implemented) |
| `57` | drop one call |  | 0 | `0x42dd20` | yes | [Flow](#flow) |
| `58` | autosave | `kind` | 0 | `0x42dd80` | no | [Not implemented](#not-implemented) |
| `59` | voice ready |  | 16,349 | `0x42a660` | yes | [Sound](#sound) |
| `5a` | wait for sound |  | 2,576 | `0x428040` | yes | [Sound](#sound) |
| `5b` | slide window | `window, ms, step, x, y` | 0 | `0x42de40` | no | [Not implemented](#not-implemented) |
| `5c` | fade window | `window, permille, ms` | 0 | `0x42df00` | no | [Not implemented](#not-implemented) |
| `5d` | wait for window | `window` | 0 | `0x42dfb0` | no | [Not implemented](#not-implemented) |
| `5e` | scale to 640 | `$dest` | 0 | `0x42e050` | no | [Not implemented](#not-implemented) |
| `5f` | save point |  | 8 | `0x42e080` | yes | [System](#system) |
| `60` | reserve character layer | `$first, $second, character` | 0 | `0x42e090` | no | [Not implemented](#not-implemented) |
| `61` | free character layer | `$first, $second, character` | 0 | `0x42e200` | no | [Not implemented](#not-implemented) |
| `62` | character layer in use | `$dest, character` | 0 | `0x42e310` | no | [Not implemented](#not-implemented) |
| `63` | circular motion | `$x, $y, period, decay, t` | 0 | `0x42e360` | no | [Not implemented](#not-implemented) |
| `64` | transition parameters | `ms, a, b` | 0 | `0x42e450` | no | [Not implemented](#not-implemented) |
| `65` | layer field 2c | `layer, value` | 0 | `0x42e4c0` | no | [Not implemented](#not-implemented) |
| `66` | wait for sound to end | `channel` | 0 | `0x42e4e0` | no | [Not implemented](#not-implemented) |
| `68` | text area | `window, x, y, w, h` | 359 | `0x42e570` | yes | [Text](#text) |
| `69` | cursor style | `style` | 359 | `0x42e5d0` | yes | [Text](#text) |
| `6a` | page to history | `window, window2` | 54,270 | `0x42d2c0` | yes | [Text](#text) |
| `6b` | is skipping | `$dest` | 0 | `0x42e5e0` | no | [Not implemented](#not-implemented) |
| `6c` | animate | `layer, ms, x, y, rot, scale, alpha, curve` | 47 | `0x42a130` | yes | [Animation](#animation) |
| `6d` | mirror position | `layer` | 0 | `0x42e680` | no | [Not implemented](#not-implemented) |
| `6e` | window frame | `window, style` | 359 | `0x42dad0` | yes | [Text](#text) |
| `6f` | random shake | `frames, ax, ay` | 0 | `0x42e6c0` | no | [Not implemented](#not-implemented) |
| `70` | wait for shake |  | 0 | `0x42e6f0` | no | [Not implemented](#not-implemented) |
| `71` | sound effect | `channel, sound, loop` | 2,576 | `0x427eb0` | yes | [Sound](#sound) |
| `72` | blend | `layer, blend` | 314 | `0x424550` | yes | [Layers](#layers) |
| `73` | store five values | `a, b, c, d, e` | 0 | `0x42e740` | no | [Not implemented](#not-implemented) |
| `74` | sound volume | `channel, volume, frames` | 3,468 | `0x42e990` | yes | [Sound](#sound) |
| `75` | music volume | `volume, frames` | 2,924 | `0x42e7d0` | yes | [Sound](#sound) |
| `77` | read a value | `$dest` | 0 | `0x42eb70` | no | [Not implemented](#not-implemented) |
| `78` | compare strings | `$dest` | 0 | `0x42eb90` | no | [Not implemented](#not-implemented) |
| `79` | store an address | `@to` | 0 | `0x42dcd0` | no | [Not implemented](#not-implemented) |
| `7a` | store five values | `a, b, c, d, e` | 0 | `0x42ec20` | no | [Not implemented](#not-implemented) |
| `7b` | show scene name | `a, frames` | 18 | `0x42ec60` | yes | [System](#system) |
| `7c` | like 7b, no effect | `a, frames` | 0 | `0x42ec90` | no | [Not implemented](#not-implemented) |
| `7d` | enter state 3e9 | `a` | 0 | `0x42d870` | no | [Not implemented](#not-implemented) |
| `7e` | set a bit | `bit` | 0 | `0x42ecc0` | no | [Not implemented](#not-implemented) |
| `7f` | set an array item | `index, value` | 0 | `0x42ece0` | no | [Not implemented](#not-implemented) |
| `80` | read two values | `$first, $second` | 0 | `0x42ed00` | no | [Not implemented](#not-implemented) |
| `81` | set a bit | `bit` | 0 | `0x42edb0` | no | [Not implemented](#not-implemented) |
| `82` | pause counter | `on` | 76 | `0x42edd0` | yes | [System](#system) |
| `83` | read system value | `$dest, which` | 1 | `0x42ede0` | yes | [System](#system) |
| `85` | spacing | `window, [line,] "text"` | 470 | `0x42c650` | yes | [Text](#text) |
| `86` | add to history | `type, voice, "text"` | 31 | `0x42efb0` | yes | [Text](#text) |
| `8a` | store a value | `a` | 0 | `0x42f040` | no | [Not implemented](#not-implemented) |
| `8b` | set extra flag | `flag, on` | 0 | `0x42f050` | no | [Not implemented](#not-implemented) |
| `8c` | read extra flag | `$dest, flag` | 0 | `0x42f0c0` | no | [Not implemented](#not-implemented) |
| `8d` | clear variables |  | 0 | `0x42f110` | no | [Not implemented](#not-implemented) |
| `90` | text, not drawn | `window, [line,] "text"` | 0 | `0x42f120` | no | [Not implemented](#not-implemented) |

## Flow

| Op | What it does |
|---|---|
| `01` | jumps to an address of the same scene |
| `02` | goes to an entry of another scene; doesn't come back |
| `03`, `04` | the same two, but `05` comes back to the next instruction |
| `05` | returns from the last `03` or `04`. With nothing to return to, ccrt ends the script and closes |
| `06`-`0b` | jump if `a` is equal, not equal, greater, greater or equal, less, less or equal to `b`, with sign |
| `0c`, `0d` | jump if the value is 0, or is not 0 |
| `0e` | compares the value with each case and jumps to the one that matches. If none does, goes on. If several do, the last one counts |
| `57` | drops the last call without a `05` and goes on from there; yields. The game never uses it |
| `00` | the end of the game: fades out and goes back to the title |

ccrt allows 64 nested calls. The original's stack holds 16 before running into other data.

`04 0, 7` is by far the most common call: scene 0, entry 7 notes which character is in a layer, for the lip movement (`23`).

## Variables

| Op | What it does |
|---|---|
| `10` | `$dest = value` |
| `11`-`17` | `$dest` = `$dest` `+` `-` `*` `/` `%` `&` `\|` the value. Dividing by 0 gives 0 in ccrt; the original crashes |
| `18` | a random number from 0 to `limit` - 1 |
| `19` | item number `index` (from 0) of a table of 16-bit numbers in the scene |
| `30` | `a + (b - a) * t / n`: a value on the way from `a` to `b`, for effects made by hand with a loop. `n` 0 counts as 1 |

## Layers

The picture is made of **8 layers**, 0 to 7. Each holds one image from `bg.cpk` (backgrounds and characters alike). The screen is
1280x720.

| Op | What it does |
|---|---|
| `1a` | chooses the layer's image, 0 to 3436. A higher number becomes 0. Also marks it as seen in the album. Yields |
| `1b` | waits until it is loaded. In ccrt images load at once and it does nothing |
| `1c` | puts the loaded image on the layer. Yields |
| `1d` | position, in pixels |
| `1e` | opacity and colour, 0 to 128 each. `128, 128, 128, 128` is the image as it is; `128, 0, 0, 0` is all black |
| `1f` | rotation around the three axes (4096 is a full turn) and horizontal and vertical scale (256 is the original size) |
| `20` | origin: the point of the image that rotation and scale are measured from |
| `21` | how much a shake moves the layer (256 is all of it) |
| `22` | depth. A higher number is further back |
| `23` | animated part: `part` 0 or 1; `anim` 1 or 2 moves the mouth, 3 blinks, 0 nothing; `stop` 1 stops it when the voice ends |
| `24` | gives the layer a frame table, which only runs in mode 2 |
| `25` | mode: 0 hidden, 1 visible, 2 visible and driven by the frame table |
| `72` | blending: 0 normal, 1 additive |

`1a`, `1b` and `1c` always go together, in that order: 12,661 uses each.

**Reading instead of writing.** With 100 added to the layer, `1d 1e 1f 20 21 22 23 25 72` *store* the current values in their operands,
which then have to be variables: `1d 107, $E0, $E1` reads the position of layer 7.

**Usual layers.** Most scenes start by setting the depths `0, 6, 5, 4, 3, 1, 2, 9` for layers 0 to 7: 7 is the background, at the back, and
0 is in front of everything. Character images use `20 layer, 640, 360` and `1d layer, 0, 0`, like the backgrounds.

**Frame table** (`24`). Pairs of 16-bit numbers `a, b`:

| Pair | Meaning |
|---|---|
| `a` is a number | show frame `a` of the image for `b` frames. With `b` = -1 the table starts again, -2 stays there and 0 hides the layer |
| `a` is a variable | store `b` in it |

## Animation

All of them run by themselves while the script goes on; `43` waits for them.

| Op | What it does |
|---|---|
| `42` | moves the layer in a straight line to `x, y` in `ms` |
| `51` | takes the opacity to `alpha` (0 to 128) in `ms`. 0 ms is at once (`0x42a040`, `0x437240`) |
| `6c` | position, rotation around z, scale (both axes) and opacity together, with a curve (`0x42a130`, `0x4373c0`) |
| `43` | `wait` not 0: waits until the three are done. 0: stops them where they are. Yields |

The curve of `6c`, with `t` going from 0 to 1:

| `curve` | Progress |
|---|---|
| 0 | `t`: constant speed |
| n > 0 | `t^n`: starts slowly |
| n < 0 | `1 - (1 - t)^-n`: ends slowly |

The script uses 2 and -2, always with rotation 0. With skip on, `42`, `51` and `6c` go to the end at once.

## Transitions

A change of picture is made while the screen is frozen, and shown with an effect:

```
  2d 6, 0        ; freeze what is on the screen
  1a 7, 3435     ; ... change any layers ...
  1b
  1c
  2d 8, 2        ; from the frozen picture to the new one, effect 2
  2e             ; wait for it to finish
```

(The comments are only for this page: in a scene file they go on their own line.)

`2d` takes a command and a value, and yields (`0x425f10`, `0x40c9f0`). The script only uses 6 and 8.

| Command | What it does |
|---:|---|
| 0 | unfreezes without an effect |
| 2, 4 | takes the picture without freezing |
| 3, 6 | takes the picture and freezes |
| 5 | throws the picture away |
| 7 | freezes with the picture taken before |
| 8 | starts the transition; the value is the effect |

| Effect | What it looks like | Frames |
|---:|---|---|
| 0, 1, 2, 3, 4 | cross-fade | 128, 64, 32, 16, 8 |
| 5, 6, 7 | the picture shatters | 255, 128, 64 |
| 37 | straight cut | 1 |
| 41-45, 46-50, 51-55, 56-60 | wipe, with the image of layer 0 as the mask | 256, 128, 64, 32, 16 in each group |

Any other number takes 1 frame. The script uses 0 to 4, 37, 41 to 49. With skip on, every effect becomes 37.

`2e` waits for the transition to end, and always yields.

## Screen effects

`34` turns on an effect in one of four channels, 0 to 3 (`0x4276b0`, drawn in `0x439db0`). It stays until it is replaced or turned
off. `depth` is where in the picture it goes, on the same scale as `22`.

| Type | Effect | `param` | `amount` |
|---:|---|---|---|
| -1 | off; what is already on screen finishes | | |
| -2 | off, at once | | |
| 2 | sparks, four per frame at random places | not used | not used |
| 3 | rays of light, one every 8 frames | not used | not used |
| 10 | loss of colour | strength, 0 to 255 | 0 grey, 1 sepia |
| 11 | blur | radius * 10 | 0 both ways, 1 horizontal, 2 vertical |
| 14 | heat haze | strength | number of ripples |

Types 1, 4, 13 and 16 exist in the original, but the script doesn't use them and ccrt doesn't have them.

## Text

**Windows.** There are four: `10` or `65535` is the main one, `13` the speaker's name, `70` and `71` two others. The script uses
only `10`, `65535` and `13`.

| Op | What it does |
|---|---|
| `45` | types the text into the window, character by character, and waits until it is all there. A save point if the page is empty |
| `46` | the same without typing. ccrt types it, like `45`; the game never uses it |
| `47` | the text at once, centred: the speaker's name. A save point if the page is empty |
| `85` | moves the text down with blank lines: in the script it holds nothing but `%N` and spaces. Not a save point |
| `48` | line break |
| `4a` | shows the cursor and waits for a click |
| `6a` | copies the page to the history (all windows) |
| `49` | copies to the history what `6a` hadn't, and clears all windows |
| `86` | adds an entry to the history without showing it. `type` is always 102 in the script |
| `4f` | shows (1) or hides (0) the window and its text. With 100 added to the window, stores in the second operand whether it is visible |
| `4c` | position of the window |
| `68` | area of the text, relative to the window |
| `6e` | frame: 0 the text box, 1 the name plate, 2 and 3 other pictures (2 is the one for full pages) |
| `69` | where the cursor goes: 1 at the bottom right of the screen, 2 after the last character, 3 after the last one of window `70` |
| `4b` | font size, from the table below |

The window operand of `4a` and the operands of `49` and `6a` are read and ignored.

**Line number.** With the main window, `45`, `46`, `47` and `85` have a line number, which marks the text as read for "skip read
text". 65535 is none: it isn't marked, and seen-only skip doesn't stop at it.

**In the text**, `%N` is a line break. Lines break by character when the next one doesn't fit. `0xFF` switches between Shift-JIS and UTF-8 (only ccrt, for mods: see [mods.md](mods.md#characters-outside-shift-jis)); those texts break between words. With the usual size, a half-width
character takes 18 pixels and a line 38.

| `4b` size | 0 | 2 | 3 | 4 | 5 | 9 | other |
|---|---|---|---|---|---|---|---|
| Scale | 11/12 | 2 | 1/4 | 4/3 | 5/6 | 2/3 | 1 |

The two layouts of the game:

```
  4c 10, 0, 543                  4c 10, 0, 0
  6e 10, 0                       6e 10, 2
  68 10, 100, 17, 1080, 114      68 10, 85, 85, 1109, 554
  69 1                           69 2
  (box at the bottom)            (full page)
```

## Choices

`31`, `32` and `54` show a menu and wait. They are followed by one line per option (up to 12 visible):

```
  31 $80, 0
    - 1, h65535, h65535, @branch, "Text"
    - $41, h3, h65535, 0, "Shown only when flag 41 is on"
```

| Part | Meaning |
|---|---|
| `$dest` | gets the number of the option, from 0, counting the hidden ones |
| flags | buttons that close the menu without choosing (see below) |
| condition | 0 hides the option |
| first `h` | choice number, to mark it as already chosen. 65535 is none |
| second `h` | *unknown*: always 65535 in the script, and ccrt doesn't read it |
| address | where to go. 0 goes on after the menu |
| text | up to 255 bytes in ccrt |

If every option is hidden there is no menu, and `$dest` doesn't change.

- `31` is the one of the story: it autosaves, and shows options already chosen in another colour.
- `32` does neither in the original. The game only uses it in scene 0, 45 times.
- `54` is the same menu in another state of the main loop. The game never uses it.

**Flags.** In the original, 1 lets B close the menu with the result 15, 2 the right button with 14 and 4 the left one with 13
(`0x430a30`). Only `32` uses them, in scene 0. ccrt ignores them.

## Sound

| Op | What it does |
|---|---|
| `36` | plays a track of `bgm.cpk`, looping; -1 stops. If it is already playing, nothing happens. Yields when it starts |
| `75` | takes the music volume (0 to 100) to a value in some frames. -1 fades out and stops |
| `71` | plays a sound of `se.cpk` in channel 0, 1 or 2, looping if `loop` is 1. -1 stops the channel |
| `5a` | waits for the sound of the last `71` to load. Does nothing in ccrt |
| `74` | takes the volume of a channel to a value, like `75` |
| `44` | plays a voice of `vo.cpk`; -1 stops it. The first operand is always 10 and isn't used |
| `59` | waits for the voice to load, and spreads the typing of the next text over its length |

**Three instructions skip what follows them.** `36` always skips one byte, `44 10, -1` skips the `59` and `71 n, -1, n` the `5a`. This is why `36`
is written with a `b55` (the byte of opcode `37`), `44` is always followed by `59` and `71` by `5a`. Keep them together; anything
else in their place would be read from the middle.

Volumes stay as they were left: after `75 -1, n`, the next track is silent until another `75`.

## Waits

| Op | What it does |
|---|---|
| `3c` | waits some frames. Skip cuts it |
| `2f` | the same, but skip doesn't cut it |
| `33` | waits one frame |

A click cuts `3c` and `2f` when more than 2 frames are left. `3c 1` is the one for loops that change something in each frame. See also
`4a` (click), `43` (animation) and `2e` (transition).

## System

| Op | What it does |
|---|---|
| `3b` | start of a titled scene: marks the title as seen, makes a save point, adds the title to the history and autosaves. -1 does nothing. The titles are in `cc.exe` (`0x4c82c8`) |
| `7b` | shows the current title at the top left for some frames, plus the fades. The first operand isn't used |
| `5f` | save point |
| `82` | 1 stops counting instructions, 0 starts again: see [Saving and loading](#saving-and-loading). For loops whose length changes |
| `83` | reads a value from outside the script, and notes it for loading (table below). Use it instead of anything that could change between saving and loading |
| `3a` | gamepad vibration from a table: `u16` strong motor, `u16` weak motor, `i16` frames per entry; -1 frames starts again, 0 ends. 0 as the address stops it. At most 900 frames, only with the option on, and not while skipping |
| `39` | a group of functions (table below) |

| `83` | Value |
|---:|---|
| 0 | the first 16 endings, one bit each |
| 1, 2 | two values of the save file. *Unknown* |
| 3 | start mode: which story or chapter was chosen in the menus |
| 4-7 | the ending bits, in groups of 15 |
| 8 | 1 if 29 flags of the save file are all set (`0x697fa5c`). *Unknown* which they are |

| `39` | Uses | What it does |
|---:|---:|---|
| 1 | 10 | marks an ending as seen |
| 2 | 11 | plays movie 0, 1 or 2, after clearing the layers and stopping all sound |
| 3 | 0 | turns skip and auto off. Yields |
| 4 | 0 | `$7E` = whether an image has been seen |
| 5, 8, 10 | 10 | marks an image as seen in the album (the script uses 5) |
| 6, 9, 11 | 0 | marks a track as heard |
| 7 | 0 | *unknown*; also stops the jump to the next scene |
| 12 | 18 | *unknown*; does nothing in ccrt |
| 20 | 4 | notes this point, to come back to it |
| 21 | 4 | goes back to the point of 20: loads it like a save |
| 25 | 14 | which functions the player can use, one bit each (below) |
| 26 | 23 | end of an EXTRA STORY or DIARY chapter |
| 30 | 0 | sets a flag of the save file. *Unknown* |
| 99 | 12 | clears all layers |
| 0, 16, 100, 101 | 36 | nothing visible (the script uses 100) |

Bits of `39 25`: 1 load, save and system menu; 2 history; 4 the LB shortcuts; 8 SKIP; 16 AUTO; 32 quick save and autosave;
64 jump to the next scene or unread line. ccrt applies 4, 8, 16, 64 and, of 32, only the autosave.

## Not implemented

The script never uses these, so ccrt only skips their operands. What they do in the original comes from reading the code; none has
been seen running.

**An older text system**, without windows (720 pixels wide, its own cursor):

| Op | What it does |
|---|---|
| `28`, `29` | set up the text; `29` also with a voice |
| `26`, `27` | the same two, making a save point first |
| `2a` | waits for that voice to load and plays it |
| `2b` | types the text. It has its own codes: `%C %D %F %K %L %N %P %T %X` |
| `2c` | 0 a window, anything else a full page |
| `41` | the speaker's name |
| `50` | a transition of the older system, from a table at `0x4c7b18` |
| `56` | a choice of up to 8 options taken from variables |

**Text and windows:**

| Op | What it does |
|---|---|
| `4d`, `4e` | opacity and colour of a window; its depth |
| `5b` | slides a window to `x, y`, `step` pixels every `ms` (`0x4301c0`) |
| `5c` | takes the transparency of a window to `permille` / 1000 in `ms`: 0 opaque, 1000 invisible (`0x430320`) |
| `5d` | waits for the last two |
| `90` | like `47`, without drawing: history, position and read mark |

**Layers and screen:**

| Op | What it does |
|---|---|
| `35` | moves the whole picture by `x, y`, more or less by each layer's `21` |
| `6f`, `70` | random shake for some frames (-1 until `70`), and waiting for it to end |
| `6d` | mirrors the position of a layer around its origin |
| `60`, `61`, `62` | give a character one of two layers, free it, and ask whether it has one |
| `63` | multiplies `$x` by the sine and `$y` by the cosine of `t / period` half turns, and both by `1 - t / decay` (by 0 if `decay` is 0 or less) |
| `5e` | `$dest * 640 / 800` |
| `64` | parameters of a transition. *Unknown* which |
| `65` | stores a value in field `2c` of the layer. *Unknown* |

**Sound, waits and system:**

| Op | What it does |
|---|---|
| `38` | plays a sound in the first free channel. The next byte is skipped when the sound is -1 |
| `66` | waits for a channel to end |
| `3d` | waits one frame |
| `37` | repeats itself forever. It is only ever the byte that `36` skips |
| `3e` | save point; stores a value that nothing reads |
| `58` | autosave, if that kind is on in the options |
| `6b` | 1 if skipping, 0 if not |
| `8d` | sets all the variables to 0 |
| `8b`, `8c` | write and read a second group of flags, apart from the variables |

***Unknown* purpose.** What they store or read is known, but not what it is for: `52`, `53`, `55`, `73`, `77`, `78`, `79`, `7a`, `7c`, `7d`, `7e`,
`7f`, `80`, `81` and `8a`. Nothing was found that uses what `52`, `53`, `73` and `7c` store. `78` compares two texts in memory with two in
`cc.exe`: 0 if both are equal, 1 if not.
