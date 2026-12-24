/* Feeds a scripted list of SDL keyboard events through the real fe_run() loop and prints what lands in
 * the two key queues: "raw" (set-1 make/break codes) and "bios" ((scan << 8) | ascii).
 * test/input_expected.txt is this program's output with the front end as it was before input.c existed,
 * so a difference means that keyboard play has changed. No window, sound device or game is needed.
 *
 *   test_input_sdl EXPECTED     compare; exit code 0 = same
 *   test_input_sdl              print
 *   test_input_sdl --pad        check the gamepad instead: buttons and stick of a virtual pad, plugging
 *   test_input_sdl --pad-off    the same presses with the pad switched off: nothing may arrive */
#include <SDL.h>
static int fake_poll(SDL_Event *e);
#define SDL_PollEvent fake_poll
#include "input.h"
#include FRONTEND                                               /* src/recomp/frontend_sdl.c */
#undef SDL_PollEvent

/* what the front end needs from the rest of the program */
volatile unsigned long g_stat_isrs, g_stat_calls; uint64_t g_recomp_icount; int sso_sound_device;
void audio_render(int16_t *o, int n, int rate) { (void)rate; memset(o, 0, (size_t)n * 4); }
int audio_take_peak(unsigned long *n) { *n = 0; return 0; }

typedef struct { int type, sc, mod, repeat; const char *text; char drain; char note[60]; } Step;
static Step S[8000]; static int ns, at; static volatile int done;
static char got[400000]; static size_t len;
static void put(const char *f, ...) { va_list a; va_start(a, f); len += (size_t)vsnprintf(got + len, sizeof got - len, f, a); va_end(a); }

static Step *add(int type, int sc, int mod, int repeat)
{
    Step *s = &S[ns++]; s->type = type; s->sc = sc; s->mod = mod; s->repeat = repeat; s->drain = 1;
    snprintf(s->note, sizeof s->note, "%s%s%s %s", type == SDL_KEYUP ? "up" : repeat ? "repeat" : "down",
             mod & KMOD_CTRL ? " ctrl" : "", mod & KMOD_SHIFT ? " shift" : "", SDL_GetScancodeName(sc));
    return s;
}
static void text(const char *t, int drain) { Step *s = &S[ns++]; s->type = SDL_TEXTINPUT; s->text = t; s->drain = drain; snprintf(s->note, sizeof s->note, "text %s", (unsigned char)*t < 128 ? t : "(not ASCII)"); }

static void script(void)
{
    static char ch[95][2];
    static const int mods[] = { 0, KMOD_LCTRL, KMOD_LSHIFT };
    for (int m = 0; m < 3; m++) for (int sc = 1; sc < SDL_NUM_SCANCODES; sc++) { add(SDL_KEYDOWN, sc, mods[m], 0); if (!m) add(SDL_KEYUP, sc, 0, 0); }
    for (int c = 0; c < 95; c++) { ch[c][0] = (char)(32 + c); text(ch[c], 1); }
    text("ABC12", 1); text("\xC3\xA9", 1); text("a\xC3\xA9z", 1);
    /* a held key: repeats enter the bios queue only when it is empty, and their text is skipped too */
    add(SDL_KEYDOWN, SDL_SCANCODE_UP, 0, 0)->drain = 0;
    for (int i = 0; i < 3; i++) add(SDL_KEYDOWN, SDL_SCANCODE_UP, 0, 1)->drain = 0;
    add(SDL_KEYDOWN, SDL_SCANCODE_SPACE, 0, 0)->drain = 0; text(" ", 0);
    add(SDL_KEYDOWN, SDL_SCANCODE_5, 0, 1)->drain = 0; text("5", 0);
    add(SDL_KEYUP, SDL_SCANCODE_SPACE, 0, 0)->drain = 0; add(SDL_KEYUP, SDL_SCANCODE_UP, 0, 0);
    add(SDL_KEYDOWN, SDL_SCANCODE_5, 0, 1)->drain = 0; text("5", 1);
    /* nobody reading: a full queue keeps the oldest keys and drops the new ones */
    for (int i = 0; i < 70; i++) { int sc = SDL_SCANCODE_F1 + i % 10; add(SDL_KEYDOWN, sc, 0, 0)->drain = 0; add(SDL_KEYUP, sc, 0, 0)->drain = i == 69; }
    add(SDL_KEYDOWN, SDL_SCANCODE_RETURN, 0, 0); add(SDL_KEYUP, SDL_SCANCODE_RETURN, 0, 0);
}

