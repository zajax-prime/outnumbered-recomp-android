/* Key input: the two queues between the front end (one producer: the thread that runs fe_run) and the
 * game (one consumer: the guest thread). The game needs both: raw codes for walking, jumping and the
 * zapper, BIOS keys for menus and typing. */
#ifndef SSO_INPUT_H
#define SSO_INPUT_H
/* producer; a key that does not fit is dropped */
void fe_push_raw(int code);                             /* set-1 scan code, bit 7 = release */
void fe_push_key(int scan_ascii);                       /* (scan << 8) | ascii */
int  fe_keys_waiting(void);                             /* 1 = the game has not taken every BIOS key yet */
/* consumer; -1 = nothing waiting */
int  fe_pop_raw(void);
int  fe_pop_key(void);
#endif
