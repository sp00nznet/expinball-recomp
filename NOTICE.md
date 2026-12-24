# Notice

The MIT license in [LICENSE](LICENSE) covers what is ours in this repository:
the lift drivers (`run_lift.py`, `tools/lift16bit.py`), the host (`src/runtime`), the build
scripts, the tools and the documentation. It does not cover the game.

*Extreme Pinball* is © Epic MegaGames, Digital Extremes and their successors, its MASI sound drivers are
Joshua C. Jensen's, and none of it is ours to license. Its program, data and music are not in this
repository and are excluded by `.gitignore`.

- You need your own copy of the game to use any of this.
- Lifted code is a derivative work of the binary it came from. Anything the
  pipeline writes into `work/`, `analysis/`, `data/` or `src/recomp/gen/`
  carries whatever license the original carries, not this one.
- No crack or patch is used. The programs lifted are the CD's own,
  pinned by SHA-1 in `run_lift.py` and `tools/lift16bit.py`.

## Where the code comes from

| Path | From | License |
|---|---|---|
| `run_lift.py`, `build.cmd`, `src/runtime/main.c`, `src/runtime/blit.c`, `tools/disas.py`, `tools/setup.ps1` | our [Earthworm Jim](https://github.com/sp00nznet/ewj-recomp) recomp | MIT (ours) |
| `tools/lift16bit.py` | our [Epic Pinball](https://github.com/sp00nznet/epicpinball) recomp | MIT (ours) |
| the DOS/4GW host, the lifters, the Sound Blaster, the presenter (not vendored; built from a checkout beside this one) | [pcrecomp](https://github.com/sp00nznet/pcrecomp) | MIT (ours) |
| the FM chip, inside pcrecomp | [ymfm](https://github.com/aaronsgiles/ymfm), Aaron Giles | BSD-3-Clause |

There is no third-party code in this repository.
