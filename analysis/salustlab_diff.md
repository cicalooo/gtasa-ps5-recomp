# SalustLab PS2 Atmosphere: engineering spec for the 54540082 (USA Rev 0) port

Source: [SalustLab/GTA_SA_XboxPS2Atmosphere](https://github.com/SalustLab/GTA_SA_XboxPS2Atmosphere) (MIT, © 2026 SalustLab), USA Rev 0 patch set `p2`–`p7` (`*.rev0.json`). Their PS2 models follow SkyGfx.
This file holds only addresses, formulas and constants. It contains no game bytes and no patch bytes. Phase 4 rebuilds every effect as a native hook or Vulkan pass, so the patched XBE is never used.

All addresses are virtual addresses in the locked XBE (`analysis/54540082.toml`, SHA-256 `acdbd59a…`). Symbols are named in Ghidra and listed in the TOML `[[symbols]]`.

## 1. How this was extracted (Phase 0.3, 2026-12-07)

- The patch set was applied with SalustLab's own `xbe_patch.apply()` to a throwaway copy. All of its guards were kept (per-site original-byte SHA-1, no BSS targets, no overlaps, `requires`). The one exception is the whole-file SHA-1 check: our header is edited, so that check is replaced by our locked hash.
- 20/20 per-site original-byte guards match, so our code is byte-identical to the clean Rev 0 at every patch site.
- The diff is **18 patch entries, 51 contiguous byte runs, 2,434 bytes**. That byte count is exactly the one SalustLab reports for their Rev 0 build. All runs are in `.text`; `.data` and `.rdata` are untouched.
- **51/51 runs lie inside named functions** (table in §9).
- The patched copy (SHA-1 `efa10e47…`) and the throwaway clean copy were deleted in Phase 0.4 (2026-12-07). Only the locked dump remains. A patched XBE must never be fed to the lifter.

### Rev 1 → Rev 0 address shifts

SalustLab's prose and notes quote **Rev 1** addresses; the `va` fields in their patch JSONs are Rev 0. Every shift below was checked against this binary.

| Region | Shift (Rev 0 = Rev 1 + shift) |
|---|---|
| `.data` / BSS | −0x240 (uniform) |
| `.rdata` | −0x228 |
| D3D section, RW Xbox driver code (0x29xxxx–0x2Axxxx) | −0x200 |
| PostFX + CWeather code (0x24xxxx–0x26xxxx) | −0x2CF |
| timecyc loader / `stream.ini` parser (0x157xxx) | −0xB9 |
| CPlantMgr (0x16Dxxx) | −0xF0 |
| Building pipes (0x166xxx–0x16Axxx) | −0x83 / −0x84, except `SetupShared`, which is reordered (0x16A1E5 → 0x167C14) |

## 2. Plan corrections found while extracting

1. **The timecyc PostFX alphas are already ×2 in memory.** `CTimeCycle::Initialise` doubles both PostFX alphas at load, with `FADD ST0,ST0` at `0x1571EB` and `0x1571FB`. A Phase 4 shader that reads `alpha2` from live guest memory must **not** multiply by 2 again. The plan's `… * alpha2 * 2` holds only for raw `timecyc.dat` values.
2. **Each colour-filter pass clips separately, and pass 2 samples a shifted copy.** The correct form is `out = clip(fb·2·rgb1) + clip(fb′·2·rgb2) · a2`. Here `fb′` is the frame bilinear-sampled at a `+pe/16` texel offset, and `a2` is the in-memory alpha / 255. This is not a single unclipped sum.
3. **Radiosity is also the darkness filter.** The same function is called twice with different arguments (§5). A native replacement must handle both call sites.
4. **Grass is a data change, not a code hook.** P6c is a `plants.dat` alpha change, and it was not shipped (§8).

## 3. Patch summary

| Patch | Effect | Rev 0 sites | Functions |
|---|---|---|---|
| P2 | PS2 colour filter + soft blur; Xbox blur pass off | 0x24ED38 (5 B), 0x24C9BA (5 B), 0x24E9DB (504 B) | `CPostEffects::ColourFilter`, `::Render`, `::Xbox_BlurPass` |
| P3 | PS2 radiosity (SkyGfx fixed-function path) | 0x24DCBF (1413 B) | `CPostEffects::Radiosity` |
| P4 | PS2 building lighting: ambient ×1.8, baked light ×0.91, night ×0.80 | 0x166D0D, 0x16767D, 0x167D39 (86 B each); 0x166DC8, 0x167738 (41 B each) | `XboxBuildingPipe::SetupDN_A`, `SetupDN_B`, `SetupShared` |
| P5 | Neutral display gamma at the default brightness | 0x27449F (4 B, operand) | `CMenuManager::SetBrightness` |
| P6b | PS2 alpha-test dual pass for building/foliage meshes | 0x16AEB3 (5 B), 0x24ED3D (220 B cave) | `XboxBuildingPipe::RenderMesh`; cave in the dead `ColourFilter` body |
| P7 | PS2 `stream.ini` defaults built in (blur offset 8, radiosity on) | 0x157FAA, 0x157FCB, 0x157FE9, 0x158007 (5 B each), 0x158028 (1 B), 0x24CA7B (1 B) | `CStreaming::ReadIniFile`, `CPostEffects::Render` |
| P1 | First colour-filter version | — | Superseded by P2; never apply both (they overlap at 0x24ED38) |
| P8 | Europe region-free | — | Europe only; not applicable to 54540082 |

## 4. P2: colour filter (PS2) + soft blur

**Stock Xbox behaviour**
- `CPostEffects::Render` calls `ColourFilter` at `0x24C826`.
- It then calls the Xbox-only `Xbox_BlurPass` (`0x24E9DB`) at `0x24C9BA`. That pass lerps the pre-filter copy over the result `Xbox_BlurCount` = 2 times at `Xbox_BlurAlpha` = 60, a net dilution of (1 − 60/255)² ≈ 0.585. It is gated by the byte `Xbox_BlurEnable` (`0x3CE56D`, default 1).

**PS2 model**

```
out = clip(fb · 2·c1) + clip(fb′ · 2·c2) · a2
c1, c2  = timecyc PostFX colours rgb1 / rgb2 (the RwRGBA arguments of ColourFilter), /255
a2      = in-memory PostFX alpha 2 / 255 (already ×2, see §2)
fb′     = frame copy bilinear-sampled at +pe/16 texels, pe = pe_leftx/rightx/topy/bottomy
          (0x3CE5C8/CC/D0/D4, .data default 8; the stock stream.ini writes 16 = a sharp 1-texel shift)
```

- Pass 1 uses blend ONE/ZERO; pass 2 uses SRCALPHA/ONE. Both use stage-0 COLOROP = MODULATE2X, which is written to `D3D_g_DeferredTextureState` stage 0 COLOROP (`0x36B9F8`) with dirty bit 0x800 in `D3D__DirtyFlags` (`0x36E080`). COLOROP is restored to MODULATE afterwards, before the HUD.
- **Inputs:**
  - the quad `ColourFilterQuad` (`0x5C70D8`, 4 Im2D vertices; UVs are shifted on a copy and never in place) and `QuadIndices` (`0x3CE5EC`, {0,1,2,0,2,3});
  - the frame copy `pRasterFrontBuffer` (`0x5F48E8`);
  - RW render-state set (`0x75DC40`) and `Im2DRenderIndexedPrimitive` (`0x75DC54`), both device-table slots.
- **Measured fit:** 99 % of pixels within ±2 of the PS2 prediction.

**Port spec (Phase 4)**
- Replace `CPostEffects::ColourFilter` (`0x24ED38`) with a native Vulkan fragment pass on the scene colour, before the HUD.
- Skip the call at `0x24C9BA`, or force `Xbox_BlurEnable` = 0.
- Read `c1`, `c2` and `a2` from the call arguments.
- Express the `pe/16`-texel offset in normalised UVs, so the blur stays the same at 1080p and 4K: `offset_uv = (pe/16) / 640` horizontally and `/ 480` vertically, against the native 640×480 guest frame.

## 5. P3: radiosity (PS2)

**Signature, unchanged by the patch:** `Radiosity(limit [esp+4], filterPasses [esp+8], intensity [esp+0xC]; renderPasses in EAX)`. This is an LTCG register argument; record it in `[calling_conventions]`.

| Call site | Arguments | Meaning |
|---|---|---|
| `0x24CAAE` | limit = timecyc highlight limit, 2, 35, 1 | main radiosity glow; skipped when the guard at `0x24CA7B` fails |
| `0x24C863` | 45, 0, 255, 2 | darkness filter |

**PS2 model**

```
H   = clip(2·down(F) − limit)            down = filterPasses bilinear 2:1 halvings (SkyGfx PS2 geometry,
                                                src [UC+0.5, dw+0.5] → dst [0, dw/2+1]; UC = VC = 2 at 0x3CE594/98)
out = F + renderPasses · clip(up(H) · intensity/255)
```

- With `filterPasses` = 0 (darkness filter), the highlight is merged straight into the 1:1 composite.
- The stock Xbox body draws PS2 sprite strips that degenerate on Xbox, so there is no visible bloom.
- **Surfaces SalustLab ping-pongs between:**
  - the backbuffer `Xbox_pRasterBackBuffer` (`0x5F48EC`, linear);
  - the copy `pRasterFrontBuffer` (`0x5F48E8`, 1024×512, of which x ≥ 640 is an off-screen scratch strip);
  - the cameras `Scene.m_pRwCamera` (`0x5B82E8`) and `Xbox_pCamera` (`0x5F48F0`), switched with `RwCameraEndUpdate` (`0x2975F0`) and `RwCameraBeginUpdate` (`0x297600`);
  - the BB→C copy `Xbox_CopyBackbuffer` (`0x24B8AC`).
- **Measured fit:** 100 % of pixels within ±2 of the model.

**Port spec (Phase 4)**
- Replace `CPostEffects::Radiosity` with a native Vulkan downsample → highlight (`max(0, 2x − limit)`) → upsample → additive composite, keeping the same arguments and both call sites.
- Native render targets replace the ping-pong rasters, so none of the 1024×512 strip tricks carry over.
- Scale the downsample chain from the internal resolution so that `filterPasses` keeps its meaning (each 2:1 halving is relative to 640×480).
- Keep radiosity on by default (P7 semantics, §8).

## 6. P4: PS2 building lighting

The Xbox building vertex shaders compute:

```
DN pipes:      oD0.rgb = (night·c23.x + day·c23.y)·c20 + c15·c21
other pipes:   oD0.rgb = prelight·c20 + c15·c21
c15 = ambient light (pAmbient RpLight colour), c20 = matCol·surfDiff, c21 = matCol·surfAmb,
c23 = (b, 1−b) with b = day/night balance
```

The PS2 fit (Grove Street day and night sweeps) gives `G·day·(1−b) + N·night·b + KA·ambient`, with **G = 0.91, N = 0.80, KA = 1.8**.

| Edit | Rev 0 site | Function | New value |
|---|---|---|---|
| c15 ambient | 0x166D0D | `SetupDN_A` (0x166BEC) | `min(pAmbient.rgb, 1) · (1.8, 1.8, 1.8)`, w kept (vehicles read c15.w) |
| c15 ambient | 0x16767D | `SetupDN_B` (0x16755C) | same |
| c15 ambient | 0x167D39 | `SetupShared` (0x167C14) | same, **only if** `RwXbox::CurrentVertexShader` (`0x3D4510`) is a building VS: `[0x5F26F4]` or `[0x5F2700]`. The shared setup also serves the vehicle and unlit pipes. |
| c23 DN weights | 0x166DC8 | `SetupDN_A` | `(b, 1−b, 0, 0) · (0.80, 0.91, 0, 0)`, b = `DNBalance_A` (`0x3C98D0`) |
| c23 DN weights | 0x167738 | `SetupDN_B` | same, b = `DNBalance_B` (`0x3C9B64`) |

- **Inputs:** `pAmbient` (`0x5F49BC`, RpLight*, colour floats at +0x18..+0x24).
- **VS constant registers:** c15 and c23. The Xbox D3D register index is +96, so c23 = 0x77.
- **Not reproduced by SalustLab:** PS2 overbright (the VS output still clamps at 1), and the G factor on the 4 non-DN building shaders.

**Port spec (Phase 4)**
- Hook the three setup functions in lifted C, after their stock constant computation, and rewrite the c15/c23 values before upload. Alternatively, apply the scale in the translated vertex-shader constant upload, keyed by the shader handles above.
- With native shaders the 1.0 clamp can be lifted, which would restore PS2 overbright as an optional extra.

## 7. P5: display gamma

- `CMenuManager::SetBrightness` (`0x27446F`) builds the gamma ramp and calls `D3DDevice_SetGammaRamp`. The brightness `b` is the menu integer / 512, so the default is 256 → 0.5:

  ```
  exp     = 1.0 − 0.7·b + C
  ramp[i] = trunc(pow((i+1)/256, exp) · 255)
  ```

- C is read through one `addss` operand at `0x27449F`. The stock value is `[0x3907FC]` = 0.2, which gives exp 0.85 at the default and brightens the image.
- P5 repoints that operand to `[0x390A1C]` = 0.35, which makes the default an identity ramp, as on the PS2.
- `0x3907FC` is a pooled constant used by about 335 code sites. **Never edit the constant itself.**
- **Measured fit:** noon ΔE vs PS2 drops from 5.7 to 1.0.

**Port spec (Phase 2/4):** there is no hardware gamma ramp on the Vulkan path. Implement the ramp as a final LUT or shader step, with C = 0.35 in PS2 mode and C = 0.2 in Xbox mode, driven by the same brightness value.

## 8. P6b: foliage alpha test (PS2 semantics), P7: ini defaults, P6c: grass (unshipped)

### P6b

- **The difference:** the PS2 alpha test fails to "framebuffer only", so failing pixels still blend but skip the Z write. The Xbox discards them, which thins foliage and hard-cuts its edges.
- **Hook:** `XboxBuildingPipe::RenderMesh` (`0x16ACAA`, 5 building-pipe callers). Its single draw, `call RwXbox::FlushAndDrawIndexed` (`0x2A0D00`) at `0x16AEB3`, becomes a call to the dual-pass routine. `FlushAndDrawIndexed` = `RwXbox::FlushDeferredStates` (`0x2A0030`), then `D3DDevice_DrawIndexedVertices`, cdecl.
- **Dual pass:** applies only when `D3D_g_RenderState` ALPHATESTENABLE (`0x36E178`) **and** ALPHABLENDENABLE (`0x36E174`) are on after the flush.
  - Pass 1: ALPHAFUNC GREATEREQUAL, ref 128, Z write as set.
  - Pass 2: ALPHAFUNC LESS, ref 128, Z write off.
  - Then restore the 3 RW states: 8 = ZWRITEENABLE, 29 = ALPHATESTFUNCTION, 30 = ALPHATESTFUNCTIONREF.
  - All state changes go through RW's render-state set and get (`0x75DC40` / `0x75DC44`), so RW's cache stays coherent.
- **Measured:** only alpha-tested textures change (1.7–3.9 % of pixels); opaque geometry is identical.
- **Port spec:** in the Vulkan backend, emit two pipelines per alpha-tested, blended building mesh, with the alpha-ref comparison in the fragment shader. This is also the plan's Phase 4 "dual-pass alpha" item.

### P7

- **`pe_*` offsets:** `CStreaming::ReadIniFile` (`0x157E44`) stores `pe_leftx/rightx/topy/bottomy` at `0x157FAA`, `0x157FCB`, `0x157FE9` and `0x158007`. P7 removes those stores, so the `.data` default of 8 (PS2) survives the stock ini's 16.
- **Radiosity flag:** `pe_bRadiosity` is parsed as `setnz al; mov [0x5F48DC], al` at `0x158027`. P7 makes it `sete`, and inverts the Render guard at `0x24CA7B` (`je` → `jne`). The flag byte `CPostEffects::m_bRadiosity` then means "off". Radiosity is on with no ini line or with `pe_bRadiosity 1`; `pe_bRadiosity 0` still disables it.
- **Port spec:** this is a runtime setting, not a binary edit. The settings overlay owns radiosity on/off and the blur offset. Keep honouring `stream.ini` values when the user sets them.

### P6c (grass, built but not shipped by SalustLab)

- The `plants.dat` colour column A (16–200, mostly 40/50) is read as /255 on Xbox but /128 on the PS2 GS, so Xbox grass is half as opaque.
- The fix is `A = min(2A, 255)` in `plants.dat`; no code changes. The parsed definitions live at `0x5F2C70–0x5F404C` (stride 0x28; Rev 1 range −0x240, not yet checked in this binary).
- `CPlantMgr::Initialise` (`0x16D149`) loads `models\grass\plant1.txd`. Xbox grass is unlit (`tex · matCol`).
- **Port spec:** an optional VFS override of `data/plants.dat` (Phase 6 `/mods/` layer) or a parse-time hook. It stays off by default, matching SalustLab's decision.

## 9. Coverage: modified byte runs → named functions (exit gate)

| Function | Runs | Patch entries |
|---|---|---|
| `CPostEffects::Radiosity` (0x24DCBF) | 19 | P3 |
| `CPostEffects::Xbox_BlurPass` (0x24E9DB) | 8 | P2 cave (new ColourFilter body) |
| `CPostEffects::ColourFilter` (0x24ED38) | 7 | P2 jmp + P6b cave |
| `CStreaming::ReadIniFile` (0x157E44) | 5 | P7 |
| `XboxBuildingPipe::SetupDN_A` (0x166BEC) | 3 | P4 |
| `XboxBuildingPipe::SetupDN_B` (0x16755C) | 3 | P4 |
| `XboxBuildingPipe::SetupShared` (0x167C14) | 2 | P4 |
| `CPostEffects::Render` (0x24C268) | 2 | P2 call NOP, P7 guard |
| `XboxBuildingPipe::RenderMesh` (0x16ACAA) | 1 | P6b |
| `CMenuManager::SetBrightness` (0x27446F) | 1 | P5 |
| **Total** | **51 / 51** (2,434 B) | 18 entries |

Every global and constant the patch code references is named in the TOML. These are the `CPostEffects::*` data, `pAmbient`, the DN balances, the building VS handles, `RwXbox::CurrentVertexShader`, the RW device-table slots, the `D3D_g_*` state fields, the pooled 0.2 / 0.35 constants and the timecyc ×2 sites.


## 10. Phase 4 port (2026-12-09)

Every patch is rebuilt as a hook; the XBE is untouched.

| Patch | Port | Measured |
|---|---|---|
| P2 colour filter + blur | `src/gta_ps2fx.c` wraps `ColourFilter` and `Xbox_BlurPass`; a host-effect request in the pushbuffer (toolkit patch 0018) runs the model natively in the Vulkan backend, before the HUD | 1x: 100% within +-1 of §4's model on the exact before/after frames; 2x: colour bias -0.05 |
| P3 radiosity | `Radiosity` wrapped (both call sites); the model runs at the guest resolution and is added to the full-resolution frame | 1x: 100% within +-1 (noon L180, interior L0, midnight L80); darkness filter exact; 2x: 99.8% within 2 at guest resolution (SF fog L117: 99.7%) |
| P4 building lighting | `src/gta_ps2light.c`: hooks before the c15/c23 uploads at 0x166DB8, 0x166DF1, 0x167728, 0x167761, 0x167DE4 (shared: building VS only) | Grove St ground, on/off: noon 0.98/0.91/0.91 (§ boot test 0.97/0.89/0.91), midnight 1.16/1.26/1.48 (1.20/1.35/1.58), sky 1.00 |
| P5 display gamma | `SetBrightness` wrapped; the ramp's exponent goes to the backend, applied at each flip (C 0.35 in PS2 mode: identity at the default) | default brightness: exponent 1.0000 (identity) in PS2 mode, 0.8500 in Xbox mode |
| P6b alpha test | `RwXbox::FlushAndDrawIndexed` wrapped for `RenderMesh`'s call (return 0x16AEB8): solid then fringe pass through RW's render states | Grove St toggled: 3.0-3.6% of pixels change by > 8 (1.4% between frames with it unchanged); fuller foliage, cables whole |
| P7 ini defaults | pe 8 used by the port itself; `m_bRadiosity` set on each frame in PS2 mode | |
| P6c grass | not done (a `plants.dat` change for Phase 6's `mods/` layer, off by default as SalustLab ships it) | |

The C15/C23 upload is `D3D8LTCG::D3DDevice_SetVertexShaderConstant1` (0x35CEA0: ECX register, EDX the data).
