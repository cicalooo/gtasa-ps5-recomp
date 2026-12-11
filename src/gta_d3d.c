/* D3D8LTCG glue for the NV2A pushbuffer executor (Phase 1.3).
 *
 * D3D::BlockOnTime(Time, Flags) replaced by hand ([runtime].manual_functions).
 * The original waits for the GPU semaphore to pass a fence; when it judges the
 * GPU far behind, it patches a software method into the pushbuffer and sleeps on
 * an event that only the GPU's interrupt sets. Nothing raises that interrupt on a
 * POSIX host, so the original can sleep for ever. This version follows
 * docs/technical/d3d8ltcg-device-context.md ("When Something Does Read the
 * Pushbuffer"):
 *   - hand the title's real semaphore to the executor, which writes the
 *     BACK_END_WRITE_SEMAPHORE_RELEASE values there as it finishes work;
 *   - kick off the pushbuffer holding the fence's release first, as the original
 *     does (SetFence(0) when waiting on the newest fence);
 *   - wait for the semaphore, bounded at 250 ms;
 *   - without RECOMP_PB_EXEC nothing executes the pushbuffer, so every fence is
 *     reported consumed (the "GPU always caught up" mode).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <sched.h>

#include "nv2a_backend.h"     /* nv2a_pb_set_semaphore_target */
/* This file is a guest function written by hand: use the generated code's
 * register names (esp, eax, ...), which RECOMP_ICALL also expects. */
#define RECOMP_GENERATED_CODE 1
#include "recomp_types.h"     /* MEM32, PUSH32, esp, RECOMP_ICALL */
#include "recomp_funcs.h"     /* D3D8LTCG_D3D_SetFence */
#include "gta_addrs.h"

#define FENCE_WAIT_LIMIT_NS (250ull * 1000 * 1000)

static int pb_exec_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_PB_EXEC");
        on = e && *e && *e != '0';
    }
    return on;
}

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

/* GTASA_FRAMETIME: time this thread spent waiting on the executor, read and
 * cleared by the [FRAMETIME] report (src/gta_framerate.c). */
uint64_t gta_d3d_fence_wait_ns, gta_d3d_flush_ns;
unsigned gta_d3d_fence_waits, gta_d3d_flushes;

static int frametime_on(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("GTASA_FRAMETIME") && *getenv("GTASA_FRAMETIME") != '0';
    return on;
}

/* The original's test: fence `t` has passed when newest - sem <= newest - t. */
static int fence_passed(uint32_t dev, uint32_t t)
{
    uint32_t newest = MEM32(dev + GTA_DEV_FENCE_NEWEST);
    uint32_t sem = MEM32(MEM32(dev + GTA_DEV_SEMAPHORE_PTR));
    return (uint32_t)(newest - sem) <= (uint32_t)(newest - t);
}

/* stdcall (Time, Flags), ret 8 */
void D3D8LTCG_D3D_BlockOnTime(void)
{
    static uint32_t s_sem_va;
    static unsigned s_timeouts;
    uint32_t t = MEM32(esp + 4);
    uint32_t flags = MEM32(esp + 8);
    uint32_t dev = MEM32(GTA_D3D_G_PDEVICE);

    if (dev) {
        uint32_t sem_va = MEM32(dev + GTA_DEV_SEMAPHORE_PTR);

        /* D3D rewrites the field on device reset, so re-check every call. */
        if (sem_va != s_sem_va) {
            s_sem_va = sem_va;
            nv2a_pb_set_semaphore_target(sem_va);
            fprintf(stderr, "[D3D] GPU semaphore at 0x%08X (device 0x%08X)\n", sem_va, dev);
        }
        if (!fence_passed(dev, t)) {
            if (t == MEM32(dev + GTA_DEV_FENCE_NEWEST)) {
                /* Its release is still in the unsubmitted part of the ring. */
                PUSH32(esp, 0);                      /* Flags */
                PUSH32(esp, GTA_D3D_BLOCKONTIME);    /* return address inside D3D */
                D3D8LTCG_D3D_SetFence();             /* stdcall: pops both */
            }
            if (!pb_exec_on()) {
                MEM32(sem_va) = MEM32(dev + GTA_DEV_FENCE_NEWEST);
            } else {
                uint64_t start = now_ns();
                unsigned spins = 0;
                while (!fence_passed(dev, t)) {
                    if (now_ns() - start > FENCE_WAIT_LIMIT_NS) {
                        if (s_timeouts++ < 20 || (s_timeouts & 1023) == 0)
                            fprintf(stderr, "[D3D] fence 0x%08X still pending after 250 ms "
                                            "(semaphore 0x%08X, newest 0x%08X; %u timeouts)\n",
                                    t, MEM32(sem_va), MEM32(dev + GTA_DEV_FENCE_NEWEST), s_timeouts);
                        break;
                    }
                    if (++spins < 1000) {
                        sched_yield();
                    } else {
                        struct timespec ts = { 0, 100 * 1000 };
                        nanosleep(&ts, NULL);
                    }
                }
                gta_d3d_fence_wait_ns += now_ns() - start;
                gta_d3d_fence_waits++;
            }
        }
        /* SetBlockCallback: the original calls it with Flags | 0x80000000 before
         * its final wait. Restore esp afterwards, whatever its convention. */
        {
            uint32_t cb = MEM32(dev + GTA_DEV_BLOCK_CALLBACK);
            if (cb) {
                uint32_t sp = esp;
                MEM32(dev + GTA_DEV_BLOCK_TIME) = t;
                PUSH32(esp, flags | 0x80000000u);
                PUSH32(esp, GTA_D3D_BLOCKONTIME);
                RECOMP_ICALL(cb);
                esp = sp;
            }
        }
    }
    esp += 12;   /* return address + 2 stdcall arguments */
}

/* D3D's write-combine flush (0x35D960): the original, which spins until the
 * executor answers the flush kick; timed for the [FRAMETIME] report. */
extern void sub_0035D960_gen(void);
void sub_0035D960(void)
{
    uint64_t t0;

    if (!frametime_on()) {
        sub_0035D960_gen();
        return;
    }
    t0 = now_ns();
    sub_0035D960_gen();
    gta_d3d_flush_ns += now_ns() - t0;
    gta_d3d_flushes++;
}
