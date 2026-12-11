/* Hor+ widescreen (Phase 2, milestone 3).
 *
 * The game draws its 3D scene through RenderWare's scene camera with a 4:3
 * view window: CameraSize sets x = tan(FOV / 2) and y = x * 3/4. For a wider
 * picture the vertical view stays and the horizontal one grows (Hor+): x is
 * multiplied by (target aspect) / (4/3), y is left alone. The game keeps
 * drawing into its 640x480 surface, now holding the wider view squeezed
 * horizontally (anamorphic), and the window shows that surface at the target
 * aspect (RECOMP_PRESENT_ASPECT, which main.c sets from GTASA_ASPECT).
 *
 * The view window is widened where RenderWare stores it,
 * RwCameraSetViewWindow, replaced by hand ([runtime].manual_functions), so
 * everything derived from it agrees: the projection the camera's begin-update
 * builds, RenderWare's frustum planes (rebuilt by RwFrameUpdateObjects, as the
 * original does), and the game's world scan, which reads the view window back.
 * Only the scene camera (Scene.m_pRwCamera) is widened; the shadow, post-effect
 * and other render-to-texture cameras keep the window they ask for.
 *
 * The 2D layer (HUD, radar, text, menus, and the screen-space sprites such as
 * coronas) is drawn in the same 640x480 space through RenderWare's Im2D, and
 * would come out stretched by the same factor. The Im2D draw entry points in
 * the device table are wrapped (by address in recomp_manual.c, which indirect
 * calls consult first; the lifted originals still run): each batch is
 * squeezed horizontally about the screen's centre by 1/factor before it is
 * drawn, and put back after, so the 2D layer keeps its 4:3 proportions in a
 * centred 4:3 area of the wide picture. Only draws to the scene camera are
 * squeezed, and only while it draws to the screen-sized raster; other cameras
 * (shadows, reflections) draw into their own. Nothing is squeezed during the
 * post effects (CPostEffects::Render, 0x24C268, wrapped): heat haze, blur,
 * radiosity, colour filter and the rest copy the wide picture and draw pieces
 * of it back where they came from, so a squeezed piece would land beside its
 * source as a ghost.
 * Shapes spanning
 * nearly the whole width (fades, letterbox bars, full-screen effects and
 * backgrounds) are left as they are, judged triangle by triangle in a
 * triangle list: the font draws every string of the frame in one batch, and
 * that batch spans the screen. The frontend map (CMenuManager::PrintMap,
 * 0x11A750, wrapped) is the exception: it fills the whole screen with sea,
 * draws its tiles, then masks all but its window in black and draws a
 * crosshair across, so there everything is squeezed.
 * In 4:3 the screen's edges cut off what the game draws past them, and the
 * frontend map draws its tiles far past them: squeezed, they would land in
 * the wide picture's sides. A squeezed rectangle (the four vertices of a fan
 * or strip, as CSprite2d draws) is cut at the 4:3 screen's edges first, its
 * texture coordinates and colour taken along; one wholly past an edge is
 * left zero wide.
 *
 * The game keeps two things of its own the view window does not reach:
 *   - Frustum planes for culling entities, built from the FOV global
 *     (CDraw::ms_fFOV, a 4:3 horizontal angle) by the function at 0xE2D2D.
 *     It is wrapped (the lifter emits its body as sub_000E2D2D_gen and sends
 *     every call here) and sees the widened angle while it runs, so things in
 *     the extra width are no longer culled. Its top and bottom planes use the
 *     same angle and so get looser too: some extra drawing, nothing lost.
 *   - A copy of RenderWare's view matrix (TheCamera.m_mViewMatrix), which
 *     sprites, coronas and other screen-placed effects project through with
 *     the widened window baked in. After the game refreshes the copy
 *     (CMatrix::UpdateMatrix, 0x137B8A, also wrapped) it is turned back into
 *     the 4:3 projection, so those effects take the same squeeze as the rest
 *     of the 2D layer and land where the wide camera drew their 3D point; the
 *     crosshair and aiming, worked out from the FOV in 4:3, agree likewise.
 *
 * GTASA_ASPECT: 4:3 (stock, the default), 16:9 or 16:10.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* This file is a guest function written by hand: use the generated code's
 * register names (esp, eax, ...). */
