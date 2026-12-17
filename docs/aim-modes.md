# Aim modes and no recoil

Implemented 2026-11-05. The Aim page selects exactly one mode: Aimbot or Silent Aim. The shared enable switch, activation key/toggle, target filters, bone priority, FOV and prediction remain common. The mode uses options bit 5; bit 4 remains the FOV-color marker. The configuration remains 160 bytes and defaults to Aimbot. A compile-time assertion prevents overlap with the existing option bits.

## Silent Aim

Frida attached to BloodStrike PID 17280 and captured metadata/marshalled bytecode from 261 loaded modules. The successful capture contains 1,667 methods in `reports/aim-mode-probe/contract.json`. The probe validates the embedded Python ABI prologues before calling its GIL/run helpers and executes metadata collection in a separate globals dictionary. It does not reload the game runtime.

The exact hook is `gclient.gameplay.logic_base.spell.spell_core.gun_spell.SpellWorker.GetShootDir(self, shoot_pos)`. Its observed bytecode returns a camera ray with native scatter applied. `SpellWorker.SpellStrike.func` first restricts the caster to `genv.player`, then uses GetShootDir's return as `shoot_dir_fps` and passes it into the shot geometry/result flow. Disassembly is saved in `reports/aim-mode-probe/gun_spell.dis.txt` and `gun-callers.dis.txt`.

The runtime hook calls the original direction function once to preserve native bookkeeping, then substitutes only the local player's shot direction when Silent Aim is active. It uses the latest selected target and current shot origin. It rejects a closed activation gate, menu opening, hall state, a dead/stale target, changed space, invalid range/FOV, or an unavailable interface. Those cases retain the native result. Aimbot selection/toggle-off/hall state restores the original class method without overwriting a later external replacement.

Silent Aim bypasses camera turning, humanization and tracking smoothing. Prediction excludes camera smoothing lag in this mode. The UI omits the smooth and humanization controls while retaining their values for Aimbot. This implementation targets the verified `gun_spell` path; launcher/bow/other independent spell implementations have not been adapted.

## Silent Aim v2

Implemented 2026-12-17 as an independent option bit (`OPT_SILENT_AIM_V2 = 1 << 6`, C++ `OPT_AIM_SILENT_V2 = 1u << 6`, Rust `opt::AIM_SILENT_V2 = 1 << 6`). Bit 5 remains the original Silent Aim implementation and its behavior is untouched when bit 6 is off. The config wire format stays 160 bytes; the compile-time option overlap assertions and Rust sanitize/persistence test cover the new bit. The UI exposes a separate `Silent aim v2` toggle on the Aim page.

When enabled, v2 takes ownership of the `SpellWorker.GetShootDir` hook and also installs a passthrough wrapper on `SpellWorker.GetShootStartPos`; it does not require the activation key or the v1 Silent Aim bit. Each shot first calls the native `GetShootDir` to preserve scatter/heat bookkeeping, then replaces the local caster's direction with the normalized vector from the resolved camera origin to the selected bone. Selection runs inside the shared screen-space pixel FOV derived from the configured aim FOV and the camera `FieldOfView` (60° fallback), targets the nearest-to-center alive enemy `CombatAvatar` (skipping the local avatar, friendlies, dead entities and targets behind the camera), samples `"biped Head"` first with spine fallback, and caches the target/origin pair for 30 ms. Camera origin resolution tries the engine camera node/position accessors, then the placer `BasePosition` with `y + 1.6`, then `GetOrigin()`. Screen dimensions come from `gui.cocos_screen_size`, then `MUI.GetScreenSize()`, then 1920x1080. Space resolves from `genv.space` with a `Space._instance` fallback.

v2 also bypasses camera tracking, humanization and tracking smoothing like v1. Per-shot gates reject menu-open, hall state, a non-local caster or missing `F_TRACK_VIEW`; any rejection returns the native direction. Disabling v2 restores both original methods while preserving any external replacement, and switching between v1 and v2 swaps ownership without clobbering wrappers.

## Per-mode silent-aim settings

Both Silent Aim v1 and v2 keep independent visibility, target bone, FOV, hit chance and priority settings without changing the 160-byte config wire format. Everything packs into reserved bits 16..31 and the unused high bits of `pad[1]` and `pad[2]`; zero keeps the legacy shared behavior.

