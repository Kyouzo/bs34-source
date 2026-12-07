# UI source port

The UI reference implementation is preserved under `reference/34Cheat-UI`: `loader.cpp`, `loader.hpp`, `menu.cpp`, `menu.hpp`, `ui_renderer.cpp` and `ui_renderer.hpp`.

The donor uses Direct2D and unavailable original project headers. The implemented adaptation retains the existing native Win32/DirectX 11 ImGui backend and shares palette, logo, navigation, switches, sliders and shadow helpers in `src/overlay/menu_theme.h`. Donor geometry and visual vocabulary inform the menu; existing feature content and callbacks remain. CiyE branding and the explicit absence of a sidebar footer are durable constraints. The current tokens and composition are documented in `DESIGN.md`; `.impeccable/design.json` supplies non-normative standalone design-panel previews.

Preserve active-only saved Inventory selections, highest valid gun-level filtering and reference-only Artifact rows. Inventory presents user selections, not account ownership. This presentation work does not change runtime, injection or wire behavior.

Validation for this pass: the overlay builds clean with MSVC at `/W4` and the workspace with `cargo clippy --workspace --all-targets`. Rendered behavior is verified in game.
