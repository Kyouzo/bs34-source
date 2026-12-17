
// ================================================================================
// Get latest sources from @imguisource_bot
// Join ImGui Source: t.me/ImGui_Source_FIXNEY
// Join shit src 🧨: t.me/il2cpp_src
// ================================================================================

#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d2d1_1.h>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <cstdio>

namespace melora {

struct Color {
    float r = 1.f, g = 1.f, b = 1.f, a = 1.f;
    static constexpr Color FromRGB(uint8_t R, uint8_t G, uint8_t B, uint8_t A = 255) {
        return { R / 255.f, G / 255.f, B / 255.f, A / 255.f };
    }
    static constexpr Color FromHex(uint32_t hex, float alpha = 1.f) {
        return { ((hex >> 16) & 0xFF) / 255.f, ((hex >> 8) & 0xFF) / 255.f, (hex & 0xFF) / 255.f, alpha };
    }
    D2D1_COLOR_F d2d(float aMul = 1.f) const {
        return D2D1::ColorF(r, g, b, std::clamp(a * aMul, 0.f, 1.f));
    }
    Color withAlpha(float na) const { return { r, g, b, na }; }
    Color mulAlpha(float m) const { return { r, g, b, std::clamp(a * m, 0.f, 1.f) }; }
    Color scaled(float f) const {
        return { std::clamp(r * f, 0.f, 1.f), std::clamp(g * f, 0.f, 1.f), std::clamp(b * f, 0.f, 1.f), a };
    }
    static Color Lerp(const Color& c1, const Color& c2, float t) {
        t = std::clamp(t, 0.f, 1.f);
        return { c1.r + (c2.r - c1.r) * t, c1.g + (c2.g - c1.g) * t, c1.b + (c2.b - c1.b) * t, c1.a + (c2.a - c1.a) * t };
    }
    std::string toHex() const {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "#%02X%02X%02X",
            std::clamp((int)std::round(r * 255.f), 0, 255),
            std::clamp((int)std::round(g * 255.f), 0, 255),
            std::clamp((int)std::round(b * 255.f), 0, 255));
        return buf;
    }
};

inline void RGBtoHSV(float r, float g, float b, float& h, float& s, float& v) {
    float mx = std::max({ r, g, b }), mn = std::min({ r, g, b }), d = mx - mn;
    v = mx; s = (mx > 0.0001f) ? (d / mx) : 0.f;
    if (d < 0.0001f) { h = 0.f; return; }
    if (mx == r)      h = std::fmod((g - b) / d + (g < b ? 6.f : 0.f), 6.f) / 6.f;
    else if (mx == g) h = ((b - r) / d + 2.f) / 6.f;
    else              h = ((r - g) / d + 4.f) / 6.f;
}

inline Color HSVtoRGB(float h, float s, float v, float a = 1.f) {
    h = std::fmod(h, 1.f); if (h < 0.f) h += 1.f;
    s = std::clamp(s, 0.f, 1.f); v = std::clamp(v, 0.f, 1.f);
    float c = v * s, x = c * (1.f - std::fabs(std::fmod(h * 6.f, 2.f) - 1.f)), m = v - c;
    float r = 0, g = 0, b = 0;
    switch ((int)(h * 6.f) % 6) {
        case 0: r = c; g = x; break;
        case 1: r = x; g = c; break;
        case 2: g = c; b = x; break;
        case 3: g = x; b = c; break;
        case 4: r = x; b = c; break;
        default: r = c; b = x; break;
    }
    return { r + m, g + m, b + m, a };
}

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    float right() const { return x + w; }
    float bottom() const { return y + h; }
    bool contains(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
    D2D1_RECT_F d2d() const { return D2D1::RectF(x, y, x + w, y + h); }
};

struct Vec2 { float x = 0, y = 0; };

enum class BindMode : int { Hold = 0, Toggle = 1, Always = 2 };