| Storage | Bits | Meaning |
|---|---|---|
| `reserved` | 16..17 | v1 visibility: 0 legacy (`F_AIM_VISIBLE`), 1 off, 2 on |
| `reserved` | 18..19 | v2 visibility: 0 legacy (off), 1 off, 2 on |
| `reserved` | 20..22 | v1 bone: 0 legacy, 1 head, 2 neck, 3 body, 4 multipoint, 5 random |
| `reserved` | 23..25 | v2 bone: same codes |
| `reserved` | 26..28 | v1 priority: 0 balanced/legacy, 1 distance, 2 FOV/center, 3 health, 4 random |
| `reserved` | 29..31 | v2 priority: same codes |
| `pad[1]` | 0..2 | theme preset 0..4 |
| `pad[1]` | 3..10 | v1 FOV override byte; 0 = shared FOV, otherwise quarter degrees in 4..160 |
| `pad[1]` | 11..18 | v2 FOV override byte; same encoding |
| `pad[2]` | 0 | reduced motion |
| `pad[2]` | 1..8 | v1 hit chance byte; 0 = 100%, otherwise 1..100 |
| `pad[2]` | 9..16 | v2 hit chance byte; same encoding |

v1 is active when bit 5 is set and bit 6 is clear; v2 is active when bit 6 is set. Per-mode values only apply while their mode is active. Bone `random` picks a shuffled valid head/neck/body order per target, `multipoint` tries all three, and the explicit head/neck/body codes select that joint. Priority `distance` ranks by 3D distance, `FOV / center` ranks v1 by smallest view angle and v2 by nearest screen center, `health` by lowest current HP, and `random` by a random key; balanced keeps the existing v1 scoring and legacy v2 center distance. Both priority and team/dying filters remain enforced.

Sanitization in C++, Rust and the UI bridge preserves the packed bytes: a bad `pad[0]` tag resets `pad[0..2]` to defaults, a valid tag with an invalid theme repairs only the theme bits, FOV bytes 1..3 clear to legacy zero, FOV bytes above 160 clamp to 160, and hit chance bytes above 100 clamp to 100. The Aim page gains per-mode blocks for v1 and v2 with visibility, bone, priority, FOV (0 = shared) and hit-chance controls; the tab scrolls vertically when the window is shorter than the combined content.

## No recoil

The old fixed downward camera pull was removed. The shared No recoil switch now wraps the observed FpsPlacer RecoilUp/RecoilFall/RecoilDown methods. Their recoil magnitudes, cycle recovery percentage and persistent recovery flag are neutralized only during each native call, then restored in a finally block. The native FSM callbacks still run. Hooks are removed when disabled, leaving the match or replacing the camera placer. It works independently of the aim activation gate and applies in either mode. Native spread and unrelated camera effects remain separate from recoil.

## Validation and limits

The C++ overlay/menu-preview targets build. All 138 tests pass, including mode exclusivity, no camera/humanization calls from Silent Aim, no smoothing-lag dependency, original shot bookkeeping, local-caster restriction, stale/invalid-target fallback, hook restoration, recoil suppression during aiming, exception cleanup and option persistence. Both menu modes were rendered and visually inspected.

Silent Aim v2 adds focused unit coverage in `tests/test_aim_modes.py` (`SilentAimV2Tests`: both hooks, head/spine fallback, filtering, pixel-radius math, 30 ms cache, per-shot gates, v1/v2 ownership and restore with external replacements, camera-origin fallbacks and `Space._instance`) plus config persistence assertions and a Rust bit-sanitize test. Per-mode silent settings add `tests/test_aim_modes.py::PerModeSilentAimTests`, the native packed round-trip/sanitize assertions in `tests/test_config_store.py`, and Rust `packed_mode_settings_roundtrip_and_sanitize`. On 2026-12-17 the targeted Python tests passed (`tests.test_aim_modes`, `tests.test_aim_prediction`, 46 tests; `tests.test_config_store` native harness passed against MSVC), `cargo test -p bs-core` passed 13/13 and the C++ `bs_overlay` Release target built cleanly. The full Python discovery run still reports pre-existing failures in untouched `tests/test_esp_filters.py` (31 errors) and `tests/test_runtime_tick.py` (1 failure) caused by extracted test namespaces missing runtime helpers. Live in-game verification of v2 redirection and the per-mode settings has not been run.

A separate eight-second Frida passthrough trace installed GetShootDir interception and restored the original successfully. It observed **zero shots** during that interval. This is evidence of installation/cleanup only, not successful redirection, hit registration or live no-recoil behavior. No active Silent Aim/no-recoil patch was injected into the running session. The packaged feature build needs a fresh game session for live validation.
