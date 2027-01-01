# Quackulous Progress

## How this file is used

- Keep [BACKLOG.md](/c:/dev/quackulous/BACKLOG.md) as the long-term queue.
- Use this file for current execution state, active work, blockers, and next actions.
- Update this file when a task changes status or when a new blocker/decision affects execution.
- Do not turn this into a full diary; keep entries short and operational.

## Status legend

- `todo`: not started
- `in_progress`: actively being worked
- `blocked`: cannot move without an external dependency or decision
- `done`: completed and no longer on the critical path

## Current phase

- Combat HUD and equipment menus (local Release). The Tremor menu test sold and repurchased a rifle, then evolved a Dretch into a Basilisk. Confirmed inventory and credit snapshots in GL1 at 1280 x 720 and GL2 at 1720 x 720 and 3840 x 2160. Nine image checks per renderer covered five damage bearings, a 90-degree turn, expiry, undirected damage and the disabled indicator. The menus use test-only open and close hooks. Physical input still needs a playtest. The isolated UI test covers keyboard navigation, scroll capture and same-row command changes.
- Bot recovery (local Release). On Tremor, a guard defended an egg, two builders were active, one Overmind was built and the guard returned to the attack order. With no builder, a human guard protected a Telenode and resumed automatic attack between 30 and 35 seconds after the Reactor fell. The devmap accelerates construction. Repeat on crowded sites and with normal timers.
- Rendering (local Release). Both renderer layouts passed 2,056 skinned position checks each. Five offline GGX tests passed and GL2 loaded the generated 16 x 16 HDR cube. Production map lighting and GPU skinning remain open.
- Local integration checks passed. Release ran 17/17 CTests with the fullscreen display test excluded. Debug ran 9/9 focused checks covering stage layout, both renderers, lighting, bots and multiplayer. The separate feedback, equipment and recovery tests use isolated Release profiles. See [test commands](README.md).

- First-person blaster (`done` in local Release). Reproduced the missing rear faces on Transit at 3440 x 1440. Verified the GL2 correction with the default world near plane at both 3440 x 1440 and 3840 x 2160 in windowed mode. Checked firing, movement, the rifle and hiding the gun. All five targeted Release checks passed (layout, GL2 startup, lighting, renderer bootstrap and ultrawide window).
- Local hosting (`done` for native Release): Play > Create server > Match > Play & host entered A.T.C.S. and quit cleanly in isolated 3840 x 2160 windows with GL1 and GL2. The smoke invokes the shipped menu action on open. Inspected fresh-profile browser and match screenshots at 3840 x 2160 and Advanced at 3440 x 1440. Release headless CTest passed 3/3.
- Pure hosting (`blocked` by stock bytecode): the original UI QVM still fails initialization. The debugger confirmed the client returns to native menus after this error. Compatible packaged modules remain in BACKLOG.md.

- Graphics phases M-P2 and M-P3 and bot phases 4 and 5 are in progress. P0 and P1 are the renderer baseline.
- Overall status: `in_progress`
- Milestone (M): GL2 renderer enabled and stable; game runs at native resolution on modern GPUs
- Milestone (D): `done` — all vendored C libraries and shadowed `src/SDL2/` + `src/AL/` headers removed; all C dependencies pinned in `vcpkg.json` (`0cd8f102740ded67d1f23db399054666f3b95c90`); Debug & Release clean (0 warnings) with 12/12 Debug smoke (incl. OpenAL), `dedicated_version` (1/1), and Release runtime checks (3/3) passing

## Completed (Phase 1 — build bring-up)

