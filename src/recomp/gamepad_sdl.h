/* Gamepads through SDL's controller API -> input_key(). All calls from the fe_run() thread. */
#ifndef SSO_GAMEPAD_SDL_H
#define SSO_GAMEPAD_SDL_H
#include <SDL.h>
void pad_init(void);                    /* after SDL_Init; does nothing with --no-pad */
void pad_event(const SDL_Event *e);
void pad_tick(void);                    /* every frame */
#endif
