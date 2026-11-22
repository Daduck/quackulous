# Quackulous Memory

## Purpose

- Keep short, durable notes for future agent sessions.
- Prefer facts that change how work should be done over general project history.
- Update this file when a new constraint, trap, workaround, or verified workflow would save time later.

## Working rules

- Treat this as project-specific memory, not a changelog.
- Keep entries brief and actionable.
- If a note belongs in long-term planning, put it in [BACKLOG.md](/c:/dev/quackulous/BACKLOG.md) instead.
- If a note belongs in current execution tracking, put it in [PROGRESS.md](/c:/dev/quackulous/PROGRESS.md) instead.
- If a note is a durable technical finding with fuller context, keep the canonical detail in [LEARNINGS.md](/c:/dev/quackulous/LEARNINGS.md) and leave a short pointer here.

## Current memory

- The supported modernization path is Windows + CMake + Visual Studio 2022/2026 + MSVC x64, with the shared build tree under `build/windows-msvc` and C dependencies managed via root `vcpkg.json` manifest mode (`VCPKG_TARGET_TRIPLET=x64-windows`).
- `scripts/bootstrap-windows.ps1` automatically resets stale classic-mode build trees (`VCPKG_MANIFEST_MODE:BOOL=OFF`) when `vcpkg.json` is present; never run classic `vcpkg install <pkg>` commands now that `vcpkg.json` exists.
- The default smoke preset is `ctest --preset windows-msvc-debug-smoke`; it currently validates all 11 smoke tests (`client_version`, `runtime_layout`, `client_startup_smoke`, `client_renderer_bootstrap`, `client_renderer_opengl2_bootstrap`, `client_display_ultrawide_windowed_opengl2`, `client_display_fullscreen_opengl2`, `client_filesystem_network_bootstrap`, `client_audio_bootstrap`, `server_bot_progression_smoke`, and `integration_multiplayer_handshake`), and `dedicated_version` also passes under the `server` label.
- Bot/navigation pitfalls: `usercmd_t.angles[PITCH/YAW]` must subtract `client->ps.delta_angles` (keeping `ROLL == 0`) because `PM_UpdateViewAngles` adds `ps->delta_angles`; never pass `index++` to multi-evaluation vector macros (`VectorCopy`/`VectorSet`); see `LEARNINGS.md` for details.
- Display sizing in this engine uses `r_width` and `r_height` (not `r_customwidth`/`r_customheight`); `scripts/client-module-smoke.ps1` sets `r_width` and `r_height` explicitly on every run so `autogen.cfg` does not leak custom sizes across tests.
- The startup smoke and the VS Code F5 launch both need native DLL mode: `.vscode/launch.json` now pins `fs_basepath`/`fs_homepath` to `build/windows-msvc/stage/Debug` and forces `vm_ui=0`, `vm_cgame=0`, and `vm_game=0`.
- `FS_FindVM` has a DLL-first pass for offline development, but that alone is not enough because the VM cvars still default to compiled/QVM mode.
- Stale `tremulous.pid` files trigger the engine's `Abnormal Exit` dialog on the next launch and can break automation before `qconsole.log` is created.
- Module and bot smoke tests write logs and pid files under `stage/<Config>/testhome/<module>/` so multiple bring-up checks do not trample the shared staged runtime log state.
- If a future task touches bring-up or test coverage, update this file with any newly verified launch args, logging quirks, or automation hazards.
