/* A virtual gamepad for tests (SDL's own virtual joystick), so presses arrive as real controller events.
 * With SSO_PLAY_PAD=1 the player in play_probe.c presses its keys on this pad: walking on the stick,
 * digits and letters through the on-screen picker, the rest on buttons. */
#include <SDL.h>
#include "picker.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { KEY, AXIS, TYPE };
static struct { int what, which, val; } Q[256]; static unsigned r, w;
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static SDL_Joystick *joy; static volatile int down = -1;        /* button being pressed: 20 ms, short on purpose */

int pad_probe_on(void) { static int on = -1; if (on < 0) { const char *e = getenv("SSO_PLAY_PAD"); on = e && *e == '1'; } return on; }
static void post(int what, int which, int val)
{
    pthread_mutex_lock(&m);
    if (w - r < 256) { Q[w % 256].what = what; Q[w % 256].which = which; Q[w % 256].val = val; w++; } else fprintf(stderr, "PAD queue full\n");
    pthread_mutex_unlock(&m);
}
/* guest thread */
int pad_probe_busy(void) { pthread_mutex_lock(&m); int b = r != w || down >= 0; pthread_mutex_unlock(&m); return b; }
int pad_probe_key(int bios)                                     /* 1 = done on the pad */
{
    static const int K[][2] = { {0x4800, SDL_CONTROLLER_BUTTON_DPAD_UP}, {0x5000, SDL_CONTROLLER_BUTTON_DPAD_DOWN}, {0x4B00, SDL_CONTROLLER_BUTTON_DPAD_LEFT},
        {0x4D00, SDL_CONTROLLER_BUTTON_DPAD_RIGHT}, {0x1C0D, SDL_CONTROLLER_BUTTON_A}, {0x011B, SDL_CONTROLLER_BUTTON_B}, {0x3920, SDL_CONTROLLER_BUTTON_X},
        {0x0F09, SDL_CONTROLLER_BUTTON_Y}, {0x4700, SDL_CONTROLLER_BUTTON_LEFTSHOULDER}, {0x4900, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER},
        {0x3C00, SDL_CONTROLLER_BUTTON_START}, {0x3B00, SDL_CONTROLLER_BUTTON_BACK}, {0x3D00, SDL_CONTROLLER_BUTTON_RIGHTSTICK} };
    for (unsigned i = 0; i < sizeof K / sizeof *K; i++) if (K[i][0] == bios) { post(KEY, K[i][1], 0); return 1; }
    if (bios == 0x0E08 || bios >= ' ' && bios < 127) { post(TYPE, 0, bios); return 1; }
    fprintf(stderr, "PAD cannot press %04X\n", bios);
    return 0;
}
int pad_probe_raw(int c)
{
    int on = !(c & 0x80);
    switch (c & 0x7F) {
    case 0x4B: post(AXIS, SDL_CONTROLLER_AXIS_LEFTX, on ? -32000 : 0); return 1;
    case 0x4D: post(AXIS, SDL_CONTROLLER_AXIS_LEFTX, on ? 32000 : 0); return 1;
    case 0x48: post(AXIS, SDL_CONTROLLER_AXIS_LEFTY, on ? -32000 : 0); return 1;
    case 0x39: if (on) pad_probe_key(0x3920); return 1;
    }
    fprintf(stderr, "PAD cannot press raw %02X\n", c);
    return 0;
}
/* SDL thread: the next button towards typing ch; *done when that press types it */
static int towards(int ch, int *done)
{
    int page, row, col;
    if (!picker_is_open()) return SDL_CONTROLLER_BUTTON_LEFTSTICK;
    if (ch == 0x0E08) { *done = 1; return SDL_CONTROLLER_BUTTON_X; }
    picker_where(&page, &row, &col);
    for (int i = 0; i < 3; i++) { const char *at = strchr(picker_pages[page][i], ch);
        if (at) { int c = (int)(at - picker_pages[page][i]);
            if (i != row) return i > row ? SDL_CONTROLLER_BUTTON_DPAD_DOWN : SDL_CONTROLLER_BUTTON_DPAD_UP;
            if (c != col) return c > col ? SDL_CONTROLLER_BUTTON_DPAD_RIGHT : SDL_CONTROLLER_BUTTON_DPAD_LEFT;
            *done = 1; return SDL_CONTROLLER_BUTTON_A; } }
    return SDL_CONTROLLER_BUTTON_Y;
}
void pad_probe_tick(void)
{
    static Uint32 next; Uint32 now = SDL_GetTicks();
    if (!pad_probe_on()) return;
    SDL_Delay(8);                                               /* the dummy display has no refresh to wait for, so the loop would spin */
    if (!joy) {
        int i = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
        if (i < 0 || !(joy = SDL_JoystickOpen(i))) { fprintf(stderr, "PAD: no virtual pad: %s\n", SDL_GetError()); exit(2); }
        fprintf(stderr, "pad attached\n");
    }
    static unsigned gap;                                        /* SSO_PAD_MS: slower presses, to watch or photograph */
    if (!gap) { const char *g = getenv("SSO_PAD_MS"); gap = g && atoi(g) > 0 ? (unsigned)atoi(g) : 20; }
    if ((Sint32)(now - next) < 0) return;
    pthread_mutex_lock(&m);
    if (down >= 0) { SDL_JoystickSetVirtualButton(joy, down, 0); down = -1; next = now + gap; }
    else if (r != w) {
        int what = Q[r % 256].what, which = Q[r % 256].which, val = Q[r % 256].val, done = 1;
        if (what == TYPE) { done = 0; which = towards(val, &done); }
        else if (picker_is_open()) {                            /* Enter is Start there; anything else: close it first */
            if (what == KEY && which == SDL_CONTROLLER_BUTTON_A) which = SDL_CONTROLLER_BUTTON_START;
            else { what = KEY; which = SDL_CONTROLLER_BUTTON_B; done = 0; }
        }
        if (what == AXIS) SDL_JoystickSetVirtualAxis(joy, which, (Sint16)val);
        else { SDL_JoystickSetVirtualButton(joy, which, 1); down = which; next = now + gap; }
        r += (unsigned)done;
    }
    pthread_mutex_unlock(&m);
}