static void drain(void)
{
    static int from; int c, any = 0, last = at - 1;
    if (last < 0 || !S[last].drain) return;
    char line[4000]; int n = 0;
    for (const char *q = "rb"; *q; q++) for (int first = 1; (c = *q == 'r' ? fe_pop_raw() : fe_pop_key()) >= 0; first = 0, any = 1)
        n += snprintf(line + n, sizeof line - (size_t)n, first ? *q == 'r' ? " raw %02X" : " bios %04X" : *q == 'r' ? " %02X" : " %04X", c);
    if (any) { if (last > from) put("%s ... ", S[from].note); put("%s:%s\n", S[last].note, line); }
    from = at;
}
static int pad_poll(SDL_Event *e);
static int fake_poll(SDL_Event *e)
{
    if (at < 0) return pad_poll(e);
    drain();
    if (at == ns) { done = 1; return 0; }
    Step *s = &S[at++]; memset(e, 0, sizeof *e); e->type = (Uint32)s->type;
    if (s->type == SDL_TEXTINPUT) snprintf(e->text.text, sizeof e->text.text, "%s", s->text);
    else { e->key.keysym.scancode = (SDL_Scancode)s->sc; e->key.keysym.sym = SDL_GetKeyFromScancode((SDL_Scancode)s->sc);   /* needs SDL_Init, so not in add() */
         e->key.keysym.mod = (Uint16)s->mod; e->key.repeat = (Uint8)s->repeat; }
    return 1;
}
static void no_guest(void) { }

