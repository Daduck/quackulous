# Quackulous Learnings

## How this file is used

- Record durable technical findings, decisions, and constraints discovered during modernization.
- Prefer facts and decisions over day-by-day narration.
- If something changes execution today but will not matter in a month, keep it in [PROGRESS.md](/c:/dev/quackulous/PROGRESS.md) instead.

## Current durable findings

### Build system

- The legacy Windows solution in [misc/msvc/tremulous.vcproj](/c:/dev/quackulous/misc/msvc/tremulous.vcproj) is only a Visual Studio 2005 NMake wrapper around the GNU [Makefile](/c:/dev/quackulous/Makefile).
- The old `Makefile` is Unix-shell-oriented and assumes tools like `make`, `uname`, `sed`, and GCC-style toolchains.
- The new supported modernization path is Windows + Visual Studio 2022 + MSVC x64 + CMake.
- `scripts/bootstrap-windows.ps1` must use the repo-local `.tools/vcpkg` instance. On systems with `VCPKG_ROOT` pointing at Visual Studio's bundled vcpkg, `vcpkg install sdl2:x64-windows openal-soft:x64-windows` can fail with "Could not locate a manifest" because that instance is manifest-only and lacks classic mode.
- `quackulous_target_defaults` in `CMakeLists.txt` now scopes `/W3` and `/wd*` suppressions to `COMPILE_LANGUAGE:C` only. Without this, CMake forwarded the same options to `ASM_MASM` and MASM emitted `A4018 invalid command-line option` warnings for every `/wd*` flag.
- `WIN32_LEAN_AND_MEAN` should not be set globally from `QUACK_COMMON_DEFINES`. Vendored SDL headers (`src/SDL2/include/SDL_opengl.h`) define it internally on Windows; a command-line global define caused repetitive C4005 macro redefinition warnings in renderer builds. Removing the global define eliminated the warning without changing runtime behavior.
- MSVC x64 emitted `C4334` warnings in `src/opus-1.1/src/opus_encoder.c` for multiple `1<<...` expressions inside transient frame-size logic. Durable fix: compute those spans via explicit 64-bit shifts (`(opus_int64)1 << n`) and store in local `int` temporaries before indexing/arithmetics. This preserves behavior and removes warning noise from vendored Opus without broad warning-policy changes.
- On modern MSVC/UCRT, `<errno.h>` can already define `EAGAIN`, `EADDRNOTAVAIL`, `EAFNOSUPPORT`, and `ECONNRESET`. In `src/qcommon/net_ip.c`, WinSock alias macros for those values must be wrapped in `#ifndef` guards to avoid `C4005` redefinition warnings while preserving compatibility where they are absent.

### Runtime layout

- The client loads renderer DLLs by name from the binary directory, for example `renderer_opengl1_x86_64.dll`.
- Native game modules are loaded via the filesystem as `cgamex86_64.dll`, `gamex86_64.dll`, and `uix86_64.dll` from the active game directory, typically `base/`.
- That means the staged runtime layout must keep:
  - executables and renderer DLLs in the top runtime directory,
  - game DLLs under `base/`,
  - assets available under `base/`.
- Forced termination leaves `tremulous.pid` in `fs_homepath`, which triggers the engine's `Abnormal Exit` safe-mode dialog on the next launch before normal logging starts.
- Automated startup smoke should remove stale `tremulous.pid` before launch and clean it up afterward so the run stays non-interactive.
- Headless/CI smoke bring-up can stall before expected `qconsole.log` markers if renderer choice or abnormal-exit state is left to prior config. Durable fix in smoke launch args: explicitly set `cl_renderer=opengl1` for default bring-up tests (keep GL2 only for the dedicated GL2 smoke case) and set `com_abnormalExit=0` to suppress safe-mode dialog paths.

### Scope control

- Phase 1 is not a rewrite.
- The first goal is a reproducible playable Windows build, not architectural cleanup for its own sake.
- Rust/C#, browser support, and Cloudflare Workers are later exploration tracks and must not block basic bring-up.

### MSVC compile fixes applied on 2026-03-17

- **`Q_snprintf` unresolved (cgame, game DLLs):** `bg_lib.c`'s `Q_snprintf` is inside `#ifdef Q3_VM` and is never compiled for native builds. Under GCC, `q_shared.h` maps `Q_snprintf → snprintf` via macro. The MSVC block lacked this macro. Fix: added `#define Q_snprintf snprintf` to the MSVC block in `src/qcommon/q_shared.h`.

- **`__asm__` in `ftola.c` / `snapvector.c`:** These files use GCC AT&T inline assembly. MSVC does not support `__asm__` on x64. Fix: wrapped GCC asm in `#ifndef _MSC_VER`; added MSVC paths using plain C (`(long)f`, `(float)(int)vec[i]`) — correct on x64 where SSE2 is always available.

- **`TIMECAPS` / `MMSYSERR_NOERROR` undeclared in `sys_win32.c`:** `WIN32_LEAN_AND_MEAN` (set globally in CMakeLists.txt) suppresses `<mmsystem.h>` inside `<windows.h>`. Fix: added `#include <mmsystem.h>` explicitly after `<windows.h>` in `src/sys/sys_win32.c`. `winmm` was already linked.

- **`mdct_lookup` redefinition (opus vs vorbis):** `libvorbis-1.3.4/lib` appeared before `opus-1.1/celt` in the global include paths. When opus source files did `#include "mdct.h"`, the compiler found vorbis's version first; then celt's own `mdct.h` was included via the internal celt path, causing the redefinition. Fix: swapped order in `CMakeLists.txt` so `opus-1.1/celt` comes before `libvorbis-1.3.4/lib`. Vorbis source files find their own `mdct.h` via same-directory lookup.

- **`misc/tremulous.ico` not found by RC:** `win_resource.rc` used a path relative to the repo root (`misc/tremulous.ico`), but the RC compiler resolves paths relative to the `.rc` file's directory (`src/sys/`). Fix: changed to `../../misc/tremulous.ico` in `src/sys/win_resource.rc`.

