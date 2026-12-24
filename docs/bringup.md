# Bring-up

## The disc

The US CD (volume dated 1995-10-31): one data track, no CD audio. The root holds the game; `BONUS` holds
demos of three other games, which `tools/unpack.py` leaves there. A full installation copies the root's
files (14 MB) and does not need the CD again, so neither does the recomp. No manual or CD check was met.

| File | |
|---|---|
| `EXTREME.EXE` | what you start: a 16-bit program that loads the sound and then runs `MAIN.EXE` |
| `MAIN.EXE` | the game: 32-bit, Watcom C, for DOS/4GW |
| `TABLE_A.O32` to `TABLE_D.O32` | each table's rules, as a program `MAIN.EXE` loads and links itself |
| `MDRV000R.MUS`, `MDRV001R.MUS` ... | Joshua Jensen's MASI sound system: a mixer, and a driver per card |
| `MUSIC_x.PSM`, `SND_x.BND` | songs and samples |
| `SETUP.EXE` | picks the card; it writes `SOUNDCRD.INF` |
| `USER.TXT` | the physics and the volumes, which the game reads as it starts and you may change |

All of them are as shipped: `run_lift.py` and `tools/lift16bit.py` read the disc's files, nothing patched.

## Three kinds of program

**`MAIN.EXE`** and the four tables are lifted together, by pcrecomp's 32-bit lifter. A table is a small
object file: imports by name, fixups, exports by name, then the image (`load_table` in `run_lift.py`). The
game puts it in a block of its heap; here each has an address of its own (0x500000, 0x540000...), and
`xp_overlay_load` hands the game's loader that block. The names are a gift: they say what 126 of `MAIN.EXE`'s
own functions and variables are.

**`EXTREME.EXE`** and the two MASI files are 16-bit, and stay resident under the game. `tools/lift16bit.py`
lifts them with pcrecomp's lift16, and `src/runtime/real16.c` runs them on a 16-bit CPU of their own over the
same low memory. The game asks for a sound by filling a buffer and calling a real-mode interrupt; the
Sound Blaster's interrupt goes to the driver. They are lifted for the segments they load at, which
the host checks.

**The code it writes for itself**: `MAIN.EXE` compiles each lamp and each flipper position into x86 code as a
table loads, and calls the result to draw it. `src/runtime/blit.c` carries it out: `mov [edi+n], imm` and
nothing else.

## The walls

| Wall | Fix |
|---|---|
| "can not be run directly" | `MAIN.EXE` wants `MASI=<address>` in its environment, which `EXTREME.EXE` puts there: that program is lifted too |
| Jumps to 0:0 in the sound loader | The host cleared its data after loading it |
| Functions only a pointer names | The interrupt handlers, `qsort` and `printf` helpers, the mixing routines: listed in `FORCED` |
| No lamps, no flippers | The compiled drawing code above |
| The dot display missing, the table's top in its place | dos32 did not know the VGA's split screen (Line Compare); now it does |

Two of the fixes are in pcrecomp's `runtime/dos32`: real-mode code beside the program (`dos32_on_real_int`),
and the split screen. The third it needs, a function for code the program wrote (`dos32_code_at`), came with
Earthworm Jim.

## Picture and pace

Unchained VGA, 320x400 in 256 colours at 70 Hz. The table is 1,000 lines tall and scrolls in the upper 336
lines; the 128x32 dot display is the lower 64, drawn at address 0 with the split screen, so it stands still.
The game moves the view a sixth of the way to where the ball is, once a frame, at most 20 lines.

## Addresses

| | |
|---|---|
| 0x436A6C | the four players, 12 bytes each: a pointer to the score, in thousands |
| 0x436B24, 0x436B38, 0x4348C8 | the player, the ball in play, the balls in a game |
| 0x435F1C | the balls: x and y at +0 and +4 (16.16 table pixels), speed at +8 and +0Ch, the next at +CCh |
| 0x436124, 0x436128 | the flippers (218h bytes each) and their number |
| 0x438844 | the table's line at the top of the screen |
| 0x4348D8 | 1 in a demo |
| 0x40B0CA | the wait for the retrace |