inline std::string VkName(int vk) {
    if (vk <= 0) return "None";
    switch (vk) {
        case VK_LBUTTON:  return "M1";
        case VK_RBUTTON:  return "M2";
        case VK_MBUTTON:  return "M3";
        case VK_XBUTTON1: return "M4";
        case VK_XBUTTON2: return "M5";
        case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return "Shift";
        case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return "Ctrl";
        case VK_MENU: case VK_LMENU: case VK_RMENU: return "Alt";
        case VK_SPACE:    return "Space";
        case VK_TAB:      return "Tab";
        case VK_CAPITAL:  return "Caps";
        case VK_INSERT:   return "Insert";
    }
    if (vk >= 'A' && vk <= 'Z') return std::string(1, (char)vk);
    if (vk >= '0' && vk <= '9') return std::string(1, (char)vk);
    if (vk >= VK_F1 && vk <= VK_F12) return "F" + std::to_string(vk - VK_F1 + 1);
    return "K" + std::to_string(vk);
}

struct InputState {
    float mx = 0, my = 0;
    float dt = 0.016f; // frame delta for caret blink; not reset by beginFrame
    bool leftDown = false, leftPressed = false, leftReleased = false;
    bool rightDown = false, rightPressed = false, rightReleased = false;
    float wheelDelta = 0.f;
    bool keysDown[256] = {};
    bool keysPressed[256] = {};
    int lastKeyPressed = 0;
    std::wstring typedChars;
    bool backspacePressed = false;
    bool delPressed = false;
    bool enterPressed = false;
    bool escapePressed = false;
    bool tabPressed = false;
    bool upPressed = false, downPressed = false, leftPressedK = false, rightPressedK = false;
    bool homePressed = false, endPressed = false, pageUpPressed = false, pageDownPressed = false;
    bool shiftDown = false, ctrlDown = false;

    void beginFrame() {
        leftPressed = leftReleased = rightPressed = rightReleased = false;
        wheelDelta = 0.f;
        lastKeyPressed = 0;
        typedChars.clear();
        backspacePressed = delPressed = enterPressed = escapePressed = tabPressed = false;
        upPressed = downPressed = leftPressedK = rightPressedK = false;
        homePressed = endPressed = pageUpPressed = pageDownPressed = false;
        shiftDown = ctrlDown = false;
        for (int i = 0; i < 256; ++i) keysPressed[i] = false;
    }
};

struct MeloraTheme {
    Color accent      = Color::FromHex(0xA855F7); // Signature Melora lavender-violet
    Color accentHi    = Color::FromHex(0xC07BFF); // Soft highlight violet
    Color glassTop    = Color::FromRGB(36, 26, 48, 152); // Frosted smoked amethyst tint
    Color glassBot    = Color::FromRGB(20, 16, 26, 178); // Deeper frosted bottom tint
    Color glassRim    = Color::FromRGB(255, 255, 255, 36);
    Color textBright  = Color::FromHex(0xEDE9F4); // Crisp soft white headings & active labels
    Color textBody    = Color::FromHex(0xC8C1D4); // Row labels & values
    Color textMuted   = Color::FromHex(0x8C849A); // Russian helper subtitles & unit suffixes
    Color trackBg     = Color::FromRGB(255, 255, 255, 30);
    Color pillBg      = Color::FromRGB(255, 255, 255, 16);
    Color pillBorder  = Color::FromRGB(255, 255, 255, 24);
    float blurAmount  = 24.0f;
    float glassAlpha  = 1.0f;

    void applyAccent(const Color& c) {
        accent = c;
        accentHi = Color::Lerp(c, Color::FromHex(0xFFFFFF), 0.25f);
    }
    void resetDefault() { *this = MeloraTheme{}; }
};

enum class PopupKind : int {
    None = 0,
    Dropdown = 1,
    MultiHitbox = 2,
    ColorPicker = 3,
    GearSettings = 4,
    ProfileMenu = 5
};

struct PopupState {
    PopupKind kind = PopupKind::None;
    std::string id;
    std::string title;
    float x = 0, y = 0, w = 200, h = 150;
    float openAnim = 0.f;
    bool justOpened = false;
    bool waitingForKey = false;
    bool keyWaitJustStarted = false;

