# Quackulous Backlog

## Phase 1: Build and runtime bring-up

- Keep Visual Studio 2022 + MSVC x64 as the supported first-class development target.
- Replace the old `make`-driven Windows wrapper workflow with the CMake path in this repo.
- Stabilize the native client, dedicated server, renderer DLLs, and game DLLs under a predictable staged runtime layout.
- Treat the current staged runtime as the baseline for future agent-driven changes.

## Immediate backlog after the first playable build

- Add startup smoke tests that move beyond `--version` and validate client boot, asset discovery, and local connection flow. ✓ done
- Add module-level tests around filesystem, networking, VM loading, renderer bootstrap, and audio bootstrap. ✓ done
- Provide compatible packaged UI, game and cgame QVMs for pure hosting. Check a full pure connection and a rejected package before claiming support. The stock 1.1 pack still fails during UI initialization.
- Track and burn down compiler warnings so regressions become easier to review.
- Audit any features that stay temporarily gated during bring-up and either restore them or retire them explicitly.

## Graphics modernization backlog (Phase M — active)

Reconciled against actual codebase and asset state on 2027-01-01 (`M1–M11` bring-up complete in `PROGRESS.md`; deeper visual work below organized into prioritized tracks covering **Textures/Materials**, **Lighting/Shaders**, **Models/VFX**, and **UI/HUD/Fonts**).

### Phase M-P0: Visual Unblockers & Core Fixes (✓ done — see `PROGRESS.md`)
- **P0.1 — Activate GL2 properly & fix quality-killing defaults** *(expands M1/M4)*: Enable `QUACK_BUILD_RENDERER_OPENGL2=ON` in `CMakePresets.json`, add `CMAKE_CONFIGURE_DEPENDS` for GLSL fallback generation in `CMakeLists.txt`, default `cl_renderer` to `"opengl2"` with safe fallback to `"opengl1"` in `src/client/cl_main.c`, and fix GL2 defaults in `src/renderergl2/tr_init.c` (`r_picmip 0`, `r_roundImagesDown 0`, `r_ext_framebuffer_multisample 4`, `r_textureMode GL_LINEAR_MIPMAP_LINEAR`, `r_dlightMode 1`, `r_shadowMapSize 2048`, `r_shadowBlur 1`).
- **P0.2 — OpenGL 3.3 Core alpha-testing & GL2 rendering bugfixes** *(completes M2/M7 + fixes GL2 bugs)*: Replace removed `GL_ALPHA_TEST` in Core Profile with shader `u_AlphaTest` `discard;` (`generic_fp.glsl`, `lightall_fp.glsl`, `dlight_fp.glsl`); enable `CalcSpecular` for dlights/deluxemaps/entity lights with initialized `H`/`NH`/`EH` and HDR NaN guards; fix `r_shadowCascadeZFar->integer` pointer bug, `lightViewIndependentOfCameraView = qtrue`, `fabs` axis check, depth-only `sunShadowFbo`, `r_shadows 4` `USE_DEPTH` pshadow fill shader, `r_pbr 1` `specularScale` parser, cubemap `specularScale` upload, `RawImage_UploadTexture` sRGB compression check, and `RGBAtoNormal` width clamp.
- **P0.3 — Widescreen 2D `aspectScale` & FOV hardening** *(completes M3)*: Restore unified widescreen virtual `[0..640] x [0..480]` mapping (`xoffset = yoffset = 0`) matching `aspectScale`, `IN_GetUIMousePosition`, `CG_WorldToScreen`, and `CG_PainBlend`; auto-center non-fullscreen popup menus lacking `aspectBias` in `Menu_AspectCompensate`; fix `Item_Model_Paint` FOV; and clamp `fov_y` after `cg_fovBasis` scaling in `src/cgame/cg_view.c`.
- **P0.4 — Unshadow & repair `z_data-1.1.0-hd.pk3`** *(new; unblocks existing 4x HD map textures)*: Add `FS_GetFileSearchPathIndex` so `R_LoadImage` prioritizes searchpath/pk3 order over file extension fallback (in both GL1 and GL2), raise `ResampleTexture` width cap from `2048` to `4096`, and repair `gamedata/base/z_data-1.1.0-hd.pk3` (restore missing varying alpha channels on TGA-derived PNGs and resize the 6 NPOT textures to power-of-two).

