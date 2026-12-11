/* Hand-written guest functions and the lifter's runtime hooks (Phase 1.3).
 *
 * recomp_lookup_manual() routes every call to an address in
 * analysis/54540082.toml [runtime].manual_functions -- direct calls in the
 * generated code as well as function pointers -- to its hand-written version.
 * The logging hooks follow vendor/xboxrecomp/templates/new-game/src/recomp_manual.c.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "gta_addrs.h"

typedef void (*recomp_func_t)(void);

extern volatile uint32_t g_icall_trace[16];
extern volatile uint32_t g_icall_trace_idx;
extern volatile uint64_t g_icall_count;

void D3D8LTCG_D3D_BlockOnTime(void);     /* src/gta_d3d.c */
void XAPILIB_XGetGameRegion(void);       /* src/gta_xapi.c */
void RwCameraSetViewWindow(void);        /* src/gta_widescreen.c */
void GTA_Im2DRenderPrimitive(void);       /* src/gta_widescreen.c, wraps 0x2AB810 */
void GTA_Im2DRenderIndexedPrimitive(void); /* src/gta_widescreen.c, wraps 0x2AB840 */

static const struct { uint32_t va; recomp_func_t fn; } s_manual[] = {
    { GTA_D3D_BLOCKONTIME, D3D8LTCG_D3D_BlockOnTime },
    { GTA_XAPI_XGETGAMEREGION, XAPILIB_XGetGameRegion },
    { GTA_RW_CAMERASETVIEWWINDOW, RwCameraSetViewWindow },
    /* Not in [runtime].manual_functions: only indirect calls (the RW device
     * table) come here, and the lifted bodies stay for the wrappers to call. */
    { GTA_RW_IM2DPRIM, GTA_Im2DRenderPrimitive },
    { GTA_RW_IM2DIDXPRIM, GTA_Im2DRenderIndexedPrimitive },
};

recomp_func_t recomp_lookup_manual(uint32_t xbox_va)
{
    for (size_t i = 0; i < sizeof s_manual / sizeof s_manual[0]; i++)
        if (s_manual[i].va == xbox_va)
            return s_manual[i].fn;
    return (recomp_func_t)0;
}

void recomp_icall_fail_log(uint32_t va)
{
    fprintf(stderr, "[ICALL] Failed to resolve VA 0x%08X (total calls: %llu)\n",
            va, (unsigned long long)g_icall_count);
    fprintf(stderr, "  Recent ICALL targets:\n");
    for (int i = 0; i < 16; i++) {
        int idx = (g_icall_trace_idx - 16 + i) & 15;
        if (g_icall_trace[idx])
            fprintf(stderr, "    [%2d] 0x%08X\n", i, g_icall_trace[idx]);
    }
    fflush(stderr);
}

/* Null or wild function pointers: log each distinct target at 1, 10, 100, ... hits. */
void recomp_icall_not_code_log(uint32_t va)
{
    enum { SLOTS = 16 };
    static uint32_t seen[SLOTS];
    static uint64_t hits[SLOTS];
    static int count;
    int i;

    for (i = 0; i < count; i++)
        if (seen[i] == va)
            break;
    if (i == count) {
        if (count == SLOTS)
            return;
        seen[count] = va;
        hits[count] = 0;
        count++;
    }
    hits[i]++;
    {
        uint64_t n = hits[i];
        while (n >= 10 && n % 10 == 0)
            n /= 10;
        if (n != 1)
            return;
    }
    fprintf(stderr, "[ICALL] target 0x%08X is not code -- skipped %llu time(s) "
                    "(null or wild function pointer, at call #%llu)\n",
            va, (unsigned long long)hits[i], (unsigned long long)g_icall_count);
    fflush(stderr);
}

/* Untranslated instructions ([lift].privileged in the TOML).
 * cli/sti: interrupt masking around XAPI / USB driver register access; the host
 *          has no interrupt flag to clear, so a no-op is the right behaviour.
 * sgdt/ljmp: only in 0x27CADC, the XAPI reboot / mode-switch path. Reaching it
 *          means the title asked to leave the game: stop cleanly.
 * Anything else is logged (first 50) and, with RECOMP_UNIMPL_TRAP=1, aborts. */
void recomp_unimpl(const char *text, uint32_t va)
{
    static int printed;
    const char *trap = getenv("RECOMP_UNIMPL_TRAP");
    int stop = trap && *trap && *trap != '0';

    if (!strncmp(text, "cli", 3) || !strncmp(text, "sti", 3))
        return;
    if (!strncmp(text, "sgdt", 4) || !strncmp(text, "ljmp", 4)) {
        fprintf(stderr, "[EXIT] title reached the privileged reboot path (`%s` at 0x%08X); stopping\n",
                text, va);
        fflush(stderr);
        exit(3);
    }
    if (printed < 50 || stop) {
        printed++;
        fprintf(stderr, "[UNIMPL] untranslated instruction REACHED: `%s` at 0x%08X"
                        " (a no-op; set RECOMP_UNIMPL_TRAP=1 to stop here)\n", text, va);
        fflush(stderr);
    }
    if (stop)
        abort();
}