#define RECOMP_GENERATED_CODE 1
#include "recomp_types.h"     /* MEM32, MEMF, PUSH32, esp, eax, ebx, g_ebp */
#include "recomp_funcs.h"     /* RwFrameUpdateObjects (0x299C50) */
#include "gta_addrs.h"

/* Horizontal factor for the scene camera: target aspect over 4:3. */
static float s_hor = -1.0f;

float gta_widescreen_hor(void)
{
    if (s_hor < 0.0f) {
        const char *e = getenv("GTASA_ASPECT");
        s_hor = 1.0f;
        if (e && !strcmp(e, "16:9"))
            s_hor = (16.0f / 9.0f) / (4.0f / 3.0f);
        else if (e && !strcmp(e, "16:10"))
            s_hor = (16.0f / 10.0f) / (4.0f / 3.0f);
        else if (e && *e && strcmp(e, "4:3") != 0)
            fprintf(stderr, "[WIDESCREEN] GTASA_ASPECT=%s not one of 4:3, 16:9, 16:10;"
                    " using 4:3\n", e);
        if (s_hor != 1.0f)
            fprintf(stderr, "[WIDESCREEN] Hor+ %s: the scene camera's horizontal view"
                    " window x%.4f\n", e, (double)s_hor);
    }
    return s_hor;
}

/* Squeezes n Im2D vertices at va (x first, IM2D_STRIDE bytes apart) about
 * the screen's centre; their x values go to saved (n of them). 0: left as
 * they are. */
#define IM2D_STRIDE 0x1Cu               /* RwIm2DVertex: x y z rhw colour u v */
#define IM2D_MAX    8192u
#define IM2D_TRILIST 3u                 /* rwPRIMTYPETRILIST */
#define IM2D_TRISTRIP 4u                /* rwPRIMTYPETRISTRIP */
#define IM2D_TRIFAN  5u                 /* rwPRIMTYPETRIFAN */
#define IM2D_WORDS   (IM2D_STRIDE / 4u)

static float   s_saved_x[IM2D_MAX];
static int     s_in_post;               /* inside CPostEffects::Render */
static int     s_in_map;                /* inside CMenuManager::PrintMap */
static uint8_t s_keep[IM2D_MAX];        /* part of a full-width triangle */
static uint32_t s_clip_saved[4 * IM2D_WORDS];   /* the rectangle im2d_clip_rect cut */
static int      s_clipped;

/* Cuts a rectangle of 4 Im2D vertices at va (two x values, two y values, a
 * vertex at each pairing) at x = 0 and x = w, interpolating along its top and
 * bottom edges as the rasteriser would: z and rhw linearly in screen space,
 * colour and u, v perspective-correct (the same as linear when rhw is one
 * value, as in 2D). A rectangle wholly past an edge is left zero wide there.
 * 1: changed (s_clip_saved holds the original vertices). */
