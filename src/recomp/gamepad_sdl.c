/* Gamepads: buttons and left stick become the keys the game knows; pressing the stick opens picker.c. Up to 4 pads, plugged in at any time. */
#include "gamepad_sdl.h"
#include "input.h"
#include "picker.h"
#include <stdio.h>
#include <stdlib.h>

#define PADS 4                          /* two input sources each: buttons, stick */
static struct { SDL_GameController *c; SDL_JoystickID id; int dirs; } g_pad[PADS];
enum { STICK_ON = 16000, STICK_OFF = 11000 };                   /* of 32767; the gap stops flicker at the edge */

static const struct { int button, raw, bios; } MAP[] = {
    { SDL_CONTROLLER_BUTTON_DPAD_UP, 0x48, 0x4800 }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, 0x50, 0x5000 },
    { SDL_CONTROLLER_BUTTON_DPAD_LEFT, 0x4B, 0x4B00 }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 0x4D, 0x4D00 },
    { SDL_CONTROLLER_BUTTON_A, 0x1C, 0x1C0D },                  /* Enter */
    { SDL_CONTROLLER_BUTTON_B, 0x01, 0x011B },                  /* Esc */
    { SDL_CONTROLLER_BUTTON_X, 0x39, 0x3920 },                  /* Space: zapper */
    { SDL_CONTROLLER_BUTTON_Y, 0x0F, 0x0F09 },                  /* Tab: decoder */
    { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, 0x47, 0x4700 },       /* Home: flip left */
    { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 0x49, 0x4900 },      /* PgUp: flip right */
    { SDL_CONTROLLER_BUTTON_START, 0x3C, 0x3C00 },              /* F2: File */
    { SDL_CONTROLLER_BUTTON_BACK, 0x3B, 0x3B00 },               /* F1: Help */
    { SDL_CONTROLLER_BUTTON_RIGHTSTICK, 0x3D, 0x3D00 },         /* F3: Options */
};

#ifdef SSO_PUZZLE_PROBE
void pad_probe_tick(void);              /* test/pad_probe.c: a virtual pad */
#endif

void pad_init(void)
{
    if (!input_pad_enabled) return;
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) fprintf(stderr, "gamepad: %s (continuing without)\n", SDL_GetError());
}

static int slot_of(SDL_JoystickID id) { for (int i = 0; i < PADS; i++) if (g_pad[i].c && g_pad[i].id == id) return i; return -1; }

/* what the buttons do while the picker is open; -1 = nothing */
static int pick_of(int button)
{
    switch (button) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return PICK_UP; case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return PICK_DOWN;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return PICK_LEFT; case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return PICK_RIGHT;
    case SDL_CONTROLLER_BUTTON_A: return PICK_TYPE; case SDL_CONTROLLER_BUTTON_X: return PICK_DELETE;
    case SDL_CONTROLLER_BUTTON_Y: return PICK_PAGE; case SDL_CONTROLLER_BUTTON_START: return PICK_ENTER;
    case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_LEFTSTICK: return PICK_CLOSE;
    default: return -1;
    }
}
static void stick(int p)
{
    int x = SDL_GameControllerGetAxis(g_pad[p].c, SDL_CONTROLLER_AXIS_LEFTX), y = SDL_GameControllerGetAxis(g_pad[p].c, SDL_CONTROLLER_AXIS_LEFTY);
    double ax = abs(x), ay = abs(y), lim = g_pad[p].dirs ? STICK_OFF : STICK_ON;
    int d = 0;                          /* 8 directions of 45 degrees: 0.414 = tan 22.5 */
    if (ax * ax + ay * ay >= lim * lim) {
        if (ay > 0.414 * ax) d |= y < 0 ? 1 : 2;
        if (ax > 0.414 * ay) d |= x < 0 ? 4 : 8;
    }
    int changed = d ^ g_pad[p].dirs; g_pad[p].dirs = d;
    for (int i = 0; i < 4; i++) if (changed >> i & 1) {          /* MAP and PICK_ both go up, down, left, right */
        if (!(d >> i & 1)) picker_let_go(PICK_UP + i);
        if (picker_is_open() && d >> i & 1) picker_press(PICK_UP + i, SDL_GetTicks());
        else input_key(MAP[i].raw, MAP[i].bios, d >> i & 1, 2 * p + 1, SDL_GetTicks());
    }
}

void pad_event(const SDL_Event *e)
{
    int p;
    switch (e->type) {
    case SDL_CONTROLLERDEVICEADDED:     /* also sent at the start for pads already plugged in */
        for (p = 0; p < PADS && g_pad[p].c; p++) ;
        if (p == PADS || slot_of(SDL_JoystickGetDeviceInstanceID(e->cdevice.which)) >= 0) return;
        if (!(g_pad[p].c = SDL_GameControllerOpen(e->cdevice.which))) { fprintf(stderr, "gamepad: %s\n", SDL_GetError()); return; }
        g_pad[p].id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pad[p].c)); g_pad[p].dirs = 0;
        fprintf(stderr, "gamepad %d: %s\n", p + 1, SDL_GameControllerName(g_pad[p].c));
        return;
    case SDL_CONTROLLERDEVICEREMOVED:
        if ((p = slot_of(e->cdevice.which)) < 0) return;
        SDL_GameControllerClose(g_pad[p].c); g_pad[p].c = NULL;
        fprintf(stderr, "gamepad %d: unplugged\n", p + 1);
        input_release_all(3u << (2 * p), SDL_GetTicks());
        for (int i = 0; i < 4; i++) picker_let_go(PICK_UP + i);
        for (p = 0; p < PADS && !g_pad[p].c; p++) ;
        if (p == PADS) picker_press(PICK_CLOSE, SDL_GetTicks());        /* no pad left to close it with */
        return;
    case SDL_JOYDEVICEADDED:
        if (!SDL_IsGameController(e->jdevice.which)) fprintf(stderr, "gamepad: SDL has no button layout for \"%s\"; set SDL_GAMECONTROLLERCONFIG to use it\n", SDL_JoystickNameForIndex(e->jdevice.which));
        return;
    case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP:
        if ((p = slot_of(e->cbutton.which)) < 0) return;
        if (e->type == SDL_CONTROLLERBUTTONUP) picker_let_go(pick_of(e->cbutton.button));
        else if (picker_is_open()) { picker_press(pick_of(e->cbutton.button), SDL_GetTicks()); return; }
        else if (e->cbutton.button == SDL_CONTROLLER_BUTTON_LEFTSTICK) { picker_open(SDL_GetTicks()); return; }
        for (unsigned i = 0; i < sizeof MAP / sizeof *MAP; i++) if (MAP[i].button == e->cbutton.button)
            input_key(MAP[i].raw, MAP[i].bios, e->type == SDL_CONTROLLERBUTTONDOWN, 2 * p, SDL_GetTicks());
        return;
    case SDL_CONTROLLERAXISMOTION:
        if ((e->caxis.axis == SDL_CONTROLLER_AXIS_LEFTX || e->caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) && (p = slot_of(e->caxis.which)) >= 0) stick(p);
        return;
    case SDL_WINDOWEVENT:
        if (e->window.event == SDL_WINDOWEVENT_FOCUS_LOST) { input_release_all(0xFF, SDL_GetTicks()); for (int i = 0; i < 4; i++) picker_let_go(PICK_UP + i); for (p = 0; p < PADS; p++) g_pad[p].dirs = 0; }
        return;
    }
}

void pad_tick(void)
{
#ifdef SSO_PUZZLE_PROBE
    pad_probe_tick();
#endif
    input_tick(SDL_GetTicks()); picker_tick(SDL_GetTicks());
}
