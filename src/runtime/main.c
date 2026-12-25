/*
 * Extreme Pinball recomp - the host.
 *
 * The game's lifted code runs on pcrecomp's DOS/4GW host (runtime/dos32),
 * which answers DOS, DPMI, the VGA, the timer and the keyboard. This file is
 * the window around it (pcrecomp's presenter, runtime/present: F12 scaling,
 * F11 fullscreen, F10 settings, the pad), the frame dos32 composes, the keys
 * into it, where MAIN's table programs go, and the switches test runs use.
 * real16.c runs the 16-bit half: EXTREME.EXE and the sound drivers it loads,
 * which play on pcrecomp's Sound Blaster (sb.c).
 *
 * The game's drive C: is a data folder (default `data`) with XPIN in it, as
 * the CD's installer lays it out in full, copied from `game\cd` (tools/unpack.py)
 * the first time.
 *
 *   xpinball [--game DIR] [--data DIR] [--args A] [--headless]
 *          [--seconds S] [--watchdog S] [--shot S FILE]... [--keys "S:key,..."]
 *          [--mailbox FILE] [--log] [--mute] [--wav FILE] [--watch FILE] [--auto] [--games N] [--seed N] [--fast] [--replay FILE]
 *          [--scale MODE] [--look natural|vivid] [--fullscreen] [--windowed] [--classic] [--whole-table] [--gdi] [--no-pad]
 *
 * --keys presses a key (or does what a line of the mailbox does, "40:peek 436B24 1") at S seconds: enter
 * space esc up down left right ctrl alt shift rshift tab f1..f10, 0..9, a..z; key+S holds it S seconds, +key
 * presses it and leaves it down, -key lets it up. --watchdog ends the process S seconds after its start,
 * whatever the game is doing. --fast runs on a clock of its own as fast as the machine can, headless and
 * silent: the same options (and --seed, for --auto's dice) give the same run, to the last ball's position.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "dos32.h"
#include "audio.h"
#include "sb.h"
#include "real16.h"
#include "blit.h"
#include "present/present.h"

extern const uint32_t recomp_image_base, recomp_image_size, recomp_image_stack, recomp_entry_va;
extern const uint8_t recomp_image[];

static dos32_config cfg;
static int headless, mute, classic;
static const char* wav;
static double seconds;
static volatile LONG exit_code;

/* ---- test runs ------------------------------------------------------------ */

typedef struct { double at; char what[MAX_PATH]; } due_t;
#define NSHOTS 2048
static due_t shots[NSHOTS], keys[1024];
static int nshots, nkeys, ishot, ikey, held_key;
static double release_at;
static double now_s(void);

/* The picture, taken on the game's thread at each retrace: a page that is done. Read from another
 * thread at any time (dos32_frame), a mode X page is seen while its planes are being swapped. */
#define PIC_W 400
#define PIC_H 1100
static void watch(void);
static void play(void);
static void replay(void);
static const char* replaying;
static void script_step(void);
static CRITICAL_SECTION pic_lock;
static uint32_t pic[PIC_W * PIC_H];
static int pic_w = 320, pic_h = 200, pic_ok;

/* The whole table, a setting that is off by default. The game composes all 1,000 lines of a table in its own
 * memory and copies to the VGA the 336 around the ball; this shows that memory, with the dot display under it
 * as it is on the screen. It only reads: nothing the game does can depend on it. */
#define TABLE_H 995                   /* the last line its view reaches */
static int whole;
static int whole_table(uint32_t* out, int* h) {
    uint32_t pal[256], img = *(uint32_t*)dos32_mem(0x438834);
    int dots = *(int32_t*)dos32_mem(0x4348A0);
    if (!*(int32_t*)dos32_mem(0x438D5C) || !img) return 0;      /* no table is up */
    const uint8_t* p = dos32_mem(img);
    dos32_palette(pal);
    if (dots < 0 || dots > 64) dots = 64;
    memmove(out + TABLE_H * 320, out + (400 - dots) * 320, (size_t)dots * 320 * 4);
    for (int i = 0; i < TABLE_H * 320; i++) out[i] = pal[p[i]];
    *h = TABLE_H + dots;
    return 1;
}
static void take_picture(void) {
    int w, h;
    EnterCriticalSection(&pic_lock);
    if (dos32_frame(pic, PIC_W, PIC_H, &w, &h)) {
        if (whole && w == 320 && h == 400) whole_table(pic, &h);
        pic_w = w; pic_h = h; pic_ok = 1;
    }
    LeaveCriticalSection(&pic_lock);
    if (replaying) replay();
    watch();
    play();
    if (dos32_virtual_clock) script_step();
}


