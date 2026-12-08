# Changelog

## Unreleased

- Manual-map the overlay by default. The two things that made `LoadLibraryW` necessary are gone: the `thread_local` Present recursion guard is now a `GetCurrentThreadId` comparison over a plain global, and `bs_overlay` builds with `/Zc:threadSafeInit-` so ImGui/backend function-local statics lower to a guard byte instead of loader TLS. The overlay also stopped depending on its own module entry: the root path falls back to the loader's `root.txt` hint when `GetModuleHandleExW(FROM_ADDRESS)` finds no module, and unload exits the worker thread instead of calling `FreeLibraryAndExitThread` on an image the loader never owned. `--loadlib` stays as an explicit fallback.
- Gate the bridge bootstrap on the client env instead of a timer: a microsecond probe of `builtins.genv` runs every 600 ms (3 s floor) and writes `pyexec\ready.txt` only once `genv.space` exists, so the bootstrap never starts while the map is still streaming at 98/99%, with a 120 s fallback and `bridge_log.txt` lines naming which signal armed it. The runtime binds `genv` at tick entry and returns early while it is absent, so a tick registered before login can no longer raise `NameError` on every frame and break the first network handshake. First-tick maintenance (`_install_hooks`, `_install_instance_hooks`, disk scrub, template cache) is stamped from the boot clock with a 2 s warmup instead of all firing on the frame after injection; the ~5 s catalog rebuild now waits for its 120 s interval. Regression tests cover the tick both with a live client env and before one exists.
- Make the Python bridge passive at injection: drop the `story_tick` priming import and the eager `__main__.__dict__` lookup, resolve the dict lazily on the first submitted script, and keep bootstrap retries off until a script is actually submitted. Touching the game's interpreter during startup is what stalled the loading screen at 98/99% and broke the first network handshake before login.
- Defer the HWID spoofer on a late attach: past 8 s of process uptime the client has already cached the adapter/disk/serial identity, so installing the detours then leaves two identities in one session and the login endpoint answers with a network error. The current session keeps the real values and the next launch spoofs normally. A script submitted before the interpreter exists is also retried instead of dropped.

- Repair the Python regression suite after the tree restructure: point the native config harness at `src/overlay/overlay.cpp` and `src/common/bs_cfg.hpp`, and give the two AST harnesses the module-level globals their extracted functions read (`_hooks_done`, `_install_hooks`, `DEFAULT_CFG`, `_VISUAL_ATTR_TEMPLATE_KEYS`). All 154 tests pass (4 skipped).

- Replace the Rust/hudhook overlay with the C++ ImGui `bs_overlay.dll` (MinHook Present hook) and inject it with `LoadLibraryW`: a manually mapped image has no loader TLS slot, which broke the overlay's MSVC magic statics and `thread_local` Present guard. `--manual-map` keeps the old path. The UDP 47200 state feed and `root.txt` remain the only boundary between Rust and the UI.
- Rewrite the overlay `Log()` to open the file per call with `FILE_SHARE_READ|WRITE`, so `overlay_log.txt` can be tailed while the game runs.
- Add `build.ps1`: Python tests, `cargo build --workspace --release`, the CMake `bs_overlay` target and `package.ps1` in one step.
- Remove the retired `bs-overlay` crate, the unused C++ loader helpers (`src/common/inject_common.hpp`, `src/common/string_utils.hpp`) and the hudhook/imgui/once_cell workspace dependencies.
- Port the loader and Python bridge to a single Rust workspace (`bs-core`, `bs-loader`, `bs-pyexec`, `bs-pack`, edition 2024). Retire the C++ loader, the unused kernel injection path and the vendored mapper.
- Resolve the bridge's `PyGILState_Ensure`, `PyGILState_Release` and `PyRun_SimpleStringFlags` by byte-signature scan of the mapped executable, with executable-section validation and `pyexec\bridge_log.txt` diagnostics. Keep `--py-offsets` / `bridge.ini` as an explicit override and fail closed when no candidate is executable.
- Package the Rust loader with `bs_pack`: `CiyE_Loader.exe` embeds the bridge, overlay and runtime Python files, and stages them under `%TEMP%\CiyE_BSLoader`.

- Recognize remote CombatAvatar variants in custom rooms, prefer cur_maxhp for current maximum health, and resolve the active local combat avatar before stale avatar references. Add regression coverage; all 143 Python tests pass. The user confirmed the updated build works in game.
- Package the Release loader as one portable CiyE.exe with eight embedded payload files; verify embedded scripts match the runtime source.
- Add a saved FOV color picker to Aim, reusing an unused config slot without changing the 160-byte layout. Migrate older configs to the existing blue color. Keep the original FOV projection; the scaled-preview change was withdrawn at the user's request.
- Restore the original game WndProc when the menu closes and remove global GetAsyncKeyState/GetKeyState detours. Remove custom ShowCursor/clip restoration; use ImGui's drawn menu cursor and leave gameplay cursor behavior to the game. Native checks now verify real window-chain attach/detach across repeated menu transitions.
- Stop swallowing keyboard/raw keyboard merely because the menu is visible. Capture keyboard only for text entry/key binding, forward key releases, distinguish raw mouse from raw keyboard and clean up consumed raw input.
- Show the menu cursor on the game window thread with balanced ShowCursor adjustments; restore the original visibility/clip on close. Add actual WndProc routing checks for movement keys, Escape/backtick, text/bind capture and releases, plus cursor-state checks with stubbed OS calls.
- Temporarily disable Stream-proof at the user's request: ignore its saved flag, publish/save it off, and remove its activation control. Remove the forced gameplay cursor-hiding policy; return cursor handling to the game when the menu closes.
- Explicitly hide the OS cursor with the menu closed during a match, on both game and protected windows. Refresh the cursor on state changes without requiring mouse motion; preserve native cursor handling outside matches.
- Forward protected-window mouse events to the game in both menu states, and keep ImGui button releases working after closing. Use only the Windows cursor, restore the pre-menu cursor clip, and return cursor selection to the game. Draw ESP above the menu. Extend native checks with actual ImGui button activation through forwarded input.
- Fix Stream-proof menu mouse delivery across window threads. Stop repeatedly reclaiming the game's WndProc/raising the visual window; guard nested Present calls and reject foreign swap chains before frame/input work. Add native mouse-delivery checks. Discord coexistence still needs live verification.
- Fix the Stream-proof window's opaque redirection surface using a transparent composition-only window, and present before showing it. Route the complete ImGui frame, including the menu, exclusively to the protected output. Add GPU readback checks for transparent background and protected menu/ESP pixels.
- Match radar/offscreen-arrow switches to the other Visuals controls. Snaplines now end at the ESP box bottom for Bottom origin and box top for Top/Mid origins.
- Route Stream-proof ESP, snaplines, radar and aim FOV to a separate capture-excluded visual window; leave the game capturable. Add isolated native affinity/render/lifecycle checks. Requires borderless/windowed mode; live OBS verification remains pending.
- Defer Artifact equip and gun kill-feed/deathbox changes. Preserve the latest radar and snapline source in the packed build.

