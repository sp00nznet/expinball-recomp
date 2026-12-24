/*
 * blit.c - the code Extreme Pinball writes for itself.
 *
 * MAIN.EXE compiles each lamp and each sprite's cell into x86 as it loads them (0x418078, 0x418584) and
 * calls the result to draw it. None of it exists before the game runs, so it can't be lifted; dos32 asks
 * blit_code_at() for those addresses, and this carries out the bytes. The two generators write only:
 *   pusha; mov edi, eax; mov [edi+disp32], imm (4, 2 or 1 bytes), again and again; popa; ret
 * Anything else stops the program with a message, rather than drawing on with it. A third generator in
 * MAIN (0x417E70, straight to the VGA) has no caller.
 */
#include <stdio.h>
#include <stdlib.h>

#include "recomp_types.h"
#include "dos32.h"
#include "blit.h"

static uint32_t entry;                /* where the run about to start begins */

static void bad(uint32_t at) {
    printf("[blit] 0x%08X in the code at 0x%08X:", at, entry);
    for (int i = 0; i < 16; i++) printf(" %02X", MEM8(at + i));
    printf("\n");
    exit(3);
}

static void run_code(void) {
    uint32_t ip = entry;
    if (MEM8(ip) != 0x60 || MEM16(ip + 1) != 0xF88B) bad(ip);
    for (ip += 3;;) {
        uint8_t op = MEM8(ip), m = MEM8(ip + 1);
        if (op == 0xC7 && m == 0x87) { MEM32(g_eax + MEM32(ip + 2)) = MEM32(ip + 6); ip += 10; }
        else if (op == 0xC6 && m == 0x87) { MEM8(g_eax + MEM32(ip + 2)) = MEM8(ip + 6); ip += 7; }
        else if (op == 0x66 && m == 0xC7 && MEM8(ip + 2) == 0x87) { MEM16(g_eax + MEM32(ip + 3)) = MEM16(ip + 7); ip += 9; }
        else if (op == 0x61 && m == 0xC3) { g_esp += 4; return; }
        else bad(ip);
    }
}

/* Only what the DPMI heap holds: a call to a wrong address stays an error. */
recomp_func_t blit_code_at(uint32_t va) {
    if (va < 0x01000000u || va >= 0x05000000u) return NULL;
    entry = va;
    return run_code;
}
