/* Feeds a scripted list of SDL keyboard events through the real fe_run() loop and prints what lands in
 * the two key queues: "raw" (set-1 make/break codes) and "bios" ((scan << 8) | ascii).
 * test/input_expected.txt is this program's output with the front end as it was before input.c existed,
 * so a difference means that keyboard play has changed. No window, sound device or game is needed.
 *
 *   test_input_sdl EXPECTED     compare; exit code 0 = same
 *   test_input_sdl              print */
#include <SDL.h>
static int fake_poll(SDL_Event *e);
#define SDL_PollEvent fake_poll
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
static int fake_poll(SDL_Event *e)
{
    drain();
    if (at == ns) { done = 1; return 0; }
    Step *s = &S[at++]; memset(e, 0, sizeof *e); e->type = (Uint32)s->type;
    if (s->type == SDL_TEXTINPUT) snprintf(e->text.text, sizeof e->text.text, "%s", s->text);
    else { e->key.keysym.scancode = (SDL_Scancode)s->sc; e->key.keysym.sym = SDL_GetKeyFromScancode((SDL_Scancode)s->sc);   /* needs SDL_Init, so not in add() */
         e->key.keysym.mod = (Uint16)s->mod; e->key.repeat = (Uint8)s->repeat; }
    return 1;
}
static void no_guest(void) { }

int main(int argc, char **argv)
{
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1); SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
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
