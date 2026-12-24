/*
 * real16.c - the real-mode half of the game.
 *
 * You start EXTREME.EXE, a 16-bit program. It loads the MASI sound system's mixer and card driver,
 * puts a handler on a free interrupt vector and runs MAIN.EXE, which asks it for every song and sample
 * through a buffer in low memory and that vector (DPMI's "simulate a real-mode interrupt"). The card's
 * interrupt goes to the driver in real mode too. All three are lifted with pcrecomp's lift16 and run
 * here on a CPU of their own, over dos32's low memory.
 *
 * DOS is dos32's (dos32_real_int), but for what differs in real mode: memory blocks, vectors, EXEC.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lifted16.h"
#include "real16.h"
#include "dos32.h"

/* dos32's, from recomp_types.h, which can't be included beside recomp16's cpu.h */
uint8_t recomp_in8(uint32_t port);
void recomp_out8(uint32_t port, uint8_t v);
void recomp_int(int n);
extern void (*recomp_yield_hook)(void);
extern uint32_t g_eax, g_ebx, g_edx;

/* Low memory: dos32 leaves 8000h to 9F000h to programs. The first 512 KB are EXTREME's, as DOS gave it
 * all there was; the rest is left for MAIN's own DOS blocks. */
#define PSP     0x0800
#define TOP     0x8800
#define ENV     0x8800            /* its environment */
#define STACK   0x8840            /* the stack an interrupt from protected mode gets: 8 KB */
#define END     0x8A40

static CPU cpu16;
int g_recomp_tick_budget = 1;
static struct { uint16_t seg, off; } vec[256];
static void (*start32)(void);
static const LiftedImage *const images[] = { &g_img_xt, &g_img_mlpr, &g_img_sb };

/* The last functions entered (RECOMP_TRACE, lifted16.h), for the report below. */
static const char *trail[128];
static unsigned ntrail;
void recomp_enter(const char *fn) { trail[ntrail++ & 127] = fn; }

static void die(const char *what, unsigned a, unsigned b) {
    fprintf(stderr, "real16: %s %04X:%04X (last lifted cs %04X)\n", what, a, b, cpu16.cs);
    fprintf(stderr, "real16: ax=%04X bx=%04X cx=%04X dx=%04X si=%04X di=%04X bp=%04X ds=%04X es=%04X, stack %04X:%04X",
            cpu16.ax, cpu16.bx, cpu16.cx, cpu16.dx, cpu16.si, cpu16.di, cpu16.bp, cpu16.ds, cpu16.es, cpu16.ss, cpu16.sp);
    for (int i = 0; i < 24; i++) fprintf(stderr, " %04X", mem_read16(&cpu16, cpu16.ss, (uint16_t)(cpu16.sp + 2 * i)));
    fprintf(stderr, "\nreal16: the way here:");
    for (unsigned i = 0; i < 128; i++) if (trail[ntrail + i & 127]) fprintf(stderr, " %s", trail[ntrail + i & 127]);
    fprintf(stderr, "\n");
    exit(3);
}

/* ---- calls ---------------------------------------------------------------------------------- */

/* A driver must be where it was lifted; its 20 first bytes ("REAL16", its name) say which it is. */
static uint8_t tag[3][20];
static int checked[3];
static void where_images(void) {
    for (int i = 1; i < 3; i++)
        for (uint32_t s = PSP; s < TOP; s++)
            if (!memcmp(cpu16.mem + s * 16, tag[i], 20))
                fprintf(stderr, "real16: %s is at %04X, lifted at %04X (LAYOUT in tools/lift16bit.py)\n",
                        images[i]->file, s, images[i]->load_seg);
}
static void check_image(int i) {
    if (checked[i] || i == 0) return;
    if (memcmp(cpu16.mem + images[i]->load_seg * 16, tag[i], 20)) {
        where_images();
        die("a call to a driver that is not there", images[i]->load_seg, 0);
    }
    checked[i] = 1;
}

static void (*find(uint16_t seg, uint16_t off))(CPU *) {
    uint32_t lin = seg * 16u + off;
    for (int i = 0; i < 3; i++) {
        const LiftedImage *m = images[i];
        uint32_t a = lin - m->load_seg * 16u, lo = 0, hi = m->nfuncs;
        if (a >= m->size) continue;
        while (lo < hi) {
            uint32_t mid = (lo + hi) / 2;
            if (m->funcs[mid].addr == a) { check_image(i); return m->funcs[mid].fn; }
            if (m->funcs[mid].addr < a) lo = mid + 1; else hi = mid;
        }
        fprintf(stderr, "real16: %s+%04X is not lifted (FORCED in tools/lift16bit.py)\n", m->file, a);
    }
    where_images();
    die("nothing lifted at", seg, off);
    return NULL;
}

