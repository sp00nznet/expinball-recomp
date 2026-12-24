/* real16.h - EXTREME.EXE and the MASI sound drivers, the real-mode half of the game (real16.c). */
#pragma once

/* Runs EXTREME.EXE in low memory, from the program's entry point, until it starts MAIN.EXE: then calls
 * `main32` with EXTREME's arguments in the program's PSP. `dir` is the host folder of the game's files. */
void real16_boot(const char *dir, void (*main32)(void));
