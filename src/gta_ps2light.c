/* PS2 atmosphere, building lighting and alpha test (Phase 4).
 *
 * SalustLab's GTA_SA_XboxPS2Atmosphere (MIT, (c) 2026 SalustLab) P4 and P6b,
 * done as hooks instead of rewritten bytes (analysis/salustlab_diff.md §6,
 * §8). Switched with GTASA_PS2_LIGHTING and GTASA_PS2_ALPHA (on in the PS2
 * atmosphere, src/gta_ps2fx.c).
 *
 * Building lighting (P4). The Xbox building vertex shaders light a vertex as
 *     DN pipes:    (night * c23.x + day * c23.y) * c20 + c15 * c21
 *     the others:  prelight * c20 + c15 * c21
 * with c15 the ambient light, min(pAmbient, 1), and c23 = (b, 1 - b, 0, 0),
 * b the day/night balance. SalustLab's fit to PS2 captures (Grove Street,
 * day and night sweeps) is G * day * (1 - b) + N * night * b + KA * ambient,
 * G 0.91, N 0.80, KA 1.8: so c15.rgb * 1.8 (w kept: vehicles read it) and
 * c23 * (0.80, 0.91). Each setup function computes the values into its frame
 * and uploads them with the vertex-shader constant call 0x35CEA0 (ECX the
 * register, 0x60 + n; EDX the four floats); the hooks scale them just before
 * that call. XboxBuildingPipe::SetupShared also serves the vehicle and unlit
 * pipes, so there only when the current vertex shader is a building one.
 *
 * Alpha test (P6b). The PS2's alpha test for the 3D world lets a failing
 * pixel through to the colour buffer and only skips its Z write; the Xbox
 * discards it, which thins foliage and cuts its edges hard. The one draw of
 * XboxBuildingPipe::RenderMesh (0x16ACAA), RwXbox::FlushAndDrawIndexed
 * (0x2A0D00, cdecl prim, count, indices), is wrapped: when the flushed
 * state has alpha test and blending on, the mesh is drawn twice, the solid
 * part (alpha >= 128, Z written as set), then the fringe (alpha < 128, no Z
 * write), and RW's three states are put back. All through RW's render-state
 * set and get, so its cache stays right.
 */
#include <stdint.h>

#define RECOMP_GENERATED_CODE 1
#include "recomp_types.h"     /* MEM32, MEMF, PUSH32, esp, edx, RECOMP_ICALL */
#include "recomp_funcs.h"     /* RwXbox_FlushDeferredStates */
#include "gta_addrs.h"
#include "gta_ps2fx.h"

#define KA 1.80f    /* ambient */
#define N  0.80f    /* night prelight */
#define G  0.91f    /* day prelight */

static void ambient(void)
{
    if (!gta_ps2_lighting())
        return;
    MEMF(edx) *= KA;
    MEMF(edx + 4) *= KA;
    MEMF(edx + 8) *= KA;
}

static void dn_weights(void)
{
    if (!gta_ps2_lighting())
        return;
    MEMF(edx) *= N;
    MEMF(edx + 4) *= G;
}

void at_00166DB8(void) { ambient(); }          /* SetupDN_A: c15 */
void at_00166DF1(void) { dn_weights(); }       /* SetupDN_A: c23 */
void at_00167728(void) { ambient(); }          /* SetupDN_B: c15 */
void at_00167761(void) { dn_weights(); }       /* SetupDN_B: c23 */

/* SetupShared: c15 (a definition's line must end at `(void)` or `{`, or
 * the lift does not see the hook). */
void at_00167DE4(void)
{
    uint32_t vs = MEM32(GTA_RW_CUR_VS);
    if (vs && (vs == MEM32(GTA_BUILDING_VS_SHARED0) || vs == MEM32(GTA_BUILDING_VS_SHARED1)))
        ambient();
}

/* ---- the alpha test ------------------------------------------------------- */
#define RS_ZWRITE 8u
#define RS_AFUNC  29u
#define RS_AREF   30u
#define CMP_LESS  2u
#define CMP_GEQUAL 7u

static void rs_set(uint32_t st, uint32_t v)
{
    uint32_t sp = esp;
    PUSH32(esp, v);
    PUSH32(esp, st);
    PUSH32(esp, GTA_RENDERMESH_DRAW_RET);
    RECOMP_ICALL(MEM32(GTA_RW_RS_SET));
    esp = sp;
}

static uint32_t rs_get(uint32_t st)
{
    uint32_t sp = esp, slot, v;
    esp -= 4;
    slot = esp;
    MEM32(slot) = 0;
    PUSH32(esp, slot);
    PUSH32(esp, st);
    PUSH32(esp, GTA_RENDERMESH_DRAW_RET);
    RECOMP_ICALL(MEM32(GTA_RW_RS_GET));
    v = MEM32(slot);
    esp = sp;
    return v;
}

extern void sub_002A0D00_gen(void);

static void draw(uint32_t ret, uint32_t a1, uint32_t a2, uint32_t a3)
{
    uint32_t sp = esp;
    PUSH32(esp, a3);
    PUSH32(esp, a2);
    PUSH32(esp, a1);
    PUSH32(esp, ret);
    sub_002A0D00_gen();
    esp = sp;
}

void sub_002A0D00(void)
{
    uint32_t ret = MEM32(esp), a1, a2, a3, zw, af, ar, sp;

    if (ret != GTA_RENDERMESH_DRAW_RET || !gta_ps2_alpha()) {
        sub_002A0D00_gen();
        return;
    }
    a1 = MEM32(esp + 4);
    a2 = MEM32(esp + 8);
    a3 = MEM32(esp + 12);
    sp = esp;
    PUSH32(esp, ret);
    RwXbox_FlushDeferredStates();      /* D3D's state is now this mesh's */
    esp = sp;
    if (!MEM32(GTA_D3D_RS_ALPHATEST) || !MEM32(GTA_D3D_RS_ALPHABLEND)) {
        sub_002A0D00_gen();
        return;
    }
    zw = rs_get(RS_ZWRITE);
    af = rs_get(RS_AFUNC);
    ar = rs_get(RS_AREF);
    rs_set(RS_AFUNC, CMP_GEQUAL);
    rs_set(RS_AREF, 128u);
    draw(ret, a1, a2, a3);              /* the solid part, depth as set */
    rs_set(RS_AFUNC, CMP_LESS);
    rs_set(RS_ZWRITE, 0u);
    draw(ret, a1, a2, a3);              /* the fringe: colour only */
    rs_set(RS_ZWRITE, zw);
    rs_set(RS_AFUNC, af);
    rs_set(RS_AREF, ar);
    esp += 4;                           /* ret (cdecl) */
}