static int im2d_clip_rect(uint32_t prim, uint32_t va, uint32_t n, float w)
{
    float x[4], y[4];
    uint32_t i, j;
    int part[4], any = 0;

    /* Not CSprite's quad (RenderOneXLUSprite and its variants: coronas, the
     * sun, lights): a sprite is part of the wide 3D scene, and cut at the 4:3
     * edges the lights past them lost half their glow or all of it. */
    if ((prim != IM2D_TRIFAN && prim != IM2D_TRISTRIP) || n != 4 || va == GTA_SPRITE_VERTS)
        return 0;
    for (i = 0; i < 4; i++) {
        x[i] = MEMF(va + i * IM2D_STRIDE);
        y[i] = MEMF(va + i * IM2D_STRIDE + 4);
        any |= x[i] < 0.0f || x[i] > w;
    }
    if (!any)
        return 0;
    for (i = 0; i < 4; i++) {           /* the vertex across from i on its edge */
        part[i] = -1;
        for (j = 0; j < 4; j++) {
            if (j != i && y[j] == y[i] && x[j] != x[i]) {
                if (part[i] >= 0)
                    return 0;
                part[i] = (int)j;
            }
        }
        if (part[i] < 0)
            return 0;                   /* not an axis-aligned rectangle */
    }
    for (i = 0; i < 4 * IM2D_WORDS; i++)
        s_clip_saved[i] = MEM32(va + 4u * i);
    for (i = 0; i < 4; i++) {
        float edge, t, r0, r1, r;
        uint32_t v = va + i * IM2D_STRIDE, p = (uint32_t)part[i];
        const uint32_t *a = &s_clip_saved[i * IM2D_WORDS], *b = &s_clip_saved[p * IM2D_WORDS];
        int c;

        if (x[i] >= 0.0f && x[i] <= w)
            continue;
        edge = x[i] < 0.0f ? 0.0f : w;
        if ((x[p] - edge) * (x[i] - edge) >= 0.0f) {
            MEMF(v) = edge;             /* the whole edge is past it */
            continue;
        }
        t = (edge - x[i]) / (x[p] - x[i]);
        memcpy(&r0, &a[3], 4);
        memcpy(&r1, &b[3], 4);
        r = r0 + (r1 - r0) * t;
        MEMF(v) = edge;
        {
            float z0, z1;
            memcpy(&z0, &a[2], 4);
            memcpy(&z1, &b[2], 4);
            MEMF(v + 8) = z0 + (z1 - z0) * t;
        }
        MEMF(v + 0xC) = r;
        if (!(r > 0.0f) || !(r0 > 0.0f) || !(r1 > 0.0f))
            r0 = r1 = r = 1.0f;         /* no usable rhw: linear */
        for (c = 0; c < 2; c++) {       /* u, v */
            float u0, u1;
            memcpy(&u0, &a[5 + c], 4);
            memcpy(&u1, &b[5 + c], 4);
            MEMF(v + 0x14 + 4u * (uint32_t)c) = (u0 * r0 * (1.0f - t) + u1 * r1 * t) / r;
        }
        {
            uint32_t c0 = a[4], c1 = b[4], out = 0;
            for (c = 0; c < 32; c += 8) {
                float k0 = (float)((c0 >> c) & 0xFFu), k1 = (float)((c1 >> c) & 0xFFu);
                float k = (k0 * r0 * (1.0f - t) + k1 * r1 * t) / r + 0.5f;
                out |= (uint32_t)(k < 0.0f ? 0.0f : k > 255.0f ? 255.0f : k) << c;
            }
            MEM32(v + 0x10) = out;
        }
    }
    s_clipped = 1;
    return 1;
}

/* 1 when a 2D draw now would be squeezed: a wide aspect, outside the post
 * effects, and the scene camera current and drawing to the screen-sized
 * raster. *wout: the screen's width. */
static int im2d_scene(float *wout)
{
    uint32_t cam, ras;
    float w;

    if (gta_widescreen_hor() == 1.0f || s_in_post)
        return 0;
    cam = MEM32(GTA_SCENE_RWCAMERA);
    if (!cam || MEM32(GTA_RW_CURCAMERA) != cam)
        return 0;                       /* drawing into another camera's raster */
    w = (float)MEM32(GTA_RSGLOBAL_MAXWIDTH);
    if (!(w >= 320.0f && w <= 4096.0f))
        w = 640.0f;
    ras = MEM32(cam + GTA_RWCAM_RASTER);
    if (ras && MEM32(ras + GTA_RWRASTER_WIDTH) != (uint32_t)w)
        return 0;                       /* the scene camera lent to a texture */
    *wout = w;
    return 1;
}

/* Squeezes n Im2D vertices at va about the screen's centre, all but those of
 * full-width shapes; their x values are saved for im2d_restore. ia/ni: the
 * index list (16-bit), 0 for none. 0: nothing changed. */
