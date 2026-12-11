/* PS2 atmosphere, post effects (Phase 4).
 *
 * The PS2 GTA:SA colour filter and radiosity, as SkyGfx models them and as
 * SalustLab's GTA_SA_XboxPS2Atmosphere (MIT, (c) 2026 SalustLab) measured and
 * patched them into this Xbox build (analysis/salustlab_diff.md, P2, P3, P7).
 * SalustLab rewrote the functions in place in the XBE; here the game's calls
 * are kept and the work is done natively at the render resolution: each
 * wrapper puts a host-effect request into the title's own pushbuffer, so the
 * NV2A executor reaches it between the draws before it and after it (the
 * 3D scene, then the HUD), and the Vulkan backend runs it on the scene
 * target (toolkit patch 0018, nv2a_vk_hostfx.inc, where the maths is).
 *
 *   CPostEffects::ColourFilter (0x24ED38, cdecl rgb1, rgb2): the PS2's two
 *     MODULATE2X passes, the second sampled pe/16 of a pixel to the right
 *     and down (pe 8, the PS2's stream.ini value: the Xbox's ini says 16).
 *   CPostEffects::Xbox_BlurPass (0x24E9DB): an Xbox-only dilution of the
 *     filter; skipped (SalustLab P2 removes its call).
 *   CPostEffects::Radiosity (0x24DCBF, cdecl limit, filterPasses, intensity;
 *     renderPasses in EAX): SkyGfx's PS2 radiosity, from both callers (the
 *     glow, and the darkness filter with filterPasses 0). The Xbox body draws
 *     nothing visible (SalustLab E2).
 *   CPostEffects::m_bRadiosity (0x5F48DC): on in PS2 mode, as P7 makes it;
 *     the Xbox's stream.ini has no pe_bRadiosity line, so it reads 0.
 *
 * Switches (Phase 6 puts them in the PS5 overlay):
 *   GTASA_ATMOS: only ps2 now. The Xbox mode (the game's own Xbox effects)
 *     and off (neither filter nor radiosity) were removed on 2026-12-11: on
 *     the console neither showed a picture while the game ran, and the port
 *     keeps the PS2 look. Another value is logged and ignored;
 *   GTASA_RADIOSITY=0 turns the PS2 radiosity off; GTASA_RADIOSITY_INTENSITY
 *     scales it, in percent (100);
 *   GTASA_PS2_BLUR_OFFSET=pe (8; "ini" takes the game's pe_* values);
 *   GTASA_PS2_BLUR=0..1 (0): the soft term's blur, from one host pixel
 *     (sharp at any render scale) to one guest pixel (as soft as the PS2 at
 *     640x480, at any scale; at 1x both are the PS2's);
 *   GTASA_PS2_LIGHTING=0|1, GTASA_PS2_ALPHA=0|1: the building lighting and
 *     the alpha test of src/gta_ps2light.c (on in PS2 mode);
 *   GTASA_PS2FX_LOG: the arguments of the first requests on stderr;
 *   GTASA_DEBUG_DARKNESS=1 turns the darkness filter on (a test of its path);
 *   GTASA_PS2FX_FILE=<path>: the same switches as KEY=VALUE lines, read
 *     again while the game runs (see opt below).
 *
 * Display gamma (SalustLab P5): CMenuManager::SetBrightness (0x27446F)
 * builds the gamma ramp, ramp[i] = trunc(((i + 1) / 256) ^ e * 255) with
 * e = 1 - b * k + C, and hands it to D3D, whose ramp nothing here displays.
 * The wrapper sends e to the backend, which applies that ramp as it copies
 * the frame into the window. C is the Xbox's 0.2 (a brighter picture at the
 * default brightness), or in PS2 mode 0.35, the constant P5 points the
 * game at, which makes the default ramp the PS2's identity.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>

#define RECOMP_GENERATED_CODE 1
#include "recomp_types.h"     /* MEM32, MEM8, PUSH32, esp, eax */
#include "recomp_funcs.h"     /* D3D8LTCG_D3D_MakeRequestedSpace */
#include "gta_addrs.h"
#include "gta_ps2fx.h"
#include "gta_settings.h"

