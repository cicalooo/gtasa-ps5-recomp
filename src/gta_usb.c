/* The USB driver's transfer-descriptor free list, made atomic.
 *
 * The peripheral driver (XPP) keeps its free OHCI transfer descriptors in a
 * singly linked list: head at 0x75848C, next pointer at +0x14. 0x374A9A
 * takes the head, 0x3737C8 returns one (it also marks the descriptor's
 * buffer pointer 0xFFFFFFFF). On the console both run at DISPATCH_LEVEL or
 * above on the one CPU, so they never overlap. Here they do:
 * XInputSetState takes three for a rumble request on the game thread while
 * the driver's completion DPC returns finished ones on the timer thread. A
 * pop and a push that interleave lose a descriptor or hand out one that is
 * still in use. On the PS5 that ended in a pad that stopped answering
 * (falling off a bike) and a fault on descriptor 0xFFFFFFFF (Sweet & Kendl,
 * the bike chase).
 *
 * Both are leaf functions of a few instructions on plain memory, with no
 * kernel call, so a spin lock around each body is enough. The toolkit's
 * one-CPU DISPATCH gate orders them too, but it orders every DPC and
 * interrupt in the title, and on the PS5 its holder stalled the game for
 * seconds at a time.
 */
#include <stdio.h>
#include <stdint.h>

#define RECOMP_GENERATED_CODE 1
#include "recomp_types.h"

static volatile int s_td_lock;
static volatile unsigned long s_td_contended;

static void td_lock(void)
{
    if (!__atomic_exchange_n(&s_td_lock, 1, __ATOMIC_ACQUIRE))
        return;
    {
        /* Report at 1, 10, 100, ...: the race this closes, seen happening. */
        unsigned long n = __atomic_add_fetch(&s_td_contended, 1, __ATOMIC_RELAXED);
        unsigned long p = 1;
        while (p < n && p <= (unsigned long)-1 / 10)
            p *= 10;
        if (p == n) {
            fprintf(stderr, "[USB] descriptor free list: %lu overlapping "
                            "take/return(s) held apart\n", n);
            fflush(stderr);
        }
    }
    while (__atomic_exchange_n(&s_td_lock, 1, __ATOMIC_ACQUIRE))
        while (__atomic_load_n(&s_td_lock, __ATOMIC_RELAXED))
            __builtin_ia32_pause();
}

static void td_unlock(void)
{
    __atomic_store_n(&s_td_lock, 0, __ATOMIC_RELEASE);
}

/* Take a descriptor: eax = the old head (0 when empty). */
extern void sub_00374A9A_gen(void);
void sub_00374A9A(void)
{
    td_lock();
    sub_00374A9A_gen();
    td_unlock();
}

/* Return a descriptor ([esp+4]) to the head of the list. */
extern void sub_003737C8_gen(void);
void sub_003737C8(void)
{
    td_lock();
    sub_003737C8_gen();
    td_unlock();
}