static int im2d_squeeze(uint32_t prim, uint32_t va, uint32_t n, uint32_t ia, uint32_t ni)
{
    float k = gta_widescreen_hor(), w, c, lo = 1e30f, hi = -1e30f;
    uint32_t i, any = 0;

    if (!va || !n || n > IM2D_MAX || !im2d_scene(&w))
        return 0;
    for (i = 0; i < n; i++) {
        float x = MEMF(va + i * IM2D_STRIDE);
        s_saved_x[i] = x;
        s_keep[i] = 0;
        lo = x < lo ? x : lo;
        hi = x > hi ? x : hi;
    }
    if (lo < -2.0f * w || hi > 3.0f * w)
        return 0;                       /* not screen positions */
    if (prim == IM2D_TRILIST) {
        uint32_t cnt = ia ? ni : n, t, j;
        for (t = 0; t + 2 < cnt; t += 3) {
            uint32_t v[3];
            float tlo = 1e30f, thi = -1e30f;
            for (j = 0; j < 3; j++) {
                v[j] = ia ? MEM16(ia + 2u * (t + j)) : t + j;
                if (v[j] >= n)
                    break;
                tlo = s_saved_x[v[j]] < tlo ? s_saved_x[v[j]] : tlo;
                thi = s_saved_x[v[j]] > thi ? s_saved_x[v[j]] : thi;
            }
            if (j == 3 && !s_in_map && thi - tlo >= w * 0.9f)
                s_keep[v[0]] = s_keep[v[1]] = s_keep[v[2]] = 1;
        }
    } else if (!s_in_map && hi - lo >= w * 0.9f) {
        return 0;                       /* a strip or fan: one shape */
    }
    s_clipped = 0;
    im2d_clip_rect(prim, va, n, w);
    c = w * 0.5f;
    for (i = 0; i < n; i++) {
        if (!s_keep[i]) {
            MEMF(va + i * IM2D_STRIDE) = c + (MEMF(va + i * IM2D_STRIDE) - c) / k;
            any = 1;
        }
    }
    return (int)any;
}

static void im2d_restore(uint32_t va, uint32_t n)
{
    uint32_t i;
    if (s_clipped) {
        for (i = 0; i < 4 * IM2D_WORDS; i++)
            MEM32(va + 4u * i) = s_clip_saved[i];
        s_clipped = 0;
    }
    for (i = 0; i < n; i++)
        MEMF(va + i * IM2D_STRIDE) = s_saved_x[i];
}

static float s_cull_off, s_cull_right;  /* see sprite_cull_call */

/* RwIm2DRenderPrimitive(primType, vertices, numVertices), the device table's
 * entry; the original runs on the same stack and pops its return address. */
void GTA_Im2DRenderPrimitive(void)
{
    uint32_t va = MEM32(esp + 8), n = MEM32(esp + 0xC), i;
    int sq;

    if (s_cull_off != 0.0f && va == GTA_SPRITE_VERTS && n == 4) {
        for (i = 0; i < n; i++)         /* a rotated sprite's quad, shifted */
            MEMF(va + i * IM2D_STRIDE) -= s_cull_off;
        s_cull_off = 0.0f;
    }
    sq = im2d_squeeze(MEM32(esp + 4), va, n, 0, 0);
    sub_002AB810();
    if (sq)
        im2d_restore(va, n);
}

/* RwIm2DRenderIndexedPrimitive(primType, vertices, numVertices, indices,
 * numIndices). */
void GTA_Im2DRenderIndexedPrimitive(void)
{
    uint32_t va = MEM32(esp + 8), n = MEM32(esp + 0xC);
    int sq = im2d_squeeze(MEM32(esp + 4), va, n, MEM32(esp + 0x10), MEM32(esp + 0x14));
    sub_002AB840();
    if (sq)
        im2d_restore(va, n);
}

/* CPostEffects::Render (0x24C268): the original, with the 2D squeeze off. */
extern void sub_0024C268_gen(void);
void sub_0024C268(void)
{
    s_in_post++;
    sub_0024C268_gen();
    s_in_post--;
}

/* CMenuManager::PrintMap (0x11A750): the original, with nothing left full
 * width (its sea, black masks and crosshair are squeezed with its tiles). */
extern void sub_0011A750_gen(void);
void sub_0011A750(void)
{
    s_in_map++;
    sub_0011A750_gen();
    s_in_map--;
}

/* The 4:3 horizontal FOV (degrees) widened by the Hor+ factor. */
static float wide_fov(float fov)
{
    const double r = 3.14159265358979323846 / 360.0;
    if (!(fov > 1.0f && fov < 179.0f))
        return fov;
    return (float)(atan(tan(fov * r) * gta_widescreen_hor()) / r);
}

/* The camera's frustum planes from the FOV global (0xE2D2D): the original,
 * run with the widened FOV in the global and the stock one put back. */
extern void sub_000E2D2D_gen(void);
void sub_000E2D2D(void)
{
    static unsigned s_said;
    float fov;

    if (gta_widescreen_hor() == 1.0f) {
        sub_000E2D2D_gen();
        return;
    }
    fov = MEMF(GTA_DRAW_FOV);
    MEMF(GTA_DRAW_FOV) = wide_fov(fov);
    if (s_said < 1) {
        s_said++;
        fprintf(stderr, "[WIDESCREEN] frustum planes: FOV %.2f -> %.2f\n",
                (double)fov, (double)wide_fov(fov));
    }
    sub_000E2D2D_gen();
    MEMF(GTA_DRAW_FOV) = fov;
}

