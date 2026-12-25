# Extreme Pinball — Static Recompilation

Static recompilation of **Extreme Pinball** (Digital Extremes / Epic MegaGames, 1995) for DOS to a native
Windows program. The game, its four table programs and its 16-bit sound system are lifted to C and built into
a host of their own. No emulator, no DOSBox.

Built on the [pcrecomp](https://github.com/sp00nznet/pcrecomp) toolchain: its LE front end and its 16-bit
lifter translate the programs, and its DOS/4GW host (`runtime/dos32`) answers DOS, DPMI, the VGA, the timer,
the keyboard and the Sound Blaster. The host comes from the
[Earthworm Jim](https://github.com/sp00nznet/ewj-recomp) recomp, the 16-bit lift driver from
[Epic Pinball](https://github.com/sp00nznet/epicpinball)'s, whose sound system this game shares.

![A ball in play on Medieval Knights](docs/screenshots/table-a.png)

## What it adds

- **The whole table at once.** A setting (F10, or `whole_table=1` in `xpinball.ini`) shows all of the table
  with the dot display under it, instead of the view that follows the ball. Best on a big or an upright screen.
  It is off until you turn it on, and the game plays the same.
- **A window of its own.** F11 or Alt+Enter is fullscreen, F12 goes through the scalings, F9 is vivid
  color, F10 the settings menu. The picture keeps its 4:3 shape, and what you choose is saved in
  `xpinball.ini`.
- **An Xbox pad.** The triggers or bumpers work the flippers, the left stick or the d-pad pulls the plunger,
  Y, X and B nudge the table, A chooses in the menus, Start pauses. `controller.ini` beside the program
  changes the buttons.
- **One fault of the original mended**: on Medieval Knights, once in a few hundred balls, the next ball never
  came ([why](docs/bringup.md#the-ball-that-never-came)).
- `--classic` starts with plain pixels, natural color and the scrolling view, whatever the settings say, and
  leaves that fault in.

Otherwise the game is untouched: the same speed, rules and look.

## Getting Started

You need **your own copy** of *Extreme Pinball* for DOS: the CD, or an image of it (`.cue` with its `.bin`, or
`.iso`). Nothing from the game is in this repository or downloaded for you; everything is built on your machine
from your copy.

### The setup script

`Setup.cmd` does all of the steps below. A folder with an image in it will do too.

1. Download this repository and unzip it somewhere with 500 MB free.
2. Windows: double-click **`Setup.cmd`** and give it the CD's drive or the image. Linux and macOS: not yet.
3. Play with the **`Extreme Pinball`** shortcut in that folder.

### Building by hand

1. Install Python 3.10+ with `pefile` and `capstone`, Visual Studio 2022 with clang-cl, CMake and
   Ninja.
2. Put [pcrecomp](https://github.com/sp00nznet/pcrecomp) beside this folder (or name it with
   `PCRECOMP`).
3. Lay the game out, lift and build:

   ```
   py -3 tools\unpack.py "Extreme Pinball.cue" game
   py -3 run_lift.py
   py -3 tools\lift16bit.py
   build.cmd
   ```

4. Play: `build\xpinball.exe`. The first run copies the game to `data\` and plays there, so your copy is
   never written to.

### Keys

**Shift**, **Ctrl**, **Alt** or the arrow on its side works a flipper. Hold **Down** and let go for the
plunger. **Space** nudges the table up, **Z** and **/** to the sides. **P** pauses, **Page Up** and
**Page Down** look around the table, **Enter** hides or shows the dot display, **Esc** twice ends the game. In the menus: the arrows and **Enter**.
Leave with **Quit**: the game writes its high scores then, not when the window is closed.
`data\XPIN\USER.TXT` has the game's own settings for the ball, the nudge and the volumes.

## Status

**Playable from the menu to the high scores.** All four tables were played by a script that watches the ball,
three balls each to the game over: bumpers, targets, ramps, lamps and the dot display work, the score rises, a
name goes into the high scores, and up to four players take turns. The Options screen works. Music and effects come from the game's own
Sound Blaster driver. The picture runs at the original's 70 frames a second and scrolls evenly.

Nobody has tried it on a real screen, with a real pad or by ear yet: the window and the pad were driven by a
script, on a Windows VM without a graphics card.

The full table is [docs/STATUS.md](docs/STATUS.md).

## Screenshots

Real output of the recompiled program, saved from the game's own framebuffer. The whole table, a setting:

| | |
|---|---|
| ![All of Medieval Knights](docs/screenshots/whole-a.png) | ![All of Monkey Mayhem](docs/screenshots/whole-d.png) |

And as the game was:

| | |
|---|---|
| ![The menu](docs/screenshots/menu.png) | ![Rock Fantasy](docs/screenshots/table-b.png) |
| ![Urban Chaos](docs/screenshots/table-c.png) | ![Monkey Mayhem](docs/screenshots/table-d.png) |
| ![A name for the high scores](docs/screenshots/high-score.png) | ![The Options screen](docs/screenshots/options.png) |

## Documentation

- [docs/STATUS.md](docs/STATUS.md): what works, and what nobody has tried
- [docs/bringup.md](docs/bringup.md): the disc, the programs, and every wall so far and its fix
- [docs/testing.md](docs/testing.md): headless runs, the mailbox, the player that watches the ball
- [ROADMAP.md](ROADMAP.md), [CHANGELOG.md](CHANGELOG.md)

## Contributors

See **[CONTRIBUTORS.md](CONTRIBUTORS.md)** for who did what. Thank you, all of you.

## License

MIT for this repository's own code ([LICENSE](LICENSE)). Extreme Pinball is © Epic MegaGames, Digital
Extremes and their successors; none of its files, and nothing generated from them, is in this repository
([NOTICE.md](NOTICE.md)).
