/* Play probe: plays a whole game from the halls to the final guess, using key presses only. It
 * reads the game's memory to know where things are but never writes to it. Same test build as
 * puzzle_probe.c (-DSSO_PUZZLE_PROBE=ON); driven by test/fullgame.py.
 *
 * SSO_PLAY=plan
 *   win    every room and all 4 pieces of secret code, then the right room
 *   rooms  every room and 1 piece of code, then the right room
 *   codes  4 pieces of code and one room's clues, then the right room
 *   wrong  as codes, but name a wrong room
 *   early  try to decide before there is enough evidence (must be refused), then as codes
 *   idle   do nothing until midnight
 *   room   solve one room and come back out, then go on with what follows the "|"
 * or a script, "do:word word ...", for menus: a key name (up down left right enter esc tab f1 f2 f3 bs),
 * =text to type, +N to wait N ms, drillN to answer N drill questions, "play:plan" to carry on as a plan,
 * "zap" to fire (test pad only), "end" to stop. One screenshot is taken before every key.
 * SSO_PROBE_OUT is a prefix for screenshots, SSO_PROBE_COV a file for the functions reached.
 * "PLAY ..." lines on stderr say what happened. The run ends at the
 * "play again?" box, or goes on there with a second plan or script given after a "|". */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "ega.h"
#include "input.h"

#define DG 0x13F3u
#ifdef NO_PAD_PROBE                                      /* headless: no SDL, so no pad */
static int pad_probe_on(void) { return 0; }
static int pad_probe_key(int k) { (void)k; return 0; }
static int pad_probe_raw(int c) { (void)c; return 0; }
static int pad_probe_busy(void) { return 0; }
#else
int pad_probe_on(void), pad_probe_key(int bios), pad_probe_raw(int code), pad_probe_busy(void);        /* pad_probe.c: press it on a virtual gamepad */
#endif
static CPU *C;
static unsigned rd8(unsigned o) { return C->mem[((uint32_t)DG << 4) + o]; }
static unsigned rd16(unsigned o) { return rd8(o) | rd8(o + 1) << 8; }
static uint64_t now_ms, loop_at, busy_until, decide_at, last_log;
static const char *plan, *out, *after;
static int raw[16], rawn, keys[64], kn, kp, held; static uint64_t raw_at, key_at;
static int started, drill, decoder, ending, over, ask, floor_dir = 1, matched, refused, early_done;
static int npuz, ndrill, nzap, nshot, nlift, nenergy, nroom, nbox, right_guess = -1;
static unsigned roomdone;                                /* bit per hall page */
static const int DOOR[5] = { 1, 3, 6, 7, 8 };            /* decoder row -> hall page */

static int is(const char *p) { return plan && !strcmp(plan, p); }
static void key(int k) { if (kn < 64) keys[kn++] = k; }
static void rawput(int c) { if (rawn < 16) raw[rawn++] = c; }
static void tap(int c) { rawput(c); rawput(c | 0x80); }
static void hold(int c) { if (held == c) return; if (held) rawput(held | 0x80); held = c; if (c) rawput(c); }
static void snap(const char *tag)
{
    static int n; char f[300];
    if (!out || n > 400) return;
    snprintf(f, sizeof f, "%s%03d_%s.ppm", out, n++, tag); ega_dump_ppm(f);
}
#define SAY(...) do { fprintf(stderr, "PLAY %6d ", (int)(now_ms / 1000)); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } while (0)

/* functions reached, by name */
static const char *cov[4096]; static int ncov;
static void cover(const char *fn)
{
    unsigned h = ((uintptr_t)fn >> 2) & 4095;
    while (cov[h] && cov[h] != fn) h = (h + 1) & 4095;
    if (!cov[h] && ncov < 4000) { cov[h] = fn; ncov++; }
}
static void cov_write(void)
{
    const char *p = getenv("SSO_PROBE_COV"); FILE *f = p ? fopen(p, "w") : NULL;
    if (!f) return;
    for (int i = 0; i < 4096; i++) if (cov[i]) fprintf(f, "%s\n", cov[i]);
    fclose(f);
}