| ID | Task | Status | Notes |
|---|---|---|---|
| P1 | Introduce Windows-first CMake build path | `done` | Added top-level CMake, presets, bootstrap script, and CI workflow. |
| P2 | Validate configure/build on a machine with VS 2022 + MSVC | `done` | Built successfully under VS 2026 (v18.4) + MSVC 19.50 on 2026-03-17. |
| P3 | Fix compile errors under modern MSVC | `done` | Five issues resolved; see LEARNINGS.md. |
| P4 | Validate runtime layout and boot path | `done` | Smoke script passes; `tremulous.x86_64.exe` boots to FS_Startup. |
| P5 | Expand smoke tests beyond `--version` | `done` | Added startup smoke that boots the client, loads native UI/game/cgame DLLs, mounts staged assets, and reaches a local `tremor` session. |
| P6 | Fix F5 debug launch - UI init crash | `done` | `.vscode/launch.json` now pins `fs_basepath`/`fs_homepath` to the staged runtime and forces `vm_ui/vm_cgame/vm_game` to native DLL mode, matching the passing startup smoke path. |
| P7 | Add module-level bring-up coverage | `done` | Added client renderer, filesystem/network, and audio bootstrap smoke tests with isolated `fs_homepath` sandboxes; `ctest --preset windows-msvc-debug-smoke` now runs 6 passing tests. |
| P8 | Stabilize bootstrap vcpkg selection | `done` | `scripts/bootstrap-windows.ps1` now always uses repo-local `.tools/vcpkg` so global/VS `VCPKG_ROOT` cannot force a manifest-only instance and break SDL2/OpenAL install. |
| P9 | Stop MASM `/wd*` option noise | `done` | Scoped `/W3` and `/wd*` flags in `quackulous_target_defaults` to C sources only, so MASM no longer reports `A4018 invalid command-line option` for inherited MSVC warning flags. |
| P10 | Remove SDL `WIN32_LEAN_AND_MEAN` redefinition noise | `done` | Removed global `WIN32_LEAN_AND_MEAN` from `QUACK_COMMON_DEFINES` in `CMakeLists.txt`; rebuild confirms the `SDL_opengl.h` C4005 warning no longer appears. |
| P11 | Remove Opus `C4334` shift warnings | `done` | In `src/opus-1.1/src/opus_encoder.c`, replaced repeated `1<<...` expressions in dynamic-frame logic with typed `opus_int64` shifts cached in local `int` variables (`frame_span`, `state_mask`, `best_span`) to avoid MSVC x64 shift-width warnings without changing behavior. |
| P12 | Remove net_ip errno redefinition warnings | `done` | Guarded WinSock-to-errno mappings (`EAGAIN`, `EADDRNOTAVAIL`, `EAFNOSUPPORT`, `ECONNRESET`) with `#ifndef` in `src/qcommon/net_ip.c` so MSVC/UCRT predefines are not redefined (`C4005`). |
| P13 | Stabilize smoke tests in CI/headless runners | `done` | Updated startup/module smoke scripts to force deterministic renderer selection (`cl_renderer=opengl1` except explicit GL2 test) and set `com_abnormalExit=0` to avoid non-interactive startup stalls before log creation; verified with `ctest --test-dir build/windows-msvc --build-config Debug -L smoke` (7/7 pass). |
| P14 | Separate hosted CI smoke from interactive client launches | `done` | GitHub-hosted Windows runners can build and verify static runtime layout, but full SDL/OpenGL client launches may never create `qconsole.log`; CTest now labels those launches `interactive`, and CI excludes them with `-LE interactive`. |
| P15 | Remove MSVC `/wd4113` and `/wd4244` warning suppressions | `done` | Removed global `/wd4113` and `/wd4244` flags from `CMakeLists.txt`; fixed OpenGL function pointer prototypes in `qgl.h`/`tr_extensions.c` and `ptrdiff_t` cast in `repacketizer.c`. All targets compile with zero warnings. |

## Active tasks (Phase M — graphics modernization)