static int key_code(const char* k) {
    static const struct { const char* n; int sc; } t[] = {
        {"enter",0x1C},{"space",0x39},{"esc",0x01},{"up",0xE048},{"down",0xE050},
        {"left",0xE04B},{"right",0xE04D},{"ctrl",0x1D},{"alt",0x38},{"shift",0x2A},{"rshift",0x36},
        {"tab",0x0F},{"y",0x15},{"n",0x31},{"f1",0x3B},{"f2",0x3C},{"f3",0x3D},{"f4",0x3E},
        {"f5",0x3F},{"f6",0x40},{"f7",0x41},{"f8",0x42},{"f9",0x43},{"f10",0x44}};
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) if (!_stricmp(k, t[i].n)) return t[i].sc;
    if (k[0] == '0' && k[1] == 'x') return (int)strtol(k, NULL, 16);   /* a raw scancode */
    if (k[0] >= '1' && k[0] <= '9' && !k[1]) return 0x02 + (k[0] - '1');
    if (k[0] == '0' && !k[1]) return 0x0B;
    if (k[0] && !k[1]) {
        static const char row[] = "qwertyuiop\0\0\0\0asdfghjkl\0\0\0\0\0zxcvbnm";
        const char* p = memchr(row, k[0] | 0x20, sizeof row);
        if (p) return 0x10 + (int)(p - row);
    }
    return 0;
}

static void write_bmp(const char* path) {
    int w, h;
    static uint32_t frame[PIC_W * PIC_H];
    if (!pic_ok) { printf("[shot] no graphics mode yet (mode %02X)\n", dos32_video_mode()); return; }
    EnterCriticalSection(&pic_lock);
    memcpy(frame, pic, sizeof frame); w = pic_w; h = pic_h;
    LeaveCriticalSection(&pic_lock);
    FILE* f = fopen(path, "wb");
    if (!f) return;
    uint32_t stride = ((uint32_t)w * 3 + 3) & ~3u, size = stride * h;
    BITMAPINFOHEADER bh = { sizeof bh, w, h, 1, 24, BI_RGB };
    BITMAPFILEHEADER fh = { 0x4D42, sizeof fh + sizeof bh + size, 0, 0, sizeof fh + sizeof bh };
    fwrite(&fh, sizeof fh, 1, f);
    fwrite(&bh, sizeof bh, 1, f);
    uint8_t* row = calloc(1, stride);
    for (int y = h - 1; y >= 0; y--) {
        for (int x = 0; x < w; x++) {
            uint32_t p = frame[y * w + x];
            row[x * 3] = (uint8_t)p; row[x * 3 + 1] = (uint8_t)(p >> 8); row[x * 3 + 2] = (uint8_t)(p >> 16);
        }
        fwrite(row, stride, 1, f);
    }
    free(row);
    fclose(f);
    printf("[shot] %dx%d mode %02X -> %s\n", w, h, dos32_video_mode(), path);
}

/* Test runs: what is due, on a thread of its own (the game waits for long stretches without
 * touching the retrace, so nothing it does can be the clock). */
static LARGE_INTEGER qpf, qp0;
static double now_s(void) {
    LARGE_INTEGER t;
    if (dos32_virtual_clock) return dos32_time();
    QueryPerformanceCounter(&t);
    return (double)(t.QuadPart - qp0.QuadPart) / qpf.QuadPart;
}

/* --mailbox FILE: lines dropped into FILE while the game runs are done as they
 * arrive, 0.4 s apart: a key as in --keys, or a command (command(), below). The
 * file is deleted when read. Drives a headless run step by step. */
static char mailbox[MAX_PATH];

#define G32(va) (*(int32_t*)dos32_mem(va))

/* The work of a frame, for --watch: the time between an event taken from MAIN's queue (three a
 * retrace) and the next look at the queue, less its waits for the retrace. */
static double work_ms, busy_since;
void xp_wait(void (*lifted)(void)) {
    double t = now_s();
    if (dos32_virtual_clock)               /* --fast: straight to the retrace, or the tick that stands for it */
        while (!(recomp_in8(0x3DA) & 8) && !*dos32_mem(0x434E68)) dos32_advance(5e-5);
    lifted();
    if (busy_since) busy_since += now_s() - t;
}
void xp_event(void (*lifted)(void)) {
    if (busy_since) work_ms += (now_s() - busy_since) * 1000;
    lifted();
    busy_since = g_eax ? now_s() : 0;
    if (!g_eax && dos32_virtual_clock) dos32_advance(5e-5);
}