- **`qvmcall64` unresolved (client, dedicated):** The x64 JIT entry point is in `src/asm/vm_x86_64.asm` (MASM), which was never added to the CMake build. Fix: added `ASM_MASM` to `project()` languages in `CMakeLists.txt`; added `vm_x86_64.asm` to `client_platform` and `dedicated_platform` in `cmake/QuackulousSources.cmake`; added `idx64` compile definition to both targets (required by the `#if defined(_MSC_VER) && defined(idx64)` guard in `vm_x86.c`).

### QVM vs native DLL loading priority (discovered 2026-03-17)

- `FS_FindVM` iterates `fs_searchpaths` in priority order: pk3 pack files come **before** raw directories.
- `vms-1.1.0.pk3` contains `vm/ui.qvm`, `vm/cgame.qvm`, `vm/qagame.qvm`. These are found by `FS_FindVM` before the native DLLs in `base/`, even when `enableDll = qtrue`.
- Result: the engine loads the Tremulous 1.1.0 QVM bytecode instead of the freshly-compiled native DLL.
- The x64 JIT (`vm_x86.c` + `vm_x86_64.asm`) compiled the QVM successfully but it crashed at `UI_INIT` with `Q_strncpyz: destsize < 1`. Root cause not yet fully diagnosed — suspected x64 argument sign-extension issue in `DoSyscall` (`data[index]` read as `int`, signed-extended to `intptr_t`), or a pre-existing QVM bug triggered by the x64 execution environment.
- **Partial fix applied:** `FS_FindVM` in `src/qcommon/files.c` now does a DLL-first pass over all directories before falling back to QVM search from packs (when `enableDll` and `!fs_numServerPaks`). This makes native DLLs win over pk3-embedded QVMs in offline/development mode.
- **Known remaining work:** The x64 JIT path (`DoSyscall` idx64 branch) may need its own fix for pure-server mode where native DLLs are prohibited and QVM must be used. Track as a separate backlog item.

### Native DLL smoke path

- The default `vm_ui`, `vm_cgame`, and `vm_game` cvars still prefer compiled/QVM mode, so local development and smoke coverage must explicitly set them to `0` to force the native DLL path.
- The new startup smoke test uses that native-DLL mode plus a local `map tremor` launch to validate client boot, staged asset discovery, and local client/server bring-up in one run.
- The VS Code debug launch now follows the same path: [.vscode/launch.json](/c:/dev/quackulous/.vscode/launch.json) pins `fs_basepath` and `fs_homepath` to the staged runtime directory and forces `vm_ui=0`, `vm_cgame=0`, and `vm_game=0`.
- Module-level bring-up coverage now lives in [scripts/client-module-smoke.ps1](/c:/dev/quackulous/scripts/client-module-smoke.ps1) and runs three isolated client launches for renderer, filesystem/network, and audio bootstrap. Each run uses a unique `fs_homepath` under `stage/<Config>/testhome/<module>/` so log files and `tremulous.pid` do not collide across tests.
- [scripts/startup-smoke.ps1](/c:/dev/quackulous/scripts/startup-smoke.ps1) now accepts `-Renderer opengl2`, which makes it usable for full local-gameplay GL2 bring-up instead of only the default renderer path.
- GL2 bootstrap coverage is now a first-class CTest smoke entry: `client_renderer_opengl2_bootstrap` invokes `scripts/client-module-smoke.ps1 -Module renderer-opengl2` (which sets `+set cl_renderer opengl2`) and is included by `ctest --preset windows-msvc-debug-smoke`.
- M7 first pass (core-profile prep): `src/renderergl2/tr_extensions.c` now loads key GL2 entry points by trying core symbol names first (e.g., `glUniform*`, `glBindAttribLocation`, `glBufferData`) and then ARB names as fallback. For shader-object APIs that differ between ARB and core (`DeleteObject`, `GetObjectParameteriv`, `GetInfoLog`, `GetAttachedObjects`), compatibility shims were added so existing `qgl*ARB` call sites continue to run while core symbols are used underneath when ARB symbols are missing.
- M7 call-site step: `src/renderergl2/tr_glsl.c` now requests core shader enums/status constants (`GL_VERTEX_SHADER`, `GL_FRAGMENT_SHADER`, `GL_COMPILE_STATUS`, `GL_LINK_STATUS`, `GL_VALIDATE_STATUS`, `GL_ACTIVE_UNIFORMS`, `GL_INFO_LOG_LENGTH`, `GL_SHADER_SOURCE_LENGTH`) while preserving `qgl*ARB` wrapper usage. Important pitfall: ARB and core enum values can be numerically identical, so compatibility mapping code must avoid duplicate `case` labels in `switch`; use `if`/`else` checks instead.
- M7 core-profile bring-up: in OpenGL 3.3 core contexts, `glGetString(GL_EXTENSIONS)` can return `NULL`; relying on that string causes `Q_strncpyz: NULL src` during renderer init. Durable fix in `src/sdl/sdl_glimp.c`: populate `glConfig.extensions_string` from `glGetStringi(GL_EXTENSIONS, i)` using `GL_NUM_EXTENSIONS` when legacy extension string is unavailable.
- GLSL version query should be treated as nullable during early bring-up or strict drivers. `src/renderergl2/tr_extensions.c` now validates `qglGetString(GL_SHADING_LANGUAGE_VERSION[_ARB])` before copying so failures report explicit fatal errors instead of indirect string-copy crashes.
- M8 quality-default first pass (post-GL2 core stabilization): raised default renderer quality knobs in init cvars and validated with smoke. Defaults now: `r_ext_texture_filter_anisotropic=1`, `r_ext_max_anisotropy=8`, `r_ext_multisample=2` (set in both GL1/GL2 init to ensure first-run consistency), and `r_shadowMapSize=2048` (GL2). `ctest --preset windows-msvc-debug-smoke` remained green (7/7).
- Display regression coverage now includes a GL2 ultrawide windowed path: `scripts/client-module-smoke.ps1` accepts `-CustomWidth`, `-CustomHeight`, and `-Fullscreen`, sets `r_mode=-1` with custom dimensions, and asserts the renderer mode marker (`MODE: -1, <w> x <h> windowed|fullscreen`) from `qconsole.log`. `client_display_ultrawide_windowed_opengl2` currently runs `3440x1440` windowed in smoke (`ctest --preset windows-msvc-debug-smoke`: 8/8 pass).
- Fullscreen mode can override requested `r_customwidth/r_customheight` and use desktop dimensions while still reporting `r_mode=-1`; strict width/height assertions are brittle for fullscreen smoke. Durable fix: `scripts/client-module-smoke.ps1` supports `-ModeRegex` so tests can assert fullscreen mode semantics (`MODE: -1, [0-9]+ x [0-9]+ fullscreen`) without hard-coding desktop resolution. `client_display_fullscreen_opengl2` now runs in smoke and the suite passes 9/9.