| ID | Task | Status | Notes |
|---|---|---|---|
| M1 | Enable GL2 renderer build | `done` | `QUACK_BUILD_RENDERER_OPENGL2` flipped ON; `RENDERER_OPENGL2` define added to target. |
| M2 | Request explicit OpenGL context version | `done` | `sdl_glimp.c` now sets GL 2.0 compat context for GL2, GL 1.4 for GL1. |
| M3 | Verify ultrawide (3440×1440) FOV path | `done` | cgame uses Hor+ scaling via `atan2(width, y)` — correct, no changes needed. |
| M4 | Build and smoke-test GL2 renderer | `done` | GL2 builds clean under MSVC; `renderer_opengl2_x86_64.dll` in stage. Smoke preset now runs 7 passing tests including GL2 renderer bootstrap. |
| M5 | Fix any MSVC compile errors in GL2 sources | `done` | One LNK2005 (tr_subs.c linked twice); fixed in QuackulousSources.cmake. No other errors. |
| M6 | Add GL2 bootstrap smoke test | `done` | `client_renderer_opengl2_bootstrap` is wired in `CMakeLists.txt` via `scripts/client-module-smoke.ps1 -Module renderer-opengl2`; verified passing in `ctest --preset windows-msvc-debug-smoke`. |
| M7 | OpenGL 3.3 core profile upgrade for GL2 | `done` | `sdl_glimp.c` now requests a 3.3 core profile for GL2. Core-profile bring-up required null-safe GL string handling: GLSL version query in `tr_extensions.c` now validates `qglGetString` results before copy, and `sdl_glimp.c` now rebuilds `glConfig.extensions_string` via `glGetStringi` + `GL_NUM_EXTENSIONS` when legacy `GL_EXTENSIONS` is unavailable. Rebuilt + `ctest --preset windows-msvc-debug-smoke` pass (7/7, including `client_renderer_opengl2_bootstrap`). |
| M8 | Quality defaults (anisotropic, MSAA, shadow res) | `done` | First-pass defaults tuned in renderer init: anisotropic filtering enabled by default (`r_ext_texture_filter_anisotropic=1`, `r_ext_max_anisotropy=8`), MSAA default raised to 2x (`r_ext_multisample=2`), and GL2 sun shadow map default raised to 2048 (`r_shadowMapSize=2048`). Rebuilt + smoke validated (7/7 pass). |
| M9 | Add GL2 ultrawide display smoke coverage | `done` | Extended `scripts/client-module-smoke.ps1` with explicit display launch knobs (`-CustomWidth`, `-CustomHeight`, `-Fullscreen`) and mode assertion logic; added `client_display_ultrawide_windowed_opengl2` CTest (`3440x1440`, windowed, GL2). Rebuilt + `ctest --preset windows-msvc-debug-smoke` now passes 8/8. |
| M10 | Add GL2 fullscreen display smoke coverage | `done` | Added flexible `-ModeRegex` assertion support in `scripts/client-module-smoke.ps1` for fullscreen mode validation when desktop sizing overrides requested dimensions; added `client_display_fullscreen_opengl2` CTest with GL2 + fullscreen and regex mode check (`MODE: -1, [0-9]+ x [0-9]+ fullscreen`). `ctest --preset windows-msvc-debug-smoke` now passes 9/9. |
| M11 | Phase M5: Lighting & SSAO Tuning | `done` | SSAO 16-sample Poisson disc, radius control, r_shadowCascadeZFar extended to 4096. |
| M12 | Implement AI Bots Integration Proof of Concept | `done` | Engine-side client slot reservation, network snapshot exclusion, and game-side AI think loops. Exposed bot settings in the host UI. |
| M13 | Phase 2 AI Bots: Waypoint Navigation & A* Pathfinding | `done` | Added graph data structures (`g_nav.h`/`g_nav.c`), level auto-generation from spawns/doors, `.wpt` disk serialization, asymmetric A* pathfinding, in-game console commands, and goal-directed bot behavior with combat strafing, objective attack, and anti-stuck detection. 10/10 tests pass. |
| M14 | Phase 3 AI Bots: Class Selection & Progression | `done` | Fixed bot spawn-queue entry, `PM_DEAD` wait, structure LOS leak, Dretch 25-HP flee threshold, `ps.delta_angles` subtraction (`Bot_SetCmdAngles`), and `NAV_AutoGenerate` door centers + 72-unit buildable offset nodes (`26` waypoints / `19` links on `tremor`); extracted `G_Try*` helpers in `g_cmds.c`; added stage/credit-aware alien evolution, human Armoury shopping, and `server_bot_progression_smoke` CTest. |
| P0.1 | Activate GL2 properly & fix quality-killing defaults | `done` | `CMakePresets.json` GL2 ON, `CMAKE_CONFIGURE_DEPENDS` for GLSL fallbacks, `cl_renderer` default `"opengl2"` with safe fallback to `"opengl1"`, GL2 defaults (`r_picmip 0`, `r_roundImagesDown 0`, FBO MSAA `4`, `GL_LINEAR_MIPMAP_LINEAR`, `r_dlightMode 1`, `r_shadowMapSize 2048`, `r_shadowBlur 1`). Verified default launch loads `renderer_opengl2_x86_64.dll` with `texturemode: GL_LINEAR_MIPMAP_LINEAR` and `GL_EXT_framebuffer_multisample`. |
| P0.2 | Core Profile alpha-test & GL2 rendering bugfixes | `done` | Replaced removed `GL_ALPHA_TEST` with shader `u_AlphaTest` `discard;` (`generic_fp.glsl`, `lightall_fp.glsl`, `dlight_fp.glsl`), added `shadowmapDepthShader` (`USE_DEPTH`) for `pshadow`, enabled `CalcSpecular` + `H`/`NH`/`EH` + HDR NaN guards, fixed `r_shadowCascadeZFar->integer`, `lightViewIndependentOfCameraView = qtrue`, `fabs` axis check, depth-only `sunShadowFbo`, `r_pbr 1` `specularScale` parser, cubemap `specularScale` upload, `RawImage_UploadTexture`, and `RGBAtoNormal` width clamp. 81 GLSL shaders compile/link cleanly under GL 3.3 Core (0 errors). |
| P0.3 | Widescreen 2D `aspectScale` & FOV hardening | `done` | Restored unified widescreen `[0..640] x [0..480]` mapping (`xoffset = yoffset = 0`) in `ui_main.c` and `cg_main.c` matching `aspectScale`, `IN_GetUIMousePosition`, `CG_WorldToScreen`, and `CG_PainBlend`; auto-centered non-fullscreen popup menus lacking `aspectBias` in `Menu_AspectCompensate`; fixed `Item_Model_Paint` aspect-preserving FOV; clamped `fov_y` to `[1.0f, MAX_FOV_Y]` after `cg_fovBasis` scaling in `cg_view.c`. |
| P0.4 | Unshadow & repair `z_data-1.1.0-hd.pk3` | `done` | Added `FS_GetFileSearchPathIndex`, switched `R_LoadImage` (GL1/GL2) to searchpath-first override ordering, raised `ResampleTexture` cap to `4096`, and repaired local `z_data-1.1.0-hd.pk3` (5 varying-alpha RGBA PNGs restored, 6 NPOT PNGs resized to exact POT, 94 PNGs verified). Live `tremor` run verified HD PNGs load at full `1024x1024`/`512x512`/`256x1024` resolutions. |
| P1.1 | Linear sRGB pipeline, 5-mip HDR Bloom & clean SSAO | `done` | Added `r_srgb`/`r_bloom`/`r_bloomThreshold`/`r_bloomIntensity`/`r_emissiveBoost`, hardware `GL_SRGB8_ALPHA8_EXT`/sRGB-compressed 3D diffuse textures (keeping UI/fonts/normal/specular linear), `emissiveMap`/`glowMap`/`glowScale`, Jimenez 13-tap + Karis prefilter + 9-tap tent HDR bloom (`*bloom0..4`), and moved resolution-independent SSAO into `lightall_fp.glsl`. |
| P1.2 | Stock-map sun shadows (`q3map_sun`) & atmospheric fog | `done` | Enabled `tr.sunShadows = qtrue` for `q3map_sun`/`q3map_sunExt` across outdoor stock maps (`mapLightScale=1.0`, `sunShadowScale=0.5`), and added depth-based distance + height atmospheric fog (`atmofog_vp/fp.glsl`, `RB_AtmoFog`). |
| P1.3 | HiDPI FreeType font pipeline & GL2 options UI | `done` | Added `freetype` to `vcpkg.json` (pinned baseline) and `BUILD_FREETYPE` to both renderers; bundled SIL OFL `Rajdhani-SemiBold.ttf` (`assets/fonts/default.ttf`); upgraded `tr_font.c` to `1024x1024` HiDPI atlases (`MAX_FONTS=16`); fixed `UI_Char_Width` off-by-one; fixed `uiScript glCuston` & trailing space on `r_ext_compressed_textures`; exposed GL2 settings in `ingame_options.menu`/`options.menu` and updated `ui_glCustom` presets. Verified 0 warnings, 12/12 CTest smoke, `85` GLSL shaders and `3` `1024x1024` FreeType atlases (`dpi=216`) live on `atcs`. |
| P2.1 | PBR 3-channel ORM, HDR cubemaps & calibrated PBR pack | `in_progress` | Upgraded `r_pbr 1` to standard ORM (`R=AO, G=Roughness, B=Metallic`), defaulted `r_pbr 1` + `r_parallaxMapping 1`, guarded against `_s`/`_n`/`_h`/`_orm` and `evil6_` filename collisions, upgraded cubemaps to `GL_RGBA16F` with mip generation, and generated `z_quackulous-pbr.pk3` via `scripts/generate-pbr-pack.py` (`202` material pairs / `404` maps, `72.1 MB`). Verified `101` `_n` RGBA + `101` `_orm` RGB maps load live on `tremor`. |
| P2.2 | VFX & combat feedback overhaul | `in_progress` | Added `r_softParticles` (`tr.hdrDepthImage` depth fade in `generic_fp.glsl`, sprite draws with a valid depth prepass), default `missileDlight` on `blaster`/`prifle`/`lcannon`, `mdriverTrailTS` registration, first-person weapon recoil kickback, Tesla electrocution screen flash, `EV_BUILD_CONSTRUCT` light/sound, deduplicated buildable destruction effects, native `CG_GibPlayer` particle gibs, and raised `MAX_MARK_POLYS` (`1024`) + `MARK_TOTAL_TIME` (`25000`). |
| P2.3 | HUD combat feedback, crisp crosshairs & icon-backed menus | `in_progress` | Added crosshair hitmarkers (`cg_hitMarker`), directional damage arcs (`cg.damageX`/`cg.damageY`), top-right weapon-icon killfeed (`cg_drawKillFeed`), compact top-center match bar (`cg_drawMatchBar`), dark translucent backing panels on tutorial and human/alien HUD cards, `9` crisp `256x256` RGBA PNG crosshairs (incl. `crosshair-psaw`), `UI_FeederItemImage` icons across all 7 buy/sell/evolve/build menus, and PBR/Parallax/Cubemap/SoftParticles controls in `ingame_options.menu`. Verified 0 warnings, 12/12 CTest smoke, and all `9` `256x256` crosshairs loaded on `tremor`. |
| P3.1 | Large IQM meshes and attachment tags | `in_progress` | GL1 and GL2 remap large meshes at registration. CPU animation and interpolated `tag_back` pass the generated grid test. Legacy models retain a head-tag fallback. |
| P3.3 | Map lighting and refraction | `in_progress` | GL2 accepts optional directional PNGs and HDR DDS probes. Fixture data exercises the loaders. Production relighting and distortion are open. |

