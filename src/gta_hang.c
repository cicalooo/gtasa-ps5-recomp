/* Hang reports, for play-testing.
 *
 * A hang in a long session leaves nothing to work from: no crash, no last log
 * line, and a host stack that only names whichever translated function is
 * spinning. This counts the game's frames with an entry hook on CTimer::Update
 * (0x11044F; the lifter calls sub_X_enter at the top of the generated body,
 * and tools/lift.sh hands it the sources that define one). When no frame has
 * started for GTASA_HANG_SECS seconds (default 15; 0 turns this off) and no
 * movie is playing, it prints the game thread's guest registers and the code
 * addresses on its guest stack, three samples a second apart, plus the last
 * indirect-call targets, to stderr and to gtasa_hang_<date>-<time>.txt in the
 * working directory. The code addresses are mostly return addresses: in
 * generated/gen each appears as PUSH32(esp, 0x...u) before the call it returns
 * from, which names the loop and its callers. One report per stall; if frames
 * start again, that is said too (a long load, not a hang).
 */
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

/* Written in the generated code's terms: g_eax..g_esp are its thread-local
 * guest registers (g_ebp is the frame the generated code publishes). */
#define RECOMP_GENERATED_CODE 1
#include "recomp_types.h"     /* MEM32, g_eax..g_esp, g_icall_trace */

int xbox_VideoIsPlaying(void);

#define CODE_LO     0x00011000u   /* the XBE's code, first to last function */
#define CODE_HI     0x00375000u
#define GUEST_RAM   0x04000000u   /* 64 MB */
#define STACK_WORDS 1024u
#define MAX_SHOWN   48u

static volatile uint32_t s_frames;
static uint32_t *s_reg[8];        /* the game thread's eax ecx edx ebx esi edi ebp esp */

static void out(FILE *f, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    if (f) {
        va_start(ap, fmt);
        vfprintf(f, fmt, ap);
        va_end(ap);
    }
}

static void sample(FILE *f, int n)
{
    uint32_t r[8], i, shown = 0;

    for (i = 0; i < 8; i++)
        r[i] = *s_reg[i];
    out(f, "[HANG] sample %d: eax=%08X ecx=%08X edx=%08X ebx=%08X esi=%08X edi=%08X"
        " ebp=%08X esp=%08X\n", n, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]);
    if (r[7] < 0x1000u || r[7] > GUEST_RAM - STACK_WORDS * 4u) {
        out(f, "  esp is not in guest RAM\n");
        return;
    }
    out(f, "  code addresses on the stack (offset:address):");
    for (i = 0; i < STACK_WORDS && shown < MAX_SHOWN; i++) {
        uint32_t v = MEM32(r[7] + 4u * i);
        if (v >= CODE_LO && v < CODE_HI) {
            out(f, "%s +%03X:%08X", shown % 6 ? "" : "\n   ", 4u * i, v);
            shown++;
        }
    }
    out(f, "\n");
}

static void report(uint32_t frame, unsigned secs)
{
    char name[64];
    time_t t = time(NULL);
    struct tm tm;
    FILE *f;
    uint32_t k;
    int n;

    localtime_r(&t, &tm);
    strftime(name, sizeof name, "gtasa_hang_%Y%m%d-%H%M%S.txt", &tm);
    f = fopen(name, "w");
    out(f, "[HANG] no frame for %u s (last frame %u); the game thread:\n", secs, frame);
    for (n = 0; n < 3; n++) {
        if (n)
            sleep(1);
        sample(f, n);
    }
    out(f, "  recent indirect-call targets:");
    for (k = 0; k < ICALL_TRACE_SIZE; k++)
        out(f, " %08X", g_icall_trace[(g_icall_trace_idx + k) & (ICALL_TRACE_SIZE - 1)]);
    out(f, "\n");
    if (f) {
        fclose(f);
        fprintf(stderr, "[HANG] written to %s\n", name);
    }
}

static void *hang_main(void *arg)
{
    unsigned secs = (unsigned)(uintptr_t)arg, quiet = 0;
    uint32_t last = s_frames;
    int reported = 0;

    for (;;) {
        uint32_t f;
        sleep(1);
        f = s_frames;
        if (f != last || xbox_VideoIsPlaying()) {
            if (reported)
                fprintf(stderr, "[HANG] frames again after %u s (frame %u)\n", quiet, f);
            last = f;
            quiet = 0;
            reported = 0;
            continue;
        }
        if (++quiet == secs && !reported) {
            reported = 1;
            report(f, quiet);
        }
    }
    return NULL;
}

/* CTimer::Update's entry hook: once a frame, on the game thread. */
void sub_0011044F_enter(void)
{
    if (!s_reg[0]) {
        const char *e = getenv("GTASA_HANG_SECS");
        long secs = e && *e ? strtol(e, NULL, 10) : 15;
        pthread_t th;

        s_reg[0] = &g_eax; s_reg[1] = &g_ecx; s_reg[2] = &g_edx; s_reg[3] = &g_ebx;
        s_reg[4] = &g_esi; s_reg[5] = &g_edi; s_reg[6] = &g_ebp; s_reg[7] = &g_esp;
        if (secs > 0 && secs < 3600
            && pthread_create(&th, NULL, hang_main, (void *)(uintptr_t)secs) == 0)
            pthread_detach(th);
    }
    s_frames++;
}