### Defensive null guards in syscall handlers (added 2026-03-17)

- `VM_ArgPtr` explicitly returns `NULL` when `intValue == 0` or `currentVM == NULL` (with comment: "currentVM is missing on reconnect").
- `GetClientState`, `CL_GetGlconfig` in `src/client/cl_ui.c` and `CL_GetGameState`, `CL_GetGlconfig` in `src/client/cl_cgame.c` had no null guards — if `VMA(1)` returned NULL (QVM null pointer or reconnect race), these would crash on a write.
- Fix: added `if (!state/config/gs) return;` guards to all four functions.

### Visual Studio version support

- The bootstrap script and CMakePresets.json now support both VS 17 (2022) and VS 18 (2026).
- `Get-VisualStudioInstance` queries vswhere with `[17.0,19.0)` and picks the latest install.
- `Get-CMakeGenerator` maps major version → generator name (`Visual Studio 17 2022` / `Visual Studio 18 2026`).
- `vswhere.exe` lives at `C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe` (not x64 Program Files).
- CMakePresets.json default preset uses VS 18 2026; `-vs2022` variants are available for VS 2022.

### Graphics modernization — renderer architecture (2026-03-28)

- The codebase has two renderer DLLs: `renderer_opengl1_x86_64.dll` (fixed-function, default) and `renderer_opengl2_x86_64.dll` (GLSL, FBO, HDR, SSAO, normal/specular mapping, shadow maps — ~90% implemented).
- GL2 was gated by `QUACK_BUILD_RENDERER_OPENGL2=OFF`. This has been flipped to ON so it builds by default.
- `sdl_glimp.c` is compiled into **each renderer DLL separately** (it is in `renderer_platform` source list, not the client). This means OpenGL context attributes can be conditioned per-renderer via compile defines.
- A `RENDERER_OPENGL2` compile define was added to the GL2 target so `sdl_glimp.c` can branch on it.
- GL2 renderer currently requests OpenGL 2.0 compatibility profile. Upgrading to 3.3 core requires replacing all ARB extension suffix names (e.g., `qglCreateShaderObjectARB`) with core equivalents — tracked as M2.
- No hardcoded resolution limits exist in the codebase. Ultrawide (3440×1440, 21:9) is automatically handled by SDL2 mode enumeration and `glConfig.windowAspect`.
- The cgame uses **Hor+ FOV scaling**: `fov_x = 2 * atan2(refdef.width, refdef.height / tan(fov_y/2))`. Wider displays correctly get wider horizontal FOV with no code changes needed.
- The GL2 MSVC compile risk items identified by scan:
  - `tr_public.h` `__attribute__` uses — neutralized by `q_shared.h` being included first in every GL2 TU.
  - `__frsqrte` PowerPC intrinsic in `tr_surface.c` — inside `#if 0`, never compiled.
  - No other MSVC blockers found in scan. Actual build needed to confirm.

## Decision log

### 2026-03-28

- Enabled GL2 renderer by default (was OFF). Rationale: Phase 1 build stability is confirmed; GL2 is the correct renderer for modern GPU hardware and is the prerequisite for all future graphics quality work.
- OpenGL context version: set GL2 to 2.0 compat (not 3.3 core) for now to avoid breaking the existing ARB-named extension loading system. Core profile upgrade is a separate tracked task (M2).
- GL2 build fix (2026-03-28): `renderer_dlopen_common` in `cmake/QuackulousSources.cmake` originally listed `src/renderergl1/tr_subs.c` explicitly. The GL2 glob (`src/renderergl2/*.c`) also pulls in `src/renderergl2/tr_subs.c`, causing LNK2005 duplicate-symbol errors for `Com_Error` and `Com_Printf`. Fix: removed `tr_subs.c` from `renderer_dlopen_common` and added it explicitly only to `renderer_gl1_sources`; GL2 gets it via the glob.
- `bootstrap-windows.ps1` was passing `-DQUACK_BUILD_RENDERER_OPENGL2=OFF`, overriding the `ON` default in CMakeLists.txt. Changed to `=ON` so the bootstrap script actually builds GL2.
- OpenAL staging (2026-03-28): The sound system uses `USE_OPENAL_DLOPEN` (LoadLibrary at runtime), so `OpenAL32.dll` is invisible to CMake's `TARGET_RUNTIME_DLLS`. Fix: added `openal-soft:x64-windows` to vcpkg install and a POST_BUILD copy command in CMakeLists.txt that copies `OpenAL32.dll` from `${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/bin` (Debug) or `.../bin` (Release) to the stage directory.

### 2026-03-16

- Chosen first-class platform: Windows + MSVC.
- Chosen modernization strategy: incremental hardening.
- Chosen first milestone: playable client build.
- Chosen tracking split:
  - [BACKLOG.md](/c:/dev/quackulous/BACKLOG.md) for the queue,
  - [PROGRESS.md](/c:/dev/quackulous/PROGRESS.md) for current status,
  - [LEARNINGS.md](/c:/dev/quackulous/LEARNINGS.md) for durable knowledge.

- **2026-07-01 MSVC Warnings Burn Down**: Investigated global /wd* suppressions in CMakeLists.txt. We successfully removed the following 10 suppressions because they currently have zero instances in the codebase on /W3: /wd4018, /wd4028, /wd4047, /wd4090, /wd4101, /wd4133, /wd4311, /wd4312, /wd4477, and most notably /wd4013 (undefined function). Restoring /wd4013 as a warning is a critical win because it now catches implicit int declarations for undeclared functions (like missing extern function pointers), directly preventing pointer-as-code DEP crashes during refactoring.

