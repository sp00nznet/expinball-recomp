# Status

2026-12-25. Every line marked "works" was seen in the recompiled program's own frames, in a headless
run or a window on a Windows VM.

| Stage | State |
|---|---|
| Unpacking the disc | works from a CUE with its BIN, an ISO, a folder and a drive: 107 files. No manual or CD check was met |
| Lift of `MAIN.EXE` and the four tables | 3,749 functions, 0 errors |
| Lift of `EXTREME.EXE`, the MASI mixer and its Sound Blaster driver | 343 functions, run on a 16-bit CPU of their own |
| Logo, menu | work: Begin, the table, the number of players, High Scores, Credits, Quit, 3 or 5 balls |
| Options | the volumes, stereo, the scoreboard's color and visibility all change; what is set is there again after leaving by Quit and starting anew |
| Medieval Knights, Rock Fantasy, Urban Chaos, Monkey Mayhem | each played by a script from the plunger through three balls to the game over: the score rises, bumpers, targets, ramps and lamps work, the dot display shows the score, the modes and their animations |
| Match, game over, high scores | work: a name typed for first place is in the list after a restart. The game writes the list when it leaves by Quit, so closing the window loses it |
| The attract tour and the demo game | work |
| Pause, Esc to leave a game, the arrows as flipper keys | work |
| Speed | 70.0 pictures a second, one a retrace, three steps of the ball's physics in each, as the game sets its timer |
| The picture's resolution | the original's 320x400. The tables are bitmaps of 320x1000, so there are no more pixels to draw: the gain is in seeing more of the table, and in clean scaling |
| Scrolling | even: the tour moves 2 lines each picture, and in 15 minutes of following the ball the view stopped once for a picture between two steps of 3 lines or more. The gap between pictures is 14.1 to 14.5 ms (1st to 99th percentile) |
| Music and effects | work, by measurement of the mix, not by ear: with the game's music volume at 0 the menu is silent and the table gives separate bursts of effects; with it up there is music throughout, also in the pause |
| Long runs | six copies at once, 83 minutes each on the tests' own clock, without a crash or a hang |
| The ball that never came | understood and mended: the original's own fault, a number left in Medieval Knights' file ([bringup.md](bringup.md#the-ball-that-never-came)). A recorded game that hit it goes on; with `--classic` it still stops there. The same six long games on the four tables, twice: numbered as the original does, one stopped so within 537 balls; mended, none did in 666 |
| `Setup.cmd` | works from a fresh clone on a Windows VM, from the CUE, tools already there: about a minute, and the exe it built played a ball. Installing the tools, and the launcher, are untested |
| Games for two, three and four | work: 3 and 4 players with 5 balls each were played to the game over, taking turns, each with a score of their own |
| The window | works on a VM's desktop: five scalings, vivid color, fullscreen by F11 and Alt+Enter, F10's menu, the settings kept in `xpinball.ini`; `--classic` ignores them. 70 pictures a second, no gap over 17 ms in a minute and a half of play, with the whole table shown too. That desktop has no graphics card: Direct3D ran in software |
| The whole table (a setting, off by default) | works on all four tables. The game composes the whole table in memory, so nothing is made up. Shown to leave the game alone: 5 minutes of each table, with and without, give the same ball positions and scores to the byte |
| An Xbox pad | works with a stand-in for XInput: menus, plunger, the flippers by triggers and bumpers, pause, leaving a game, and other buttons set in `controller.ini` |
| A real screen, a real pad, a listener | untested |
| `SETUP.EXE` and the other sound cards | not supported: the host writes `SOUNDCRD.INF` for a Sound Blaster |
| Linux, macOS | no |