    int* intPtr = nullptr;
    std::vector<std::string> options;

    bool* hbPtrs[5] = {}; // Head, Chest, Stomach, Arms, Legs

    Color* colorPtr = nullptr;
    float cpH = 0, cpS = 1, cpV = 1, cpA = 1;
    bool dragSV = false, dragHue = false, dragAlpha = false;
};

struct SkinItem {
    std::string weapon;
    std::string skin;
    Color rarityCol;
    float wear = 0.012f;
    int seed = 412;
    bool statTrak = true;
    bool equipped = false;
};

struct ConfigCard {
    std::string name;
    std::string author;
    std::string tag;
    std::string updated;
    int downloads = 0;
};

struct SkinRow {
    uint32_t item = 0;       // item id fed to ApplyItem
    std::string name;        // skin / item name
    std::string sub;         // weapon or owner label
    Color swatch = Color::FromHex(0xA855F7);
    bool isDefault = false;  // "Restore default" row
    bool equipped = false;   // matches the saved config item
    int type = 0;            // BS item type: 1 hero, 2 gun, 3 knife
    bool locked = false;     // inventory not writable: cannot remove
};

enum class UiRequestKind : int {
    None = 0,
    ApplySkin,        // target: SkinRow.item, type: BS item type
    RestoreDefault,   // type: BS item type
    RemoveSkin,       // type + item: drop it from the saved inventory
    SaveConfig,
    ResetConfig,
    ReloadCatalog,
    ReloadInventory,
    RunScript,
    ClearScript,
    StopScript,
    CopyScript,
    CopyOutput,
    ClearOutput,
    Unload,
    ExitGame,
    ArmAimKey,        // host g_bind_slot = 1
    ArmMenuKey        // host g_bind_slot = 3
};

struct UiRequest {
    UiRequestKind kind = UiRequestKind::None;
    uint32_t item = 0;
    int type = 0;
};

// Bound directly to a host-owned buffer so no copy is needed per frame.
struct TextEditState {
    char* buf = nullptr;
    size_t cap = 0;
    int caret = 0;
    int sel = 0;          // anchor; == caret when no selection
    float scroll = 0.f;   // vertical pixel offset
    float scrollX = 0.f;  // horizontal pixel offset (no-wrap lines)
    int scrollLine = 0;   // top visible logical line
    bool dragging = false;
    bool focused = false;
    float blink = 0.f;
};

// UI-side mirror of the Blood Strike config. Written to g_cfg every menu frame.
struct BsUi {
    // Visuals
    bool esp = false;
    bool radar = false;
    bool box = false, skeleton = false, line = false, name = false, gun = false;
    bool distance = false, health = false, armor = false, headdot = false, count = false;
    bool team = false, visibleOnly = false, offscreenArrow = false;
    int  boxStyle = 0; // index into style presets
    bool corner = false, outline = false, filled = false, gradient = false, shadow = false;

    Color colBox      = Color::FromHex(0x60EB9B);
    Color colBoxHidden= Color::FromHex(0xF05A5A);
    Color colTeam     = Color::FromHex(0x5AAAFF);
    Color colMonster  = Color::FromHex(0xA855F7);
    Color colSkel     = Color::FromHex(0xEAE6F4);
    Color colLine     = Color::FromHex(0xC8C1D4);
    Color colName     = Color::FromHex(0xFFFFFF);
    Color colGun      = Color::FromHex(0xD4CCE2);
    Color colDist     = Color::FromHex(0xC8C1D4);
    Color colHealth   = Color::FromHex(0x60EB9B);
    Color colArmor    = Color::FromHex(0x5AAAFF);
    Color colHeaddot  = Color::FromHex(0xFFD166);
    Color colCount    = Color::FromHex(0xFFFFFF);