/* nv2a_host_fx.h (toolkit patch 0018), the request's encoding. */
#define HFX_SUBCH       7u
#define HFX_METHOD_OP   0x0100u
#define HFX_METHOD_ARG  0x0104u
#define HFX_MAGIC       0x48465800u
#define HFX_COLOUR      1u
#define HFX_RADIOSITY   2u
#define HFX_GAMMA       3u

static struct {
    int      init, radiosity, log, pe_ini, lighting, alpha, dark;
    uint32_t pe, blur, intensity;       /* blur in 1/256 */
} s_cfg;

/* GTASA_PS2FX_FILE=<path>: KEY=VALUE lines (the GTASA_* names above) that
 * override the environment, read again within a second of the file
 * changing: the switches can be changed while the game runs (a test can
 * show both sides of one in the same scene; Phase 6's overlay sets them). */
#define OPT_MAX 16
static struct { char k[40], v[40]; } s_opt[OPT_MAX];
static int s_nopt;

static const char *opt(const char *name)
{
    static char buf[16][48];
    static unsigned k;
    int i;
    for (i = 0; i < s_nopt; i++)
        if (!strcmp(s_opt[i].k, name))
            return s_opt[i].v;
    /* the settings overlay's value, else the environment's */
    return gta_setting(name, buf[k++ % 16], sizeof buf[0]);
}

static void opt_read(const char *path)
{
    char line[128];
    FILE *f = fopen(path, "r");

    s_nopt = 0;
    if (!f)
        return;
    while (s_nopt < OPT_MAX && fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '='), *end;
        if (!eq || line[0] == '#')
            continue;
        *eq = 0;
        end = eq + 1 + strcspn(eq + 1, "\r\n");
        *end = 0;
        snprintf(s_opt[s_nopt].k, sizeof s_opt[s_nopt].k, "%.39s", line);
        snprintf(s_opt[s_nopt].v, sizeof s_opt[s_nopt].v, "%.39s", eq + 1);
        s_nopt++;
    }
    fclose(f);
}

static uint32_t s_gen;                 /* bumped at each change: tags the requests */
static float s_brightness = -1.0f;     /* SetBrightness's last argument */
static void gamma_send(void);

/* Once a frame (ColourFilter): has the file changed? Then the switches are
 * read again, and the display ramp sent again for the mode. */
static void cfg_poll(void)
{
    static const char *path;
    static int checked;
    static time_t last_check, last_mtime;
    struct stat st;
    time_t now = time(NULL);

    static unsigned gen;
    if (!checked) {
        checked = 1;
        path = getenv("GTASA_PS2FX_FILE");
        gen = gta_settings_gen();
    }
    if (gen != gta_settings_gen()) {
        /* the settings overlay changed a switch */
        gen = gta_settings_gen();
        s_cfg.init = 0;
        s_gen++;
        if (s_brightness >= 0.0f)
            gamma_send();
    }
    if (!path || !*path || now == last_check)
        return;
    last_check = now;
    if (stat(path, &st) != 0 || st.st_mtime == last_mtime)
        return;
    last_mtime = st.st_mtime;
    opt_read(path);
    s_cfg.init = 0;
    s_gen++;
    fprintf(stderr, "[PS2FX] %s changed: %d setting%s\n", path, s_nopt, s_nopt == 1 ? "" : "s");
    if (s_brightness >= 0.0f)
        gamma_send();
}

