# Status

2026-12-24. Every line marked "works" was seen in the recompiled program's own frames, in a headless
run on a Windows VM.

| Stage | State |
|---|---|
| Unpacking the disc | works from a CUE with its BIN, an ISO, a folder and a drive: 107 files. No manual or CD check was met |
| Lift of `MAIN.EXE` and the four tables | 3,749 functions, 0 errors |
| Lift of `EXTREME.EXE`, the MASI mixer and its Sound Blaster driver | 343 functions, run on a 16-bit CPU of their own |
| Logo, menu | work: Begin, the table, the number of players, High Scores, Credits, Quit. Options and the number of balls are untested |
| Medieval Knights, Rock Fantasy, Urban Chaos, Monkey Mayhem | each played by a script from the plunger through three balls to the game over: the score rises, bumpers, targets, ramps and lamps work, the dot display shows the score, the modes and their animations |
| Match, game over, high scores | work: a name typed for first place is in the list after a restart. The game writes the list when it leaves by Quit, so closing the window loses it |
| The attract tour and the demo game | work |
| Pause, Esc to leave a game, the arrows as flipper keys | work |
| Speed | 70.0 pictures a second, one a retrace, three steps of the ball's physics in each, as the game sets its timer |
| Scrolling | even: the tour moves 2 lines each picture, and in 15 minutes of following the ball the view stopped once for a picture between two steps of 3 lines or more. The gap between pictures is 14.1 to 14.5 ms (1st to 99th percentile) |
| Music and effects | work, by measurement of the mix, not by ear: with the game's music volume at 0 the menu is silent and the table gives separate bursts of effects; with it up there is music throughout, also in the pause |
| Long runs | 15 minutes at a time, up to four copies at once, without a fault: more than 200 balls |
| **Known fault** | once in those balls the next ball never came: Medieval Knights, the second ball, the dot display blank and the music playing on. Esc twice ended that game. Not seen again and not understood; whether the original does it is unknown |
| `Setup.cmd` | works from a fresh clone on a Windows VM, from the CUE, tools already there: about a minute, and the exe it built played a ball. Installing the tools, and the launcher, are untested |
| A game for two | works: the players take turns, each with a score of their own |
| The window, a real screen, a real pad | untested with this game; the presenter and the pad code are pcrecomp's, shared with its other recomps |
| `SETUP.EXE` and the other sound cards | not supported: the host writes `SOUNDCRD.INF` for a Sound Blaster |
| Linux, macOS | no |
