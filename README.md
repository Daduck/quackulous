# Quackulous

Quackulous is a Windows-focused fork of [Tremulous](https://github.com/darklegion/tremulous-legacy), an asymmetric multiplayer first-person shooter where humans fight aliens.

Quackulous builds with CMake, MSVC and a pinned vcpkg manifest.

## Current supported path

- Windows
- Visual Studio 2022 or 2026
- MSVC x64
- CMake
- SDL2, FreeType, OpenAL and other native dependencies from [vcpkg.json](vcpkg.json)

The legacy [Makefile](Makefile) and [misc/msvc/tremulous.vcproj](misc/msvc/tremulous.vcproj) remain in the tree for reference, but they are no longer the recommended entrypoint.

## Bootstrap

Install Git and the native C++ toolchain in Visual Studio.

- `Desktop development with C++`
- MSVC build tools for x64/x86
- `C++ CMake tools for Windows`

For a playable build and the interactive tests, copy the PK3 files from your local Tremulous installation into `gamedata/base/`, including `data-1.1.0.pk3` and `map-tremor-1.1.0.pk3`. The builder test also needs `map-transit-1.1.0.pk3`. These files stay outside Git. Run the bootstrap from the repository root.

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\bootstrap-windows.ps1 -Configuration Debug
```

The script selects the installed Visual Studio generator, bootstraps `.tools/vcpkg`, resolves the x64 manifest and builds the requested configuration.

The canonical CMake output directory is `build/windows-msvc`, and the runnable staged layout is `build/windows-msvc/stage/<Config>`.

If you previously configured with a broken toolchain argument and see `CMAKE_TOOLCHAIN_FILE=$toolchain`, rerun the bootstrap script. It now removes that stale CMake cache automatically before reconfiguring.

## Runtime layout

The staged runtime layout is intentionally predictable:

- `stage/<Config>/tremulous.x86_64.exe`
- `stage/<Config>/tremded.x86_64.exe`
- `stage/<Config>/renderer_opengl1_x86_64.dll`
- `stage/<Config>/renderer_opengl2_x86_64.dll` with the default presets
- `stage/<Config>/base/cgamex86_64.dll`
- `stage/<Config>/base/gamex86_64.dll`
- `stage/<Config>/base/uix86_64.dll`
- `stage/<Config>/base/...` copied from [`assets/`](assets)

The client and server share one build step that stages loose assets and local PK3 files. Keep the renderer DLLs with the matching client. The client defaults to OpenGL 2 and falls back to OpenGL 1 if the GL2 DLL is unavailable. Use `+set cl_renderer opengl1` to select GL1 explicitly.

### Launch a local Release game

The Windows client is `build\windows-msvc\stage\Release\tremulous.x86_64.exe`. For local play with the newly built DLLs, use these arguments from the repository root. They keep settings in a separate `play` directory. Existing profiles can still select bytecode from a PK3. A fresh native build now prefers the staged UI and server DLLs.

```powershell
$stage = (Resolve-Path .\build\windows-msvc\stage\Release).Path
& "$stage\tremulous.x86_64.exe" +set fs_basepath $stage +set fs_homepath "$stage\play" +set sv_pure 0 +set vm_ui 0 +set vm_cgame 0 +set vm_game 0
```

Choose **Play > Create server > Match**, select a map and click **Play & host**. This starts a non-pure listen server and sets the profile to use native UI, server and client game modules. It can accept network players. A blank password leaves the match open. **Advanced > Start server** uses the displayed dedicated and pure settings. Pure clients require compatible packaged QVMs. The original 1.1 UI in the stock archive fails to initialize in this mode.

To check the local menu action in an isolated profile, run the following command. Omit `-TestUHD` for a 1280 x 720 window.

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\startup-smoke.ps1 -RuntimeRoot .\build\windows-msvc\stage\Release -Renderer opengl2 -TestHost -TestUHD
```

## Direct CMake usage

After bootstrap, use the local vcpkg checkout for direct builds. The example uses Visual Studio 2026. With Visual Studio 2022 use `windows-msvc-debug-vs2022` for the configure and build commands.

```powershell
$env:VCPKG_ROOT = (Resolve-Path .tools/vcpkg).Path
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug-smoke
```

Run all tests with `ctest --test-dir build/windows-msvc -C Debug --output-on-failure`. Substitute `Release` after a Release build. Add `-LE interactive` for the headless subset. The interactive tests use isolated home directories and cover native startup, GL1 and GL2, display modes, audio, bots and a client/server handshake. The model and lighting tests generate their own IQM and MD3 meshes, particle definition, direction maps and HDR probes.

For focused checks, use a native build with stock Tremor installed. Each game test creates its own profile in the stage's `testhome` directory. Run them one at a time. The equipment test invokes the shipped menu actions from temporary menu copies. The combat test checks the red arc in saved images with the crosshair disabled. Both accept `-Renderer opengl1` or `-Renderer opengl2` and `-Ultrawide` (1720 x 720). The equipment test also accepts `-UHD` (3840 x 2160) in place of `-Ultrawide`.

```powershell
$stage = 'build/windows-msvc/stage/Release'
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/equipment-menu-smoke.ps1 -RuntimeRoot $stage
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/combat-feedback-smoke.ps1 -RuntimeRoot $stage -Ultrawide
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/bot-recovery-smoke.ps1 -RuntimeRoot $stage
```

The recovery test uses two alien builders by default. Add `-HumanTimeout` to destroy the Reactor and check that a human bot guards a spawn, then attacks again when nobody rebuilds.

For CPU checks, `python scripts/test-ui-listbox.py` uses MSVC in a Developer Shell or GCC. The header of `scripts/test-iqm-bounds.c` gives the GCC command for both renderer layouts. `python scripts/test-prefilter-probe.py` requires NumPy.

### In-game menus

Press Esc and choose Teams to switch sides. In the team, equipment, evolution and construction lists, use the arrows or Page Up and Page Down to select a row. Enter confirms a visible selection. If you scroll it out of view, the first Enter brings it back. Tab moves between controls. At the Armoury, move between the available and equipped lists to see the details of the selected item. A double-click acts on one row. Stage and inventory changes update the available choices while the menu is open.

Under HUD, **Damage Direction** (`cg_damageIndicator`) toggles the arc separately from the crosshair and hit markers. The top indicates a hit from ahead and the bottom a hit from behind. The arc follows the source direction as you turn and fades over 0.6 seconds.

## Playing with bots

Start a local map and use the host or dedicated server console. Transit has room for both teams to expand.

```text
map transit
addbot Granger aliens builder
addbot Engineer humans builder
```

Omit `builder` for a combat bot. Use a unique player name and remove a bot with `removebot Engineer`. Only the host or server console can manage bots. Manually added bots last until removal, a map change or a restart. Automatic bots follow `g_bot_count` separately. Set `g_bot_team` to 0 for automatic balancing, 1 for aliens or 2 for humans. Private slots and a local host slot are reserved. Bots count toward team strength and scores. Only players vote and signal readiness between rounds.

Builders use the team's current build points, stage, equipment, placement checks and cooldowns. They look for sites near the base, protect the core and spawn capacity, then add support and defense. Human builders can approach visible damaged buildings with a construction kit. A supplied base can leave a builder idle. For local checks run `ctest --test-dir build/windows-msvc -C Debug -L bots --output-on-failure` with both maps installed.

Use team chat to direct combat bots. Type `bots defend` to guard your base, `bots attack` to push out or `bots auto` to resume automatic play. The equivalent console commands are `say_team bots defend` as a player and `say_team humans bots defend` on a dedicated server. Substitute `aliens` for the other side. Public chat and spectators cannot issue orders.

Each team can change orders once every three seconds. Attack and defense orders last 30 seconds. A hit on the Reactor or Overmind overrides orders for 12 seconds after the last hit. If the core goes down, combat bots guard live spawns until the core returns or the recovery window ends (12 seconds plus the normal core build time). They resume the original order if it is still active. In automatic play, teams with multiple live members regroup for the last six seconds of each 45-second cycle when the core is available. Builders keep their construction and repair role. Set `g_debugBots 1` on the server to log orders, strategy changes and kit repairs.

## Flame animation

When Python 3.9+ and `gamedata/base/data-1.1.0.pk3` are available, the client build packs the 23 stock flame images into `base/gfx/flame/atlas.tga` in the stage directory. This uses only the Python standard library. The source archive stays unchanged. Both renderers use the same frame layout. Missing or invalid sheets fall back to individual shaders. For a mod that replaces the original frames, set `cg_particleFlipbooks 0` before loading the map. Run `python scripts/test-flame-atlas.py` to check packing and fallback with synthetic frames.

## Optional materials and lighting

With Python 3.10+, Pillow and NumPy, generate a separate test pack from local textures. Repeat `--map-pk3` for additional maps. The generator also uses `z_data-1.1.0-hd.pk3` if present. It writes normal maps with height in alpha and ORM maps with occlusion, roughness and metallic in RGB.

```powershell
python scripts/generate-pbr-pack.py --map-pk3 gamedata/base/map-tremor-1.1.0.pk3 --output build/tremor-pbr.pk3
```

GL2 accepts optional lighting files relative to `base/` or inside a PK3. The BSP can stay unchanged.

- With `r_deluxeMapping 1`, supply one 8-bit RGB or RGBA PNG per ordinary BSP lightmap in the same row order. For Tremor use 128×128 images named `maps/tremor/dm_0000.png` through `dm_0025.png`. Encode world-space directions in RGB, with (128, 128, 255) pointing up. Embedded direction maps take priority. An incomplete set leaves the original lighting in place.
- For HDR reflections enable `r_cubeMapping 1` and `r_hdr 1` before map load. A minimal `cubemaps/tremor/env.json` is `{"Cubemaps":[{"Name":"hall","Position":[12,30,40],"Radius":1000}]}`. Positions are in world units. Number the DDS files by array order starting at `cubemaps/tremor/000.dds`. Use a DX10 `R16G16B16A16_FLOAT` cube with six square faces (+X, −X, +Y, −Y, +Z, −Z), each with a full mip chain and base size matching `r_cubemapSize` (default 128). GL2 renders missing or rejected probes locally. Negative or nonfinite RGB values in any HDR mip invalidate the probe.
- To generate the mip chain offline, run `python scripts/prefilter-probe.py input.npy 000.dds --samples 256` with NumPy. Supply a linear floating-point array shaped `(6, size, size, 3)` or `(6, size, size, 4)` in the face order above. Row zero corresponds to OpenGL t=0. Use a power of two from 2 to 2048 and RGB values from 0 to 65504. Alpha is ignored. The default orientation matches the engine lookup directions. Pass `--world` for incoming light indexed by world direction. The base mip preserves the input at half precision. GGX filtering increases roughness with each mip, and GL2 keeps trilinear filtering for these probes even with `r_textureMode GL_LINEAR`.

## Scope of this modernization phase

This phase is intentionally conservative:

- get a native Windows build path in place,
- preserve the legacy runtime architecture,
- make the staged output debuggable and scriptable,
- add CI and smoke validation,
- write down the follow-on backlog before larger refactors or rewrites.

## Project tracking files

- [BACKLOG.md](BACKLOG.md): long-term queue and future work.
- [PROGRESS.md](PROGRESS.md): current execution state, blockers, and next actions.
- [LEARNINGS.md](LEARNINGS.md): durable technical findings and decisions.

Deeper migration work, browser research, and Rust/C# exploration are tracked in [BACKLOG.md](BACKLOG.md), while active status and discovered constraints should be captured in the adjacent tracking files.