/* --watch FILE: a line per retrace while a table is up: seconds, the last frame's work in ms, the table's row at the top of the screen,
 * player, ball number, the player's score in thousands, then x y vx vy of each ball. */
static FILE* watching;
static void watch(void) {
    if (!watching) return;
    if (!G32(0x435F1C)) return;
    int p = G32(0x436B24), pl = p >= 0 && p < 4 ? G32(0x436A6C + 12 * p) : 0;
    fprintf(watching, "%.4f %.2f %d %d %d %d", now_s(), work_ms, G32(0x438844), p, G32(0x436B38), pl);
    work_ms = 0;
    for (uint32_t b = G32(0x435F1C); b && G32(b + 0xCC); b = G32(b + 0xCC))
        fprintf(watching, "  %X %X %X %X", G32(b), G32(b + 4), G32(b + 8), G32(b + 12));
    fputc('\n', watching);
}

/* --replay FILE: a --watch file played back. Each retrace the first ball is put where that file has it, ball by
 * ball of the game, so what a run on another clock did to the table's rules can be had again (the scores in this
 * run's own --watch say whether it was). */
static const char* replaying;
static void replay(void) {
    static struct { int n; int32_t v[4]; } *r;
    static int count, at, was;
    if (!r) {
        char line[512];
        FILE* f = fopen(replaying, "r");
        if (!f || !(r = calloc(1 << 20, sizeof *r))) { printf("[replay] no %s\n", replaying); ExitProcess(3); }
        while (count < 1 << 20 && fgets(line, sizeof line, f)) {
            r[count].n = sscanf(line, "%*f %*f %*d %*d %*d %*d %x %x %x %x", &r[count].v[0], &r[count].v[1], &r[count].v[2], &r[count].v[3]) == 4;
            count++;
        }
        fclose(f);
    }
    uint32_t b = G32(0x435F1C);
    int n = b && G32(b + 0xCC) && !G32(0x4348D8);
    if (n && !was) {                       /* the k-th ball: to where the file's k-th begins */
        static int k;
        k++; at = 0;
        for (int i = 0; at < count && !(r[at].n && !(at && r[at - 1].n) && ++i == k); ) at++;
        printf("[replay] %.2fs a ball, line %d of %d\n", now_s(), at + 1, count);
    } else if (at < count) at++;
    was = n;
    if (n && at < count && r[at].n) memcpy(dos32_mem(b), r[at].v, 16);
}

/* --auto: a player that watches the ball. It holds Down when a ball lies still in the plunger's lane,
 * works a flipper (Shift, left or right) when a ball comes down on the outer part of its blade,
 * types ACE at the end of a game, and begins another; --games N leaves by the menu's Quit after N.
 * Flippers: 0x436124 (their count at 0x436128), 218h bytes each: side at +8, how far up at +0Ch,
 * the rectangle last drawn at +1Ch. Balls: x and y in 16.16 table pixels. */
