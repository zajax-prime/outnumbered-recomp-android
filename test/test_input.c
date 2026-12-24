/* The key queues on their own: order, full, empty, and two threads at once. */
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
    printf(bad ? "%d checks failed\n" : "ok\n", bad);
    return bad != 0;
}
