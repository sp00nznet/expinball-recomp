/*
 * lifted16.h - what the lifted 16-bit C (tools/lift16bit.py) compiles against: pcrecomp's
 * recomp16/cpu.h, and the calls it makes out, answered by real16.c.
 */
#pragma once

#define RECOMP_IRQ               /* loops poll */
#define RECOMP_TRACE             /* each function says its name: real16.c's report when something is missing */
#include "recomp16/cpu.h"

void dos_int21(CPU *cpu);
void bios_int10(CPU *cpu);
void bios_int16(CPU *cpu);
void mouse_int33(CPU *cpu);
void int_handler(CPU *cpu, unsigned num);

uint8_t  port_in8(CPU *cpu, uint16_t port);
uint16_t port_in16(CPU *cpu, uint16_t port);
void     port_out8(CPU *cpu, uint16_t port, uint8_t v);
void     port_out16(CPU *cpu, uint16_t port, uint16_t v);

void recomp_dispatch(CPU *cpu, uint16_t seg, uint16_t off);   /* jmp: no frame */
void dispatch_near(CPU *cpu, uint16_t cs, uint16_t off);      /* call: 2-byte frame pushed */
void dispatch_far(CPU *cpu, uint16_t seg, uint16_t off);      /* call: 4-byte frame pushed */
void recomp_div0(const char *what);

typedef struct { uint32_t addr; void (*fn)(CPU *); } RecompFunc;

/* One lifted program or driver: tools/lift16bit.py's <image>_table.c. */
typedef struct {
    const char *name, *file;      /* "sb", "MDRV004R.MUS" */
    uint16_t load_seg;            /* the segment its first byte was lifted at */
    uint32_t size, fnv;           /* of the file the lift was made from */
    unsigned nfuncs;
    const RecompFunc *funcs;      /* sorted by image-relative linear address */
} LiftedImage;
extern const LiftedImage g_img_xt, g_img_mlpr, g_img_sb;