void recomp_dispatch(CPU *cpu, uint16_t seg, uint16_t off) {
    if (off == 0xFFFF) return;                 /* a popped return address: back to the C caller */
    find(seg, off)(cpu);
}
void dispatch_near(CPU *cpu, uint16_t cs, uint16_t off) { find(cs, off)(cpu); }
void dispatch_far(CPU *cpu, uint16_t seg, uint16_t off) { find(seg, off)(cpu); }
void recomp_div0(const char *what) { fprintf(stderr, "real16: divide error, %s\n", what); exit(3); }

/* A lifted interrupt handler, with the frame a real INT pushes; its IRET pops it. */
static void call_vector(CPU *cpu, unsigned n) {
    push16(cpu, cpu->flags);
    push16(cpu, 0xFFFF);
    push16(cpu, 0xFFFF);
    cpu->flags &= ~(FLAG_IF | FLAG_TF);
    find(vec[n].seg, vec[n].off)(cpu);
}

/* An interrupt from outside: on the stack in use, or its own when real mode is idle. */
static int depth;
static void interrupt(unsigned n, const dos32_rmregs *r) {
    CPU was = cpu16;
    if (!depth) { cpu16.ss = STACK; cpu16.sp = 0x2000; cpu16.flags = 0; }
    if (r) {
        cpu16.eax = r->eax; cpu16.ebx = r->ebx; cpu16.ecx = r->ecx; cpu16.edx = r->edx;
        cpu16.esi = r->esi; cpu16.edi = r->edi; cpu16.ebp = r->ebp; cpu16.ds = r->ds; cpu16.es = r->es;
    }
    depth++;
    call_vector(&cpu16, n);
    depth--;
    cpu16 = was;
}

static int on_real_int(int n, dos32_rmregs *r) {
    if (!vec[n & 255].seg) return 0;
    interrupt(n & 255, r);                     /* MAIN looks at no registers after it: the buffer has it all */
    return 1;
}

void recomp_tick(CPU *cpu) {
    g_recomp_tick_budget = 2000;
    if ((cpu->flags & FLAG_IF) && recomp_yield_hook) recomp_yield_hook();
}

/* ---- ports ---------------------------------------------------------------------------------- */

uint8_t  port_in8(CPU *cpu, uint16_t port) { (void)cpu; return recomp_in8(port); }
uint16_t port_in16(CPU *cpu, uint16_t port) { return (uint16_t)(port_in8(cpu, port) | port_in8(cpu, (uint16_t)(port + 1)) << 8); }
void     port_out8(CPU *cpu, uint16_t port, uint8_t v) { (void)cpu; recomp_out8(port, v); }
void     port_out16(CPU *cpu, uint16_t port, uint16_t v) { recomp_out8(port, (uint8_t)v); recomp_out8(port + 1u, (uint8_t)(v >> 8)); }

/* ---- DOS ------------------------------------------------------------------------------------ */

/* Memory blocks, in paragraphs: first fit, sorted, as DOS's. */
static struct { uint16_t at, n; } blk[2048];
static int nblk;

static uint16_t mem_alloc(uint16_t n, uint16_t *largest) {
    uint32_t at = PSP, big = 0;
    for (int i = 0; i <= nblk; i++) {
        uint32_t end = i < nblk ? blk[i].at : TOP, room = end > at + 1 ? end - at - 1 : 0;   /* 1: DOS's own header */
        if (room >= n && nblk < 2048) {
            memmove(&blk[i + 1], &blk[i], (nblk - i) * sizeof blk[0]);
            blk[i].at = (uint16_t)(at + 1); blk[i].n = n; nblk++;
            return (uint16_t)(at + 1);
        }
        if (room > big) big = room;
        if (i < nblk) at = blk[i].at + blk[i].n;
    }
    *largest = (uint16_t)big;
    return 0;
}
static int mem_find(uint16_t at) { for (int i = 0; i < nblk; i++) if (blk[i].at == at) return i; return -1; }