### 2027-01-01 follow-up after `54b90cf3`

- **P2.2** GL1 and GL2 support flame flipbooks. The CMake stage can pack 23 stock frames into one 1024×512 sheet. All 23 cells matched the original pixels. The GL2 lighting test checks that playback advances and still exercises lit particles and ribbons.
- **P2.3** Twelve in-game menus share colors and layout rules. The Esc menu has a Teams action. Item details follow the active Armoury list. Empty or stale selections cannot issue buy, sell, spawn or build commands. A local match on Tremor switched from humans to spectator to aliens. Console purchase and sale of Light Armour changed credits from 2,000 to 1,930 and back. Keyboard and click handling received a separate local check.
- **P3.1** GL1 and GL2 use local translation, quaternion rotation and scale for animated IQM meshes. The rotating grid failed at both sample points before the fix. Both renderers now place the child at (4.23, 2.46, 8) and (5.46, 0.27, 10). A separate CPU check covered skinned vertex heights, opposite quaternion signs, static poses and inverse binds with nonuniform scale.
- **AI phases 4 and 5** The dedicated test sends opposite orders to both teams and checks the cooldown. The local Tremor test fires on the friendly Reactor, checks the switch from attack to defense, waits for a kit repair to full health and observes automatic attack resume. A separate devmap run destroyed the Reactor at 0:03 and recorded Engineer placing its replacement at 0:10. A four-bot Release server on Tremor logged order expiry, regrouping and the next attack for both teams.
- **Verification** The first full Debug suite passed 18/18 before final list navigation and scrolling adjustments. Both final configurations built with no compiler warnings and passed the six version, layout and dedicated bot tests each. Three synthetic atlas tests passed. Standalone MSVC checks covered keyboard selection, scroll and double-click handling, empty lists and IQM transforms. Full interactive reruns after the last UI edits are pending available graphics capacity.

