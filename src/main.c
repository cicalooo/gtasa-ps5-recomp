/* GTA San Andreas (Xbox, 54540082) static recompilation: POSIX host entry (Phase 1.4).
 *
 * Boot order follows vendor/xboxrecomp/templates/new-game/src/main.c, with the
 * POSIX fault handler and window entry from docs/runtime/README.md.
 *
 * usage: gtasa_recomp [GAME_DIR]
 *   GAME_DIR holds default.xbe and the disc files (default: $GTASA_GAME_DIR, else ./game).
 *
 * Useful switches (docs/runtime/environment-variables.md):
 *   RECOMP_PB_EXEC=1     execute the title's pushbuffer (CPU rasteriser)
 *   RECOMP_FB_WINDOW=1   show the framebuffer in an SDL window
 *   RECOMP_USB=1         emulated MCPX USB controllers, so XAPI finds a pad
 *   RECOMP_KEYBOARD=1    keyboard as the port-0 pad (needs RECOMP_USB=1)
 *   RECOMP_PAD_PRESS=0x10 / RECOMP_PAD_SCRIPT=...  scripted input for headless runs
 *   RECOMP_AC97_READY=1  emulate the MCPX APU (DirectSound, and the clock XMV movies play against)
 *   RECOMP_VBLANK=paced  60 Hz vblank interrupts (the frame limiter counts them)
 *   RECOMP_WATCHDOG_SECS=N  after N seconds, dump guest state and exit (a snapshot, not a hang test)
 */
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>

#include "kernel.h"
#include "xbox_memory_layout.h"
#include "video/video_player.h"
#include "apu.h"
#include "usb/ohci.h"
#include "gta_addrs.h"
#include "gta_settings.h"
#include "gta_mods.h"
void gta_texpacks_init(void) __attribute__((weak));

typedef void (*recomp_func_t)(void);
recomp_func_t recomp_lookup(uint32_t xbox_va);
int recomp_dispatch_init(void);

#if !defined(RECOMP_REGFILE)   /* the PS5: platform/recomp_regfile.h */
extern RECOMP_TLS uint32_t g_esp;
#endif
extern ptrdiff_t g_xbox_mem_offset;
extern MCPXAPUState *g_apu_state;

static const char *s_game_dir;
static void *s_xbe;
static size_t s_xbe_size;

/* Trapped hardware registers (APU, AC'97, USB OHCI) fault here; return when serviced. */
static void on_fault(int sig, siginfo_t *si, void *uc)
{
    if (xbox_PosixMmioFault(uc, (uintptr_t)si->si_addr))
        return;
    fprintf(stderr, "[FAULT] signal %d at host address %p\n", sig, si->si_addr);
    signal(sig, SIG_DFL);   /* a real crash: let it die with the default action */
}

