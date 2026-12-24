/* Key input: the two queues between the front end (one producer: the thread that runs fe_run) and the
 * game (one consumer: the guest thread). The game needs both: raw codes for walking, jumping and the
 * zapper, BIOS keys for menus and typing. */
#ifndef SSO_INPUT_H
#define SSO_INPUT_H
#include <stdint.h>
/* producer; a key that does not fit is dropped */
void fe_push_raw(int code);                             /* set-1 scan code, bit 7 = release */
void fe_push_key(int scan_ascii);                       /* (scan << 8) | ascii */
int  fe_keys_waiting(void);                             /* 1 = the game has not taken every BIOS key yet */
/* consumer; -1 = nothing waiting */
int  fe_pop_raw(void);
int  fe_pop_key(void);

/* Keys from buttons (gamepad now, touch later); producer thread only. The keyboard does not come this
 * way, so it plays exactly as before. A press sends both codes, short taps are stretched so the game
 * cannot miss them, and held arrows repeat in menus. source 0-7 tells apart buttons that share a key. */
void input_key(int raw, int scan_ascii, int down, int source, uint32_t now_ms);
void input_tick(uint32_t now_ms);                       /* call every frame */
void input_release_all(unsigned sources, uint32_t now_ms);   /* bit mask: unplugged, or window left */
void input_tap(int raw, int scan_ascii, uint32_t now_ms);     /* one short press; not for a key a button is holding */
void input_text(int ch, uint32_t now_ms);               /* one typed character */
int  input_scan_of(int ch);                             /* its scan code on a US keyboard, 0 = none */
void input_question_asked(void);                        /* game thread: a drill question has come up */
unsigned input_questions(void);                         /* how many so far */
extern int input_pad_enabled;                           /* 0 = --no-pad */
#endif