int play_on(void) { static int on = -1; if (on < 0) { plan = getenv("SSO_PLAY"); out = getenv("SSO_PROBE_OUT"); on = plan && *plan; if (on) atexit(cov_write);
    if (on && strchr(plan, '|')) { char *q = strdup(plan); plan = q; q = strchr(q, '|'); *q = 0; after = q + 1; } } return on; }
int play_key(void)
{
    if (pad_probe_on() || kp >= kn || now_ms < key_at) return -1;       /* on a pad, play_tick() presses them: nothing may go round it */
    key_at = now_ms + 80; int k = keys[kp++]; if (kp == kn) kp = kn = 0;
    return k;
}
int play_raw(void)
{
    if (!rawn || now_ms < raw_at) return -1;
    int c = raw[0]; memmove(raw, raw + 1, --rawn * sizeof *raw); raw_at = now_ms + (c & 0x80 ? 60 : 140);
    return pad_probe_on() && pad_probe_raw(c) ? -1 : c;
}
static int codes(void) { int n = 0; for (int i = 0; i < 4; i++) n += !(rd8(0x5BCF + i) & 0x80); return n; }
static int clues(int row) { int n = 0; for (int i = 0; i < 4; i++) n += !(rd8(0x5BBB + 4 * row + i) & 0x80); return n; }
static int allclues(void) { int n = 0; for (int i = 0; i < 5; i++) n += clues(i) == 4; return n; }
static void status(const char *what)
{
    SAY("%s: code %d/4, clues %d%d%d%d%d, clock %u, energy %u+%u, puzzles %d, drills %d", what, codes(), clues(0), clues(1), clues(2),
        clues(3), clues(4), rd16(0x5B8E), rd8(0x5B91), rd8(0x5B92), npuz, ndrill);
}

void play_enter(CPU *cpu, const char *fn)
{
    C = cpu; cover(fn);
    if (fn[0] != 'f') return;
    if (!strcmp(fn, "fn_070D7")) {
        if (!started) { started = 1; status("exploring"); }
        loop_at = now_ms; drill = 0; if (decoder && !ending) decoder = 0;
    } else if (!strcmp(fn, "fn_03C37")) { if (rd16(0x6AFA) < 3 && rd8(0x5B91)) nshot++; }   /* a shot is fired */
    else if (!strcmp(fn, "fn_1373E")) started = 0;           /* longjmp: back to the sign-in or the game choice */
    else if (!strcmp(fn, "fn_1108A")) { drill = 1; busy_until = now_ms + 350; }
    else if (!strcmp(fn, "fn_0D102")) { ask = 0; SAY("puzzle type %u sum %u", rd16(0x784A), rd8(0x5B9D + rd16(0x784A))); }
    else if (!strcmp(fn, "fn_0EC32")) { if (!ask) { ask = 1; busy_until = now_ms + 500; } }
    else if (!strcmp(fn, "fn_09726")) { decoder = 1; matched = 0; busy_until = now_ms + 1500; }
    else if (!strcmp(fn, "fn_0396B")) nlift++;
    else if (!strcmp(fn, "fn_03CFB")) nroom++;
    else if (!strcmp(fn, "fn_0B16F")) { nenergy++; }
    else if (!strcmp(fn, "fn_0555D")) {
        if (!ending) { ending = 1; right_guess = rd16(0x7322) == rd16(0x5BEB); status(right_guess ? "ending, right room" : "ending, wrong room"); busy_until = now_ms + 1500; }
    } else if (!strcmp(fn, "fn_07BEB")) {
        over = 1; busy_until = now_ms + 2000;
    }
}

/* object under the player, as fn_0255C works it out */
static int objat(int page, int hall, int x, int *slot)
{
    int id = 0; unsigned o = 0x6B2B + page * 0x18;
    for (int i = 0; i < 4; i++, o += 6) {
        int a = (int8_t)rd8(o + 1), w = (int8_t)rd8(o + 3) - a; if (hall) a += page * 0x26;
        if (!rd8(o)) continue;
        if ((a <= x && a + w > x) || (a > x && x + 6 > a)) { id = (int8_t)rd8(o); if (slot) *slot = i; }
    }
    return id;
}
static int find(int page, int id) { for (int i = 0; i < 4; i++) if (rd8(0x6B2B + page * 0x18 + i * 6) == (unsigned)id) return i; return -1; }
static int objx(int page, int slot) { unsigned o = 0x6B2B + page * 0x18 + slot * 6; return ((int8_t)rd8(o + 1) + (int8_t)rd8(o + 3)) / 2 - 3; }