static void ok(CPU *cpu) { cpu->flags &= ~FLAG_CF; }
static void fail(CPU *cpu, uint16_t e) { cpu->flags |= FLAG_CF; cpu->ax = e; }

/* EXTREME starts MAIN.EXE (through DOS4GW.EXE) with "MASI=<address of the buffer>" in its environment.
 * dos32's environment is at 0, ended by an empty string, and is 128 bytes: put it at the end. */
static void exec_main(CPU *cpu) {
    uint32_t env = mem_read16(cpu, cpu->es, cpu->bx);
    const char *path = (const char *)cpu->mem + cpu->ds * 16u + cpu->dx;
    const char *m = (const char *)cpu->mem + (env ? env : ENV) * 16;
    while (*m && strncmp(m, "MASI=", 5)) m += strlen(m) + 1;
    fprintf(stderr, "real16: EXTREME.EXE runs %s, %s\n", path, *m ? m : "without MASI");
    if (!*m) { fail(cpu, 2); return; }
    char *e = (char *)cpu->mem, name[64];
    while (*e) e += strlen(e) + 1;
    memcpy(name, e + 1, sizeof name); name[63] = 0;     /* 1, 0, the program's path */
    char *p = e + strlen(m) + 1;
    if (p + 4 + strlen(name + 2) > (char *)cpu->mem + 0x80) die("the environment is full", 0, 0);
    strcpy(e, m);
    *p = 0;
    memcpy(p + 1, name, 2);
    strcpy(p + 3, name + 2);
    fprintf(stderr, "real16: %d DOS blocks, the last ends at %04X\n", nblk, blk[nblk - 1].at + blk[nblk - 1].n);
    depth = 0;                                 /* from here on real mode only answers interrupts */
    start32();
    ok(cpu);
}

void dos_int21(CPU *cpu) {
    int i;
    switch (cpu->ah) {
    case 0x25: vec[cpu->al].seg = cpu->ds; vec[cpu->al].off = cpu->dx; return;
    case 0x35: cpu->es = vec[cpu->al].seg; cpu->bx = vec[cpu->al].off; return;
    case 0x29: cpu->al = 0; return;            /* a file name into an FCB nobody reads */
    case 0x37: cpu->al = 0; cpu->dl = '/'; return;
    case 0x48: {
        uint16_t big = 0, at = mem_alloc(cpu->bx, &big);
        if (at) { cpu->ax = at; ok(cpu); } else { fail(cpu, 8); cpu->bx = big; }
        return; }
    case 0x49:
        if ((i = mem_find(cpu->es)) < 0) { fail(cpu, 9); return; }
        memmove(&blk[i], &blk[i + 1], (nblk - i - 1) * sizeof blk[0]); nblk--;
        ok(cpu); return;
    case 0x4A: {
        if ((i = mem_find(cpu->es)) < 0) { fail(cpu, 9); return; }
        uint32_t room = (i + 1 < nblk ? blk[i + 1].at - 1u : TOP) - blk[i].at;
        if (cpu->bx > room) { fail(cpu, 8); cpu->bx = (uint16_t)room; return; }
        blk[i].n = cpu->bx; ok(cpu); return; }
    case 0x4B: exec_main(cpu); return;
    case 0x4C: fprintf(stderr, "real16: EXTREME.EXE ends (%d)\n", cpu->al); exit(cpu->al ? cpu->al : 4);
    case 0x62: cpu->bx = PSP + 1; return;
    }
    dos32_rmregs r = { cpu->edi, cpu->esi, cpu->ebp, 0, cpu->ebx, cpu->edx, cpu->ecx, cpu->eax, cpu->flags, cpu->es, cpu->ds };
    dos32_real_int(0x21, &r);
    cpu->edi = r.edi; cpu->esi = r.esi; cpu->ebp = r.ebp; cpu->ebx = r.ebx; cpu->edx = r.edx; cpu->ecx = r.ecx;
    cpu->eax = r.eax; cpu->es = r.es; cpu->ds = r.ds;
    cpu->flags = (uint16_t)((cpu->flags & ~(FLAG_CF | FLAG_ZF)) | (r.flags & (FLAG_CF | FLAG_ZF)));
}