static int autoplay;    /* -1, or the number of games */
static uint32_t seed = 1;
static double dice(void) { seed = seed * 1103515245u + 12345u; return (seed >> 16 & 0x7FFF) / 32768.0; }
static void play(void) {
    enum { MAXF = 8 };
    static struct { int x0, y0, x1, y1, side, known; } f[MAXF];
    static uint32_t table;
    static double up[2], plunge, rest, hold;
    static const int key[2] = { 0x2A, 0x36 };
    double t = now_s();
    int n = G32(0x436128), want[2] = { 0, 0 }, waiting = 0;
    if (!autoplay) return;
    /* The game over: a name for the high scores if it asks, and later Down, which begins another. */
    static const int name[4] = { 0x1E, 0x2E, 0x12, 0x1C };
    static const struct { double at; int key; } again[] = { {35,0xE050}, {0} },
        quit[] = { {22,0x01}, {23,0x01}, {27,0xE050}, {27.5,0xE050}, {28,0xE050}, {28.5,0xE050}, {29,0xE050}, {29.5,0xE050},
                   {30,0xE050}, {30.5,0xE050}, {31.5,0x1C}, {0} }, *over = again;
    static double over_at; static int typed, games;
    int players = G32(0x4348C4), i = typed / 2, j = i - 4 * players;    /* each may be asked for a name */
    if (games == autoplay && typed) over = quit;
    if (G32(0x436B24) < players && over != quit) over_at = t, typed = 0;
    else {
        int k = j < 0 ? name[i % 4] : over[j].key;
        if (k && t > over_at + (j < 0 ? 12 + i / 4 * 7 + i % 4 : over[j].at + (players - 1) * 7) + typed % 2 * 0.2) {
            if (!typed) printf("[auto] %.1fs game over\n", t), games++;
            dos32_key(k, !(typed & 1));
            typed++;
        }
    }
    if (!G32(0x435F1C)) return;
    if (table != (uint32_t)G32(0x436124)) { table = G32(0x436124); memset(f, 0, sizeof f); }
    if (!table || n < 1 || n > MAXF) return;
    if (G32(0x4348D8)) return;              /* the game's own demo */
    for (int i = 0; i < n; i++) {
        uint32_t p = table + 0x218 * i;
        if (f[i].known || G32(p + 12) || !G32(p + 0x24)) continue;
        f[i].x0 = G32(p + 0x1C); f[i].y0 = G32(p + 0x20); f[i].x1 = G32(p + 0x24); f[i].y1 = G32(p + 0x28);
        f[i].side = G32(p + 8) & 1; f[i].known = 1;
        printf("[auto] flipper %d, side %d: %d,%d to %d,%d\n", i, f[i].side, f[i].x0, f[i].y0, f[i].x1, f[i].y1);
    }
    for (uint32_t b = G32(0x435F1C); G32(b + 0xCC); b = G32(b + 0xCC)) {
        int w = *(uint16_t*)dos32_mem(b + 0x74), h = *(uint16_t*)dos32_mem(b + 0x76);
        int x = (G32(b) >> 16) + w / 2, y = (G32(b + 4) >> 16) + h, vy = G32(b + 12);
        if (x > 290 && y > 850 && vy < 0x4000 && vy > -0x4000) waiting = 1;
        for (int i = 0; i < n; i++) {
            if (!f[i].known) continue;
            double u = (double)(x - f[i].x0) / (f[i].x1 - f[i].x0);
            if (f[i].side) u = 1 - u;                               /* 0 at the pivot, 1 at the tip */
            if (u < 0.45 || u > 1.1 || vy < 0) continue;
            double top = f[i].y0 + u * (f[i].y1 - f[i].y0) * 0.7;   /* the blade's upper edge there */
            if (y + vy / 65536.0 * 4 > top && y < f[i].y1 + 8) want[f[i].side] = 1;
        }
    }
    static double empty_at = 1e9;               /* until the first ball */
    if (G32(G32(0x435F1C) + 0xCC) || G32(0x436B24) >= G32(0x4348C4)) empty_at = t;
    else if (t > empty_at + 40) {                  /* the next ball should be here by now */
        printf("[auto] %.1fs no ball for 40 s\n", t);
        FILE* d = fopen("stuck.bin", "wb");                         /* 0x400000 up to the end of the heap */
        if (d) { fwrite(dos32_mem(0x400000), 1, 0xF00000, d); fclose(d); }
        empty_at = 1e9;
        if (dos32_virtual_clock) dos32_quit = 1;
    }
    for (int s = 0; s < 2; s++) {
        if (want[s] && !up[s] && (replaying || dice() < 0.8)) { dos32_key(key[s], 1); up[s] = t; }
        else if (up[s] && t > up[s] + 0.2) { dos32_key(key[s], 0); if (t > up[s] + 0.3) up[s] = 0; }
    }
    if (plunge) { if (t > plunge + hold) { dos32_key(0xE050, 0); plunge = 0; rest = t + 2; } }
    else if (!waiting) rest = t;
    else if (t > rest + 1.0) { dos32_key(0xE050, 1); plunge = t; hold = 0.6 + dice() * 0.7; printf("[auto] %.1fs plunger\n", t); }
}
/* A line that is not a key. 0 when it is one. */
static int command(const char* line, double t) {
    if (!strncmp(line, "shot ", 5)) write_bmp(line + 5);
    else if (!strncmp(line, "burst ", 6)) {   /* burst N DT PREFIX: N shots DT s apart, PREFIX000.bmp.. */
        int n; double dt; char pre[MAX_PATH];
        if (sscanf(line + 6, "%d %lf %259s", &n, &dt, pre) == 3)
            for (int k = 0; k < n && nshots < NSHOTS; k++, nshots++) {
                shots[nshots].at = t + k * dt;
                snprintf(shots[nshots].what, MAX_PATH, "%s%03d.bmp", pre, k);
            }
    }
    else if (!strcmp(line, "quit")) dos32_quit = 1;
    else if (headless && !strncmp(line, "ptest ", 6)) present_test(line + 6);   /* the picture now, drawn at every scaling, into DIR; with a window its thread owns the device */
    else if (!strcmp(line, "vga")) dos32_vga_dump();
    else if (!strncmp(line, "dump ", 5)) {   /* dump FILE: the program's image and data as they are now */
        FILE* d = fopen(line + 5, "wb");
        if (d) { fwrite(dos32_mem(recomp_image_base), 1, recomp_image_size, d); fclose(d); printf("[dump] %.3fs %s\n", now_s(), line + 5); }
    }
    else if (!strncmp(line, "peek ", 5)) {   /* peek ADDR N: N guest dwords */
        unsigned a = 0, n = 1;
        sscanf(line + 5, "%x %u", &a, &n);
        printf("[peek] %.3fs %08X:", now_s(), a);
        for (unsigned k = 0; k < n && k < 64; k++) printf(" %08X", G32(a + 4 * k));
        printf("\n");
    }
    else if (!strncmp(line, "poke ", 5)) {   /* poke ADDR V: one guest dword, to reach a level in a test */
        unsigned a, v;
        if (sscanf(line + 5, "%x %x", &a, &v) == 2) { G32(a) = (int32_t)v; printf("[poke] %.3fs %08X = %08X\n", now_s(), a, v); }
    }
    else if (!strcmp(line, "where")) {   /* the lifted function running, and code addresses on the stack */
        extern uint32_t g_cur_func, g_esp;
        printf("[where] in 0x%08X, esp 0x%08X:", g_cur_func, g_esp);
        for (int k = 0; k < 64; k++) {
            uint32_t v = *(uint32_t*)dos32_mem(g_esp + 4 * k);
            if (v >= recomp_image_base && v < recomp_image_base + 0x23DA6) printf(" %08X", v);
        }
        printf("\n");
    }
    else return 0;
    return 1;
}
static void read_mailbox(double t) {
    char line[MAX_PATH], mine[MAX_PATH + 4];
    snprintf(mine, sizeof mine, "%s.in", mailbox);   /* taken by renaming it: the next one can't be lost */
    if (!MoveFileExA(mailbox, mine, MOVEFILE_REPLACE_EXISTING)) return;
    FILE* f = fopen(mine, "r");
    if (!f) return;
    double at = t;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (command(line, t)) {}
        else if (line[0] && nkeys < 1024) {
            keys[nkeys].at = at;
            strcpy(keys[nkeys++].what, line);
            at += 0.4;
        }
    }
    fclose(f);
    remove(mine);
}

