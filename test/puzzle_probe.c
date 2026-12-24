/* Puzzle probe: opens chosen math puzzles through the game's own code path, answers them and
 * reports what happened. Test builds only (-DSSO_PUZZLE_PROBE=ON); driven by test/puzzles.py.
 *
 * SSO_PROBE="type,variant,sum,seed,pick,mode;..." where type 0-9, variant 0-1, sum 0-3 (add,
 * divide, multiply, subtract), seed 1-10, pick 0-3 (the game's second random choice) and mode is r (type the right answer), w (wrong answer first), m (miss: wrong three times) or
 * c (let the calculator work it out: answer+3-3=). SSO_PROBE_OUT is a prefix for screenshots; unset = none.
 * One "PROBE ..." line per puzzle goes to stderr.
 *
 * It walks to the first room door, then points that room's objects at the wanted puzzle and
 * presses Up. Game state used (offsets in DGROUP):
 *   784A type   784C variant*5   784E sum   7833+2t seed   5B9D+t sum   5BA7+t pick   5B93+t status
 *   (1 open, 2 solved, 3 missed)   7847 right answer   5B78 calculator on   5BB1+t wrong tries */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "ega.h"

int play_on(void), play_key(void), play_raw(void); void play_enter(CPU *cpu, const char *fn), play_tick(CPU *cpu, uint64_t now);   /* play_probe.c, when SSO_PLAY is set */

#define DG 0x13F3u
#define ADDR(o) (((uint32_t)DG << 4) + (o))
static CPU *C;
static unsigned rd8(unsigned o) { return C->mem[ADDR(o)]; }
static unsigned rd16(unsigned o) { return rd8(o) | rd8(o + 1) << 8; }
static void wr8(unsigned o, unsigned v) { C->mem[ADDR(o)] = (uint8_t)v; }
static void wr16(unsigned o, unsigned v) { wr8(o, v & 0xFF); wr8(o + 1, v >> 8); }

typedef struct { int type, var, sum, seed, pick; char mode; } Job;
static Job J[4000]; static int nj, cur;
enum { WAIT, HALL, DOOR, ROOM, OPENING, ASK, ANSWERED, VERDICT, LEAVING, DONE };
static int st = WAIT, shot, tries, calc;
static uint64_t t_st, now_ms, t_open;
static const char *out;
static int raw[16], rawn; static uint64_t raw_at;       /* raw make/break queue, 150 ms apart */
static int keys[64], kn, kp; static uint64_t key_at;
static char mods[1024];