### Phase M-P1: Lighting, HDR Bloom, Crisp Fonts & GL2 Menus (✓ done — see `PROGRESS.md`)
- **P1.1 — Linear sRGB pipeline, HDR Bloom & clean SSAO** *(new / extends M4–M5)*: Wire `IMGFLAG_SRGB` for diffuse/albedo and 2D/UI images (keeping normal/specular/ORM linear), add a 5-mip separable/Kawase HDR Bloom pass on `tr.renderImage` (`GL_RGBA16F`) plus `emissiveMap`/`glowScale`, and move SSAO application into `lightall_fp.glsl` ambient lighting (fixing `ssao_fp.glsl` resolution scaling).
- **P1.2 — Stock-map sun shadows (`q3map_sun`) & atmospheric fog** *(extends M5)*: Parse `q3map_sun`/`q3map_sunExt` in GL2 (`tr_shader.c`) so outdoor stock maps automatically get CSM sun shadows and optional `r_drawSunRays`; add optional height/distance exponential atmospheric fog.
- **P1.3 — Crisp FreeType / MSDF font pipeline & GL2 options UI** *(new)*: Enable FreeType (via `vcpkg.json`) or add a 2D MSDF/SDF shader pass in `tr_font.c` (fixing the `UI_Char_Width` off-by-one bug), ship modern readable TTF fonts, fix `uiScript glCuston` typo, and expose GL2 graphics/quality cvars in `options.menu` and `ingame_options.menu`.

### Phase M-P2: PBR Materials, VFX & HUD Feedback Overhaul (in progress)
- **P2.1 — PBR/Normal/Specular material upgrade & IBL cubemaps** *(concretizes M5)*: Author/package calibrated `_n` (height in alpha for POM), `_s` (3-channel ORM: AO/Roughness/Metallic), and emissive masks as DDS BC7/BC5 starting with core weapons/buildables/player-alien skins (~170 textures), then shared `titan`/`tremor` and stock maps; upgrade `r_pbr 1` to standard ORM, enable pre-convolved `GL_RGBA16F` IBL cubemaps (`r_cubeMapping 1`), and guard against false-positive `_s`/`_h` diffuse filenames.
  - **In progress.** The PNG generator now covers base and optional map PK3s. GL2 reads ORM and prefiltered half-float probe mips. Offline GGX filtering and validation of HDR samples are available. Finish per-material calibration, authored emissive masks, BC7/BC5 output and stock-map probe authoring.
- **P2.2 — VFX & combat feedback overhaul** *(new)*: Soft depth-faded particles, sprite-sheet flipbook atlases (replacing 23 discrete `flame*.tga` files), `realLight` dynamic light sampling, connected triangle-strip trails (`mdriver.trail`), `missileDlight` on `blaster`/`prifle`/`lcannon`, first-person weapon recoil kick, electrocution screen/arc FX, implement `EV_BUILD_CONSTRUCT`/`EV_BUILD_DESTROY`/`EV_GIB_PLAYER` stubs in `cg_event.c`, expand `MAX_MARK_POLYS`, and upgrade `gfx/` VFX sprites to 256–512px.
  - **In progress.** Depth fade, projectile lights, recoil and combat event effects are in place. Native realLight particles and trails now sample scene lights. The Mass Driver uses connected quads for its core and halo. GL1 and GL2 can play the original flame sequence from a locally generated sheet. Higher-resolution art remains open. Measure the benefit of native strip submission before changing the renderer API. Check hit effects during live combat.
- **P2.3 — HUD readability, combat feedback & Buy/Evolve menu polish** *(new)*: Crosshair hitmarkers, directional damage arcs (`cg_damageIndicator`), dedicated weapon-icon killfeed, compact persistent match bar (stage/spawns/BP), contextual `CG_TUTORIAL`, translucent HUD backing panels, 256px+ crosshairs (incl. `crosshair-psaw`), icon-backed Armoury/Evolve/Build menus (`feederItemImage`), and modernized `main.menu`.
  - **In progress.** The in-game menu now loads all tabs. Hitmarkers, killfeed and match bar have controls. The main menu has six keyboard-accessible actions and a lit model. Tested team changes, spectator mode and armour purchases and sales on Tremor. Directional damage arcs and alien killfeed icons are implemented. The Tremor equipment smoke exercises menu-driven rifle sale, repurchase and evolution. Check physical keyboard and mouse navigation across resolutions and playtest the HUD in larger matches.

### Phase M-P3: Skeletal Models, Forward+ Lighting & Map Relighting
- **P3.1 — Skeletal IQM pipeline, GPU skinning & high-poly model refresh** *(new)*: Lift `SHADER_MAX_VERTEXES = 1000` cap on static/IQM meshes, implement GPU skeletal skinning + animation blending + `tag_back`, and author 5k–15k-tri IQM models starting with rigged first-person hands/weapons (replacing 0-tri `*_hand.md3`) and hero characters/buildables.
  - **In progress.** GL1 and GL2 split oversized IQM surfaces on load and resolve animated tag_back attachments. The automated test uses 8,000 vertices and 15,642 triangles. Both renderers also batch animated MD3 surfaces up to the format limit of 4,096 vertices. Both renderers blend local joint rotations over the short arc and interpolate translation and scale. Both renderers now use joint influence boxes during blended poses for culling and fog. Remaining work includes GL2 GPU skinning, clip transitions and original production assets.