static void script_step(void) {
    double t = now_s();
    static int tick;
    if (mailbox[0] && ++tick % 40 == 0) read_mailbox(t);
    for (int i = ishot; i < nshots; i++)             /* in any order: a burst and --shot overlap */
        if (shots[i].at >= 0 && t >= shots[i].at) { shots[i].at = -1; write_bmp(shots[i].what); }
    while (ishot < nshots && shots[ishot].at < 0) ishot++;
    if (held_key && t >= release_at) {
        dos32_key(held_key, 0);
        held_key = 0;
    }
    while (!held_key && ikey < nkeys && t >= keys[ikey].at) {
        if (keys[ikey].what[0] == '+' || keys[ikey].what[0] == '-') {   /* +key goes down and stays, -key comes up */
            int sc = key_code(keys[ikey].what + 1);
            printf("[keys] %.1fs %s\n", t, keys[ikey].what);
            if (sc) dos32_key(sc, keys[ikey].what[0] == '+');
            ikey++;
            continue;
        }
        if (command(keys[ikey].what, t)) { ikey++; continue; }
        char* hold = strchr(keys[ikey].what, '+');   /* key+S: hold it S seconds */
        double dur = hold ? (*hold = 0, atof(hold + 1)) : 0.15;
        int sc = key_code(keys[ikey].what);
        printf("[keys] %.1fs %s\n", t, keys[ikey].what);
        ikey++;
        if (sc) { dos32_key(sc, 1); held_key = sc; release_at = t + dur; }
    }
    if (seconds > 0 && t >= seconds) { printf("[xp] %.0f s: done\n", seconds); dos32_quit = 1; }
}