### 2027-01-01 follow-up after `897856e4`

- **P2.2** Native cgame collects up to 32 lights per scene for `realLight`. Mass Driver uses a bright core and a lit halo with shared edges. Rendering uses the existing quad API. Light sampling uses distance attenuation without shadow tests.
- **P2.3** The main menu keeps Play, News, Options, Demos, Mods, Quit and Esc. It opens with Play focused and shows a lit Overmind using existing game assets.
- **P3.1** GL1 and GL2 share MD3 and IQM index remapping. The new two-frame MD3 fixture has 4,096 vertices and 7,938 triangles. It splits into five surfaces and preserves the interpolated attachment at (2, 3, 8).
- **AI phase 4** Opt-in builder bots use normal team construction rules. Human builders seek nearby repair targets. Automatic quotas exclude manual bots. The server separates virtual slots from clients that need network acknowledgements. Manual bots reset at map changes and restarts.
- **Checks** The dedicated Transit run recorded an Armoury built by Engineer and an Acid Tube built by Granger. A separate local run handled 150 broadcasts, removal and reuse, a restart and a map change. On a three-slot listen server with one private slot and a quota of six, the host and one automatic bot stayed in slots 1 and 2 across a restart. The GL2 lighting test exercises both particle lighting and the lit Mass Driver halo. A standalone local check compared all 23,814 MD3 triangle corners with the source grid, including UVs and both animation frames, and rejected a short file, a bad index and an unterminated tag.