    // Aim
    bool aim = false;
    bool aimSilent = false;
    bool aimSilentV2 = false;
    bool aimV1Visible = false;
    bool aimV2Visible = false;
    int  aimV1Bone = 0;      // raw 0..5 dropdown value
    int  aimV2Bone = 0;
    int  aimV1Priority = 0;  // raw 0..4 dropdown value
    int  aimV2Priority = 0;
    float aimV1Fov = 0.f;    // 0 = shared aim FOV
    float aimV2Fov = 0.f;
    int  aimV1HitChance = 100;
    int  aimV2HitChance = 100;
    bool aimVisibleOnly = false;
    bool aimTeam = false;
    bool ignoreKnocked = false;
    bool fovCircle = false;
    Color colFov = Color::FromHex(0xA855F7);
    bool humanize = false;  // doubles as RCS enable in cfg
    bool predict = false;
    bool recoil = false;
    bool boneHead = true, boneNeck = true, boneBody = false;
    int boneSel = 0; // 0 head, 1 neck, 2 body — the dropdown's single source
    float aimFov = 10.f;
    float aimSmooth = 0.35f;
    float aimMaxDist = 300.f;
    float humanSmooth = 0.5f;
    float humanizeAmt = 0.4f;

    // Settings
    int  themeIdx = 0;      // 0..4
    float scaleMul = 1.f;
    float blur = 24.f;
    float glassAlpha = 1.f;
    int  bgPreset = 0;
    bool reducedMotion = false;
    int  menuKey = VK_INSERT;
    bool blockReport = false;
    bool unlockEffects = false;
    bool forceKillFx = false;

    // Visuals extras
    float boxThickness = 1.5f;
    float espMaxDist = 400.f;
    int   lineOrigin = 0; // 0=Bottom, 1=Top, 2=Mid

    // Aim extras
    int  aimKey = VK_XBUTTON2;
    bool aimToggle = false;

    // Bind capture state mirrors (host g_bind_slot arms the actual capture)
    bool aimBinding = false;
    bool menuBinding = false;

    // Skins browser
    int   skinPage = 0;      // 0=Characters, 1=Knives, 2=Guns, 3=Inventory
    int   skinSel = 0;       // selected skin row
    int   skinPreview = -1;  // row index shown in the side preview panel
    float skinScroll = 0.f;  // list scroll offset in px
    bool  autoSkin = false;
    bool  skinCurrent = false;
    std::string skinError;

    // Movement (pyexec\bs_movement.py); mirrors OPT_MOVE_* in cfg.reserved
    bool fly = false;
    bool highJump = false;
    bool speedhack = false;
    bool telekill = false;

    // Python tab
    bool pyRunning = false;
    float pyElapsed = 0.f;
    std::string pyStatus;
    std::string pyOut;
};

struct MeloraFeatures {
    // --- TAB 0: LEGIT (EXACT match to reference photo & video!) ---
    int weaponProfile = 0; // 0=All weapons, 1=Rifles, 2=Pistols, 3=Snipers, 4=SMGs, 5=Shotguns
    bool legitBotMaster = true;

    // Aimbot (left col)
    bool aimbot = false;
    int aimbotBindVk = VK_LBUTTON;
    BindMode aimbotBindMode = BindMode::Hold;
    bool aimbotVisCheck = true;
    bool aimbotSmokeCheck = true;
    bool aimbotFlashCheck = true;
    float aimFov = 10.f;          // 0..30 deg
    float aimSmooth = 10.f;       // 1..100
    float aimReactMin = 0.f;      // 0..500 ms
    float aimReactMax = 0.f;      // 0..500 ms
    bool humanize = true;
    float humanizeCurve = 42.f;
    bool aimHbHead = true, aimHbChest = true, aimHbStomach = true, aimHbArms = true, aimHbLegs = true; // -> "All"
    bool autoFire = false;
    float autoFireChance = 88.f;
    bool firstShotDelay = false;

    // Triggerbot (right col)
    bool triggerbot = true;
    int triggerBindVk = VK_XBUTTON2;
    BindMode triggerBindMode = BindMode::Hold;
    bool triggerSmokeCheck = true;
    bool triggerFlashCheck = true;
    float trigReactMin = 306.f;   // 0..600 ms
    float trigReactMax = 353.f;   // 0..600 ms
    int trigMode = 0;             // 0=Seed, 1=Always, 2=Hold, 3=Toggle
    bool trigHbHead = true, trigHbChest = true, trigHbStomach = true, trigHbArms = false, trigHbLegs = false; // -> "Head, Chest +1"
    float minDamage = 100.f;      // 1..100 hp

