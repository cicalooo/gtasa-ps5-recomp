/* Guest addresses the host runtime needs. Source of truth: analysis/54540082.toml.
 * Only addresses and offsets here, never game code or data. */
#ifndef GTA_ADDRS_H
#define GTA_ADDRS_H

#define GTA_XBE_SIZE              4018176u     /* [xbe].size; the locked USA Rev 0 XBE */
#define GTA_ENTRY_POINT           0x00278AB9u  /* [xbe].entry_point: XAPILIB mainCRTStartup */
#define GTA_XAPI_XGETGAMEREGION   0x0027853Au  /* XAPI XGetGameRegion, replaced in src/gta_xapi.c */

/* D3D8LTCG (XDK 5849), Phase 1.3 symbols */
#define GTA_D3D_G_PDEVICE         0x0036E078u  /* D3D::g_pDevice */
#define GTA_D3D_BLOCKONTIME       0x0035D4A0u  /* D3D::BlockOnTime, replaced in src/gta_d3d.c */

/* Device struct offsets used by BlockOnTime (same layout as Burnout 3 / X-Men Legends) */
#define GTA_DEV_FENCE_NEWEST      0x2Cu        /* newest fence handed out */
#define GTA_DEV_SEMAPHORE_PTR     0x30u        /* -> word the GPU's semaphore release writes */
#define GTA_DEV_BLOCK_CALLBACK    0x19FCu      /* SetBlockCallback function, 0 = none */
#define GTA_DEV_BLOCK_TIME        0x1A00u      /* fence passed to the block callback */
#define GTA_DEV_PUSH_PUT          0x00u        /* CDevice m_Pusher.m_pPut: D3D's next pushbuffer word */
#define GTA_DEV_PUSH_THRESHOLD    0x04u        /* m_pThreshold: at or past it, make space first */
#define GTA_D3D_REQUESTED_SPACE   0x0036EF40u  /* the request D3D::SetFence passes D3D_MakeRequestedSpace */
#define GTA_D3D_SETFENCE_MAKESPACE_RET 0x0035D1CEu  /* after SetFence's MakeRequestedSpace call */

/* RenderWare scene camera, Phase 2 Hor+ (src/gta_widescreen.c) */
#define GTA_RW_CAMERASETVIEWWINDOW     0x00297900u  /* RwCameraSetViewWindow, replaced */
#define GTA_RW_CAMERASETVIEWWINDOW_RET 0x00297940u  /* its call to RwFrameUpdateObjects returns here */
#define GTA_SCENE_RWCAMERA        0x005B82E8u  /* Scene.m_pRwCamera */
#define GTA_RWCAM_FRAME           0x04u        /* RwCamera: object.parent (RwFrame*) */
#define GTA_RWCAM_VIEWWINDOW      0x68u        /* RwV2d viewWindow */
#define GTA_RWCAM_RECIPVIEWWINDOW 0x70u        /* RwV2d recipViewWindow */
#define GTA_RSGLOBAL_MAXWIDTH     0x005B82F0u  /* RsGlobal.maximumWidth (640) */
#define GTA_RW_DEV_IM2DPRIM       0x0075DC50u  /* RwEngineInstance.dOpenDevice.fpIm2DRenderPrimitive */
#define GTA_RW_DEV_IM2DIDXPRIM    0x0075DC54u  /* ...fpIm2DRenderIndexedPrimitive */
#define GTA_RW_IM2DPRIM           0x002AB810u  /* the Xbox driver's Im2D primitive draw, wrapped */
#define GTA_RW_IM2DIDXPRIM        0x002AB840u  /* its indexed draw, wrapped */
#define GTA_RW_CURCAMERA          0x0075DC20u  /* RwEngineInstance->curCamera (RwGlobals is static) */
#define GTA_RWCAM_VIEWMATRIX      0x20u        /* RwMatrix viewMatrix */
#define GTA_RWCAM_RASTER          0x60u        /* RwRaster *frameBuffer */
#define GTA_RWRASTER_WIDTH        0x0Cu        /* RwRaster.width */
#define GTA_DRAW_FOV              0x003CE0B8u  /* CDraw::ms_fFOV: horizontal, degrees, for 4:3 */
#define GTA_CAM_VIEWMATRIX        0x006C4C94u  /* TheCamera.m_mViewMatrix (CMatrix), sprites project through it */

/* Frame rate, Phase 3.1 (src/gta_framerate.c) */
#define GTA_PRESENT_STEP          0x00273678u  /* the present step with the 30 fps vblank wait, wrapped */
#define GTA_GAME_STATE            0x005ECE48u  /* the game state word (main loop) */
#define GTA_GS_IN_GAME            7u           /* its value in game: the present step waits only then */
#define GTA_VBLANK_COUNTER        0x005F2534u  /* moved by the game's vblank callback */
#define GTA_LAST_PRESENT_VBLANK   0x005F4A28u  /* the counter saved at the last present */

/* 60 fps physics, Phase 3.2 (src/gta_physics60.c). The hooked instructions
 * are named by the at_XXXXXXXX hooks themselves. */
