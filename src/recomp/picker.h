/* On-screen digits and letters for gamepads; see picker.c. fe_run() thread only. */
#ifndef SSO_PICKER_H
#define SSO_PICKER_H
#include <SDL.h>
enum { PICK_UP, PICK_DOWN, PICK_LEFT, PICK_RIGHT, PICK_TYPE, PICK_DELETE, PICK_PAGE, PICK_ENTER, PICK_CLOSE };
int  picker_is_open(void);
void picker_open(uint32_t now);
void picker_press(int what, uint32_t now);
void picker_let_go(int what);                           /* directions repeat until then */
void picker_tick(uint32_t now);
void picker_draw(SDL_Renderer *rd);                     /* over the game's picture, 640x480 logical size */
void picker_where(int *page, int *row, int *col);
extern const char *const picker_pages[3][3];            /* the keys, row by row */
#endif
