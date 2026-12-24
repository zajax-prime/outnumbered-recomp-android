/* On-screen picker: types digits and letters with a gamepad. It covers the strip under the game's
 * picture: time, energy and score, and in a math challenge the calculator's keys but not its display.
 * That strip is also where the game says "That's right!" and gives hints, so Enter hides the picker.
 * In a drill it comes back by itself with the next question. */
#include "picker.h"
#include "input.h"
#include <string.h>

const char *const picker_pages[3][3] = {
    { "789/*", "456-+", "1230=" },
    { "ABCDEFGHI", "JKLMNOPQR", "STUVWXYZ " },
    { "abcdefghi", "jklmnopqr", "stuvwxyz " },
};
static int g_open, g_page, g_row, g_col, g_dir = -1, g_back;
static uint32_t g_repeat, g_back_until; static unsigned g_seen;

int  picker_is_open(void) { return g_open; }
void picker_where(int *page, int *row, int *col) { *page = g_page; *row = g_row; *col = g_col; }

static void show(int page) { g_page = page; g_row = 1; g_col = page ? 4 : 1; }   /* start in the middle: 5 or N */
void picker_open(uint32_t now)
{
    if (g_open) return;
    input_release_all(0xFF, now);                       /* stop walking */
    show(0); g_open = 1; g_dir = -1; g_back = 0;
}
static void step(int d)
{
    int w = (int)strlen(picker_pages[g_page][0]);
    if (d == PICK_UP) g_row = (g_row + 2) % 3; else if (d == PICK_DOWN) g_row = (g_row + 1) % 3;
    else if (d == PICK_LEFT) g_col = (g_col + w - 1) % w; else g_col = (g_col + 1) % w;
}
void picker_press(int what, uint32_t now)
{
    if (!g_open) return;
    switch (what) {
    case PICK_UP: case PICK_DOWN: case PICK_LEFT: case PICK_RIGHT: step(what); g_dir = what; g_repeat = now + 350; return;
    case PICK_TYPE:
        input_text(picker_pages[g_page][g_row][g_col], now);
        if (g_page == 1 && picker_pages[1][g_row][g_col] != ' ') g_page = 2;     /* one capital, then small letters */
        return;
    case PICK_DELETE: input_tap(0x0E, 0x0E08, now); return;
    case PICK_PAGE: if (g_page == 1) g_page = 2; else show(g_page ? 0 : 1); return;     /* digits, capitals, small letters */
    case PICK_ENTER: input_tap(0x1C, 0x1C0D, now); g_open = 0; g_back = 1; g_back_until = now + 6000; g_seen = input_questions(); return;
    case PICK_CLOSE: g_open = 0; return;
    }
}
void picker_let_go(int what) { if (g_dir == what) g_dir = -1; }
void picker_tick(uint32_t now)
{
    if (g_open && g_dir >= 0 && (int32_t)(now - g_repeat) >= 0) { step(g_dir); g_repeat = now + 110; }
    if (g_back && input_questions() != g_seen) picker_open(now);
    if (g_back && (int32_t)(now - g_back_until) >= 0) g_back = 0;
}