- **2026-07-08 GitHub-hosted Windows smoke scope**: `client_version` and `runtime_layout` are appropriate for hosted CI. Full SDL/OpenGL client launch tests (`client_startup_smoke`, renderer/module bootstraps, and display smoke tests) require an interactive graphics/runtime session and can hang on GitHub-hosted Windows runners without producing `qconsole.log`. Keep those tests labeled `interactive`; run them locally with the normal smoke preset, and exclude them from hosted CI with `ctest ... -L smoke -LE interactive`.

- **Headless Console Subsystem Bug**: The Windows console subsystem (`src/sys/con_win32.c`) crashes on exit if `CON_Init` fails or has not been called. `GetStdHandle` and `GetConsoleScreenBufferInfo` fail when standard output is redirected (e.g. running from `ctest` or redirecting to a file). We patched `CON_Shutdown` to aggressively check that the console output handle is valid and the screen buffer info query succeeds before invoking console win32 APIs.

- **2026-08-13 MSVC Warning Burn-Down & Prototype Cleanup**:
  - Removed `/wd4113` (function pointer mismatch) and `/wd4244` (conversion / data loss) from global compiler flags in `CMakeLists.txt`.
  - Fixed OpenGL extension function pointer declaration mismatch in `src/renderercommon/qgl.h` and `src/renderergl2/tr_extensions.c` by using `PFNGLMULTIDRAWARRAYSEXTPROC` and `PFNGLMULTIDRAWELEMENTSEXTPROC` prototype definitions.
  - Fixed `ptrdiff_t` pointer subtraction warning (`C4244`) in `src/opus-1.1/src/repacketizer.c` with explicit `(int)(ptr - data)` cast.
  - Rebuilt all targets and verified zero compiler warnings across client, dedicated server, renderers, UI, game, and cgame.
  - Fixed `scripts/multiplayer-smoke.ps1` to clean up stale `$serverHomeRoot\tremulous.pid` and `$clientHomeRoot\tremulous.pid` before process launch so aborted test runs never leave PID files that trigger interactive safe-mode dialogs.

- **2026-08-13 AI Navigation & Asymmetric A\* Pathfinding System**:
  - Implemented graph data structure `bot_nav_graph_t` supporting up to 2048 waypoints and 8 neighbors per node with distance caching and bitflags (`WPF_GROUND`, `WPF_JUMP`, `WPF_LADDER`, `WPF_DOOR`, `WPF_WALL`, `WPF_HUMAN_BASE`, `WPF_ALIEN_BASE`, `WPF_FLANK`).
  - Added level startup auto-generation in `NAV_AutoGenerate`: extracts seed locations from `team_human_spawn`, `team_alien_spawn`, `info_player_deathmatch`, and `func_door`, traces to floor level, inserts midpoint bridge nodes, and runs hull visibility traces (`trap_Trace`) with `MASK_PLAYERSOLID` to autolink nodes.
  - Built `.wpt` disk reader and writer in `src/game/g_nav.c` to load hand-tuned or saved navigation graphs from `maps/<mapname>.wpt`.
  - Added in-game console commands (`/nav_add`, `/nav_del`, `/nav_link`, `/nav_autolink`, `/nav_save`, `/nav_load`, `/nav_stats`) for runtime graph tuning.
  - Integrated team-asymmetric A\* pathfinding into `src/game/g_bot.c`: Aliens favor wall climbs and flanks, while humans stick to ground paths; bots target opposing players and key structures (Overmind/Reactor), execute combat strafing and pounces, use line-of-sight path shortcutting, and use stuck detection with jump/direction recovery.



- **2026-09-19 D1: zlib moved from vendored 1.2.3 to vcpkg (1.3.1)**:
  - The in-tree `src/zlib/` was zlib 1.2.3 (2005), inflate-only, with no version in the directory name, so it was easy to miss in dependency audits. It unpacks pk3 files that servers can push via autodownload, which made it the highest-exposure vendored library.
  - Switch was mechanical because `src/qcommon/unzip.h` and `ioapi.c` already include `<zlib.h>` when `USE_LOCAL_HEADERS` is off (the default). CMake now does `find_package(ZLIB REQUIRED)` and links `ZLIB::ZLIB` into `quackulous-client` and `quackulous-dedicated`; the `src/zlib` include dir, the `QUACK_USE_INTERNAL_ZLIB` option, and the `NO_GZIP` define were removed along with the sources.
  - The minizip pieces (`src/qcommon/unzip.c`, `ioapi.c`, minizip 1.01e) are engine code, not zlib, and stay in-tree. `NOUNCRYPT` is defined, so the `get_crc_table()` pointer-type change in newer zlib never compiles.
  - vcpkg's `x64-windows` triplet is dynamic: the DLL is `zlibd1.dll` in Debug and `zlib1.dll` in Release. It is staged through `TARGET_RUNTIME_DLLS`, which required adding `quackulous_copy_runtime_dlls(quackulous-dedicated)` so a server-only build also gets the DLL. `scripts/smoke-runtime.ps1` accepts either name.
  - Pattern for D2..D5 (opus, jpeg-turbo, curl, ogg/vorbis): add the port to the install line in both `scripts/bootstrap-windows.ps1` and `.github/workflows/windows-msvc.yml`, `find_package` + link the imported target, drop the include dir and the `QUACK_USE_INTERNAL_*` option, delete the vendored directory, rebuild, run the smoke preset.