/* ---- gamepad: press things on SDL's virtual pad, 20 ms each, and look at the queues ---- */
typedef struct { int what, val; const char *want; } PadStep;    /* what: button, 100/101 = left stick x/y, 200 = unplug, 201 = plug in, 202 = lose focus, 203 = a drill question */
static const PadStep PS[] = {
    {0,1,0},{0,0,"raw 1C 9C bios 1C0D"}, {1,1,0},{1,0,"raw 01 81 bios 011B"}, {2,1,0},{2,0,"raw 39 B9 bios 3920"}, {3,1,0},{3,0,"raw 0F 8F bios 0F09"},
    {4,1,0},{4,0,"raw 3B BB bios 3B00"}, {5,1,0},{5,0,""}, {6,1,0},{6,0,"raw 3C BC bios 3C00"}, {8,1,0},{8,0,"raw 3D BD bios 3D00"},
    {9,1,0},{9,0,"raw 47 C7 bios 4700"}, {10,1,0},{10,0,"raw 49 C9 bios 4900"},
    {11,1,0},{11,0,"raw 48 C8 bios 4800"}, {12,1,0},{12,0,"raw 50 D0 bios 5000"}, {13,1,0},{13,0,"raw 4B CB bios 4B00"}, {14,1,0},{14,0,"raw 4D CD bios 4D00"},
    {100,10000,""}, {100,-32000,0},{100,0,"raw 4B CB bios 4B00"}, {101,-32000,0},{101,0,"raw 48 C8 bios 4800"}, {101,32000,0},{101,0,"raw 50 D0 bios 5000"},
    {100,32000,"raw 4D bios 4D00"}, {100,12000,""}, {14,1,"bios 4D00"}, {100,0,"bios 4D00"}, {14,0,"raw CD"},     /* wobble at the edge; stick and D-pad share a key, which repeats */
    {100,32000,"raw 4D bios 4D00"}, {101,-32000,"raw 48 bios 4800"}, {202,0,"raw C8 CD"}, {100,0,0},{101,0,"raw 48 C8 bios 4800"},     /* a stick still held counts again once it moves */
    /* the picker: 5, 6, N, n, delete, Enter (which hides it) */
    {7,1,0},{7,0,""}, {0,1,0},{0,0,"raw 06 86 bios 0635"}, {14,1,0},{14,0,""}, {0,1,0},{0,0,"raw 07 87 bios 0736"}, {3,1,0},{3,0,""}, {0,1,0},{0,0,"raw 31 B1 bios 314E"},
    {0,1,0},{0,0,"raw 31 B1 bios 316E"}, {2,1,0},{2,0,"raw 0E 8E bios 0E08"}, {6,1,0},{6,0,"raw 1C 9C bios 1C0D"}, {11,1,0},{11,0,"raw 48 C8 bios 4800"},
    {203,0,""}, {0,1,0},{0,0,"raw 06 86 bios 0635"}, {1,1,0},{1,0,""}, {203,0,""}, {0,1,0},{0,0,"raw 1C 9C bios 1C0D"},     /* back for the next question; B hides it without Esc */
    {7,1,0},{7,0,""}, {100,-32000,0},{100,0,""}, {0,1,0},{0,0,"raw 05 85 bios 0534"}, {7,1,0},{7,0,""},                        /* by stick: 4 */
    {100,32000,"raw 4D bios 4D00"}, {200,0,"raw CD"}, {201,0,""}, {0,1,0},{0,0,"raw 1C 9C bios 1C0D"},
};
enum { NPS = sizeof PS / sizeof *PS };
static SDL_Joystick *vj; static int vdev, pad_bad, pad_at = -1; static Uint32 pad_next; static int quiet;
static void plug(void) { vdev = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0); vj = SDL_JoystickOpen(vdev); if (!vj) { printf("no virtual pad: %s\n", SDL_GetError()); exit(2); } }
static int pad_poll(SDL_Event *e)
{
    Uint32 now = SDL_GetTicks();
    if (pad_at < 0) { SDL_InitSubSystem(SDL_INIT_JOYSTICK); plug(); pad_at = 0; pad_next = now + 100; return 0; }
    if ((Sint32)(now - pad_next) < 0) return SDL_PollEvent(e);
    if (pad_at && PS[pad_at - 1].want) {
        char line[400] = ""; int n = 0, c;
        for (const char *q = "rb"; *q; q++) for (int first = 1; (c = *q == 'r' ? fe_pop_raw() : fe_pop_key()) >= 0; first = 0)
            n += snprintf(line + n, sizeof line - (size_t)n, first ? *q == 'r' ? "raw %02X" : n ? " bios %04X" : "bios %04X" : *q == 'r' ? " %02X" : " %04X", c);
        const char *want = quiet ? "" : PS[pad_at - 1].want;
        if (strcmp(line, want)) { printf("step %d (%d,%d): expected \"%s\", got \"%s\"\n", pad_at - 1, PS[pad_at - 1].what, PS[pad_at - 1].val, want, line); pad_bad++; }
    }
    if (pad_at == NPS) { done = 1; return 0; }
    const PadStep *s = &PS[pad_at++]; pad_next = now + (!s->want ? 20 : s->what == 2 ? 390 : 170);     /* the zapper pulse is longer */
    if (s->what < 100) SDL_JoystickSetVirtualButton(vj, s->what, (Uint8)s->val);
    else if (s->what < 200) SDL_JoystickSetVirtualAxis(vj, s->what - 100, (Sint16)s->val);
    else if (s->what == 200) { SDL_JoystickClose(vj); SDL_JoystickDetachVirtual(vdev); }
    else if (s->what == 201) plug();
    else if (s->what == 203) input_question_asked();
    else { memset(e, 0, sizeof *e); e->type = SDL_WINDOWEVENT; e->window.event = SDL_WINDOWEVENT_FOCUS_LOST; return 1; }
    return 0;
}
static int pad_main(int off)
{
    SDL_setenv("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1", 1);
    quiet = off; input_pad_enabled = !off; at = -1;
    fe_run(no_guest, &done);
    printf("%d steps%s, %d wrong\n", pad_at, off ? " with --no-pad" : "", pad_bad);
    return pad_bad || pad_at != NPS;
}

int main(int argc, char **argv)
{
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1); SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    if (argc > 1 && !strncmp(argv[1], "--pad", 5)) return pad_main(!strcmp(argv[1], "--pad-off"));
    script();
    fe_run(no_guest, &done);
    if (at != ns) { fprintf(stderr, "the event loop did not run\n"); return 2; }
    if (argc < 2) { fputs(got, stdout); return 0; }
    FILE *f = fopen(argv[1], "r"); if (!f) { perror(argv[1]); return 2; }
    char want[4096]; const char *p = got; int n = 0, bad = 0;
    while (fgets(want, sizeof want, f)) {
        if (*want == '#') continue;
        size_t k = strcspn(p, "\n"); n++; want[strcspn(want, "\r\n")] = 0;
        if (strlen(want) != k || strncmp(want, p, k)) { bad++; if (bad <= 10) printf("line %d\n  expected %s\n  got      %.*s\n", n, want, (int)k, p); }
        p += k; if (*p) p++;
    }
    if (*p) { printf("more output than expected, from: %.80s\n", p); bad++; }
    printf("%d events, %d lines, %d different\n", ns, n, bad);
    return bad || !n;
}
