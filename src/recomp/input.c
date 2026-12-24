/* The raw and BIOS key queues; see input.h. No SDL here, so every build and the unit test can use it. */
#include "input.h"
#include <stdatomic.h>
#include <string.h>

/* r and w only count up; an entry is at index % size. The release store publishes the entry together
 * with the new count and the acquire load on the other side sees both. Plain reads are enough on x86,
 * but ARM may otherwise read the entry before the count and hand over a stale key. */
typedef struct { atomic_uint r, w; unsigned size; int *k; } Queue;
static int g_kbuf[64], g_rbuf[128];                     /* sizes: powers of two, so the counts may wrap */
static Queue g_keyq = { 0, 0, 64, g_kbuf }, g_rawq = { 0, 0, 128, g_rbuf };

static void push(Queue *q, int k)
{
    unsigned w = atomic_load_explicit(&q->w, memory_order_relaxed);
    if (w - atomic_load_explicit(&q->r, memory_order_acquire) >= q->size) return;
    q->k[w % q->size] = k;
    atomic_store_explicit(&q->w, w + 1, memory_order_release);
}
static int pop(Queue *q)
{
    unsigned r = atomic_load_explicit(&q->r, memory_order_relaxed);
    if (r == atomic_load_explicit(&q->w, memory_order_acquire)) return -1;
    int k = q->k[r % q->size];
    atomic_store_explicit(&q->r, r + 1, memory_order_release);
    return k;
}

void fe_push_raw(int code) { push(&g_rawq, code); }
void fe_push_key(int scan_ascii) { push(&g_keyq, scan_ascii); }
int  fe_pop_raw(void) { return pop(&g_rawq); }
int  fe_pop_key(void) { return pop(&g_keyq); }
int  fe_keys_waiting(void) { return atomic_load_explicit(&g_keyq.w, memory_order_relaxed) != atomic_load_explicit(&g_keyq.r, memory_order_relaxed); }

/* While exploring, the game looks at the "held" flags every 100 ms or so: 60-90 ms presses get lost,
 * 105 ms and more never did. The zapper flag stays up until the key is released or repeats, and the
 * game fires again about every 380 ms as long as it is up. One press must be one shot, so the zapper
 * gets one pulse a little shorter than that, however long the button is held. It spans a shot that is
 * already under way, so a tap during one still counts. */
enum { ZAP = 0x39, HOLD_MS = 120, ZAP_MS = 340, REPEAT_DELAY_MS = 400, REPEAT_MS = 120 };
static struct { int bios; uint8_t held, want, on; uint32_t since, repeat; } g_keys[128];     /* by raw code */
int input_pad_enabled = 1;

static void step(int raw, uint32_t now)
{
    if (g_keys[raw].on && now - g_keys[raw].since >= (raw == ZAP ? ZAP_MS : HOLD_MS)
        && (!g_keys[raw].held || g_keys[raw].want || raw == ZAP)) { fe_push_raw(raw | 0x80); g_keys[raw].on = 0; }
    if (!g_keys[raw].on && g_keys[raw].want) { fe_push_raw(raw); g_keys[raw].on = 1; g_keys[raw].want = 0; g_keys[raw].since = now; }
    if ((raw == 0x48 || raw == 0x50 || raw == 0x4B || raw == 0x4D) && g_keys[raw].held && (int32_t)(now - g_keys[raw].repeat) >= 0) {
        g_keys[raw].repeat = now + REPEAT_MS;
        if (!fe_keys_waiting()) fe_push_key(g_keys[raw].bios);        /* no backlog, as for the keyboard */
    }
}
void input_key(int raw, int scan_ascii, int down, int source, uint32_t now)
{
    unsigned before = g_keys[raw].held, bit = 1u << source;
    g_keys[raw].held = (uint8_t)(down ? before | bit : before & ~bit);
    if (down && !before) { g_keys[raw].bios = scan_ascii; g_keys[raw].want = 1; g_keys[raw].repeat = now + REPEAT_DELAY_MS; fe_push_key(scan_ascii); }
    step(raw, now);
}
void input_tick(uint32_t now) { for (int raw = 0; raw < 128; raw++) step(raw, now); }
void input_release_all(unsigned sources, uint32_t now)
{
    for (int raw = 0; raw < 128; raw++) { g_keys[raw].held &= (uint8_t)~sources; if (!g_keys[raw].held) g_keys[raw].want = 0; step(raw, now); }
}

/* US-layout set 1 scan codes for the keys games test via AH */
int input_scan_of(int c)
{
    static const char *row1 = "1234567890-=", *row2 = "qwertyuiop[]", *row3 = "asdfghjkl;'", *row4 = "zxcvbnm,./";
    const char *p; c = (c >= 'A' && c <= 'Z') ? c + 32 : c;
    if ((p = strchr(row1, c)) && c) return 0x02 + (int)(p - row1);
    if ((p = strchr(row2, c)) && c) return 0x10 + (int)(p - row2);
    if ((p = strchr(row3, c)) && c) return 0x1E + (int)(p - row3);
    if ((p = strchr(row4, c)) && c) return 0x2C + (int)(p - row4);
    if (c == ' ') return 0x39;
    return 0;
}

void input_tap(int raw, int scan_ascii, uint32_t now) { input_key(raw, scan_ascii, 1, 7, now); input_key(raw, scan_ascii, 0, 7, now); }
void input_text(int ch, uint32_t now)
{
    int scan = input_scan_of(ch);
    if (scan) input_tap(scan, scan << 8 | ch, now); else fe_push_key(ch);        /* + and *: as from the keyboard */
}

static atomic_uint g_questions;
void input_question_asked(void) { atomic_fetch_add_explicit(&g_questions, 1, memory_order_relaxed); }
unsigned input_questions(void) { return atomic_load_explicit(&g_questions, memory_order_relaxed); }