static DWORD WINAPI script_thread(LPVOID p) {
    (void)p;
    for (;;) {
        script_step();
        double t = now_s();
        Sleep(5);
        /* This thread shares nothing with the game while it sleeps: the machine stood still, not the game. */
        if (now_s() - t > 0.25) printf("[host] %.3fs the machine stalled for %.2f s\n", t, now_s() - t);
    }
}

static int parse_due(const char* s, due_t* d, int n, int max) {
    while (s && *s && n < max) {
        char* end;
        d[n].at = strtod(s, &end);
        if (*end != ':') break;
        s = end + 1;
        int k = 0;
        while (*s && *s != ',' && k < MAX_PATH - 1) d[n].what[k++] = *s++;
        d[n].what[k] = 0;
        n++;
        if (*s == ',') s++;
    }
    return n;
}

static void xp_mute(int on) { audio_master(on ? 0 : 127); }

/* ---- the window: pcrecomp's presenter --------------------------------------- */

static int xp_frame(present_frame* f) {
    static uint32_t shown[PIC_W * PIC_H];   /* the presenter draws from it after we return */
    EnterCriticalSection(&pic_lock);
    memcpy(shown, pic, sizeof shown);
    int w = pic_w, h = pic_h;
    LeaveCriticalSection(&pic_lock);
    memset(f, 0, sizeof *f);
    f->px = shown; f->w = w; f->h = h; f->bpp = 32;
    f->aspect_w = 4; f->aspect_h = 3;    /* 320x400: the monitor shows it as a full screen */
    if (h > 600) { f->aspect_w = 1600; f->aspect_h = 3 * h; }   /* the whole table, its pixels the same shape */
    return 1;
}

/* The game's own keys: a Shift, Ctrl, Alt or arrow on its side works a flipper, Down pulls the plunger,
 * Space nudges the table up and Z and / to the sides, P pauses, Enter chooses in the menus. */
#define PAD_KEYS "; Extreme Pinball's Xbox controller (pcrecomp's mapper): each input presses a key.\r\n" \
    "stick_up = UPARROW\r\nstick_down = DOWNARROW\r\nstick_left = LEFTARROW\r\nstick_right = RIGHTARROW\r\n" \
    "dpad_up = UPARROW\r\ndpad_down = DOWNARROW\r\ndpad_left = LEFTARROW\r\ndpad_right = RIGHTARROW\r\n" \
    "lt = LEFTARROW\r\nlb = LEFTARROW\r\nrt = RIGHTARROW\r\nrb = RIGHTARROW\r\n" \
    "a = ENTER\r\nx = Z\r\ny = SPACE\r\nb = /\r\nstart = P\r\nback = ESCAPE\r\n"

/* F10's item, kept in xpinball.ini. */
enum { ID_WHOLE = 100 };
static void xp_menu(void* m) { AppendMenuA(m, MF_STRING | (whole ? MF_CHECKED : 0), ID_WHOLE, "Whole table (no scrolling)"); }
static void xp_command(int id) { if (id == ID_WHOLE) present_ini_set_int(present_title.section, "whole_table", whole = !whole); }

present_hooks present_title = {
    .name = "Extreme Pinball",
    .ini = "xpinball.ini",
    .section = "display",
    .frame = xp_frame,
    .key = dos32_key,
    .mute = xp_mute,
    .menu = xp_menu,
    .command = xp_command,
};

/* SOUNDCRD.INF, the file the CD's SETUP.EXE writes: the driver's first 24 bytes, and its name. The
 * settings themselves (port 220h, IRQ 5, DMA 1) are in the driver as it is on the disc. */
static void sound_inf(const char* dir) {
    char path[MAX_PATH], drv[MAX_PATH];
    uint8_t d[38];
    snprintf(path, MAX_PATH, "%s\\SOUNDCRD.INF", dir);
    snprintf(drv, MAX_PATH, "%s\\MDRV004R.MUS", dir);
    FILE* f = fopen(drv, "rb");
    size_t n = f ? fread(d, 1, 24, f) : 0;
    if (f) fclose(f);
    if (n != 24 || GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) return;   /* one that is there stays */
    d[24] = 12;
    memcpy(d + 25, "MDRV004R.MUS", 13);
    if ((f = fopen(path, "wb"))) { fwrite(d, 1, sizeof d, f); fclose(f); }
}

/* ---- the game's own functions the host takes over (run_lift.py, OVERRIDES) -------------------- */