- **2026-11-21 Phase D completion (D2–D7) & `vcpkg.json` manifest mode**:
  - Added root [vcpkg.json](/c:/dev/quackulous/vcpkg.json) pinning `curl`, `libjpeg-turbo`, `libogg`, `libvorbis`, `openal-soft`, `opus`, `opusfile`, `sdl2`, and `zlib` at `.tools/vcpkg` baseline `4b77da7fed37817f124936239197833469f1b9a8`. In manifest mode, vcpkg rejects classic `vcpkg install <pkg>` CLI commands and installs automatically during CMake configure into `<binaryDir>/vcpkg_installed/<triplet>/` (with `-DVCPKG_TARGET_TRIPLET=x64-windows` passed explicitly). `scripts/bootstrap-windows.ps1` now resets stale build trees when `vcpkg.json` exists alongside `VCPKG_MANIFEST_MODE:BOOL=OFF`, and checks `$LASTEXITCODE` after CMake configure and build so MSBuild failures are never masked.
  - **Opus / OpusFile / Ogg / Vorbis**: `Opus::opus` (`opus.dll`) exports both `include` and `include/opus`; `OpusFile::opusfile` is static-only (`ONLY_STATIC_LIBRARY`) and links `Ogg::ogg` (`ogg.dll`) + `Opus::opus`. `OPUS_BUILD` must **not** be defined on `quackulous-client` when linking external `Opus::opus` so DLL import decorations remain intact. `Vorbis::vorbisfile` is wired when `QUACK_USE_CODEC_VORBIS=ON`.
  - **libjpeg-turbo**: `JPEG::JPEG` (`jpeg62.dll`) exports `MEM_SRCDST_SUPPORTED=1` and defines `boolean` as `unsigned char` under `_WIN32` guarded by `#ifndef __RPCNDR_H__` + `#define HAVE_BOOLEAN`, matching `<rpcndr.h>` ABI with zero redefinition or ABI issues in `src/renderercommon/tr_image_jpg.c`.
  - **libcurl**: Changed `QUACK_USE_CURL_DLOPEN` default to `OFF` on Windows so `quackulous-client` links `CURL::libcurl` directly (`libcurl-d.dll` in Debug, `libcurl.dll` in Release) instead of looking for an unstaged `libcurl-4.dll`. Removed the dead `../libcurl-7.35.0/curl/curl.h` include branch from `src/client/cl_curl.h`.
  - **`TARGET_RUNTIME_DLLS` vs `VCPKG_APPLOCAL_DEPS`**: CMake's `FindZLIB` and `FindJPEG` create `UNKNOWN IMPORTED` targets pointing to `.lib` files rather than `SHARED IMPORTED` DLL targets, so `$<TARGET_RUNTIME_DLLS:quackulous-dedicated>` evaluates to empty (causing `cmake -E copy_if_different <empty> <dir>` to fail with `MSB3073`) and `jpeg62.dll` is omitted from `$<TARGET_RUNTIME_DLLS:quackulous-renderer-opengl*>`. Guarding `quackulous_copy_runtime_dlls` with `$<$<BOOL:$<TARGET_RUNTIME_DLLS:${target}>>:...>` avoids the empty command failure while `VCPKG_APPLOCAL_DEPS=ON` (`applocal.ps1`) stages `zlibd1.dll`/`zlib1.dll` and `jpeg62.dll`.
  - **Dead trees & deferred header shadowing**: Deleted `src/opus-1.1/`, `src/opusfile-0.5/`, `src/libogg-1.3.1/`, `src/libvorbis-1.3.4/`, `src/jpeg-8c/`, `src/libcurl-7.35.0/`, `src/libspeex/`, and `src/SDL12/`. Note that `src/SDL2/include` (2.0.3) and `src/AL/` remain in `QUACK_COMMON_INCLUDE_DIRS` ahead of vcpkg's SDL2 (2.32.10) and OpenAL-Soft (1.25.1) headers; removing `src/SDL2/include` is left as a separate follow-up so `SDL_opengl.h` header diffs are verified independently.
  - **Display smoke cvar fix (`scripts/client-module-smoke.ps1`)**: Quackulous uses `r_width` and `r_height` in `src/sdl/sdl_glimp.c` and `src/renderergl2/tr_init.c` — not `r_customwidth`/`r_customheight`. The earlier M9/M10 ultrawide windowed test only matched `3440 x 1440` by coincidence on a native 3440×1440 100%-DPI monitor when `GLimp_SetMode` fell back to `desktopMode`; on a 5120×2160 display at 150% DPI scaling (`3413x1440` logical bounds), `r_customwidth`/`r_customheight` were ignored and `GLimp_SetMode` set `3413 x 1440`. Passing `r_width` and `r_height` explicitly (including `0`/`0` defaults to prevent `autogen.cfg` leakage across runs) fixes the smoke assertion across DPI scalings.

