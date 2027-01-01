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

## Direct CMake usage

After bootstrap, use the local vcpkg checkout for direct builds. The example uses Visual Studio 2026. With Visual Studio 2022 use `windows-msvc-debug-vs2022` for the configure and build commands.

```powershell
$env:VCPKG_ROOT = (Resolve-Path .tools/vcpkg).Path
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug-smoke
```

Run all tests with `ctest --test-dir build/windows-msvc -C Debug --output-on-failure`. Substitute `Release` after a Release build. Add `-LE interactive` for the headless subset. The interactive tests use isolated home directories and cover native startup, GL1 and GL2, display modes, audio, bots and a client/server handshake. The model and lighting tests generate their own IQM and MD3 meshes, particle definition, direction maps and HDR probes.

## Playing with bots

Start a local map and use the host or dedicated server console. Transit has room for both teams to expand.

```text
map transit
addbot Granger aliens builder
addbot Engineer humans builder
```

Omit `builder` for a combat bot. Use a unique player name and remove a bot with `removebot Engineer`. Only the host or server console can manage bots. Manually added bots last until removal, a map change or a restart. Automatic bots follow `g_bot_count` separately. Set `g_bot_team` to 0 for automatic balancing, 1 for aliens or 2 for humans. Private slots and a local host slot are reserved. Bots count toward team strength and scores. Only players vote and signal readiness between rounds.

Builders use the team's current build points, stage, equipment, placement checks and cooldowns. They look for sites near the base, protect the core and spawn capacity, then add support and defense. Human builders can approach visible damaged buildings with a construction kit. A supplied base can leave a builder idle. For local checks run `ctest --test-dir build/windows-msvc -C Debug -L bots --output-on-failure` with both maps installed.

## Optional materials and lighting

With Python 3.10+, Pillow and NumPy, generate a separate test pack from local textures. Repeat `--map-pk3` for additional maps. The generator also uses `z_data-1.1.0-hd.pk3` if present. It writes normal maps with height in alpha and ORM maps with occlusion, roughness and metallic in RGB.

```powershell
python scripts/generate-pbr-pack.py --map-pk3 gamedata/base/map-tremor-1.1.0.pk3 --output build/tremor-pbr.pk3
```

GL2 accepts optional lighting files relative to `base/` or inside a PK3. The BSP can stay unchanged.

- With `r_deluxeMapping 1`, supply one 8-bit RGB or RGBA PNG per ordinary BSP lightmap in the same row order. For Tremor use 128×128 images named `maps/tremor/dm_0000.png` through `dm_0025.png`. Encode world-space directions in RGB, with (128, 128, 255) pointing up. Embedded direction maps take priority. An incomplete set leaves the original lighting in place.
- For HDR reflections enable `r_cubeMapping 1` and `r_hdr 1` before map load. A minimal `cubemaps/tremor/env.json` is `{"Cubemaps":[{"Name":"hall","Position":[12,30,40],"Radius":1000}]}`. Positions are in world units. Number the DDS files by array order starting at `cubemaps/tremor/000.dds`. Use a DX10 `R16G16B16A16_FLOAT` cube with six square faces (+X, −X, +Y, −Y, +Z, −Z), each with a full mip chain and base size matching `r_cubemapSize` (default 128). GL2 renders missing or rejected probes locally.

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