/* MAIN.EXE's entry: first EXTREME.EXE, which loads the sound and then runs MAIN. */
static char xpin[MAX_PATH];
void xp_entry(void (*lifted)(void)) { real16_boot(xpin, lifted); }

/* MAIN loads a table's program into a block of its own heap and links it there. The lift has each table
 * at a fixed place (run_lift.py, OVL_BASE), so the loader's second block, the program, is that place. */
#define OVL(t) (0x500000u + 0x40000u * (t))
static int ovl_table, ovl_blocks;
/* The game's own fault, on the disc: a table's variables that should start at 0 hold what was in its linker's
 * memory, and the table stops the workers (the game's small tasks, numbered from 1) those variables name when it
 * resets. Medieval Knights has 0A5h in one (0x509EA6): when worker 165 is the one that waits for the end of a ball,
 * the next ball never comes. So the workers are numbered from where no variable of any table names one: 8 million
 * of them, weeks of play. --classic numbers them as the game did. */
#define WORKER_IDS 0x2F600000
void xp_overlay_load(void (*lifted)(void)) {
    const char* name = (const char*)dos32_mem(g_eax);      /* "TABLE_A.O32" */
    ovl_table = (name[6] & 0xDF) - 'A';
    if (ovl_table < 0 || ovl_table > 3) { printf("[xp] unknown table program %s\n", name); ExitProcess(3); }
    ovl_blocks = 2;
    printf("[xp] table program %s at %08X\n", name, OVL(ovl_table));
    lifted();
    if (!classic && G32(0x434E80) < WORKER_IDS) G32(0x434E80) = WORKER_IDS;
}
void xp_malloc(void (*lifted)(void)) {
    if (ovl_blocks && --ovl_blocks == 0) { g_eax = OVL(ovl_table); g_esp += 4; return; }
    lifted();
}
void xp_free(void (*lifted)(void)) {
    if (g_eax >= OVL(0) && g_eax < OVL(4)) { g_esp += 4; return; }
    lifted();
}

static DWORD WINAPI watchdog(LPVOID s) {
    Sleep((DWORD)(uintptr_t)s * 1000);
    printf("[xp] watchdog\n");
    TerminateProcess(GetCurrentProcess(), 124);
    return 0;
}

static DWORD WINAPI game_thread(LPVOID p) {
    (void)p;
    exit_code = dos32_run(&cfg);
    printf("[xp] exited (%ld)\n", exit_code);
    if (!headless) present_close();
    return 0;
}