static int load_file(const char *path, void **out, size_t *size)
{
    FILE *f = fopen(path, "rb");
    long n;

    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    *out = malloc((size_t)n);
    if (!*out || fread(*out, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(*out);
        return 0;
    }
    fclose(f);
    *size = (size_t)n;
    return 1;
}

static int boot_and_run(void)
{
    recomp_func_t entry;

    if (!xbox_MemoryLayoutInit(s_xbe, s_xbe_size)) {
        fprintf(stderr, "[BOOT] failed to map the Xbox address space\n");
        return 1;
    }
    g_xbox_mem_offset = xbox_GetMemoryOffset();
    fprintf(stderr, "[BOOT] Xbox memory mapped, offset 0x%llx\n", (unsigned long long)g_xbox_mem_offset);

    /* The APU walks guest RAM for voice buffers. Gated like the template: the
     * same variable routes the APU aperture to the model instead of plain memory. */
    if (getenv("RECOMP_AC97_READY")) {
        g_apu_state = mcpx_apu_init_standalone((uint8_t *)xbox_GetMemoryBase());
        fprintf(stderr, "[BOOT] emulated APU %s\n", g_apu_state ? "up" : "FAILED to initialise");
    }

    /* USB controllers (opt-in with RECOMP_USB): XAPI is statically linked and
     * drives the OHCI registers itself, so a pad only exists if they answer. */
    xbox_OhciInit();

    xbox_kernel_init();
    xbox_path_init(s_game_dir, NULL);
    xbox_kernel_bridge_init();

    g_esp = XBOX_STACK_TOP;
    if (!recomp_dispatch_init())
        fprintf(stderr, "[BOOT] flat dispatch unavailable; indirect calls use the binary search\n");
    xbox_WatchdogStart();

    entry = recomp_lookup(GTA_ENTRY_POINT);
    if (!entry) {
        fprintf(stderr, "[BOOT] entry point 0x%08X is not in the dispatch table\n", GTA_ENTRY_POINT);
        return 1;
    }
    fprintf(stderr, "[BOOT] starting guest at 0x%08X\n", GTA_ENTRY_POINT);
    g_esp -= 4;                                      /* return address: nowhere */
    *(uint32_t *)((uint8_t *)g_xbox_mem_offset + g_esp) = 0;
    entry();

    fprintf(stderr, "[BOOT] guest returned\n");
    xbox_kernel_shutdown();
    xbox_MemoryLayoutShutdown();
    return 0;
}

int main(int argc, char **argv)
{
    static char xbe_path[4096];
    struct sigaction sa;

    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    /* The player's settings, into the environment before anything reads it
     * (the PS5 build has loaded them already, before its defaults). */
    gta_settings_load();
    /* The mods folder (files over the game's), before the game opens one */
    gta_mods_init();
    /* Texture packs (the PlayStation button prompts), before the game draws;
     * only a build with the Vulkan backend has them. */
    if (gta_texpacks_init)
        gta_texpacks_init();

    /* Reserve the whole 4 GB guest window up front (toolkit's RECOMP_EXT_VMA).
     * Linux places mappings top-down, and with RECOMP_FB_WINDOW the GL driver
     * maps memory before the guest layout exists: it took the host range of the
     * contiguous window (guest 0x80000000, which also holds the kernel image),
     * the map failed with error 8, and the guest faulted on its first kernel
     * access. GTASA_EXT_VMA=0 turns this off. */
    {
        const char *e = getenv("GTASA_EXT_VMA");
        if (!e || strcmp(e, "0") != 0)
            setenv("RECOMP_EXT_VMA", "1", 0);
    }
    /* Give freed guest memory back (toolkit's RECOMP_HEAP_RECLAIM, off by
     * default there). The title streams map sectors, models, textures and
     * audio, freeing as it goes; with frees ignored the 64 MB contiguous arena
     * ran out about a minute into a new game (853 allocations, 0 frees) and
     * XPhysicalAlloc's caller retried forever. GTASA_HEAP_RECLAIM=0 turns
     * this off. */
    {
        const char *e = getenv("GTASA_HEAP_RECLAIM");
        if (!e || strcmp(e, "0") != 0)
            setenv("RECOMP_HEAP_RECLAIM", "1", 0);
    }
    /* One guest thread runs guest code at a time, as on the console's single
     * CPU (toolkit's RECOMP_GUEST_LOCK). The title's CD-stream sync wait
     * (0x12AEA) raises itself to THREAD_PRIORITY_HIGHEST, checks the channel's
     * sectors-to-read, sets its "waiting" flag and blocks; the stream thread
     * (0x12B9C) zeroes sectors-to-read and signals only if "waiting" is set.
     * On one CPU the priority keeps the stream thread out of that gap; on two
     * host cores it finished inside it in 3 of 7 runs, and LOAD_CUTSCENE waited
     * forever. Under the lock neither sequence has a kernel call to hand over
     * at, so both are atomic again (4 of 4 runs through, same frame rate).
     * GTASA_GUEST_LOCK=0 turns this off. */
    {
        const char *e = getenv("GTASA_GUEST_LOCK");
        if (!e || strcmp(e, "0") != 0)
            setenv("RECOMP_GUEST_LOCK", "1", 0);
    }
    /* The toolkit's one-CPU DISPATCH gate, for DPCs only: a DPC (the timer
     * thread's) and a guest thread at DISPATCH_LEVEL take turns, as on the
     * console's one CPU. Without it DirectSound's DPC walked a voice list a
     * thread was relinking and looped there at DISPATCH: the PS5 hung after
     * a car crash (2026-12-10; "[OHCI0] guest IRQL never dropped", APU "front
     * end trapped"). RECOMP_IRQ_SAFE_POINTS=0: device interrupts stay as
     * without the gate (beside the holder after a hold-off). Earlier PS5
     * trouble with the gate: the 2-5 s stalls were the log pipe (fixed), and
     * the first cutscene that never ended was a waiter taking the guest CPU
     * from the gate holder at its raise (patch 0025: kept at DISPATCH).
     * GTASA_DISPATCH_GATE=0 turns it off. */
    {
        const char *e = getenv("GTASA_DISPATCH_GATE");
        if (!e || strcmp(e, "0") != 0) {
            setenv("RECOMP_DISPATCH_GATE", "1", 0);
            setenv("RECOMP_IRQ_SAFE_POINTS", "0", 0);
        }
    }
    /* The executor walks the pushbuffer as the DMA engine does (JUMPs and
     * wraps followed, GET per command, kickoffs answered every 256 words),
     * not the default segment scan. Under the scan D3D's KickOff waited in
     * its write-combine flush (0x35D960) until the executor had finished the
     * whole previous segment, so the game and the executor took turns: on
     * Linux at 1x 10-11 ms of game work a frame, 5.4-6.3 under the walk
     * (GTASA_FRAMETIME, 2026-12-10). The scan also guesses each segment's
     * start from PUT alone, and a game let run ahead read vertex floats as
     * commands there. The walk's known risk, D3D's "GPU far behind" fence
     * path sleeping on an interrupt nothing raises, is in D3D::BlockOnTime,
     * which this port replaces (src/gta_d3d.c). GTASA_PB_WALK=segment is the
     * scan. */
    {
        const char *e = getenv("GTASA_PB_WALK");
        if (!e || strcmp(e, "segment") != 0)
            setenv("RECOMP_PB_WALK", "dma", 0);
    }
    /* Hor+ widescreen (src/gta_widescreen.c): the scene camera draws the wider
     * view into the same 640x480 surface, so the window shows it at that
     * aspect. RECOMP_PRESENT_ASPECT set by hand wins. */
    {
        const char *e = getenv("GTASA_ASPECT");
        if (e && (!strcmp(e, "16:9") || !strcmp(e, "16:10")))
            setenv("RECOMP_PRESENT_ASPECT", e, 0);
    }

    s_game_dir = argc > 1 ? argv[1] : getenv("GTASA_GAME_DIR");
    if (!s_game_dir || !*s_game_dir)
        s_game_dir = "game";
    snprintf(xbe_path, sizeof xbe_path, "%s/default.xbe", s_game_dir);
    if (!load_file(xbe_path, &s_xbe, &s_xbe_size)) {
        fprintf(stderr, "cannot read %s\n", xbe_path);
        return 1;
    }
    if (s_xbe_size != GTA_XBE_SIZE) {
        fprintf(stderr, "%s is %zu bytes, not the locked USA Rev 0 XBE (%u bytes)\n",
                xbe_path, s_xbe_size, GTA_XBE_SIZE);
        return 1;
    }
    fprintf(stderr, "=== GTA San Andreas (54540082) static recompilation ===\n[BOOT] game dir: %s\n", s_game_dir);

    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);

    /* With RECOMP_FB_WINDOW the window runs on this thread and the guest on another. */
    return xbox_HostWindowMain(boot_and_run);
}