/* CMatrix::UpdateMatrix (0x137B8A; this in ecx, the RwMatrix in eax): the
 * original, then, for TheCamera.m_mViewMatrix just copied from the scene
 * camera's view matrix, the 4:3 projection put back. RenderWare's view
 * matrix gives x' = a.x_cam + z/2 (x'/z from 0 to 1 across the view), with a
 * = 1/(2 viewWindow.x); the widened window made a k times smaller. With z
 * the matrix's third column, x' <- k.x' + (1 - k).z/2 restores it, row by
 * row (right, up, at, pos). */
extern void sub_00137B8A_gen(void);
void sub_00137B8A(void)
{
    static unsigned s_said;
    uint32_t self = ecx, src = eax, cam, r;
    float k;

    sub_00137B8A_gen();
    k = gta_widescreen_hor();
    if (self != GTA_CAM_VIEWMATRIX || k == 1.0f)
        return;
    cam = MEM32(GTA_SCENE_RWCAMERA);
    if (!cam || src != cam + GTA_RWCAM_VIEWMATRIX) {
        if (s_said < 2) {
            s_said = 2;
            fprintf(stderr, "[WIDESCREEN] camera view matrix copied from 0x%08X, not"
                    " the scene camera's (0x%08X + 0x%X): left as it is\n",
                    src, cam, GTA_RWCAM_VIEWMATRIX);
        }
        return;
    }
    if (s_said < 1 && getenv("GTASA_WS_DEBUG")) {
        /* The columns of RenderWare's view matrix: |z| = 1, |x - z/2| =
         * 1/(2 vw.x), |y - z/2| = 1/(2 vw.y), if it has the form assumed. */
        float nx = 0, ny = 0, nz = 0;
        for (r = 0; r < 3; r++) {
            float x = MEMF(self + r * 0x10u), y = MEMF(self + r * 0x10u + 4u);
            float z = MEMF(self + r * 0x10u + 8u);
            nx += (x - z / 2) * (x - z / 2);
            ny += (y - z / 2) * (y - z / 2);
            nz += z * z;
        }
        if (nz > 0.25f)                 /* a real matrix, not the first, empty one */
            s_said = 1;
        if (s_said) fprintf(stderr, "[WIDESCREEN] view matrix |z| %.4f, |x-z/2| %.4f (1/2vw.x %.4f),"
                " |y-z/2| %.4f (1/2vw.y %.4f)\n", sqrt(nz), sqrt(nx),
                0.5 / MEMF(cam + GTA_RWCAM_VIEWWINDOW), sqrt(ny),
                0.5 / MEMF(cam + GTA_RWCAM_VIEWWINDOW + 4u));
    }
    for (r = 0; r < 4; r++) {
        uint32_t a = self + r * 0x10u;
        MEMF(a) = k * MEMF(a) + (1.0f - k) * 0.5f * MEMF(a + 8u);
    }
}

/* cdecl RwCamera *RwCameraSetViewWindow(RwCamera *camera, const RwV2d *viewWindow) */
void RwCameraSetViewWindow(void)
{
    static unsigned s_said;
    uint32_t cam = MEM32(esp + 4), vw = MEM32(esp + 8), frame;
    float x = MEMF(vw), y = MEMF(vw + 4);

    if (cam == MEM32(GTA_SCENE_RWCAMERA) && gta_widescreen_hor() != 1.0f) {
        if (s_said < 3) {
            if (!s_said && (MEM32(GTA_RW_DEV_IM2DPRIM) != GTA_RW_IM2DPRIM
                            || MEM32(GTA_RW_DEV_IM2DIDXPRIM) != GTA_RW_IM2DIDXPRIM))
                fprintf(stderr, "[WIDESCREEN] Im2D entries are 0x%08X/0x%08X, not the"
                        " ones wrapped: the 2D layer stays stretched\n",
                        MEM32(GTA_RW_DEV_IM2DPRIM), MEM32(GTA_RW_DEV_IM2DIDXPRIM));
            s_said++;
            fprintf(stderr, "[WIDESCREEN] scene camera 0x%08X view window %.4f x %.4f ->"
                    " %.4f x %.4f\n", cam, (double)x, (double)y,
                    (double)(x * gta_widescreen_hor()), (double)y);
        }
        x *= gta_widescreen_hor();
    }
    MEMF(cam + GTA_RWCAM_VIEWWINDOW) = x;
    MEMF(cam + GTA_RWCAM_VIEWWINDOW + 4) = y;
    MEMF(cam + GTA_RWCAM_RECIPVIEWWINDOW) = 1.0f / x;
    MEMF(cam + GTA_RWCAM_RECIPVIEWWINDOW + 4) = 1.0f / y;
    frame = MEM32(cam + GTA_RWCAM_FRAME);
    if (frame) {
        uint32_t sp = esp;
        PUSH32(esp, frame);
        PUSH32(esp, GTA_RW_CAMERASETVIEWWINDOW_RET);
        RwFrameUpdateObjects();         /* cdecl: pops its return address */
        esp = sp;
    }
    eax = cam;
    esp += 4;                           /* return address; cdecl */
}

