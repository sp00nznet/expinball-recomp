# Changelog

## [Unreleased]

### Fixed
- `build.cmd`, which Setup runs, takes a pcrecomp path with a space in it.

## [0.1.0] - 2026-12-25

- `tools/unpack.py` lays out the CD, from the disc or an image of it.
- `MAIN.EXE` and the four table programs lifted with 0 errors; `EXTREME.EXE`, the MASI mixer and its Sound
  Blaster driver lifted by the 16-bit lifter and run beside them (`real16.c`).
- The host: the installed folder as `C:\XPIN`, a Sound Blaster, pcrecomp's window and pad keys, headless
  runs with a mailbox, and a player that watches the ball (`--auto`).
- `blit.c` runs the drawing code the game compiles for itself.
- `Setup.cmd` and the launcher's files.
- The whole table as a view: `--whole-table`, F10's menu, `whole_table` in `xpinball.ini`. Off by default.
- The ball that never came on Medieval Knights: found in the original's own data, and mended.
- `--fast`, `--seed` and `--replay`: test runs about 20 times as fast that come out the same every time.
- What F9, F11, F12 and the whole-table item change in `--classic` is no longer saved over your own settings.