Local CTest passed 16/16 in Debug and Release. After tightening bot name validation, the two bot tests and multiplayer handshake passed again in Debug and the full Release suite passed. Repair under fire, advanced evolution and coordinated defense still need match testing.

### 2027-01-01 review of `113d4ad2`

- Fixed a menu parse failure at item 129 of 133. The menu now has 136 items under a 160-item limit. Startup checks reject menu and weapon configuration errors. Stock guns use frame zero when the optional sequence file is absent. Hand movement still follows the torso.
- Corrected HUD state on team and spectator changes, feedback timing, duplicate destruction effects and Mass Driver endpoints. Local GL2 runs joined the human team, fired the rifle, took damage and opened the in-game options. Raised reticle opacity from 0.35 to 0.95 after checking the rifle on a dark background. The fine center marks still look subtle at 1280×720. Multiplayer combat effects and purchase flows still need a playtest.
- Corrected GL2 depth, bloom, fog, material and sRGB paths, GL1 cloud rendering and the renderer import ABI. Both DLLs reject version 8 before copying the version 9 table. The client and server now share one asset staging target.
- Generated 837 normal/ORM pairs from local data including eight maps. Validated all 1,674 PNGs in a separate test archive. No local game packs were replaced.
- Local Windows x64 runs passed all 15 CTest cases in both Debug and Release before the final HUD opacity adjustment. Both renderer startup tests passed again in both configurations after that change. The tests cover the native client, both renderers with strict GL error checks, 15,642 IQM triangles, interpolated `tag_back` at (3, 4, 10), 26 direction maps on Tremor, a five-level HDR cube, rejected truncated DDS data, audio, display, bots and multiplayer connection. Removing one direction map restored stock lighting in a separate run. Negative tests rejected an incomplete probe position and a malformed rifle animation file while accepting a complete blaster sequence with `noDrift`.

## Completed (Phase D — dependency modernization)