/* CCoronas::Render (0x23F74D) projects each corona into 4:3 screen space
 * (TheCamera's view matrix, kept 4:3 above: the Im2D squeeze puts sprites
 * where the wide camera sees them) and marks it off screen (flag 2 of the
 * byte at ebx-4; it then fades out) when x is outside 0..width, the
 * width in [ebp+0xC]. At 16:9 the screen's sides are x from w/2 - w/2*k to
 * w/2 + w/2*k in that space: a corona there was faded out (street and
 * billboard lights cut at the 4:3 edges). Here, after the test, the flag is
 * cleared for a corona inside the wide screen. x is [ebp+0x5C], y [ebp+0x60],
 * the height [ebp+8]. */
void at_0023F8DB(void)
{
    float k = gta_widescreen_hor(), x, y, w, h;
    uint8_t f;

    if (k <= 1.0f)
        return;
    f = MEM8(ebx - 4);
    if (!(f & 2))
        return;
    x = MEMF(g_ebp + 0x5C);
    y = MEMF(g_ebp + 0x60);
    w = (float)(int32_t)MEM32(g_ebp + 0xC);
    h = (float)(int32_t)MEM32(g_ebp + 8);
    if (y >= 0.0f && y <= h && x >= w * 0.5f * (1.0f - k) && x <= w * 0.5f * (1.0f + k))
        MEM8(ebx - 4) = (uint8_t)(f & ~2u);
}

/* CSprite's own screen tests. The sprite renderers take a point already
 * projected into 4:3 screen space (TheCamera's view matrix, kept 4:3 above)
 * and test the quad against that screen, x from 0 to the width:
 *   - RenderOneXLUSprite (0x25AE9A) and the buffered one (0x25ABDC) cut the
 *     quad at the edges, u moved to match, corner by corner;
 *   - the rotated ones (0x25B5CB, 0x25B8E3, 0x25B1CC) drop a quad whose four
 *     corners are all past one edge.
 * The wide screen spans x = w/2 - w/2*k to w/2 + w/2*k of that space, so the
 * moon was cut at the 4:3 line, and coronas, stars and other lights vanished
 * about a sprite's width past it. For a 3D effect's call (by return address;
 * the HUD's sprites keep the 4:3 screen) the tests see x shifted right by
 * w/2*(k-1) against a screen w*k wide, which puts the edges where the wide
 * screen's are; the quad drawn is shifted back. */
#define SPR_N(a) (sizeof(a) / sizeof((a)[0]))
static const uint32_t s_spr_one[] = {   /* 0x25AE9A */
    0x0023BAA0u, 0x0023BE7Du,           /* CClouds::Render: the moon, the big star */
    0x0025972Au,                        /* 0x259553 */
};
static const uint32_t s_spr_buf[] = {   /* 0x25ABDC */
    0x0023BD17u, 0x0023C294u,           /* CClouds::Render: the stars, ... */
    0x0023DDF4u, 0x0024025Au,           /* 0x23D35E, 0x23FECA */
};
static const uint32_t s_spr_rot[] = {   /* 0x25B5CB */
    0x0023FBAAu,                        /* CCoronas::Render */
    0x00271C81u, 0x00271D1Du, 0x00271E59u, 0x00271F05u, 0x00272834u, 0x00272A66u,
};
static const uint32_t s_spr_rot2[] = { 0x0023C0B3u };              /* 0x25B8E3, CClouds::Render */
static const uint32_t s_spr_rot3[] = { 0x0024B1CFu, 0x0024B57Au }; /* 0x25B1CC, 0x24AC18 */