    // Recoil control (right col bottom)
    bool recoilControl = false;
    bool rcsStandalone = true;
    float rcsVertical = 60.f;     // 0..100%
    float rcsHorizontal = 60.f;   // 0..100%

    // --- TAB 1: VISUALS ---
    bool espMaster = true;
    bool espBox = true;        Color espBoxCol = Color::FromHex(0xB875FF);
    bool espName = true;       Color espNameCol = Color::FromHex(0xFFFFFF);
    bool espHealth = true;
    bool espWeapon = true;     Color espWeaponCol = Color::FromHex(0xD4CCE2);
    bool espSkeleton = false;  Color espSkelCol = Color::FromHex(0xEAE6F4);
    bool espChams = true;      Color espChamsCol = Color::FromHex(0x9D4EDD);
    int espChamsStyle = 0;     // 0=Glass, 1=Flat, 2=Glow, 3=Metallic
    bool espDormant = true;

    bool worldNight = true;
    float nightDarkness = 72.f;
    bool worldSkyNebula = true; Color worldSkyCol = Color::FromHex(0x9333EA);
    float worldFov = 98.f;
    float viewmodelFov = 68.f;
    bool removeFlash = true;
    bool removeSmoke = false;
    bool grenadePred = true;   Color grenadeCol = Color::FromHex(0xC084FC);

    // --- TAB 2: MISC ---
    bool bhop = true;
    bool autoStrafe = true;
    bool fastStop = true;
    bool edgeJump = false;
    float strafeSmooth = 55.f;

    bool watermark = true;
    bool spectatorList = true;
    bool keybindHud = false;
    bool hitSound = true;
    int hitSoundKind = 0; // 0=Crystal, 1=Bell, 2=Bubble, 3=Click
    bool autoAccept = true;
    bool rankReveal = true;
    bool radarHack = false;

    // --- TAB 3: SKINS ---
    int selectedSkin = 0;

    // --- TAB 4: LIBRARY ---
    int selectedConfig = 0;

    // --- SETTINGS ---
    int bgPreset = 0; // 0=Mirage Nebula, 1=Violet Sunset, 2=Deep Aurora, 3=Obsidian Minimal
    float menuScaleMul = 1.0f;
};

struct AppState {
    float winW = 1920.f, winH = 1009.f;
    float physW = 1920.f, physH = 1009.f;
    float uiScale = 1.f;
    float time = 0.f, dt = 0.016f;

    bool menuVisible = true;
    float menuAnim = 1.f; // Smooth scale + glass opacity open animation (like 00:03.5 in video!)

    // Exact wide liquid-glass proportions from reference photo (1010 x 648)
    float menuX = 0, menuY = 0;
    float menuW = 1010.f, menuH = 648.f;
    bool menuDragging = false;
    float dragOffX = 0, dragOffY = 0;
    bool menuInit = false, menuUserMoved = false;

    int activeTab = 0; // 0=Legit, 1=Visuals, 2=Misc, 3=Skins, 4=Library, 5=Settings
    float tabPillX = 0.f, tabPillW = 90.f;
    bool tabPillInit = false;

    bool searchOpen = false;
    std::string searchText;

    std::string activeSliderId;
    int activeRangeThumb = 0; // 0=none, 1=min thumb, 2=max thumb
    std::unordered_map<std::string, float> anims;

    std::string toastMsg;
    float toastTimer = 0.f;

    MeloraTheme theme;
    MeloraFeatures feat;
    BsUi bs;
    std::vector<SkinItem> skins;
    std::vector<ConfigCard> configs;
    PopupState popup;