static void cfg(void)
{
    const char *e;

    if (s_cfg.init)
        return;
    s_cfg.init = 1;
    e = opt("GTASA_ATMOS");
    if (e && *e && strcmp(e, "ps2"))
        fprintf(stderr, "[PS2FX] GTASA_ATMOS=%s: only the PS2 atmosphere is kept; ps2\n", e);
    e = opt("GTASA_RADIOSITY");
    s_cfg.radiosity = !(e && *e == '0');
    e = opt("GTASA_RADIOSITY_INTENSITY");
    s_cfg.intensity = e && *e ? (uint32_t)atoi(e) : 100u;
    e = opt("GTASA_PS2_BLUR_OFFSET");
    s_cfg.pe_ini = e && !strcmp(e, "ini");
    s_cfg.pe = e && *e && !s_cfg.pe_ini ? (uint32_t)atoi(e) : 8u;
    e = opt("GTASA_PS2_BLUR");
    {
        double b = e && *e ? atof(e) : 0.0;
        if (b < 0.0) b = 0.0;
        if (b > 1.0) b = 1.0;
        s_cfg.blur = (uint32_t)(b * 256.0 + 0.5);
    }
    e = opt("GTASA_PS2_LIGHTING");
    s_cfg.lighting = e && *e ? *e != '0' : 1;
    e = opt("GTASA_PS2_ALPHA");
    s_cfg.alpha = e && *e ? *e != '0' : 1;
    e = opt("GTASA_DEBUG_DARKNESS");
    s_cfg.dark = e && *e == '1';
    e = opt("GTASA_PS2FX_LOG");
    s_cfg.log = e && *e && *e != '0';
    fprintf(stderr, "[PS2FX] atmosphere %s, radiosity %s (%u%%), blur offset %s%u, blur %.2f;"
            " PS2 building lighting %s, PS2 alpha test %s\n",
            "PS2",
            s_cfg.radiosity ? "on" : "off", s_cfg.intensity, s_cfg.pe_ini ? "ini, else " : "",
            s_cfg.pe, s_cfg.blur / 256.0, s_cfg.lighting ? "on" : "off", s_cfg.alpha ? "on" : "off");
}

/* The request, into the pushbuffer where D3D's next words would go: the
 * argument words (methods 0x0104..), then the op word (0x0100). Space as
 * D3D's own writers make it (D3D::SetFence's pattern): past the threshold,
 * D3D_MakeRequestedSpace(EAX = the usual request; its half on the stack)
 * returns where to write. The words go to the GPU with D3D's next kick. */
int gta_ps2_lighting(void) { cfg(); return s_cfg.lighting; }
int gta_ps2_alpha(void) { cfg(); return s_cfg.alpha; }

void gta_hfx_push(uint32_t op, const uint32_t *a, uint32_t n)
{
    uint32_t dev = MEM32(GTA_D3D_G_PDEVICE), put, i;

    if (!dev || !n || n > 16u)
        return;
    put = MEM32(dev + GTA_DEV_PUSH_PUT);
    if (put + (n + 3u) * 4u >= MEM32(dev + GTA_DEV_PUSH_THRESHOLD)) {
        uint32_t req = MEM32(GTA_D3D_REQUESTED_SPACE);
        PUSH32(esp, req >> 1);
        PUSH32(esp, GTA_D3D_SETFENCE_MAKESPACE_RET);
        eax = req;
        D3D8LTCG_D3D_MakeRequestedSpace();      /* ret 4: pops both */
        put = eax;
    }
    MEM32(put) = (n << 18) | (HFX_SUBCH << 13) | HFX_METHOD_ARG;
    for (i = 0; i < n; i++)
        MEM32(put + 4u + 4u * i) = a[i];
    MEM32(put + 4u + 4u * n) = (1u << 18) | (HFX_SUBCH << 13) | HFX_METHOD_OP;
    MEM32(put + 8u + 4u * n) = HFX_MAGIC | op;
    MEM32(dev + GTA_DEV_PUSH_PUT) = put + (n + 3u) * 4u;
}