- Replace the inert Multipoint toggle/single-bone chooser with saved multi-select Aim points, evaluated Head > Neck > Body. Each selected point independently passes geometry/FOV/range and optional visibility checks before falling back.
- Visibility raycasts now use the requested point and point-specific cache keys; blocked-head results cannot mask a visible neck/body. Old bone/toggle configs migrate without changing the serialized layout.
- Export traceable effect/HUD/bundled-item references for the captured catalog and 15 saved Inventory skins. Kill VFX/deathbox roles remain unconfirmed; live read-only process access was denied.

- Use ImGui/D3D11 exclusively for the in-game menu; remove overlay D2D/DirectWrite build dependencies while preserving the loader byte-for-byte outside its payload.
- Refresh the menu with an isolated cyan/slate theme, grouped two-column controls, independently scrolling content, restored theme/Reduced Motion settings and correct Insert key labeling.
- Add an isolated native menu capture target with real default/compact render previews, without game startup or user config IO.

- Persist config separately from session IPC under LOCALAPPDATA/CiyE/BloodStrike/config.bin; migrate the prior IPC file when no persistent file exists, preserve invalid saved files until explicit Save, report failures and retry pending writes.
- Save UI theme/reduced motion, preserve Random bone selection, sanitize non-finite values and avoid replaying exit/apply commands on startup.
- Humanize now drives a 3–8-node Catmull-Rom path with a saved Human smoothing control, live endpoint tracking and resets on target/space changes or long frame gaps. Independent per-frame aim noise is removed.

- Aim selects candidates by center alignment (85%) and range (15%), favors enemies/standing targets and retains nearly equal current targets. Retention now obeys the same FOV, visibility, team and knock checks.
- ESP/aim candidates now require concrete player, robot, dummy or guard identity. Reject skill type markers/classes (fields, drones, holographic decoys, projectiles, traps, turrets and summons); generic combat units and monsters no longer qualify as player ESP.

- Aim Prediction now measures target velocity from monotonic position samples and applies lead to fresh and retained targets. Tracking lead follows camera smoothing; valid weapon projectile speed adds an intercept solution. Stale motion, teleports and space changes reset prediction.
- Exclude Magic Field objects by IsMagicField and class ancestry before accepting combat flags; keep player avatars affected by field skills.

- ESP now requires explicit combat-avatar/monster identity and always excludes vehicles; player occupants remain eligible.
- Team checks normalize IDs, prefer same-team/IsTeammate over friendly-fire CanDamage, and apply to bots too. Unknown player relationships remain hidden with teammates off.
- Visuals exposes Enable ESP and Show teammates near the top; its body scrolls so lower settings are reachable. Counter filtering follows Show teammates.
- Aim adds a saved Ignore knocked targets option (off by default), including the retained-target path and knock transitions after gathering.

- Show the four Artifact melee entries in a reference-only Artifacts category; Apply remains disabled until multipart Artifact equipment is supported.
- Show only the highest valid permanent level per gun upgrade family; retain old template mappings for saved selections.

- Inventory now contains equipped selections only; old inactive history is removed when loading.
- Clicking a skin name or Apply in Characters, Knives or Guns immediately replaces and saves its slot. Removed the redundant Inventory Apply action.

## v2.1.0-stable — 2026-11-05

Stable checkpoint, based on the user's confirmation that the current version works in game.

- Added Inventory next to Characters, Knives and Guns.
- Persist Apply selections, retain history, and select the latest skin per hero/weapon group.
- Requeue compatible saved skins as combat avatars, equipment and sessions change, including training sessions represented by combat avatars.
- Resolve overlapping melee selections by recency; preserve saved files on read/write errors.
- Refined the menu and loader to the supplied Roblox visual reference; omitted the sidebar status/footer as requested.
- Preserved separate main and dist runtime sources and added isolated cosmetic regression coverage.

Validation: 40 offline tests passed for each runtime. User-reported in-game success is recorded separately from the agent's tests. No new application build, binary release or independent in-game validation was performed by the agent.

Known scope: matching hero, compatible melee class and available model resources are required. Artifact cosmetics need more than a single ID. The old update_runtime.py generator may overwrite edited runtime functions from its .bak input if run manually.