    // Blood Strike skins pane (filled by the host each frame while the tab is active)
    int skinsPage = 0; // 0=Characters 1=Knives 2=Guns 3=Inventory
    std::vector<std::string> skinOwners;
    std::vector<SkinRow> skinRows;
    int skinOwnerSel = 0;
    std::string skinOwnerTitle;
    bool skinAutoApply = true;
    bool skinCurrentOnly = false;
    bool skinCatalogReady = false;
    std::string skinStatus;
    float skinStatusTimer = 0.f;

    // Scroll offsets keyed by "page:list" so switching pages keeps positions.
    std::unordered_map<std::string, float> scrolls;

    // Cross-boundary actions drained by the host after the D2D render.
    std::vector<UiRequest> requests;

    TextEditState pyEdit;
    uint32_t lastCfgSeq = 0;

    Color copiedColor = Color::FromHex(0xA855F7);
    bool hasCopiedColor = false;
    bool captureMode = false;

    float animate(const std::string& id, float target, float speed = 15.f) {
        auto it = anims.find(id);
        if (it == anims.end()) {
            anims[id] = target;
            return target;
        }
        if (captureMode) {
            it->second = target;
            return target;
        }
        float step = std::clamp(dt * speed, 0.f, 1.f);
        it->second += (target - it->second) * step;
        if (std::fabs(target - it->second) < 0.002f) it->second = target;
        return it->second;
    }

    void initDefaults() {
        skins = {
            { "Butterfly Knife", "Fade (98%)",          Color::FromHex(0xE879F9), 0.008f, 412, true,  true  },
            { "Sport Gloves",    "Pandora's Box",       Color::FromHex(0xA855F7), 0.142f, 209, false, true  },
            { "AK-47",           "Wild Lotus",          Color::FromHex(0xF43F5E), 0.031f, 771, true,  true  },
            { "AWP",             "Gungnir",             Color::FromHex(0x38BDF8), 0.019f, 118, true,  true  },
            { "M4A1-S",          "Printstream",         Color::FromHex(0xE2E8F0), 0.004f, 650, true,  true  },
            { "Desert Eagle",    "Blaze",               Color::FromHex(0xFB923C), 0.009f, 333, false, false },
            { "USP-S",           "Kill Confirmed",      Color::FromHex(0xF43F5E), 0.044f, 892, true,  false },
            { "Glock-18",        "Fade",                Color::FromHex(0xC084FC), 0.011f, 515, false, false }
        };
        configs = {
            { "Legit Prime",     "vortex",   "Legit",   "Today, 21:40",  1428 },
            { "Mirage Smooth",   "melora",   "Official","Yesterday",     3890 },
            { "Faceit Safe",     "kuro",     "Closet",  "2 days ago",     964 },
            { "Semi-Rage Mix",   "nyx",      "Hybrid",  "Nov 28, 2026",   612 }
        };
    }

    void toast(const std::string& msg) {
        toastMsg = msg;
        toastTimer = 2.2f;
    }

    // Clamped list scroll offset; pass the content and view heights each frame.
    float scrollOffset(const std::string& id, float contentH, float viewH) {
        float maxOff = std::max(0.f, contentH - viewH);
        float& v = scrolls[id];
        v = std::clamp(v, 0.f, maxOff);
        return v;
    }

    void scrollBy(const std::string& id, float delta, float contentH, float viewH) {
        float maxOff = std::max(0.f, contentH - viewH);
        float& v = scrolls[id];
        v = std::clamp(v + delta, 0.f, maxOff);
    }

    void request(UiRequestKind kind, uint32_t item = 0, int type = 0) {
        UiRequest r;
        r.kind = kind;
        r.item = item;
        r.type = type;
        requests.push_back(r);
    }

    void layout(float W, float H, bool forceReset = false) {
        winW = W; winH = H;
        if (forceReset) menuUserMoved = false;
        if (!menuInit || !menuUserMoved || forceReset) {
            menuX = std::floor((W - menuW) * 0.5f);
            menuY = std::floor((H - menuH) * 0.48f);
            menuInit = true;
        }
        menuX = std::clamp(menuX, 10.f, std::max(10.f, W - menuW - 10.f));
        menuY = std::clamp(menuY, 10.f, std::max(10.f, H - menuH - 10.f));
    }
};

} // namespace melora
