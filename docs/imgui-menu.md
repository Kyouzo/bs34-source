# ImGui in-game menu

The overlay renders the menu with ImGui and the existing Direct3D 11 swap chain. It is the C++ `bs_overlay.dll` built from `src/overlay`, hooked into the game's `IDXGISwapChain::Present` with MinHook. The loader imports neither d2d1.dll nor dwrite.dll.

`src/overlay/menu_theme.h` isolates the menu's cyan/slate palette, controls and motion settings. The main window uses a 188px rail, a 960×680 default size, independent tab-body scrolling and two-column content groups. All existing feature flags and saved controls remain bound to `g_cfg`; accent and Reduced Motion preferences are restored directly into ImGui. Settings and the header expose Save. Insert is labeled correctly rather than Num 0.

Main-body scrolling keeps below-fold controls reachable at compact height. The retired `bs_menu_preview` target produced the historical renders preserved under `.impeccable/review/imgui-menu/`; they are real ImGui captures with fixture skin data, not live-game screenshots. Live behavior is verified in game.