- **2026-11-22 Phase D header hygiene (`src/SDL2/`, `src/AL/`) & Phase 3 AI Bots (`Class Selection & Progression`)**:
  - **Shadowed `src/SDL2/` and `src/AL/` cleanup**: Removed `QUACK_USE_LOCAL_HEADERS`, deleted `src/SDL2/` (2.0.3) and `src/AL/`, and removed the dead `#ifdef USE_LOCAL_HEADERS` branch in `src/client/qal.h`. `CMakeLists.txt` now invokes `find_package(OpenAL CONFIG REQUIRED)` and adds `$<TARGET_PROPERTY:OpenAL::OpenAL,INTERFACE_INCLUDE_DIRECTORIES>` to `quackulous-client` when `QUACK_USE_OPENAL_DLOPEN=ON` (linking `OpenAL::OpenAL` directly when OFF). Both Debug and Release compile cleanly with 0 warnings against vcpkg SDL2 (`2.32.10`) and OpenAL-Soft (`1.25.1`).
  - **Bot `usercmd_t.angles` must subtract `ps.delta_angles`**: `PM_UpdateViewAngles` (`src/game/bg_pmove.c`) computes `temp[i] = cmd->angles[i] + ps->delta_angles[i]` for `PITCH`/`YAW` (`temp` is `short[3]`) while keeping `cmd->angles[ROLL] == 0` (cgame asserts `cmd->angles[ROLL] == 0`). `ClientSpawn` initializes non-zero `ps.delta_angles` from spawn yaw via `G_SetClientViewAngle`. Bots in `src/game/g_bot.c` previously wrote `ANGLE2SHORT(angles[i])` without subtracting `client->ps.delta_angles[i]`, rotating all aiming and movement off-target. Durable fix: centralize via `Bot_SetCmdAngles`, subtracting `client->ps.delta_angles[PITCH/YAW]` and keeping `ROLL = 0`.
  - **Tremulous bot spawn queue, target LOS, and Dretch flee threshold**: Spectators sit in `SPECTATOR_LOCKED` / `PM_FREEZE` until added via `G_PushSpawnQueue` (setting `pers.classSelection` / `pers.humanItemSelection`), and dead bots (`PM_DEAD`) must wait passively for `ClientEndFrame` -> `respawn()` rather than spamming `BUTTON_ATTACK`. In `Bot_FindTarget`, `hasLineOfSight` must be evaluated per best candidate (for structures as well as players) rather than leaking across iterations. Dretches have `25` max HP, so fleeing when `STAT_HEALTH <= 25` kept every Dretch permanently fleeing; gate flee on `STAT_MAX_HEALTH > 30 && STAT_HEALTH * 4 <= STAT_MAX_HEALTH`.
  - **`NAV_AutoGenerate` brush doors, buildable offsets, and Q3 macro pitfall**: Brush `func_door` entities have `(0,0,0)` `r.currentOrigin`/`s.origin` and must fall back to `0.5 * (r.absmin + r.absmax)`. Solid base buildables (`team_human_armoury`, `team_human_reactor`, `team_alien_overmind`) must be seeded at a `72.0f` horizontal offset outside their solid bbox (testing `forward` plus cardinal axes with `ENTITYNUM_NONE` / `MASK_PLAYERSOLID`) so `NAV_AutoLink` connects them while keeping Armoury nodes inside the `100`-unit `G_BuildableRange` buy box (`26` waypoints / `19` connections on `tremor`). Important C pitfall: `VectorSet` and `VectorCopy` in `src/qcommon/q_shared.h` expand arguments 3 times — never pass `index++` to them.
  - **Shared progression helpers & bot smoke test**: Extracted `G_TryEvolveClass`, `G_TryBuyWeapon`, `G_TryBuyUpgrade`, `G_TrySellWeapon`, and `G_TrySellUpgrade` in `src/game/g_cmds.c` (suppressing client UI prints/menus when `SVF_BOT` is set) so players and bots share authoritative cost/stage/room/power rules. Added headless `scripts/bot-progression-smoke.ps1` (`server_bot_progression_smoke` CTest) to assert both `Bot .* evolved to ` and `Bot .* bought ` on `tremor`.

- **2026-12-22 vcpkg baseline bump (`openal-soft@1.25.2#1`), `zlib@1.4` DLL rename, and `OpenAL32.dll` transitive staging**:
  - **MSVC 14.52 CI failure on `openal-soft@1.25.1`**: GitHub's `windows-2025-vs2026` runner (MSVC `14.52.37025`) failed `openal-soft@1.25.1` with `alc/alc.cpp(1764): error C3889` (`std::views::transform(&...::operator*)`). Upstream `microsoft/vcpkg` fixed this in `openal-soft@1.25.2#1` (backporting `kcat/openal-soft@7f9c6de`). Bumped `vcpkg.json` `builtin-baseline` to `0cd8f102740ded67d1f23db399054666f3b95c90`, and updated `scripts/bootstrap-windows.ps1` to fast-forward `.tools/vcpkg` (and re-bootstrap `vcpkg.exe`) when the pinned baseline commit is missing locally.
  - **`zlib@1.4` DLL naming**: vcpkg's `zlib@1.4` (`x64-windows`) renamed the runtime DLLs from `zlibd1.dll` / `zlib1.dll` to `libzd.dll` / `libz.dll`; `scripts/smoke-runtime.ps1` was updated to match.
  - **`OpenAL32.dll` requires `fmtd.dll` / `fmt.dll` at runtime**: Because `OpenAL::OpenAL` is loaded via `LoadLibrary` (`USE_OPENAL_DLOPEN`) instead of linked directly, `TARGET_RUNTIME_DLLS` never sees `OpenAL32.dll` or its shared `fmt::fmt` dependency (`fmtd.dll` in Debug, `fmt.dll` in Release), causing `ERROR_MOD_NOT_FOUND` (`0x8007007E`) whenever `+set s_useOpenAL 1` is enabled. `CMakeLists.txt` now stages `$<TARGET_FILE:OpenAL::OpenAL>` plus `$<TARGET_FILE:fmt::fmt>` (when `fmt::fmt` is a `SHARED_LIBRARY`), `scripts/smoke-runtime.ps1` verifies `OpenAL32.dll` actually loads via `LoadLibraryExW` (`LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS`, compatible with Windows PowerShell 5.1 and `pwsh`), and `client_audio_openal_bootstrap` (`scripts/client-module-smoke.ps1 -Module audio-openal`) exercises full OpenAL init (`s_useOpenAL=1`). Note that the OpenAL backend logs `Sound initialization successful.` rather than the SDL DMA backend's `Sound memory manager started`.