/* one walking step towards x; 1 when there */
static int walk(int x, int want)
{
    int dx = want - x;
    if (dx >= -1 && dx <= 1) { hold(0); return 1; }
    hold(dx > 0 ? 0x4D : 0x4B); return 0;
}
static void press_up(void) { hold(0); tap(0x48); busy_until = now_ms + 900; }

static int goto_hall(int page, int id, int x)            /* walk to an object in the halls, by lift if needed; 1 = there, Up pressed */
{
    int here = x / 0x26;
    if (page / 5 != here / 5) { page = here / 5 * 5 + (here % 5 >= 2 ? 4 : 0); id = 2; }
    int s = find(page, id); if (s < 0) { SAY("no object %d on page %d", id, page); return 0; }
    if (walk(x, page * 0x26 + objx(page, s)) || (here == page && objat(page, 1, x, NULL) == id && abs(x - page * 0x26 - objx(page, s)) < 3)) { press_up(); return 1; }
    return 0;
}
static int enough(void)
{
    if (is("win")) return codes() == 4 && allclues() == 5;
    if (is("rooms")) return codes() >= 1 && allclues() == 5;
    return codes() == 4 && allclues() >= 1;
}
static void hall(void)
{
    int x = (int16_t)rd16(0x6D56), sx = (int16_t)rd16(0x6AEE), en = rd8(0x5B91), tel = (int16_t)rd16(0x6B0C), tx = (int16_t)rd16(0x6B00);
    if (is("idle")) return;
    if (is("room") && roomdone) { hold(0); status("one room done"); plan = after ? after : "do:end"; return; }
    if (enough() || (is("early") && !early_done)) { hold(0); key(0x0F09); busy_until = now_ms + 2500; return; }
    if (tel >= 3 && tel <= 6 && en > 0 && now_ms > 0) {   /* Telly: zap it when lit, or when it is about to hit */
        int lit = rd16(0x11BB) != 0, d = tx - sx;
        if ((lit || abs(d) < 14) && abs(d) <= 18) {
            int dir = d >= 0 ? 1 : 0xFFFF;
            if (rd16(0x5B58) != (unsigned)dir) { hold(0); tap(dir == 1 ? 0x4D : 0x4B); busy_until = now_ms + 260; return; }
            hold(0); tap(0x39); nzap++; busy_until = now_ms + 700; return;
        }
        if (lit) { hold(0); return; }                     /* wait for it */
    }
    if (en < 5 && rd8(0x5B92)) { for (int p = 0; p < 10; p++) if (find(p, 9) >= 0) { if (goto_hall(p, 9, x)) SAY("energy machine"); return; } }
    int need = (is("win") || is("rooms")) ? allclues() < 5 : allclues() < 1;
    if (need) {
        int best = -1, bd = 9999;
        for (int r = 0; r < 5; r++) { if (clues(r) == 4 || roomdone >> DOOR[r] & 1) continue;
            int d = abs(DOOR[r] * 0x26 - x) + (DOOR[r] / 5 != x / 0x26 / 5 ? 300 : 0); if (d < bd) bd = d, best = DOOR[r]; }
        if (best >= 0) { goto_hall(best, 1, x); return; }
        roomdone = 0;                                     /* clues still missing: go round again */
    }
    int lo = x / 190 * 190;                               /* secret code still missing: patrol this floor */
    if (x > lo + 160) floor_dir = -1; if (x < lo + 25) floor_dir = 1;
    hold(floor_dir > 0 ? 0x4D : 0x4B);
}
static void room(void)
{
    int pg = rd16(0x11A7), x = (int16_t)rd16(0x6AEE), slot = -1, best = -1, bd = 9999;

    if (!(roomdone >> rd16(0x614C) & 1))
        for (int i = 0; i < 4; i++) { int id = (int8_t)rd8(0x6B2B + pg * 0x18 + i * 6);
            if (id >= 11 && id <= 20 && rd8(0x5B93 + id - 11) == 1) { int d = abs(objx(pg, i) - x); if (d < bd) bd = d, best = i; } }
    if (best < 0) {
        if (!(roomdone >> rd16(0x614C) & 1)) { roomdone |= 1u << rd16(0x614C); char t[40]; snprintf(t, sizeof t, "room at page %u done", rd16(0x614C)); status(t); snap("room"); }
        best = find(pg, 1); if (best < 0) { SAY("no door in room %d", pg); return; }
    }
    int id = (int8_t)rd8(0x6B2B + pg * 0x18 + best * 6);
    if (rd16(0x6AD6) && rd8(0x5B91) > 6) {                /* LiveWire close by: zap it */
        int d = (int16_t)rd16(0x6ACA) - x;
        if (abs(d) < 12) { int dir = d >= 0 ? 1 : 0xFFFF;
            if (rd16(0x5B58) != (unsigned)dir) { hold(0); tap(dir == 1 ? 0x4D : 0x4B); busy_until = now_ms + 260; return; }
            hold(0); tap(0x39); busy_until = now_ms + 900; return; }
    }
    if (objat(pg, 0, x, &slot) == id && slot == best) { press_up(); return; }
    walk(x, objx(pg, best));
}
static void puzzle(void)
{
    unsigned t = rd16(0x784A);
    if (rd8(0x5B93 + t) != 1) {                            /* judged */
        if (ask != 3) { ask = 3; npuz++; busy_until = now_ms + 900; return; }
        if (npuz <= 2) snap("puzzle");
        key(0x1C0D); busy_until = now_ms + 1500; return;
    }
    if (ask == 1) { char b[16]; snprintf(b, sizeof b, "%d", (int16_t)rd16(0x7847)); for (char *p = b; *p; p++) key(*p); key(0x1C0D); ask = 2; busy_until = now_ms + 5000; }
    else if (ask == 2) { SAY("puzzle did not take the answer"); snap("odd"); key(0x1C0D); ask = 1; busy_until = now_ms + 1500; }
}
static void do_decoder(void)
{
    int row = rd16(0x7322), btn = rd16(0x7324), good = rd16(0x5BEB), want = is("wrong") ? (good + 1) % 5 : good;
    if (is("early") && !early_done) {
        if (btn != 2) { key(0x4D00); busy_until = now_ms + 600; return; }
        if (refused == 0) { snap("before-refusal"); key(0x1C0D); refused = 1; busy_until = now_ms + 2500; return; }
        if (refused == 1) { snap("refusal"); key(0x1C0D); refused = 2; early_done = 1; roomdone = 0; SAY("decided too early: %s", ending ? "ACCEPTED" : "refused"); busy_until = now_ms + 2000; return; }
    }
    if (!enough()) { if (btn) { key(0x4D00); busy_until = now_ms + 500; } else { key(0x1C0D); busy_until = now_ms + 2500; } return; }
    if (!matched) {
        if (btn != 1) { key(0x4D00); busy_until = now_ms + 500; return; }
        snap("decoder"); key(0x1C0D); matched = 1; busy_until = now_ms + 2500; return;
    }
    if (matched == 1) { snap("matchrule"); key(0x1C0D); matched = 2; busy_until = now_ms + 1500; return; }
    if (row != want) { key(0x5000); busy_until = now_ms + 500; return; }
    if (btn != 2) { key(0x4D00); busy_until = now_ms + 500; return; }
    if (matched == 2) { status("deciding"); snap("decide"); key(0x1C0D); matched = 3; busy_until = now_ms + 3500; return; }
    snap("confirm"); if (matched++ == 3) key(0x4B00);                 /* two "Are you sure" boxes; the first starts on No */
    key(0x1C0D); busy_until = now_ms + 3000;
}
/* one word of a "do:" script */
static void script(void)
{
    static const struct { const char *n; int k; } K[] = { {"up",0x4800}, {"down",0x5000}, {"left",0x4B00}, {"right",0x4D00}, {"enter",0x1C0D}, {"esc",0x011B},
        {"tab",0x0F09}, {"f1",0x3B00}, {"f2",0x3C00}, {"f3",0x3D00}, {"bs",0x0E08} };
    static const char *p, *of; static int left = -1; char w[64]; int n = 0;
    if (of != plan) { of = plan; p = plan + 3; left = -1; }     /* a new script starts at its beginning */
    if (left > 0) {                                        /* answering drill questions */
        if (drill) { char b[16]; snprintf(b, sizeof b, "%d", (int16_t)rd16(0x791E)); snap("drill"); for (char *q = b; *q; q++) key(*q);
            key(0x1C0D); ndrill++; drill = 0; left--; busy_until = now_ms + 700; }
        return;
    }
    while (*p == ' ') p++;
    while (*p && *p != ' ' && n < 63) w[n++] = *p++;
    w[n] = 0;
    if (!n || !strcmp(w, "end")) { snap("last"); SAY("SCRIPT END drills=%d shots=%d page=%d hall=%d decoder=%d functions=%d", ndrill, nshot, rd16(0x6D56) / 0x26, rd8(0x11A6), decoder, ncov); exit(0); }
    if (w[0] == '+') { busy_until = now_ms + atoi(w + 1); return; }
    if (!strncmp(w, "drill", 5)) { left = atoi(w + 5); return; }
    if (!strcmp(w, "zap")) { key(0x3920); return; }        /* a 20 ms tap of X on the test pad */
    if (!strncmp(w, "play:", 5)) { plan = strdup(w + 5); return; }
    snap(w[0] == '=' ? "type" : w);
    if (w[0] == '=') { for (int i = 1; w[i]; i++) key(w[i]); busy_until = now_ms + 600; return; }
    for (unsigned i = 0; i < sizeof K / sizeof *K; i++) if (!strcmp(w, K[i].n)) { key(K[i].k); busy_until = now_ms + 1300; return; }
    SAY("bad script word %s", w); exit(2);
}
void play_tick(CPU *cpu, uint64_t now)
{
    static int ends; static uint64_t snap_at;
    C = cpu; now_ms = now;
    /* a pad press goes out at once, not when the game next asks for a key */
    if (pad_probe_on() && kp < kn && now >= key_at && pad_probe_key(keys[kp])) { key_at = now + 80; if (++kp == kn) kp = kn = 0; }
    if (ending && !over && now >= snap_at && ends < 60) { snap("end"); ends++; snap_at = now + 1500; }
    if (pad_probe_on() && pad_probe_busy()) { if (busy_until < now + 300) busy_until = now + 300; return; }      /* typing with the picker takes a while */
    if (now < busy_until || kn || rawn) return;
    if (!strncmp(plan, "do:", 3)) { script(); return; }
    if (over) {
        snap("over"); unsigned p = 0x614E + rd16(0x6D50) * 0x91;
        SAY("OVER plan=%s guess=%s clock=%u code=%d clues=%d%d%d%d%d puzzles=%d drills=%d lifts=%d rooms=%d energy=%d zaps=%d boxes=%d lifetime=%lu functions=%d", plan,
            right_guess < 0 ? "none" : right_guess ? "right" : "wrong", rd16(0x5B8E), codes(), clues(0), clues(1), clues(2), clues(3), clues(4), npuz, ndrill,
            nlift, nroom, nenergy, nzap, nbox, (unsigned long)rd16(p + 9) | (unsigned long)rd16(p + 11) << 16, ncov);
        if (!after) exit(0);
        plan = after; over = ending = 0; return;
    }
    if (!started) return;
    if (now - last_log > 60000) { last_log = now; status("minute"); }
    if (ending) { if (now - decide_at > 3000 && !fe_keys_waiting()) { decide_at = now; key(0x1C0D); } return; }
    if (rd16(0x4C6E)) { hold(0); puzzle(); return; }
    if (decoder) { do_decoder(); return; }
    if (drill) {
        char b[16]; snprintf(b, sizeof b, "%d", (int16_t)rd16(0x791E)); if (!ndrill) snap("drill");
        for (char *p = b; *p; p++) key(*p); key(0x1C0D); ndrill++; drill = 0; busy_until = now + 700; return;
    }
    if (now - loop_at > 3500) { nbox++; if (nbox < 25) snap("box"); hold(0); key(0x1C0D); busy_until = now + 1500; return; }
    if (now - loop_at > 200) return;                      /* a door, lift or message is running */
    if (rd8(0x11A6)) hall(); else room();
}