/* ---- drawing: own 5x7 letters, one 5-bit number per row, left pixel = 16 ---- */
static const struct { char c; unsigned char r[7]; } FONT[] = {
    {'0',{14,17,19,21,25,17,14}}, {'1',{4,12,4,4,4,4,14}}, {'2',{14,17,1,2,4,8,31}}, {'3',{31,2,4,2,1,17,14}}, {'4',{2,6,10,18,31,2,2}},
    {'5',{31,16,30,1,1,17,14}}, {'6',{6,8,16,30,17,17,14}}, {'7',{31,1,2,4,8,8,8}}, {'8',{14,17,17,14,17,17,14}}, {'9',{14,17,17,15,1,2,12}},
    {'+',{0,4,4,31,4,4,0}}, {'-',{0,0,0,31,0,0,0}}, {'*',{0,17,10,4,10,17,0}}, {'/',{0,4,0,31,0,4,0}}, {'=',{0,0,31,0,31,0,0}}, {' ',{0,0,0,0,17,17,31}},
    {'A',{14,17,17,31,17,17,17}}, {'B',{30,17,17,30,17,17,30}}, {'C',{14,17,16,16,16,17,14}}, {'D',{30,17,17,17,17,17,30}}, {'E',{31,16,16,30,16,16,31}},
    {'F',{31,16,16,30,16,16,16}}, {'G',{14,17,16,23,17,17,15}}, {'H',{17,17,17,31,17,17,17}}, {'I',{14,4,4,4,4,4,14}}, {'J',{7,2,2,2,2,18,12}},
    {'K',{17,18,20,24,20,18,17}}, {'L',{16,16,16,16,16,16,31}}, {'M',{17,27,21,21,17,17,17}}, {'N',{17,17,25,21,19,17,17}}, {'O',{14,17,17,17,17,17,14}},
    {'P',{30,17,17,30,16,16,16}}, {'Q',{14,17,17,17,21,18,13}}, {'R',{30,17,17,30,20,18,17}}, {'S',{15,16,16,14,1,1,30}}, {'T',{31,4,4,4,4,4,4}},
    {'U',{17,17,17,17,17,17,14}}, {'V',{17,17,17,17,17,10,4}}, {'W',{17,17,17,21,21,21,10}}, {'X',{17,17,10,4,10,17,17}}, {'Y',{17,17,10,4,4,4,4}}, {'Z',{31,1,2,4,8,16,31}},
    {'a',{0,0,14,1,15,17,15}}, {'b',{16,16,30,17,17,17,30}}, {'c',{0,0,15,16,16,16,15}}, {'d',{1,1,15,17,17,17,15}}, {'e',{0,0,14,17,31,16,14}},
    {'f',{6,8,28,8,8,8,8}}, {'g',{0,15,17,17,15,1,14}}, {'h',{16,16,30,17,17,17,17}}, {'i',{4,0,12,4,4,4,14}}, {'j',{2,0,6,2,2,18,12}},
    {'k',{16,16,18,20,24,20,18}}, {'l',{12,4,4,4,4,4,14}}, {'m',{0,0,26,21,21,21,21}}, {'n',{0,0,30,17,17,17,17}}, {'o',{0,0,14,17,17,17,14}},
    {'p',{0,30,17,17,30,16,16}}, {'q',{0,15,17,17,15,1,1}}, {'r',{0,0,22,25,16,16,16}}, {'s',{0,0,15,16,14,1,30}}, {'t',{8,8,28,8,8,9,6}},
    {'u',{0,0,17,17,17,19,13}}, {'v',{0,0,17,17,17,10,4}}, {'w',{0,0,17,17,21,21,10}}, {'x',{0,0,17,10,4,10,17}}, {'y',{0,17,17,17,15,1,14}}, {'z',{0,0,31,2,4,8,31}},
};
static void glyph(SDL_Renderer *rd, char c, int x, int y, int s)
{
    for (unsigned i = 0; i < sizeof FONT / sizeof *FONT; i++) if (FONT[i].c == c)
        for (int r = 0; r < 7; r++) for (int b = 0; b < 5; b++)
            if (FONT[i].r[r] >> (4 - b) & 1) { SDL_Rect q = { x + b * s, y + r * s, s, s }; SDL_RenderFillRect(rd, &q); }
}
static void words(SDL_Renderer *rd, const char *t, int x, int y) { for (; *t; t++, x += 12) if (*t != ' ') glyph(rd, *t, x, y, 2); }

void picker_draw(SDL_Renderer *rd)
{
    if (!g_open) return;
    enum { TOP = 396, H = 28, KEYS = 414 };
    SDL_Rect all = { 0, TOP, 640, 480 - TOP };
    SDL_SetRenderDrawColor(rd, 24, 24, 32, 255); SDL_RenderFillRect(rd, &all);
    int n = (int)strlen(picker_pages[g_page][0]), w = KEYS / n;
    for (int r = 0; r < 3; r++) for (int c = 0; c < n; c++) {
        SDL_Rect k = { c * w + 2, TOP + r * H + 1, w - 2, H - 2 }; int on = r == g_row && c == g_col;
        SDL_SetRenderDrawColor(rd, on ? 255 : 64, on ? 208 : 64, on ? 0 : 88, 255); SDL_RenderFillRect(rd, &k);
        SDL_SetRenderDrawColor(rd, on ? 0 : 255, on ? 0 : 255, on ? 0 : 255, 255);
        glyph(rd, picker_pages[g_page][r][c], k.x + (k.w - 15) / 2, k.y + 3, 3);
    }
    static const char *const next[3] = { "Y      ABC", "Y      abc", "Y      123" };
    const char *help[5] = { "A      TYPE", "X      DELETE", next[g_page], "START  ENTER", "B      CLOSE" };
    SDL_SetRenderDrawColor(rd, 255, 255, 255, 255);
    for (int i = 0; i < 5; i++) words(rd, help[i], KEYS + 14, TOP + 2 + i * 16);
    SDL_SetRenderDrawColor(rd, 0, 0, 0, 255);           /* fe_run() clears with this */
}