- **2027-01-01 Phase M-P0 visual unblockers (`P0.1–P0.4`)**:
  - **GLSL fallback regeneration requires `CMAKE_CONFIGURE_DEPENDS`**: `quackulous_generate_glsl_fallback` in `CMakeLists.txt` reads `.glsl` files with `file(READ ...)` at configure time; without `set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${shader_path}")`, editing `.glsl` files will silently fail to regenerate `generated/renderergl2/glsl/*.c` during incremental builds.
  - **OpenGL 3.3 Core Profile `GL_ALPHA_TEST` -> `u_AlphaTest`**: `qglEnable(GL_ALPHA_TEST)` and `qglAlphaFunc` are removed in Core Profile and silently fail to discard fragments. Alpha-testing is now enforced in `generic_fp.glsl`, `lightall_fp.glsl`, and `dlight_fp.glsl` via `UNIFORM_ALPHATEST` (`0`=off, `1`=`> 0.0`, `2`=`< 0.5`, `3`=`>= 0.5`), including during `backEnd.depthFill` prepasses. `tr.shadowmapDepthShader` (`#define USE_DEPTH`) is compiled separately from `tr.shadowmapShader` for `VPF_SHADOWMAP` pshadow rendering, and `tr.sunShadowFbo[i]` uses depth-only attachments (`qglDrawBuffer(GL_NONE); qglReadBuffer(GL_NONE);`) with zero FBO errors on NVIDIA 3.3 Core (`81` GLSL shaders compiled in `0.06s`).
  - **Widescreen 2D `aspectScale` invariant**: Tremulous's UI/HUD/mouse/WorldToScreen code expects `xscale = vidWidth / 640`, `yscale = vidHeight / 480`, `xoffset = yoffset = 0`, paired with `aspectScale = (640 * vidHeight) / (480 * vidWidth)`. Applying a centered 4:3 pillarbox offset (`xoffset > 0`) on top of `aspectScale` double-squished all 2D elements to 75% width at 16:9 and 55.8% at 21:9. Non-fullscreen popup menus lacking `aspectBias` are now auto-compensated with `ALIGN_CENTER` in `Menu_AspectCompensate`.
  - **Searchpath-first `R_LoadImage` override priority**: Legacy `R_LoadImage` checked the requested extension (e.g. `.tga`/`.jpg`) and `tga -> jpg -> png` order *globally* before checking higher-priority pk3s, completely shadowing all 94 `.png` textures in `z_data-1.1.0-hd.pk3`. Adding `FS_GetFileSearchPathIndex` lets both GL1 and GL2 sort candidates by `(searchRank, tieRank)` so higher-priority packs/loose files win regardless of extension (while preserving `.dds` > exact ext > loader order within the same searchpath). Note: `R_FindImageFile` caches by exact requested string, so `textures/foo/bar` and `textures/foo/bar.tga` can both appear in `imagelist` (pre-existing ioq3 behavior; candidate for future cache canonicalization).

- **2027-01-01 Phase M-P1 lighting, bloom, atmospheric fog, FreeType, and GL2 UI (`P1.1–P1.3`)**:
  - **Linear sRGB + HDR Bloom + pre-transparent SSAO**: `IMGFLAG_SRGB` now selects `GL_SRGB8_ALPHA8_EXT` (or compressed sRGB BPTC/S3TC) for 3D diffuse/sky/animMap textures (`lightmapIndex != LIGHTMAP_2D`), keeping normal/specular/lightmap/2D/font textures linear. `lightall_vp/fp.glsl` and `calclevels4x_fp.glsl` operate in linear HDR (`tr.renderImage`), `RB_Bloom` runs a 5-mip Jimenez 13-tap + Karis prefilter downsample and 9-tap tent upsample, `tonemap_fp.glsl` adds bloom before Uncharted 2 filmic tonemapping and applies `pow(1/2.2)` sRGB output. SSAO is now computed with resolution-independent world-space UV scale (`viewInfo.zw`) and multiplied into ambient lighting inside `lightall_fp.glsl` (`TB_SSAOMAP`) instead of darkening the skybox and glowing particles in `RB_PostProcess`. Note: `ui/assets/title.tga` still receives `sRGBA` because it is registered with `LIGHTMAP_NONE` rather than `LIGHTMAP_2D`.
  - **FreeType via vcpkg (`freetype@2.15.0`) + HiDPI `1024x1024` atlases**: `vcpkg` builds `freetype` cleanly at baseline `0cd8f102740ded67d1f23db399054666f3b95c90` under MSVC 14.51 (staging `freetyped.dll`/`freetype.dll` plus `bz2`/`libpng16`/`brotli`). `tr_font.c` is shared across both renderers and uses `Com_Clamp` (not `CLAMP`, which is GL2-local). `assets/fonts/default.ttf` bundles SIL OFL `Rajdhani-SemiBold.ttf`, rendered at `dpi = 72 * clamp(vidHeight / 480, 1, 3)` (`dpi=216` at 1440p) with exact virtual layout metrics preserved via `glyphScale = (72/dpi) * (48/pointSize)`.
  - **`NUM_TEXTURE_BUNDLES` and `glDsaState.textures[]`**: Bumping `NUM_TEXTURE_BUNDLES` from `7` to `8` for `TB_SSAOMAP = 7` automatically resizes `glDsaState.textures[NUM_TEXTURE_BUNDLES]` in `tr_dsa.c`. `TB_BLOOMMAP` safely aliases `TB_NORMALMAP = 2` since `tonemapShader` does not sample normal maps.

- **2027-01-01 Phase M-P2 PBR ORM, soft particles, VFX, and HUD feedback (`P2.1–P2.3`)**:
  - **ORM packing & `stage/<Config>/base/autogen.cfg` gotcha**: `r_pbr 1` now uses standard 3-channel ORM (`R=AO, G=Roughness, B=Metallic`) with safe matte-dielectric defaults `(1.0, 1.0 - r_baseGloss, 0.0, 1.0)` and suffix/collision guards against `_n`/`_s`/`_h`/`_orm` and stock `evil6_*_s.tga`. `scripts/generate-pbr-pack.py` generates `202` calibrated material pairs (`404` maps) into `gamedata/base/z_quackulous-pbr.pk3` (gitignored, copied into `stage/<Config>/base/` on configure). Important runtime gotcha: Quake 3 executes `autogen.cfg` from `fs_basepath/base/` automatically, so a stale `stage/Debug/base/autogen.cfg` left behind by earlier runs silently overrides newly raised `CVAR_ARCHIVE` defaults (e.g. `r_pbr "0"` and `r_parallaxMapping "0"`).
  - **Feedback-loop-free soft particles**: `generic_fp.glsl` (`#define USE_SOFT_PARTICLES`) samples `tr.hdrDepthImage` (never `tr.renderDepthImage`, which is attached directly to `tr.renderFbo` when MSAA is off) on `TB_SSAOMAP`, gated per-draw via `u_ViewInfo.z > 0.0` so 2D UI, skyboxes, and opaque geometry are untouched.
  - **Tremulous `cgame` gibbing**: Unlike base Quake 3, Tremulous `cgame` has no `localEntity_t` / `LE_FRAGMENT` pool; gibs and buildable destruction use Tremulous's particle system (`CG_SpawnNewParticleSystem` with `alienBuildableDestroyedPS` / `humanBuildableDestroyedPS`).