static void set(int s) { st = s; t_st = now_ms; shot = 0; }
static void tap(int code) { raw[rawn++] = code; raw[rawn++] = code | 0x80; }
static void type_key(int k) { if (kn < 64) keys[kn++] = k; }
static void type_num(int v) { char b[16]; snprintf(b, sizeof b, "%d", v); for (char *p = b; *p; p++) type_key(*p); }
static void snap(const char *tag)
{
    if (!out) return;
    char n[300]; Job *j = &J[cur];
    snprintf(n, sizeof n, "%st%dv%do%ds%02dp%d%c_%s.ppm", out, j->type, j->var, j->sum, j->seed, j->pick, j->mode, tag);
    ega_dump_ppm(n);
}
static void init(void)
{
    static int done; if (done) return; done = 1;
    out = getenv("SSO_PROBE_OUT");
    const char *p = getenv("SSO_PROBE"); int n;
    while (p && *p && nj < 4000) {
        Job *j = &J[nj];
        if (sscanf(p, "%d,%d,%d,%d,%d,%c%n", &j->type, &j->var, &j->sum, &j->seed, &j->pick, &j->mode, &n) < 6) { fprintf(stderr, "PROBE bad job at: %.30s\n", p); exit(2); }
        nj++; p += n; if (*p == ';') p++;
    }
}
int probe_key(void)
{
    if (play_on()) return play_key();
    init();
    if (kp >= kn || now_ms < key_at) return -1;
    key_at = now_ms + 60;
    int k = keys[kp++]; if (kp == kn) kp = kn = 0;
    return k;
}
int probe_raw(void)
{
    if (play_on()) return play_raw();
    if (!rawn || now_ms < raw_at) return -1;
    int c = raw[0]; memmove(raw, raw + 1, --rawn * sizeof *raw); raw_at = now_ms + 150;
    return c;
}
/* Called on every guest function entry, before the function reads its state. */
void probe_enter(CPU *cpu, const char *fn)
{
    if (play_on()) { play_enter(cpu, fn); return; }
    C = cpu; init();
    if (!nj || st == DONE) return;
    Job *j = &J[cur];
    if (!strncmp(fn, "tm_", 3)) {                            /* picture module code that ran */
        if (!strstr(mods, fn + 3) && strlen(mods) < sizeof mods - 10) { strcat(mods, fn + 3); strcat(mods, " "); }
        return;
    }
    if (st == WAIT && !strcmp(fn, "fn_070D7")) { set(HALL); return; }
    if (st < ROOM) return;
    if (!strcmp(fn, "fn_0255C") && !rd8(0x11A6) && st <= OPENING) {   /* which object is the player at? */
        unsigned o = 0x6B2B + rd16(0x11A7) * 0x18;
        for (int i = 0; i < 4; i++, o += 6) { wr8(o, 11 + j->type); wr8(o + 1, 0); wr8(o + 3, 100); }
    } else if (!strcmp(fn, "fn_0283A")) {
        for (int i = 0; i < 10; i++) wr8(0x5B93 + i, 1);
        for (int i = 0; i < 5; i++) wr16(0x7850 + 2 * i, 0);          /* never a completed room */
    } else if (!strcmp(fn, "fn_0D102")) {                    /* puzzle starts */
        wr16(0x784A, j->type); wr8(0x5B9D + j->type, j->sum); wr8(0x5BA7 + j->type, j->pick); wr16(0x7833 + 2 * j->type, j->seed);
        wr8(0x5B90, j->var ? 3 : 0); wr8(0x5BB1 + j->type, 0);
        mods[0] = 0; tries = 0; t_open = now_ms; set(OPENING);
    } else if (!strcmp(fn, "fn_0EC32") && st == OPENING) set(ASK);     /* picture drawn, waiting for input */
}
static void answer(int a, char mode)
{
    if (mode == 'c' && rd16(0x5B78)) { type_num(a + 3); type_key('-'); type_num(3); type_key('='); }
    else type_num(a);
}
void probe_tick(CPU *cpu, uint64_t now)
{
    if (play_on()) { play_tick(cpu, now); return; }
    C = cpu; now_ms = now; init();
    if (!nj) return;
    uint64_t in = now > t_st ? now - t_st : 0; Job *j = &J[cur];
    int ans = (int16_t)rd16(0x7847);
    static int first;
    switch (st) {
    case HALL: {
        if (!rd8(0x11A6)) { set(ROOM); break; }
        int x = (int)rd16(0x6D56), pg = x / 0x26, at = 0;
        for (int i = 0; i < 4; i++) { unsigned o = 0x6B2B + pg * 0x18 + i * 6; int a = pg * 0x26 + (int8_t)rd8(o + 1);
            if (rd8(o) == 1 && x >= a - 1 && x <= a + 3) at = 1; }
        if (!first) { first = 1; raw[rawn++] = 0x4D; }        /* hold Right */
        if (at && rawn == 0) { raw[rawn++] = 0xCD; tap(0x48); set(DOOR); }
        break; }
    case DOOR: if (!rd8(0x11A6)) { if (in > 1500) set(ROOM); } else if (in > 5000) { first = 0; set(HALL); } break;
    case ROOM:                                               /* no puzzle after 2.5 s: a message box is open, so press Enter */
        if (in > 300 && !shot) { shot = 1; tap(0x48); } else if (in > 2500) { type_key(0x1C0D); set(ROOM); t_st = now + 700; }
        break;
    case ASK:
        if (in > 350 && !shot) {
            shot = 1; snap("q"); calc = rd16(0x5B78);
            if (j->mode == 'w' || j->mode == 'm') type_num(ans + 1); else answer(ans, j->mode);
        }
        if (shot == 1 && !kn && in > 600) { shot = 2; t_st = now; }
        else if (shot == 2 && in > 150) { snap("a"); type_key(0x1C0D); set(ANSWERED); }
        break;
    case ANSWERED: {
        unsigned s = rd8(0x5B93 + j->type);
        if (s != 1) set(VERDICT);
        else if (in > 3000) {                                 /* wrong once: the game lets you retry */
            if ((j->mode == 'w' && !tries) || (j->mode == 'm' && tries < 2)) {
                snap(tries ? "w2" : "w");
                if (tries) type_key(0x1C0D);                  /* second miss: Enter closes the message, then a hint shows */
                for (int i = 0; i < 6; i++) type_key(0x0E08); /* Backspace: clear the old answer */
                type_num(j->mode == 'w' ? ans : ans + 1); type_key(0x1C0D); tries++; set(ANSWERED);
            }
            else { snap("stuck"); set(VERDICT); }
        }
        break; }
    case VERDICT:
        if (in > 700 && !shot) {
            shot = 1; snap("v");
            fprintf(stderr, "PROBE t=%d v=%d o=%d s=%d p=%d mode=%c answer=%d status=%u retried=%d calc=%u ms=%d mods=%s\n", j->type, j->var, j->sum, j->seed,
                    j->pick, j->mode, ans, rd8(0x5B93 + j->type), tries, calc, (int)(now - t_open), mods);
            type_key(0x1C0D); set(LEAVING); shot = 0;
        }
        break;
    case LEAVING:
        if (in > 900) { if (++cur >= nj) { set(DONE); fprintf(stderr, "PROBE done %d\n", nj); exit(0); } set(ROOM); }
        break;
    }
}
