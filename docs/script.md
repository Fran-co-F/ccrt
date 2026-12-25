# Editing the script

`tools/ccstory.py` turns every scene of the game into a text file that reads like a script, and builds a mod from it. Text, pictures, music, voices,
choices, jumps and variables can be added, removed, moved or changed, and new scenes can be written. It only needs Python 3.

> The text files contain **the whole script**. Opening them spoils the game.

- [Start here](#start-here)
- [A page of dialogue](#a-page-of-dialogue)
- [Step by step](#step-by-step): [texts](#add-texts), [a choice](#add-a-choice), [a variable](#remember-something), [a new scene](#add-a-scene), [removing](#remove-something), [on top of a translation](#start-from-a-translation)
- Reference: [files](#files), [names.txt](#namestxt), [text](#text), [flow](#flow), [variables](#variables), [pictures](#pictures), [transitions](#transitions), [layers](#layers), [effects](#effects), [sound](#sound), [waits](#waits), [text window](#text-window), [system](#system), [tables](#tables), [raw](#raw)
- [Testing](#testing), [saves and read text](#saves-and-read-text), [problems](#problems), [sharing](#sharing)

**This or `ccscript.py`?** Both write the same `sn.bin`, and both give back the original byte for byte when nothing was changed.

| | `ccstory.py` | [`ccscript.py`](mods.md#editing-the-script) |
|---|---|---|
| A line is | something that happens: a page of dialogue, a background, a choice | one instruction of the engine |
| The whole script | 94,000 lines | 734,000 |
| Line numbers, for "skip read text" | kept or chosen by the tool | written by hand |
| Good for | writing and changing the story; translating | studying the engine next to [opcodes.md](opcodes.md), seeing exactly what runs |

Only one `sn.bin` counts, the one of the last mod, so the changes have to be together in one folder.

## Start here

```sh
tools/ccstory.py desarmar "/path/to/game" script/                          # once: extract
# edit script/*.scene
tools/ccstory.py armar script/ "/path/to/game" "/path/to/game/mods/20-mine/"   # build: sn.bin
./ccrt.sh
```

`armar` takes some 15 seconds. `desarmar` does not write over a folder that already has scenes. If something is wrong, `armar` says the file and the line (`045.scene:40: …`) and writes
nothing. Its messages are in Spanish; [Problems](#problems) translates the common ones.

## A page of dialogue

Invented, like every example here:

```
bg 39 transition=fade32
music 5
show 1464 transition=fade16
Ana: "Hello.\nI was waiting for you." voice=1234
"She closes the book."
hide 3 transition=fade16
```

| Line | What it does |
|---|---|
| `bg 39 transition=fade32` | background 39, `bg/39` in a [mod](mods.md#what-goes-inside), with a cross-fade of 32 frames. It also removes the characters |
| `music 5` | plays track 5, `bgm/5`, instead of the one that was playing |
| `show 1464 …` | shows picture 1464, a character, in front of the background, in layer 3 |
| `Ana: "…"` | a page with a speaker. `\n` starts a line. `voice=` is the clip, `vo/1234`, and moves the mouth. It waits for a click and clears the page |
| `"…"` | a page without a speaker |
| `hide 3 …` | removes the picture of layer 3 |

The text window has to be visible: `textbox show transition=fade8` once, if the scene doesn't have it yet, and `textbox hide transition=fade8` to put it away.

## Step by step

All of these start after `desarmar`. Afterwards, `armar` and [test](#testing).

### Add texts

Write them where they go:

```
Ana: "This was already here."
"This is new."
Ana: "And so is this."
```

A page holds 3 lines of 60 letters (30 Japanese ones). A text in the game's encoding is cut at any letter, not between words, so put `\n` where it should break; with [other letters or a font in the mod](mods.md#line-breaks-and-window-size) it breaks between words by itself and more letters fit.

### Add a choice

```
Ana: "Where do we go?" hold
choice:
    "Go home":
        clear text
        "The street is empty."
        visits += 1
    "Stay":
        clear text
        Ana: "Good."
"Both ways continue here."
```

What is inside goes further right than its option. After the last line of a branch the script continues below the choice, unless the branch ends in
`goto`. If all an option does is jump, write it on one line: `"Go home" -> home`.

`hold` leaves the question on the screen while the player chooses, and `clear text` removes it afterwards.

### Remember something

1. Add a line to `names.txt`: `var visits = number 224`. The first lines of that file say which numbers are free. 224 to 254, and the flags 64 to 89, are
   a good choice.
2. Change it with `visits = 0` or `visits += 1`.
3. Ask with `if`, in this scene or in any later one:

```
if visits == 1:
    "First time here."
elif visits < 5:
    "Here again."
else:
    "You know the way."
```

### Add a scene

The scene is a file. Scenes are numbered without gaps, and the game has 0 to 351, so the first new one is `script/352.scene`:

```
scene 352

layers default
textbox normal
bg 39 transition=fade32
music 5
textbox show transition=fade8
Ana: "A new place." hold
choice:
    "Look around" -> look
    "Leave" -> leave

look:
clear text
"Nothing here."
goto done

leave:
clear text
"Better not."

done:
textbox hide transition=fade8
music stop fade=1s
```

To get there, write `call scene 352` in an existing scene: when the new one ends, the script continues below. Its last background, window and music are still
there, so follow it with the ones that place needs.

`goto scene 352` goes there without coming back; then the new scene has to end by going somewhere too, like `goto scene 46`. At the end of the file, a scene
returns to the one that called it.

### Remove something

Delete its lines. If a label goes away and something still jumps to it, `armar` says where.

### Start from a translation

`desarmar` also takes an `sn.bin`: `tools/ccstory.py desarmar mods/10-translation/sn.bin script/`. If it has its `gaiji.txt` next to it, the letters come out right.
Keep giving `armar` the game's folder, build into another mod and disable the translation, or its `sn.bin` could win. Copy its font too.

## Reference

In the tables, `[…]` is optional; an argument left out has the value shown. Arguments with a name go in any order.

### Files

| File | |
|---|---|
| `045.scene` | scene 45. The first line is `scene 45` |
| `names.txt` | the names of variables and speakers |

A scene without a file stays as it is in the game, and `names.txt` can be missing, so a folder can hold only the scenes you changed.

One command per line, in UTF-8. `#` starts a comment, at the beginning of a line or after a space. Blank lines do not matter. Spaces at the start only matter
under a line that ends in `:` and has something inside.

Numbers are decimal, from -32512 to 32767, and almost anywhere a variable can go instead of a number. `fade=` and waits are in frames, 60 per second, or
have a unit: `30`, `500ms` and `0.5s` are the same. Animations always need the unit.

### names.txt

```
var visits = number 224
var door_open = flag 64
speaker Ana = "Ana" lips=6
speaker "???" = "???"
```

`speaker` gives the word to write before `:`, the name shown on the screen, and who moves the mouth when the line has a voice (see [lips](#text)). A speaker who is not
in the file can be written too, and is shown as written, without lips. Names are one word of letters, digits and `_`; otherwise, or if the word is a command, quote them:
`"Old man": "Hello."`.

To change a name, change it here and in the scenes.

### Text

| Command | |
|---|---|
| `"text"` | a page without a speaker |
| `Name: "text" [voice=N] [lips=…]` | a page with a speaker |
| `line "text" [voice=N]` | text that leaves the name as it was. For full pages, where texts pile up: ends in `pause` unless it says something else |
| `center "text"` | at once and centred, without waiting |
| `blank N` | moves the text down N lines. `blank "text"` with those contents |
| `history "text" [voice=N type=102]` | only adds it to the history |

After the text goes how it ends:

| | |
|---|---|
| `page` | waits for a click and clears the page. What happens if nothing is written |
| `pause` | waits for a click and goes on below, on the same page |
| `hold` | waits for a click and leaves the text. For the question before a choice |
| `nowait` | goes on below without waiting |
| `open` | nothing: the next lines say what happens |

`page`, `pause`, `hold` and `nowait` can also go on a line of their own, after `open`, `center` or `blank … open`. Smaller pieces: `wait click`, `log` (copies the page to the
history), `clear text`, `newline`, and `name "text"`, which only changes the speaker's name.

| In the text | |
|---|---|
| `\n` | new line |
| `\"` `\\` | those characters |
| `\xHH` | a byte that is not a letter |

**Letters.** Any Unicode character works, with no limit. The ones that the game's Japanese encoding lacks (`á ñ ¿`…) come from a font in the mod or the system: see
[mods.md](mods.md#characters-outside-shift-jis).

**Lips.** `lips=6` moves the mouth of character 6, 0 to 11, if it is on the screen; `lips=layer3` the picture of that layer; `lips=none` nobody. The usual ones are in `names.txt`,
so it is only written when it is different. `lips 6` can also go alone.

### Flow

| Command | |
|---|---|
| `name:` | a label. Its name is used only once per scene |
| `goto LABEL` | jumps |
| `call LABEL` … `return` | goes there and, at `return`, continues after the `call`. Up to 64 levels |
| `next scene N` | goes to the scene, as the end of a scene does in the game: started from the debug menu it returns instead |
| `if CONDITION goto LABEL` | |
| `if …:` `elif …:` `else:` | with what they do below, further right |
| `repeat until CONDITION:` | does what is below, and again until it is true. Put a `wait` inside, or something that waits |
| `choice:` | with options below: `"text" -> LABEL`, or `"text":` and what it does. With only `"text"`, it goes on below |
| `switch VARIABLE -> A, B, C` | goes to A if it is 0, to B if it is 1… In any other case goes on below |
| `switch VARIABLE:` | the same with one case per line below: `7 -> LABEL` |
| `return` | |
| `end game` | back to the title |

`LABEL` is `name`, a label of this scene; `scene 12`, the start of another one; or `12.name`, one of its entries. Only `entry name:` can be reached from other scenes. Add
new entries after the ones that are there. `start:` marks the beginning when it isn't the first line, and can be jumped to.

A condition is `visits == 3`, also with `!=` `<` `<=` `>` `>=`; `door_open`, true if it isn't 0; or `not door_open`. `->` can be written instead of `goto`.

**Choices.** Up to 12 visible options of up to 255 bytes each; 10 fit on the screen. `"text" if door_open -> LABEL` only shows the option if the variable isn't 0. The answer, from 0 and
counting hidden options, stays in the variable `answer` until the next choice; `choice into=visits:` keeps it in another one. `choice plain:` doesn't autosave or
mark what was already chosen.

### Variables

| Command | |
|---|---|
| `visits = 3`, `visits = other` | |
| `visits += 1` | also `-=` `*=` `/=` `%=` `&=` `\|=` |
| `visits = random 6` | from 0 to 5 |
| `visits = from 10 to 90 at i/30` | the value at step `i` of 30 on the way from 10 to 90 |
| `visits = system N` | a value from outside the script: `83` in [opcodes.md](opcodes.md#system) |

There are 128 flags and 128 numbers. All start at 0 in a new game and are kept from scene to scene and in saves. Without a name they are `flag70` and `number230`.

### Pictures

The picture is made of 8 layers. 7 is the background, and characters go in front, in 1 to 6. The screen is 1280 × 720.

| Command | |
|---|---|
| `bg N` | background, alone: hides layers 1 to 6 |
| `show N [layer=3]` | a character or any other picture, in a layer. It replaces the one that was there |
| `picture N [layer=3]` | the same, for what is not a character |
| `hide LAYER` | |
| `hide all` | also the background |
| `clear black`, `clear white` | only that colour stays |
| `clear screen [image=3435 …]` | the same with a picture or a colour |
| `layers default` | the usual order of the layers. At the start of a scene |

`bg`, `show` and `picture` take these arguments, and so do some of the others:

| | |
|---|---|
| `at=0,0` | position |
| `alpha=128` | opacity, 0 to 128 |
| `tint=128,128,128` | colour, 0 to 128 each. `0,0,0` is a black silhouette |
| `scale=256,256` | 256 is the original size |
| `rotate=0,0,0` | around x, y, z. 4096 is a full turn |
| `origin=640,360` | the point for scale and rotation |
| `parallax=256,256` | how much a shake moves it |
| `depth=` | greater is further back. Each layer has its own: 0, 6, 5, 4, 3, 1, 2, 9 |

Changes are seen at once. To see them with an effect, use a [transition](#transitions).

| Command | |
|---|---|
| `fadeout black [step=8]`, `fadeout white` | covers everything little by little: `step` of 128 each frame |
| `fadein [step=8]` | and uncovers it |
| `shake LAYER [times=30 step=4 limit=8 y=0]` | |

### Transitions

`transition=` at the end of a line shows that change with an effect. For several changes together:

```
transition fade32:
    bg 39
    show 1464 at=-200,0 layer=2
    show 1470 at=200,0
```

| Effect | |
|---|---|
| `fade128` `fade64` `fade32` `fade16` `fade8` | cross-fade, of so many frames |
| `wipe256` … `wipe16` with `mask=IMAGE` | follows the greys of an image. Also `wipe_inverse`, `wipe_hard`, `wipe_hard_inverse` + 256, 128, 64, 32 or 16. The mask takes layer 0 |
| `shatter255` `shatter128` `shatter64` | |
| `cut` | |

`nowait` goes on without waiting for the end; `wait transition` waits for it later. `freeze=N` is how the screen is taken; it appears where the game doesn't do the usual thing.
`freeze` and `transition fade32` can be on lines of their own, with the changes in between.

### Layers

To change one thing of a layer and leave the rest:

| Command | |
|---|---|
| `layer image LAYER N` | |
| `layer at LAYER X,Y`, `layer alpha LAYER N [tint=]`, `layer scale LAYER X,Y [rotate=]`, `layer origin LAYER X,Y`, `layer parallax LAYER X,Y`, `layer depth LAYER N` | |
| `layer show LAYER`, `layer hide LAYER` | |
| `layer blend LAYER add` | adds its light to what is behind. `normal` goes back |
| `layer set LAYER N […]` | image and all the arguments, without showing it. Also `blend=` |
| `layer mouth LAYER [part=0 anim=2 stop=1]`, `layer still LAYER` | moves a part of the picture, and stops it. `anim` 1 and 2 are the mouth, 3 the eyes |
| `layer frames LAYER TABLE`, `layer animated LAYER` | gives it a [table](#tables) of frames, and starts it |

Movements go on by themselves while the script continues:

| Command | |
|---|---|
| `move LAYER X,Y TIME` | `move 3 200,0 0.5s` |
| `fade LAYER ALPHA TIME` | |
| `animate LAYER X,Y TIME [rotate=0 scale=256 alpha=128 curve=0]` | everything at once. `curve=2` starts slowly, `-2` ends slowly |
| `wait animation LAYER`, `stop animation LAYER` | |

`read at LAYER A B`, `read alpha LAYER A R G B` and `read scale LAYER SX SY RX RY RZ` keep the current values in variables.

### Effects

| Command | |
|---|---|
| `effect grey STRENGTH [sepia]` | 0 to 255 |
| `effect blur STRENGTH [direction=both]` | also `horizontal`, `vertical` |
| `effect haze STRENGTH RIPPLES` | |
| `effect sparks`, `effect rays` | |
| `effect off`, `effect clear` | off: what is on the screen finishes. clear: at once |
| `vibrate TABLE`, `vibrate off` | the gamepad, with a [table](#tables) |

Effects stay until they are turned off. All take `channel=0`, 0 to 3, to have several, and the first five `depth=0`, like the depth of layers.

### Sound

| Command | |
|---|---|
| `music N [volume=100 fade=0]` | plays a track in a loop, instead of the one that was playing. `fade` is how long it takes to reach the volume |
| `music stop [fade=0]` | |
| `music volume N [fade=0]` | |
| `sound N [channel=0 volume=100 fade=0 loop]` | channels 0, 1 and 2 |
| `sound stop [channel=0 fade=0]`, `sound volume N [channel=0 fade=0]` | |
| `voice N`, `voice stop` | without text. For a line, use `voice=` |

`music start N` and `sound start N [channel=0 loop]` do not touch the volume, which stays as it was: 0 after a stop.

### Waits

| Command | |
|---|---|
| `wait TIME` | a click or skip cuts it short |
| `wait noskip TIME` | skip doesn't |
| `wait click`, `wait transition`, `wait animation LAYER` | |
| `wait frame` | |

### Text window

| Command | |
|---|---|
| `textbox show`, `textbox hide` | |
| `textbox normal`, `textbox full` | the box at the bottom, or the full page |
| `textbox normal fade`, `textbox full fade`, `textbox full dim [image=232 alpha=80]` | the same with a cross-fade. `dim` darkens the picture behind, with layer 5 |
| `window show WINDOW`, `window hide WINDOW`, `window at WINDOW X,Y`, `window area WINDOW X,Y,W,H`, `window frame WINDOW N`, `window font WINDOW N`, `cursor N` | the pieces. `WINDOW` is `main` or `name`; numbers in [opcodes.md](opcodes.md#text) |

### System

| Command | |
|---|---|
| `title N`, `show title TIME` | the scene has title N, from the game's own list; shows it in the corner |
| `savepoint` | |
| `counter off`, `counter on` | around a loop that doesn't always take the same number of turns, so that saves made later load in the right place |
| `movie N`, `ending N`, `unlock image N`, `unlock music N` | |
| `controls BITS`, `system N [value=0]` | `39` in [opcodes.md](opcodes.md#system) |

### Tables

They go at the start of the scene, or after a `goto` or `return`:

```
frames blinking:
    0 for 120
    1 for 6
    loop_count = 1
    0 loop
vibration bump:
    200,100 for 10
    0,0 for 5
    end
```

In `frames`, each line is a frame of the image and for how long. It ends in `loop`, `stay` or `hide`. A variable can be set on the way.
In `vibration`, the strong motor, the weak one and the time, up to `loop` or `end`. `data name: 01 02 FF` is a table of bytes.

### raw

`raw` and an instruction in [`ccscript.py`'s form](mods.md#syntax), for what has no command. The game's script doesn't need it.

```
raw 1d 7, $E0, -20
raw 0c $40, @done
done:
```

A row of a menu or a switch goes on the next line, with its own `raw`: `raw - 1, h65535, h65535, @done, "Text"`.

## Testing

```sh
tools/ccstory.py armar script/ "/path/to/game" test/10-mine/      # test/ is a mods folder just for this
CCRT_MODS=test CCRT_SAVE_DIR=/tmp/try ./ccrt.sh -s 352            # start at scene 352, with separate saves
tools/ccstory.py probar "/path/to/game"                           # checks the tool: extracting and building gives the original back
```

Starting in the middle there is no picture, music, window or variable from before. Do not save there: loading always runs from scene 0. More in
[Trying a change quickly](mods.md#trying-a-change-quickly).

## Saves and read text

A save stores how many instructions had run since the start of the game, and which choices were made. Loading runs them again.

- **Changing** a text, or the number of a picture, sound or voice, does not affect saves.
- **Adding, removing or moving** lines makes the saves that had already gone through that place load somewhere else: before or after the right point, and with
  its variables. Adding or removing a `voice=` or a `transition=` counts too. `armar` lists the scenes where this happens. Saves made before reaching them are fine.
- The same happens the other way round, with a save made with the mod and opened without it.
- So, after a change in an early scene, start a new game; and when testing, start the scene again instead of loading.

Read text is another list, by number. `armar` compares each scene with the game's and gives every text its own number back, also if other texts were added, removed or
moved around it. What was read stays read, and nothing else looks read. A translated text keeps the number of the original.

New texts take numbers that the game doesn't use, from scene 108 on. Before that the engine can't reach them, so new texts there have none: they work, but they never count as read, and "skip read text"
goes past them. The number comes from the text, so changing it makes the text unread again, while adding other texts doesn't.
Options already chosen work the same way.

An `sn.bin` always has to be built from the game's own (`armar script/ GAME …`), not from another mod: the numbers come from there.

## Problems

| Message | What it means |
|---|---|
| `no existe la orden X` | there is no command X. A text needs its quotes, and a label its colon |
| `no se entiende X` | usually, quotes that aren't closed |
| `no existe la etiqueta X` | nothing is called X in this scene |
| `la escena N no tiene ninguna entrada X` | that scene has no `entry X:` |
| `la etiqueta X está dos veces` | two labels with the same name in one scene |
| `no hay ninguna variable X` | add it to `names.txt` |
| `X es una palabra del lenguaje` | choose another name, or quote it if it is a speaker |
| `la sangría no coincide con la de arriba` | the spaces at the start don't match the lines above |
| `falta lo de adentro, con más sangría` | a line ending in `:` with nothing inside |
| `X no lleva Y`, `X: sobra Y`, `X: falta Y` | X doesn't take Y, has it in excess, or needs it |
| `falta la unidad de N` | write `300ms` or `0.3s` |
| `las escenas nuevas van seguidas, desde la N` | new scenes have to be numbered without gaps |
| `cambió la cantidad de instrucciones en las escenas …` | a warning: see [saves](#saves-and-read-text) |

| What happens | What to look at |
|---|---|
| Nothing changes | does ccrt list the mod at startup? Does a later mod have an `sn.bin`? |
| Boxes or blanks instead of letters | the mod needs a [font with them](mods.md#characters-outside-shift-jis) |
| The text doesn't show | `textbox show` |
| The first text of a branch appears under the question | `clear text` at the start of the branch |
| `demasiadas instrucciones sin ceder` in the terminal | a loop without a `wait` inside |
| ccrt closes at the end of the scene | normal with `-s`: there is nowhere to return to |

## Sharing

A built `sn.bin` and the extracted files contain the game's script: do not publish them. What is yours is what you wrote: scenes made from scratch, `names.txt`
with your own names, and a patch without context:

```sh
diff -U0 -r original_script/ script/ > my_mod.patch      # patch -p1 -d script/ < my_mod.patch
```

Check it before publishing: a line of the game that you changed or removed is in the patch too.