int main(int argc, char** argv) {
    const char* game = "game";
    const char* data = "data";
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);   /* the presenter's lines, in order, in a redirected log */
    present_load_settings();             /* xpinball.ini; the options below override it */
    whole = present_ini_int("display", "whole_table", 0);
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--headless")) headless = 1;
        else if (!strcmp(argv[i], "--classic")) {      /* the monitor's plain pixels, whatever the ini says */
            classic = 1;
            present_title.section = "classic";     /* what is changed here is saved there: the player's settings stay */
            char* v[] = { argv[0], "--scale", "nearest", "--look", "natural" };
            for (int k = 1; k < 5; k++) present_arg(5, v, &k);
        }
        else if (present_arg(argc, argv, &i)) {}   /* --scale, --fullscreen, --gdi... */
        else if (!strcmp(argv[i], "--whole-table")) whole = 1;
        else if (!strcmp(argv[i], "--log")) cfg.log = 1;
        else if (!strcmp(argv[i], "--mute")) mute = 1;
        else if (!strcmp(argv[i], "--auto")) autoplay = -1;
        else if (!strcmp(argv[i], "--games") && i + 1 < argc) autoplay = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc) seed = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--replay") && i + 1 < argc) replaying = argv[++i];
        else if (!strcmp(argv[i], "--fast")) dos32_virtual_clock = headless = 1;
        else if (!strcmp(argv[i], "--watch") && i + 1 < argc) {
            watching = fopen(argv[++i], "w");
            if (watching) setvbuf(watching, NULL, _IOFBF, 16 << 20);   /* the disk must not hold up the game */
        }
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc) wav = argv[++i];
        else if (!strcmp(argv[i], "--game") && i + 1 < argc) game = argv[++i];
        else if (!strcmp(argv[i], "--data") && i + 1 < argc) data = argv[++i];
        else if (!strcmp(argv[i], "--watchdog") && i + 1 < argc)
            CloseHandle(CreateThread(NULL, 0, watchdog, (LPVOID)(uintptr_t)atoi(argv[++i]), 0, NULL));
        else if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = atof(argv[++i]);
        else if (!strcmp(argv[i], "--shot") && i + 2 < argc && nshots < NSHOTS) {
            shots[nshots].at = atof(argv[++i]);
            GetFullPathNameA(argv[++i], MAX_PATH, shots[nshots++].what, NULL);
        } else if (!strcmp(argv[i], "--keys") && i + 1 < argc) nkeys = parse_due(argv[++i], keys, nkeys, 1024);
        else if (!strcmp(argv[i], "--mailbox") && i + 1 < argc) GetFullPathNameA(argv[++i], MAX_PATH, mailbox, NULL);
        else {
            printf("usage: xpinball [--game DIR] [--data DIR] [--headless] [--seconds S] [--watchdog S]\n"
                   "       [--shot S FILE] [--keys \"S:key,...\"] [--mailbox FILE] [--log] [--mute] [--wav FILE] [--watch FILE] [--auto] [--games N] [--seed N] [--fast] [--replay FILE]\n"
                   "       [--scale MODE] [--look natural|vivid] [--fullscreen] [--windowed] [--classic] [--whole-table] [--gdi] [--no-pad]\n");
            return 1;
        }
    }
    if (classic) whole = 0;
    static char root[MAX_PATH], src[MAX_PATH], from[MAX_PATH + 280], to[MAX_PATH + 280];
    WIN32_FIND_DATAA fd;
    GetFullPathNameA(data, MAX_PATH, root, NULL);
    GetFullPathNameA(game, MAX_PATH, src, NULL);
    snprintf(from, sizeof from, "%s\\cd\\MAIN.EXE", src);
    if (GetFileAttributesA(from) == INVALID_FILE_ATTRIBUTES) {
        printf("Extreme Pinball recomp: no %s. Run Setup.cmd, or tools\\unpack.py with your CD.\n", from);
        return 1;
    }
    snprintf(xpin, MAX_PATH, "%s\\XPIN", root);
    CreateDirectoryA(root, NULL);
    CreateDirectoryA(xpin, NULL);
    snprintf(from, sizeof from, "%s\\cd\\*", src);
    HANDLE dir = FindFirstFileA(from, &fd);
    do {                                 /* the CD's full installation, without its other games */
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        snprintf(from, sizeof from, "%s\\cd\\%s", src, fd.cFileName);
        snprintf(to, sizeof to, "%s\\%s", xpin, fd.cFileName);
        if (CopyFileA(from, to, TRUE)) SetFileAttributesA(to, FILE_ATTRIBUTE_NORMAL);
    } while (FindNextFileA(dir, &fd));
    FindClose(dir);
    sound_inf(xpin);
    cfg.root = root;
    cfg.cwd = "\\XPIN";
    cfg.args = "";
    cfg.progname = "C:\\XPIN\\MAIN.EXE";
    cfg.image = recomp_image;
    cfg.image_base = recomp_image_base;
    cfg.image_size = recomp_image_size;
    cfg.entry = recomp_entry_va;
    cfg.stack = recomp_image_stack;
    InitializeCriticalSection(&pic_lock);
    dos32_on_retrace = take_picture;
    dos32_code_at = blit_code_at;
    QueryPerformanceFrequency(&qpf);
    QueryPerformanceCounter(&qp0);
    printf("Extreme Pinball recomp: %s as C:\\\n", root);

    if (getenv("PCRECOMP_MUTE") && atoi(getenv("PCRECOMP_MUTE"))) mute = 1;
    audio_init(headless || mute);        /* a sound device unless headless or muted */
    sb_init(0x220, 5, 1);
    if (!dos32_virtual_clock) audio_pump(wav);                     /* without one, the mix at the clock's pace (and --wav) */

    if (!dos32_virtual_clock && (mailbox[0] || nkeys || nshots || seconds > 0)) CloseHandle(CreateThread(NULL, 0, script_thread, NULL, 0, NULL));
    HANDLE t = CreateThread(NULL, 256u << 20, game_thread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (headless) { WaitForSingleObject(t, INFINITE); return (int)exit_code; }
    timeBeginPeriod(1);                  /* or Windows makes the pad's 2 ms 16 */
    present_pad_ms = 2;                  /* a flipper must answer at once */
    present_pad_keys(PAD_KEYS);
    present_run();                       /* until the window closes, or the game ends */
    dos32_quit = 1;
    WaitForSingleObject(t, 5000);
    return (int)exit_code;
}
