/* The raw and BIOS key queues; see input.h. No SDL here, so every build and the unit test can use it. */
#include "input.h"
#include <stdatomic.h>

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