- **2027-01-01 — Native graphics and asset integration**
  - Both renderers must check `REF_API_VERSION` before copying `refimport_t`. Adding `FS_GetFileSearchPathIndex` changed the import layout. A version 8 client can supply a smaller table than version 9 expects.
  - The client and dedicated executable use the same staged asset paths. Parallel MSBuild post-build copies produced an intermittent Windows permission error. The shared `quackulous-runtime-assets` prerequisite runs once and also picks up asset-only edits.
  - The UI can report a loaded menu list even if a nested menu exceeded `MAX_MENUITEMS`. Check the parser diagnostics in addition to the list success message. All tabs count toward the same limit.
  - Use `r_ignoreGLErrors 0` for renderer startup tests. The GL3 core path needs indexed extension queries and cannot call fixed-function color or texture state APIs. GL1 must skip the cloud draw when the sky has no cloud vertices.
  - Keep diffuse sRGB decoding paired with HDR postprocessing and tone mapping. Preserve linear data for normal maps, ORM and half-float reflection probes. The depth copy for SSAO and sprite fading is valid only after the depth prepass.
  - Both IQM paths reserve the last tessellation array slots for sentinels. Remap triangle indices per batch during registration and keep the original vertex numbers for skinning. The stock hand MD3s use torso-driven frames even when no separate gun animation file exists.
  - Embedded deluxemaps interleave color and direction pages. Optional loose PNGs keep the BSP color indices unchanged, including with merged lightmaps. Validate the entire set before uploading. DDS cube faces each store their own mip chain. Reject truncated chains before upload and regenerate only the affected probe.

- **2027-01-01 — Large MD3 surfaces, effects and virtual clients**
  - The MD3 format permits 4,096 vertices and 8,192 triangles per surface. Batch before shader registration to cover both CPU tessellation and static VAOs. Remap the same vertex IDs for every animation frame. GL2 stores expanded vertex data, so the file size alone cannot bound the model allocation.
  - The native renderer's point-light query reads the BSP light grid. Collect cgame light submissions separately, reset on scene clear and submit all particle lights before shading the particles. The existing polygon syscall accepts fans. Quads sharing both edge vertices avoid breaks without a VM API change.
  - Transit starts with both cores and spawns but lacks an Armoury and Acid Tubes. Check the game's `Construct` records to verify placement. Spawn or selection logs alone do not prove construction. Tremor already supplies many early structures.
  - Virtual bots have no peer to acknowledge reliable commands or receive snapshots. Release their slots after game-side disconnect and before restarting the VM. During the initial settling frames a listen server can add bots before its host joins. Keep private slots and one host slot available, and pace quota changes to limit broadcasts to real clients.

### 2027-01-01 — IQM rotations, flame frames and bot tests

- Interpolating skinning matrices can shrink a rotating limb. Blend local rotations along the shorter quaternion arc, accumulate parents and use the resulting joint transform for tags. Multiply by the inverse bind only for skinning. The arc can extend past both endpoint boxes, so blended frames currently use conservative clipping.
- A packed particle definition can shadow a loose file. Matching the complete shader sequence after parsing lets the original effect keep its frame timing. The sheet uses half-texel insets without mipmaps to avoid bleeding between cells.
- The local client drains its command buffer twice per frame. With `fixedtime 25`, allow about 80 wait counts per simulated second. The defense test must allow for both the team order cooldown and the longer alert after the last hit.

### 2027-01-01 — Local hosting and the Windows x64 VM

- A compiled VM store failed with the data base register pointing into the operand stack. A headless game VM reproduced the fault. The generated caller must reserve 32 bytes of Win64 home space after stack alignment before calling DoSyscall. Restoring the saved stack pointer releases that space.
- Pure connections require packaged bytecode even when the profile requests a native UI. The original 1.1 UI then reports a missing ui/menus.txt. An error inside UI_INIT can disconnect and unload the UI. Publish the VM for callbacks only after initialization succeeds.
- The server browser and host menu opt into compact layout before aspect compensation. Transform item rectangles, type sizes and list metrics together so mouse coordinates still match the controls. Leave the full-screen background and other menus unchanged.

### 2027-01-01 - First-person weapon clipping in OpenGL 2

- GL2's four-unit world near plane cuts through the back of the human blaster. The depth range changes how depth is stored after clipping. It cannot recover clipped triangles. Use a near plane of at most one unit for first-person weapon draws, as in GL1, and restore the world projection on every transition and at the end of the pass.
- To reproduce, start a local Transit devmap at 3440 x 1440 with `cg_fovBasis 1`, join humans, spawn with the rifle, then run `itemact blaster`. The bright spawn rings make the gap visible. Compare `r_znear 4` and `r_znear 1` without moving the weapon. The rear housing should remain solid at both values.

### 2027-01-01 - Combat, recovery and renderer regression checks

- The server encodes damage direction in 256 steps per turn. The vector points along the hit. Negate it once and project onto the current view axes for an attacker-relative HUD arc. A pitch/yaw pair of 255 means world damage. A fall may supply a vertical impulse for physics and still have no directional source.
- In the UI, the same row number and list length can survive a change from one weapon to another. Check the command on that row before committing and invalidate a pending double-click when its command changes. Menu actions append console commands. Chain test scripts from the action to read the next snapshot after the server replies.
- The old Overmind can occupy an entity slot well after its replacement is active. Refresh cached core pointers when health reaches zero. A spawn on cooldown still needs protection. Player spawn selection excludes it.
- A rotating joint can carry vertices outside the union of its two frame boxes. Use the blended joint matrices on the bind-space influence boxes. With weights summing to S, bound (S*x, S*y, S*z, S) to include non-unit weight sums. Apply the entity axes before querying world fog.
- GL2 maps roughness to explicit cubemap LOD. Non-mip minification filters can ignore that selection. Keep the HDR probe filter independent of the global texture mode and validate all six faces down to the last 1x1 level.