| ID | Task | Status | Notes |
|---|---|---|---|
| D1 | zlib: vendored 1.2.3 → vcpkg 1.3.1 | `done` | `find_package(ZLIB)` + `ZLIB::ZLIB` on client and dedicated; `src/zlib/` removed; `zlibd1.dll`/`zlib1.dll` staged and checked by `smoke-runtime.ps1`. Debug & Release verified locally on 2026-11-21. |
| D2 | opus + opusfile via vcpkg | `done` | `Opus::opus` (1.5.2#1, `opus.dll`) + static `OpusFile::opusfile` (0.12+20221121#1, linking `Ogg::ogg`); removed `OPUS_BUILD` and deleted `src/opus-1.1/`, `src/opusfile-0.5/`. |
| D3 | libjpeg-turbo via vcpkg | `done` | `JPEG::JPEG` (3.1.3, `jpeg62.dll`) linked into both renderers; removed `QUACK_USE_INTERNAL_JPEG`/`USE_INTERNAL_JPEG` and deleted `src/jpeg-8c/`. |
| D4 | curl via vcpkg + stage `libcurl` | `done` | `CURL::libcurl` (8.19.0, `libcurl-d.dll`/`libcurl.dll`) linked directly (`QUACK_USE_CURL_DLOPEN` defaulted to `OFF` on Windows); removed `src/libcurl-7.35.0/`. |
| D5 | libogg + libvorbis via vcpkg | `done` | `Ogg::ogg` (1.3.6#1, `ogg.dll`) + `Vorbis::vorbisfile` (1.3.7#4, wired when `QUACK_USE_CODEC_VORBIS=ON`); deleted `src/libogg-1.3.1/`, `src/libvorbis-1.3.4/`. |
| D6 | Delete `src/libspeex/`, `src/SDL12/` | `done` | Deleted both dead vendored directories. |
| D7 | `vcpkg.json` manifest with pinned baseline | `done` | Pinned all 9 C deps to `.tools/vcpkg` HEAD `4b77da7fed37817f124936239197833469f1b9a8`; updated `bootstrap-windows.ps1` + CI for manifest mode; guarded empty `$<TARGET_RUNTIME_DLLS:...>` in `quackulous_copy_runtime_dlls`; fixed `r_width`/`r_height` in `client-module-smoke.ps1`. |
| D8 | Remove shadowed `src/SDL2/` and `src/AL/` headers | `done` | Deleted `src/SDL2/` and `src/AL/`, removed `QUACK_USE_LOCAL_HEADERS` and dead `#ifdef USE_LOCAL_HEADERS` include branch in `src/client/qal.h`, and added `find_package(OpenAL CONFIG REQUIRED)` in `CMakeLists.txt` so all targets build cleanly against vcpkg SDL2 (`2.32.10`) and OpenAL-Soft (`1.25.1`). Debug & Release 0 warnings; 11/11 Debug smoke, `dedicated_version` (1/1), and Release checks (3/3) pass. |
| D9 | Fix `windows-msvc` CI (`openal-soft@1.25.2#1`) and `OpenAL32.dll` staging | `done` | Bumped `vcpkg.json` baseline to `0cd8f102740ded67d1f23db399054666f3b95c90` (unblocking MSVC 14.52 CI compile of `openal-soft`, updating `zlib` to `1.4` / `libzd.dll`/`libz.dll`, `curl` to `8.24.0`, `opus` to `1.6.1`, `libjpeg-turbo` to `3.2.1#1`, `fmt` to `12.2.1`); auto-update `.tools/vcpkg` in `bootstrap-windows.ps1` when baseline is absent; stage shared `fmt::fmt` alongside `OpenAL::OpenAL` via imported targets; added `LoadLibraryExW` check in `smoke-runtime.ps1` and `client_audio_openal_bootstrap` CTest. |

## Current blockers

- None

## Next actions

1. **[Phase M-P3] Skeletal Models, Forward+ Lighting & Map Relighting**
- [ ] `P2` Check combat, feedback toggles and team changes in a match. Finish the materials, effects and menu work tracked in BACKLOG.md.
- [ ] `P3.1` Add GL2 GPU skinning, clip transitions and tighter blended bounds. Replace placeholder hands with rigged production assets.
- [ ] `P3.2` Clustered/Tiled Forward+ dynamic lighting (`MAX_DLIGHTS > 32`) with shadow-capable point lights
- [ ] `P3.3` Produce map-specific direction maps and filtered HDR probes, verify their appearance and add screen-space distortion.
2. **[AI Bots / Future Tracks]**
- [ ] Verify Overmind replacement, defense without a core and coordinated attacks across disconnected waypoint graphs.
- [ ] Incremental Rust `nav-core` extraction from `src/game/g_nav.c` (once Rust toolchain is installed)

