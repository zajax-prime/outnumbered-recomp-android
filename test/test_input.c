/* The key queues on their own (order, full, empty, two threads at once) and button timing on a made-up clock. */
#include "input.h"
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>

static int bad;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); bad++; } } while (0)
#define N 2000000
static atomic_uint taken[2];
static const struct { void (*push)(int); int (*pop)(void); unsigned size; } Q[2] = { { fe_push_key, fe_pop_key, 64 }, { fe_push_raw, fe_pop_raw, 128 } };

static void *producer(void *a)                          /* stays within the queue's size, so nothing may be lost */
{
    int q = (int)(long)a;
    for (unsigned i = 0; i < N; i++) { while (i - atomic_load_explicit(&taken[q], memory_order_relaxed) >= Q[q].size) sched_yield(); Q[q].push((int)i); }
    return NULL;
}
/* run the clock from *t to end in 10 ms frames; returns raw codes sent and notes when each came */
static int run(uint32_t *t, uint32_t end, int *code, uint32_t *when)
{
    int n = 0, c;
    for (;; *t += 10) { input_tick(*t); while ((c = fe_pop_raw()) >= 0) { if (n < 40) { code[n] = c; when[n] = *t; } n++; } if (*t == end) return n; }
}
static void timing(void)
{
    int c[40], n; uint32_t at[40], t = 0xFFFFFF00u;                 /* the clock wraps during this */
    input_key(0x1C, 0x1C0D, 1, 0, t); input_key(0x1C, 0x1C0D, 0, 0, t + 5);                       /* a 5 ms tap is stretched */
    n = run(&t, t + 1000, c, at); CHECK(n == 2 && c[0] == 0x1C && c[1] == 0x9C && at[1] - at[0] == 120); CHECK(fe_pop_key() == 0x1C0D && fe_pop_key() == -1);
    input_key(0x39, 0x3920, 1, 0, t);                                                                /* zapper held 3 s: one pulse */
    n = run(&t, t + 3000, c, at); CHECK(n == 2 && at[1] - at[0] == 340); input_key(0x39, 0x3920, 0, 0, t); CHECK(run(&t, t + 500, c, at) == 0);
    while (fe_pop_key() >= 0) ;
    int shots = 0;
    for (int i = 0; i < 10; i++) { input_key(0x39, 0x3920, 1, 0, t); input_key(0x39, 0x3920, 0, 0, t + 5); shots += run(&t, t + 400, c, at); }
    CHECK(shots + run(&t, t + 1000, c, at) == 20);                                                   /* ten taps, ten pulses */
    for (int i = 0; i < 10; i++) { input_key(0x39, 0x3920, 1, 0, t); input_key(0x39, 0x3920, 0, 0, t + 5); run(&t, t + 50, c, at); }
    CHECK(run(&t, t + 2000, c, at) <= 3);                                                            /* mashing leaves at most one more shot */
    while (fe_pop_key() >= 0) ;
    input_key(0x50, 0x5000, 1, 0, t); CHECK(fe_pop_key() == 0x5000); uint32_t t0 = t; int reps = 0;  /* held arrow: 400 ms, then every 120 */
    while (t - t0 < 1000) { run(&t, t + 10, c, at); if (fe_pop_key() == 0x5000) { if (!reps++) CHECK(t - t0 == 400); } } CHECK(reps == 6);
    run(&t, t + 1000, c, at); CHECK(fe_pop_key() == 0x5000 && fe_pop_key() == -1);                  /* nobody reading: no backlog */
    input_key(0x50, 0x5000, 1, 1, t); input_key(0x50, 0x5000, 0, 0, t); CHECK(run(&t, t + 200, c, at) == 0);       /* second button still down */
    input_release_all(1u << 1, t); CHECK(run(&t, t + 200, c, at) == 1 && c[0] == 0xD0);
    while (fe_pop_key() >= 0) ;
}
int main(void)
{
    for (int q = 0; q < 2; q++) {
        CHECK(Q[q].pop() == -1);
        for (int round = 0; round < 3; round++) {       /* full: the oldest stay, the rest are dropped */
            for (int i = 0; i < 200; i++) Q[q].push(1000 * round + i);
            for (unsigned i = 0; i < Q[q].size; i++) CHECK(Q[q].pop() == (int)(1000 * round + i));
            CHECK(Q[q].pop() == -1);
        }
    }
    CHECK(!fe_keys_waiting()); fe_push_raw(1); CHECK(!fe_keys_waiting()); CHECK(fe_pop_key() == -1);    /* separate queues */
    fe_push_key(2); CHECK(fe_keys_waiting()); CHECK(fe_pop_key() == 2); CHECK(!fe_keys_waiting()); CHECK(fe_pop_raw() == 1);
    for (int q = 0; q < 2; q++) {
        pthread_t t; int wrong = 0; pthread_create(&t, NULL, producer, (void *)(long)q);
        for (unsigned i = 0; i < N; ) { int k = Q[q].pop(); if (k < 0) { sched_yield(); continue; } wrong += k != (int)i; i++; atomic_store_explicit(&taken[q], i, memory_order_relaxed); }
        pthread_join(t, NULL); CHECK(!wrong);
    }
    timing();
    printf(bad ? "%d checks failed\n" : "ok\n", bad);
    return bad != 0;
}
