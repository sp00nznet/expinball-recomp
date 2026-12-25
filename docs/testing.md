# Testing: headless runs, the mailbox, screenshots

Never run the original program. Runs are headless (no window) and make no sound; screenshots are the
game's own framebuffer, taken at its retrace.

```
build\xpinball.exe --headless --watchdog 60 --shot 12 menu.bmp
```

| Flag | |
|---|---|
| `--game DIR` | your copy, as `tools/unpack.py` lays it out (default `game`) |
| `--data DIR` | the folder the game runs in, seen as `C:\` (default `data`; `XPIN` is made in it on the first run) |
| `--headless`, `--seconds S`, `--watchdog S` | no window; end after S seconds of guest time; end S real seconds after the start, whatever happens |
| `--shot S FILE`, `--keys "S:key,..."` | save the screen; press keys at S seconds |
| `--mailbox FILE` | read commands from FILE as they arrive |
| `--watch FILE` | a line per retrace: seconds, the last frame's work in ms, the table's top line, the player, the ball number, the score in thousands, then x, y and speed (16.16 hex) of each ball |
| `--auto` | watch the ball: work the flippers and the plunger, type ACE for the high scores and begin another game |
| `--games N` | the same for N games, then leave by the menu's Quit |
| `--scale MODE`, `--look natural\|vivid`, `--fullscreen`, `--windowed`, `--gdi`, `--no-pad` | the window (pcrecomp's presenter) |
| `--classic` | plain pixels and natural color, whatever the ini says |
| `--mute`, `--wav FILE` | no sound device (`PCRECOMP_MUTE=1` too); the mix into a WAV |
| `--log` | log the DOS host's calls (`SB_LOG=1`: the Sound Blaster's) |

## The mailbox

The file is taken and deleted as it is read, so write it elsewhere and rename it in place. Lines: a key
(`enter`, `esc`, `p`), `key+S` to hold it S seconds, `+key` and `-key` to hold and let go, `shot PATH`,
`burst N DT PREFIX` (N shots DT s apart), `peek ADDR N` (guest dwords, with the time), `poke ADDR V` (one
guest dword, hex), `dump FILE`, `where`, `vga`, `quit`. Keys follow one another 0.4 s apart.

## A whole game by script

```
build\xpinball.exe --headless --watchdog 400 --games 1 --watch w.txt --keys "12:down,13:up,14:enter,21:down+0.3"
```

The menu is up 12 s after the start. `down`, then `enter` once, twice or three times, picks the second, third or
fourth table; `up` and `enter` begins. `down` ends the tour of the table and starts the game. The balls
in a game are `NUMBALLS` in `data\XPIN\USER.TXT`. The game writes `SCORE_x.DAT` when it leaves by Quit.
If no new ball comes for 40 s, `--auto` says so and saves the program's memory as `stuck.bin`.