- **P3.2 — Clustered / Tiled Forward+ dynamic lighting & shadowed point lights** *(new)*: Replace multipass `ForwardDlight` (and broken `r_dlightMode 2`) with tiled/clustered Forward+ lighting (`MAX_DLIGHTS > 32`) with shadow-capable point lights.
- **P3.3 — Stock map relighting (deluxemaps + HDR probes) & refraction VFX** *(extends M5)*: Add sidecar deluxemap + HDR reflection-probe support (or BSP enrichment) for static lights, plus screen-space refraction distortion VFX for heat haze, jetpack exhaust, and alien acid/creep.
  - **In progress.** GL2 reads complete directional lightmap sets and HDR probe files. Author and check lighting for the actual maps, then add refraction for heat haze, exhaust and alien effects. See [lighting formats](README.md#optional-materials-and-lighting).

### Completed Phase M bring-up (reference)
- M1–M11: GL2 MSVC build, OpenGL 3.3 Core context bring-up, ultrawide/fullscreen smoke tests, initial quality defaults, and SSAO/cascade tuning. ✓ done (see `PROGRESS.md` for details)

## Migration-readiness backlog

- Add test coverage specifically to support future subsystem replacement:
  - gameplay rule behavior,
  - serialization and protocol behavior,
  - file/path/config loading,
  - renderer and audio initialization,
  - client/server handshake and local multiplayer.
- Define subsystem seams clearly enough that one subsystem can be replaced without forcing a full-engine rewrite.
- Add golden behavior fixtures or recordings where practical so a rewritten subsystem can be compared against the legacy engine.
- Prefer strangler-style migration by subsystem over a full rewrite.

## Language/runtime exploration backlog

- Evaluate Rust as the default future systems-language migration target for safety and long-term maintainability.
- Evaluate C# as the higher-productivity managed alternative.
- Evaluate any other high-performance runtime only if it has a concrete advantage over staying in C/C++ or moving to Rust.
- Do not start a full rewrite before the build is stable, the runtime layout is repeatable, and behavior-locking tests exist.

### Incremental Rust migration

- Start with a bounded `nav-core` Rust crate extracted from `src/game/g_nav.c`: own the graph representation and A* implementation in Rust, while retaining a small C shim for engine traps, console commands, filesystem access, and `.wpt` compatibility.
- Add Rust unit tests and golden `.wpt` fixtures for graph loading, saving, team-asymmetric pathfinding, nearest-node lookup, and invalid-input handling before replacing the C implementation in the game DLL.
- Build standalone Rust tools for asset, map, and `.wpt` validation where no engine ABI is required; prefer these as the first production Rust deliverables if the navigation extraction is not yet ready.
- Preserve the existing native module ABI during early experiments: keep `dllEntry`/`vmMain` and all shared data crossing the boundary in explicit `#[repr(C)]` types or C-owned shims.
- Consider a Rust game DLL only after the syscall ABI, shared structure layouts, deterministic gameplay behavior, and module-level fixtures are formally documented and tested.
- Defer Rust ports of `qcommon`, the client/UI, and the current OpenGL renderers until subsystem seams and behavior coverage justify their larger integration risk; do not rewrite vendored codecs in Rust when a maintained vcpkg replacement is sufficient.

## Browser and online platform backlog

- Investigate whether the game can evolve into a browser-capable client using WebAssembly plus WebGL/WebGPU or a hybrid browser/native split.
- Treat browser support as a dedicated track after native build stability, not as part of bring-up.
- Evaluate how multiplayer evolution would work with:
  - a browser client plus authoritative server,
  - a native client plus web services,
  - a hybrid architecture with shared protocol and service layers.
- Investigate Cloudflare Workers as an edge/service layer for:
  - matchmaking,
  - session discovery,
  - auth/session tokens,
  - lobby APIs,
  - asset delivery and patch metadata,
  - telemetry and anti-abuse support.
- Be explicit about which low-latency realtime gameplay responsibilities can stay on Workers and which require a more traditional authoritative game server.

## AI players backlog

- **Phase 1: Proof-of-Concept Bot Integration** (done)
  - Add basic virtual client allocation in the server engine (`SVF_BOT`).
  - Implement a basic wander-and-steer movement and combat AI in the game logic.
  - Expose bot count and basic parameters in the "Create Server" UI.
  - Implement console commands (`/addbot`, `/removebot`) for manual control.
- **Phase 2: Waypoint Navigation & Pathfinding** (in progress)
  - Waypoint editing, .wpt storage and A* are available. Close gaps between disconnected groups of generated waypoints and verify end-to-end routes.
  - Implement specific navigation actions: wall-climbing (aliens), jump-pads, ladders, and door triggers.
- **Phase 3: Class Selection & Progression** (✓ done)
  - **Humans:** AI for buying armor, upgrades, and weapons based on team stage and personal credits. ✓ done
  - **Aliens:** AI for evolving into different classes (e.g. Dretchen, Marauder, Tyrant) based on evolution points. ✓ done
- **Phase 4: Base Construction & Granger/Builder AI** (in progress)
  - Granger bot logic to place structures (overmind, eggs, acid tubes, barricades) in strategic spots.
  - Construction/Repair bot logic for humans (constructing reactor, armouries, turrets, repeaters).
  - Host-selected builders now use legal construction sites, stage and budget checks, spawn reserves and normal cooldowns. The Transit test verifies construction by both teams. Tremor tests demonstrated repair and replacement of a destroyed Reactor. Two active builders replaced one Overmind on Tremor before the old entity was freed. Verify congested sites across maps and normal build times.
- **Phase 5: Team Strategy & Coordination** (in progress)
  - Combat bots accept attack, defend and auto orders in team chat. Attacks on the core trigger temporary defense. Teams regroup automatically before an assault.
  - Verified egg defense after losing the Overmind and resumption of an attack order after recovery on Tremor. A human guard also held a Telenode after losing the Reactor and resumed automatic attack without a builder. Check objective arrival across maps and defense against live attackers during a rebuild.

## Testing backlog for future conversion

- Add a larger automated test suite so the codebase can eventually be converted to another codebase with confidence.
- Prioritize tests that lock observable behavior rather than internal implementation details.
- Build enough safety rails that an engine or language migration can be done incrementally.

## Dependency modernization backlog (Phase D — completed)

Vendored C libraries under `src/` have been migrated to vcpkg ports pinned via a root
`vcpkg.json` manifest + `builtin-baseline`, and the replaced/dead vendored source trees
have been deleted.

Completed steps:

- D1: zlib via vcpkg (`1.3.1`); `src/qcommon/unzip.c` + `ioapi.c` (minizip) stay in-tree and build against it. ✓ done
- D2: opus (`1.5.2#1`) + opusfile (`0.12+20221121#1`) via vcpkg. ✓ done
- D3: libjpeg-turbo (`3.1.3`) via vcpkg (`JPEG::JPEG`). ✓ done
- D4: curl (`8.19.0`) via vcpkg (`CURL::libcurl` linked directly with `QUACK_USE_CURL_DLOPEN=OFF`, staging `libcurl-d.dll` / `libcurl.dll`). ✓ done
- D5: libogg (`1.3.6#1`) + libvorbis (`1.3.7#4`) via vcpkg. ✓ done
- D6: deleted `src/libspeex/`, `src/SDL12/`, and all replaced vendored directories (`src/opus-1.1/`, `src/opusfile-0.5/`, `src/libogg-1.3.1/`, `src/libvorbis-1.3.4/`, `src/jpeg-8c/`, `src/libcurl-7.35.0/`). ✓ done
- D7: added `vcpkg.json` manifest with `builtin-baseline` pinned to `4b77da7fed37817f124936239197833469f1b9a8` (later bumped to `0cd8f102740ded67d1f23db399054666f3b95c90` for `openal-soft@1.25.2#1` / MSVC 14.52 CI compatibility). ✓ done
- D8: removed shadowed `src/SDL2/` (2.0.3) and `src/AL/` compatibility headers and `QUACK_USE_LOCAL_HEADERS`; wired `find_package(OpenAL CONFIG REQUIRED)` so all targets compile directly against vcpkg SDL2 (`2.32.10`) and OpenAL-Soft (`1.25.1`). ✓ done

Baseline bump procedure:
1. Advance `.tools/vcpkg` (`git -C .tools/vcpkg pull` or check out the target commit).
2. Update `builtin-baseline` in `vcpkg.json` to `git -C .tools/vcpkg rev-parse HEAD`.
3. Rebuild Debug (`scripts/bootstrap-windows.ps1 -Configuration Debug`) and Release (`cmake --build build/windows-msvc --config Release`), then run `ctest --preset windows-msvc-debug-smoke` and the Release runtime checks.