/* The shift for a sprite call returning to ret, 0 for none; *right: the
 * shifted screen's width. */
static float sprite_shift(uint32_t ret, const uint32_t *rets, size_t n, float *right)
{
    float k = gta_widescreen_hor(), w;
    size_t i;

    if (k <= 1.0f)
        return 0.0f;
    for (i = 0; i < n && rets[i] != ret; i++)
        ;
    if (i == n || !im2d_scene(&w))
        return 0.0f;
    *right = w * k;
    return w * 0.5f * (k - 1.0f);
}

/* The cutting loops: eax is the corner * 4, its x at ebp-48; the shift is
 * decided at the first corner, and the corner's x is put back after its x
 * test (exactly, when the test left it alone). */
static float s_clamp_off, s_clamp_x;

static void clamp_in(uint32_t a)
{
    if (s_clamp_off != 0.0f) {
        s_clamp_x = MEMF(a);
        MEMF(a) = s_clamp_x + s_clamp_off;
    }
}

static void clamp_out(uint32_t a)
{
    if (s_clamp_off != 0.0f) {
        float v = MEMF(a);
        MEMF(a) = v == s_clamp_x + s_clamp_off ? s_clamp_x : v - s_clamp_off;
    }
}

/* RenderOneXLUSprite: the right edge is in xmm4. */
void at_0025AF72(void)
{
    float r;

    if (eax == 0) {
        s_clamp_off = sprite_shift(MEM32(g_ebp + 4), s_spr_one, SPR_N(s_spr_one), &r);
        if (s_clamp_off != 0.0f)
            xmm4.f[0] = r;
    }
    clamp_in(g_ebp + eax - 48);
}

void at_0025AFB9(void)
{
    clamp_out(g_ebp + eax - 48);
}

/* The buffered one: the right edge is in xmm2. */
void at_0025AC83(void)
{
    float r;

    if (eax == 0) {
        s_clamp_off = sprite_shift(MEM32(g_ebp + 4), s_spr_buf, SPR_N(s_spr_buf), &r);
        if (s_clamp_off != 0.0f)
            xmm2.f[0] = r;
    }
    clamp_in(g_ebp + eax - 48);
}

void at_0025ACCA(void)
{
    clamp_out(g_ebp + eax - 48);
}

/* The rotated ones take the centre's x first on the stack. It is shifted
 * for the call; the right edge is loaded from RsGlobal's width just before
 * its test (at_ below) and replaced there; the quad, drawn through
 * CSprite::ms_aVertices, is shifted back in GTA_Im2DRenderPrimitive. */
static void sprite_cull_call(void (*gen)(void), const uint32_t *rets, size_t n)
{
    uint32_t sp = esp;
    float r = 0.0f, x, off = sprite_shift(MEM32(sp), rets, n, &r);

    if (off == 0.0f) {
        gen();
        return;
    }
    x = MEMF(sp + 4);
    MEMF(sp + 4) = x + off;
    s_cull_off = off;
    s_cull_right = r;
    gen();
    s_cull_off = 0.0f;
    MEMF(sp + 4) = x;
}

extern void sub_0025B5CB_gen(void);
void sub_0025B5CB(void)
{
    sprite_cull_call(sub_0025B5CB_gen, s_spr_rot, SPR_N(s_spr_rot));
}

extern void sub_0025B8E3_gen(void);
void sub_0025B8E3(void)
{
    sprite_cull_call(sub_0025B8E3_gen, s_spr_rot2, SPR_N(s_spr_rot2));
}

extern void sub_0025B1CC_gen(void);
void sub_0025B1CC(void)
{
    sprite_cull_call(sub_0025B1CC_gen, s_spr_rot3, SPR_N(s_spr_rot3));
}

void at_0025B71A(void)
{
    if (s_cull_off != 0.0f)
        xmm7.f[0] = s_cull_right;
}

void at_0025B9C8(void)
{
    if (s_cull_off != 0.0f)
        xmm1.f[0] = s_cull_right;
}

void at_0025B2B9(void)
{
    if (s_cull_off != 0.0f)
        xmm7.f[0] = s_cull_right;
}