static void hfx_log(const char *what, const uint32_t *a, uint32_t n)
{
    static unsigned shown;
    uint32_t i;

    if (!s_cfg.log || shown++ >= 12u)
        return;
    fprintf(stderr, "[PS2FX] %s:", what);
    for (i = 0; i < n; i++)
        fprintf(stderr, " %08X", a[i]);
    fputc('\n', stderr);
}

/* ---- CPostEffects::ColourFilter (0x24ED38) -------------------------------- */
extern void sub_0024ED38_gen(void);
void sub_0024ED38(void)
{
    uint32_t a[6];

    cfg_poll();
    cfg();
    /* The radiosity guard later in CPostEffects::Render reads this. */
    MEM8(GTA_PE_RADIOSITY_ON) = s_cfg.radiosity;
    if (s_cfg.dark)                     /* GTASA_DEBUG_DARKNESS=1: a test of that path */
        MEM8(GTA_PE_DARKNESS_ON) = 1;
    {
        a[0] = MEM32(esp + 4);          /* rgb1 */
        a[1] = MEM32(esp + 8);          /* rgb2, alpha 2 already doubled */
        if (s_cfg.pe_ini) {
            /* The four words' order differs between sources (the TOML,
             * SalustLab's notes); every ini sets them alike, so average. */
            a[2] = a[3] = (MEM32(GTA_PE_LEFTX) + MEM32(GTA_PE_RIGHTX)
                           + MEM32(GTA_PE_TOPY) + MEM32(GTA_PE_BOTTOMY) + 2u) / 4u;
        } else {
            a[2] = a[3] = s_cfg.pe;
        }
        a[4] = s_cfg.blur;
        a[5] = s_gen;                   /* not read by the backend: in dumps */
        hfx_log("colour filter", a, 6);
        gta_hfx_push(HFX_COLOUR, a, 6);
    }
    esp += 4;                           /* ret (cdecl) */
}

/* ---- CPostEffects::Xbox_BlurPass (0x24E9DB) ------------------------------- */
extern void sub_0024E9DB_gen(void);
void sub_0024E9DB(void)
{
    cfg();
    esp += 4;                           /* the Xbox's blur pass: the PS2 has none */
}

/* ---- CPostEffects::Radiosity (0x24DCBF) ----------------------------------- */
extern void sub_0024DCBF_gen(void);
void sub_0024DCBF(void)
{
    uint32_t a[7];

    cfg();
    {
        a[0] = MEM32(esp + 4);          /* limit */
        a[1] = MEM32(esp + 8);          /* filter passes, 0: the darkness filter */
        a[2] = MEM32(esp + 12);         /* intensity */
        a[3] = eax;                     /* render passes */
        a[4] = MEM32(GTA_PE_RADIOSITY_UC);
        a[5] = MEM32(GTA_PE_RADIOSITY_VC);
        if (a[1] && s_cfg.intensity != 100u)
            a[2] = a[2] * s_cfg.intensity / 100u;
        a[6] = s_gen;
        hfx_log(a[1] ? "radiosity" : "darkness filter", a, 7);
        gta_hfx_push(HFX_RADIOSITY, a, 7);
    }
    esp += 4;
}

/* ---- CMenuManager::SetBrightness (0x27446F), display gamma --------------- */
static void gamma_send(void)
{
    float b = s_brightness, e;
    uint32_t a[1];

    cfg();
    e = MEMF(GTA_BRIGHT_ONE) - b * MEMF(GTA_BRIGHT_SCALE)
        + MEMF(GTA_BRIGHT_C_PS2);
    memcpy(&a[0], &e, 4);
    if (s_cfg.log)
        fprintf(stderr, "[PS2FX] brightness %.3f: display gamma exponent %.4f\n", b, e);
    gta_hfx_push(HFX_GAMMA, a, 1);
}

extern void sub_0027446F_gen(void);
void sub_0027446F(void)
{
    s_brightness = MEMF(esp + 4);
    sub_0027446F_gen();                 /* the ramp D3D gets, as before */
    gamma_send();
}
