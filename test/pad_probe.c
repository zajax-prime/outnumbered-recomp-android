/* A virtual gamepad for tests (SDL's own virtual joystick), so presses arrive as real controller events.
 * With SSO_PLAY_PAD=1 the player in play_probe.c presses its keys on this pad: walking on the stick,
 * the rest on buttons. Only what a pad has no button for (digits, letters) still goes in as keys. */
#include <SDL.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

enum { LX = 100, LY = 101 };                                    /* stick axes, beside the button numbers */
static struct { int what, val, wait; } Q[256]; static unsigned r, w;     /* wait = ms after it before the next */
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static SDL_Joystick *joy;

int pad_probe_on(void) { static int on = -1; if (on < 0) { const char *e = getenv("SSO_PLAY_PAD"); on = e && *e == '1'; } return on; }
static void post(int what, int val, int wait)
{
    pthread_mutex_lock(&m);
    if (w - r < 256) { Q[w % 256].what = what; Q[w % 256].val = val; Q[w % 256].wait = wait; w++; } else fprintf(stderr, "PAD queue full\n");
    pthread_mutex_unlock(&m);
}
/* guest thread: 1 = the pad has this key */
int pad_probe_key(int bios)                                     /* a 20 ms tap: short on purpose */
{
    static const int K[][2] = { {0x4800, SDL_CONTROLLER_BUTTON_DPAD_UP}, {0x5000, SDL_CONTROLLER_BUTTON_DPAD_DOWN}, {0x4B00, SDL_CONTROLLER_BUTTON_DPAD_LEFT},
        {0x4D00, SDL_CONTROLLER_BUTTON_DPAD_RIGHT}, {0x1C0D, SDL_CONTROLLER_BUTTON_A}, {0x011B, SDL_CONTROLLER_BUTTON_B}, {0x3920, SDL_CONTROLLER_BUTTON_X},
        {0x0F09, SDL_CONTROLLER_BUTTON_Y}, {0x4700, SDL_CONTROLLER_BUTTON_LEFTSHOULDER}, {0x4900, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER},
        {0x3C00, SDL_CONTROLLER_BUTTON_START}, {0x3B00, SDL_CONTROLLER_BUTTON_BACK}, {0x3D00, SDL_CONTROLLER_BUTTON_RIGHTSTICK} };
    for (unsigned i = 0; i < sizeof K / sizeof *K; i++) if (K[i][0] == bios) { post(K[i][1], 1, 20); post(K[i][1], 0, 20); return 1; }
    return 0;
}
int pad_probe_raw(int c)
{
    int down = !(c & 0x80);
    switch (c & 0x7F) {
    case 0x4B: post(LX, down ? -32000 : 0, 0); return 1;
    case 0x4D: post(LX, down ? 32000 : 0, 0); return 1;
    case 0x48: post(LY, down ? -32000 : 0, 0); return 1;
    case 0x39: if (down) pad_probe_key(0x3920); return 1;
    }
    return 0;
}
/* SDL thread */
void pad_probe_tick(void)
{
    static Uint32 next; Uint32 now = SDL_GetTicks();
    if (!pad_probe_on()) return;
    SDL_Delay(8);                                               /* the dummy display has no refresh to wait for, so the loop would spin */
    if (!joy) {
        int i = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
        if (i < 0 || !(joy = SDL_JoystickOpen(i))) { fprintf(stderr, "PAD: no virtual pad: %s\n", SDL_GetError()); exit(2); }
        fprintf(stderr, "PAD attached\n");
    }
    pthread_mutex_lock(&m);
    if (r != w && (Sint32)(now - next) >= 0) {
        int what = Q[r % 256].what, val = Q[r % 256].val; next = now + (Uint32)Q[r % 256].wait; r++;
        if (what >= LX) SDL_JoystickSetVirtualAxis(joy, what - LX, (Sint16)val); else SDL_JoystickSetVirtualButton(joy, what, (Uint8)val);
    }
    pthread_mutex_unlock(&m);
}