#define GTA_TIMESTEP              0x0056B764u  /* CTimer::ms_fTimeStep: 1/50 s units, 5/3 at 30 fps */
#define GTA_TIME_MS               0x0056B78Cu  /* CTimer::m_snTimeInMilliseconds */
#define GTA_PLAYERS               0x006C8CD8u  /* CWorld::Players; [0].m_pPed at +0 */
#define GTA_ENT_POS               0x04u        /* CPlaceable: position when there is no matrix */
#define GTA_ENT_MATRIX            0x14u        /* CPlaceable: CMatrix *, position at +0x30 */
#define GTA_ENT_AREA              0x2Fu        /* CEntity: area code (byte), 0 outdoors */
#define GTA_PHYS_MOVESPEED        0x44u        /* CPhysical: m_vecMoveSpeed */
#define GTA_MAT_POS               0x30u
#define GTA_SWIM_STATE            0x0Au        /* CTaskSimpleSwim: swim state (int16) */
#define GTA_ACTIVE_SCRIPTS        0x005229CCu  /* CTheScripts::pActiveScripts (StartNewScript 0x5B03A) */
#define GTA_SCRIPT_NAME           0x08u        /* CRunningScript: m_szName[8]; m_pNext at +0 */
#define GTA_SCRIPT_NAME_LEN       8
#define GTA_PAD0                  0x006C5E70u  /* CPad::Pads[0] (ProcessSirenAndHorn calls GetHorn on it) */
#define GTA_PAD_HORN_HISTORY      0x71u        /* CPad: bHornHistory[5] (PC 0x111: the Xbox CPad is smaller) */
#define GTA_PAD_HORN_CUR          0x76u        /* CPad: iCurrHornHistory */

/* PS2 atmosphere, Phase 4 (src/gta_ps2fx.c; analysis/salustlab_diff.md). */
#define GTA_SPRITE_VERTS          0x005C7508u  /* CSprite's four Im2D vertices (28 bytes each): RenderOneXLUSprite 0x25AE9A, 0x25B43D, 0x25B5CB */
#define GTA_PE_RADIOSITY_ON       0x005F48DCu  /* CPostEffects::m_bRadiosity (byte) */
#define GTA_PE_DARKNESS_ON        0x005F48D4u  /* CPostEffects::m_bDarknessFilter (byte, Render 0x24C82B) */
#define GTA_PE_LEFTX              0x003CE5C8u  /* CPostEffects::pe_leftx (int; rightx, topy, bottomy follow) */
#define GTA_PE_RIGHTX             0x003CE5CCu
#define GTA_PE_TOPY               0x003CE5D0u
#define GTA_PE_BOTTOMY            0x003CE5D4u
#define GTA_PE_RADIOSITY_UC       0x003CE594u  /* CPostEffects::RadiosityUC (int, 2) */
#define GTA_PE_RADIOSITY_VC       0x003CE598u
#define GTA_BRIGHT_ONE            0x00390654u  /* SetBrightness: e = [ONE] - b * [SCALE] + C */
#define GTA_BRIGHT_SCALE          0x00390884u
#define GTA_BRIGHT_C_XBOX         0x003907FCu  /* 0.2, pooled (~335 users): read only */
#define GTA_BRIGHT_C_PS2          0x00390A1Cu  /* 0.35, SalustLab P5's operand */
/* Building lighting and alpha test (src/gta_ps2light.c). */
#define GTA_P_AMBIENT             0x005F49BCu  /* pAmbient (RpLight *) */
#define GTA_RW_CUR_VS             0x003D4510u  /* RwXbox::CurrentVertexShader */
#define GTA_BUILDING_VS_SHARED0   0x005F26F4u  /* building VS handles reaching SetupShared */
#define GTA_BUILDING_VS_SHARED1   0x005F2700u
#define GTA_RW_RS_SET             0x0075DC40u  /* RwEngineInstance device fpRenderStateSet */
#define GTA_RW_RS_GET             0x0075DC44u  /* ... fpRenderStateGet */
#define GTA_D3D_RS_ALPHABLEND     0x0036E174u  /* D3D_g_RenderState ALPHABLENDENABLE */
#define GTA_D3D_RS_ALPHATEST      0x0036E178u  /* D3D_g_RenderState ALPHATESTENABLE */
#define GTA_RENDERMESH_DRAW_RET   0x0016AEB8u  /* after XboxBuildingPipe::RenderMesh's one draw */
/* Draw distance (src/gta_drawdist.c). CRenderer::ms_lodDistScale: 1.0 in the
 * XBE's .data, never written by the game; read once a frame by the camera
 * (0xE13AF: [cam+0xF0] = 70 / FOV * it, the LOD multiplier). */
#define GTA_LOD_DIST_SCALE        0x003C66F0u
#define GTA_CAM_LODDISTMUL        0x006C4380u  /* TheCamera.m_fLODDistMultiplier: 70/FOV times GTA_LOD_DIST_SCALE */
#define GTA_CAM_GENDISTMUL        0x006C4384u  /* TheCamera.m_fGenerationDistMultiplier: 70/FOV; car and ped creation/removal distances */

#endif