void int_handler(CPU *cpu, unsigned n) {
    if (vec[n & 255].seg) { call_vector(cpu, n & 255); return; }
    fprintf(stderr, "real16: int %02X ax=%04X has no handler\n", n, cpu->ax);
}
void bios_int10(CPU *cpu) { int_handler(cpu, 0x10); }
void bios_int16(CPU *cpu) { int_handler(cpu, 0x16); }
void mouse_int33(CPU *cpu) { int_handler(cpu, 0x33); }

/* ---- the start ------------------------------------------------------------------------------ */

static uint8_t *load(const char *dir, const LiftedImage *m) {
    char path[600];
    snprintf(path, sizeof path, "%s\\%s", dir, m->file);
    uint8_t *d = malloc(m->size + 1);
    FILE *f = fopen(path, "rb");
    size_t n = f && d ? fread(d, 1, m->size + 1, f) : 0;
    if (f) fclose(f);
    uint32_t h = 0x811C9DC5u;
    for (size_t i = 0; i < n; i++) h = (h ^ d[i]) * 0x01000193u;
    if (n != m->size || h != m->fnv) {
        fprintf(stderr, "real16: %s is not the file this build was made from\n", path);
        exit(3);
    }
    return d;
}

#define W(p, o) ((p)[o] | (p)[(o) + 1] << 8)
static void put16(uint32_t at, uint16_t v) { cpu16.mem[at] = (uint8_t)v; cpu16.mem[at + 1] = (uint8_t)(v >> 8); }

void real16_boot(const char *dir, void (*main32)(void)) {
    start32 = main32;
    CPU *c = &cpu16;
    c->mem = dos32_mem(0);
    uint32_t a = g_eax, b = g_ebx, dx = g_edx;
    g_eax = 0x0100; g_ebx = END - PSP;
    recomp_int(0x31);                          /* the block from dos32 (cleared), so that MAIN gets none of it */
    if ((g_eax & 0xFFFF) != PSP) die("low memory starts elsewhere", g_eax & 0xFFFF, 0);
    g_eax = a; g_ebx = b; g_edx = dx;
    for (int i = 0; i < 3; i++) {
        uint8_t *d = load(dir, images[i]);
        memcpy(tag[i], d, 20);
        if (i == 0) {                          /* the MZ: header, image, fixups */
            uint32_t hdr = W(d, 8) * 16u, size = W(d, 4) * 512u - (W(d, 2) ? 512 - W(d, 2) : 0);
            uint8_t *at = c->mem + (PSP + 0x11) * 16;
            memcpy(at, d + hdr, size - hdr);
            for (int k = 0; k < W(d, 6); k++) {
                uint8_t *e = d + W(d, 24) + 4 * k;
                uint32_t p = (PSP + 0x11 + W(e, 2)) * 16u + W(e, 0);
                put16(p, (uint16_t)(W(c->mem, p) + PSP + 0x11));
            }
            c->ss = (uint16_t)(PSP + 0x11 + W(d, 14)); c->sp = (uint16_t)W(d, 16);
            c->cs = (uint16_t)(PSP + 0x11 + W(d, 22)); c->ip = (uint16_t)W(d, 20);
        }
        free(d);
    }
    if (g_img_xt.load_seg != PSP + 0x11) die("EXTREME.EXE was lifted for another place", g_img_xt.load_seg, 0);

    /* Its PSP at PSP+1 (after DOS's block header), environment and vectors. dos32 keeps the 32-bit program's PSP at 100h:
     * EXTREME reads vectors 60h to 66h from memory, under its command line, which is not made yet. */
    memset(c->mem + 0x180, 0, 0x80);
    static const char env[] = "PATH=C:\\XPIN\0COMSPEC=C:\\COMMAND.COM\0\0\1\0C:\\XPIN\\EXTREME.EXE";
    memcpy(c->mem + ENV * 16, env, sizeof env);
    uint32_t p = (PSP + 1) * 16;
    blk[0].at = PSP + 1; blk[0].n = TOP - PSP - 1; nblk = 1;
    put16(p, 0x20CD); put16(p + 2, TOP); put16(p + 0x2C, ENV);
    c->mem[p + 0x80] = 0; c->mem[p + 0x81] = 13;
    c->ds = c->es = PSP + 1;
    c->flags = FLAG_IF | 2;
    dos32_on_real_int = on_real_int;
    depth = 1;                                 /* it is running: an interrupt uses its stack */
    find(c->cs, c->ip)(c);
    die("EXTREME.EXE came back", c->cs, c->ip);
}
