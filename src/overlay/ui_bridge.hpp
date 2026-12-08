// ============================================================================
// Blood Strike <-> melora D2D UI bridge.
//
// Textually included inside overlay.cpp *after* PySubmit, so every host
// seam below (g_cfg, catalog, inventory, Python buffers, bind capture) is the
// real one from this translation unit. Nothing here owns host state.
//
// The overlay is manual-mapped and built with /Zc:threadSafeInit-: no TLS,
// no magic statics, no function-local static objects.
// ============================================================================
#pragma once

namespace bsui {

using namespace melora;

// ---------------------------------------------------------------------------
// One live UI instance. Created on the render thread, destroyed in Shutdown().
// ---------------------------------------------------------------------------
struct Bridge {
    Renderer  rnd;
    AppState  st;
    InputState inp;

    HWND hwnd = nullptr;
    ID3D11Device *device = nullptr;

    // Composite target key: rebuild only when one of these changes.
    IDXGISwapChain *scKey = nullptr;
    UINT tw = 0, th = 0;
    DXGI_FORMAT tf = DXGI_FORMAT_UNKNOWN;

    bool prevLeft = false;
    bool prevRight = false;

    int builtPage = -1;
    int builtOwner = -1;
    int builtOwnerCount = -1;
};

static Bridge *g_ui = nullptr;

// ---------------------------------------------------------------------------
// WndProc -> frame message queues. Drained once per open frame.
// ---------------------------------------------------------------------------
struct MsgRec {
    UINT msg;
    WPARAM wp;
    LPARAM lp;
};

static constexpr int kKeyQueue = 128;
static constexpr int kCharQueue = 256;

static MsgRec g_keyQ[kKeyQueue];
static int g_keyHead = 0;
static int g_keyTail = 0;

static wchar_t g_charQ[kCharQueue];
static int g_charHead = 0;
static int g_charTail = 0;

static int g_leftDownPend = 0;
static int g_leftUpPend = 0;
static int g_rightDownPend = 0;
static int g_rightUpPend = 0;
static int g_wheelPend = 0;

// ---------------------------------------------------------------------------
// Colors cross the boundary as the config's 0xAARRGGBB byte order:
// R | G<<8 | B<<16 | A<<24.
// ---------------------------------------------------------------------------
inline uint32_t PackColor(const Color &c)
{
    auto q = [](float x)
    { return static_cast<uint32_t>(std::min(1.f, std::max(0.f, x)) * 255.f + 0.5f); };
    return q(c.r) | (q(c.g) << 8) | (q(c.b) << 16) | (q(c.a) << 24);
}

inline Color UnpackCfgColor(uint32_t v)
{
    return Color::FromRGB(v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF, (v >> 24) & 0xFF);
}

inline bool F32Differs(float a, float b) { return std::fabs(a - b) > 1e-4f; }

inline void SetColor(uint32_t &dst, const Color &c)
{
    const uint32_t v = PackColor(c);
    if (dst != v)
    {
        dst = v;
        g_cfg_dirty = true;
    }
}

inline void SetF32(float &dst, float v)
{
    if (F32Differs(dst, v))
    {
        dst = v;
        g_cfg_dirty = true;
    }
}

// ---------------------------------------------------------------------------
// Theme: pad[0] is the tag, pad[1] the preset index, pad[2] reduced motion.
// The D2D theme is rebuilt from scratch every open frame so a preset change
// never leaves stale glass colours behind.
// ---------------------------------------------------------------------------
inline void ApplyThemeNow()
{
    if (!g_ui)
        return;
    const bool valid = g_cfg.pad[0] == CFG_UI_TAG && g_cfg.pad[1] <= 4;
    const int idx = valid ? static_cast<int>(g_cfg.pad[1]) : 2;
    static const uint32_t kAccent[5] = {0xA855F7u, 0xF43F5Eu, 0x38BDF8u, 0x34D399u, 0xE2E8F0u};

    AppState &st = g_ui->st;
    st.theme.resetDefault();
    st.theme.applyAccent(Color::FromHex(kAccent[idx]));
    st.theme.blurAmount = std::clamp(st.bs.blur, 0.f, 48.f);
    st.theme.glassAlpha = std::clamp(st.bs.glassAlpha, 0.2f, 1.f);
    st.bs.themeIdx = idx;
}

// ---------------------------------------------------------------------------
// cfg -> UI mirror.
// ---------------------------------------------------------------------------
// Option bits live in `reserved`, not `flags`: the OPT_* values overlap the
// F_* bit numbers by design, so they must never go through Has/SetF.
inline bool HasOpt(uint32_t f)
{
    return (g_cfg.reserved & f) != 0;
}

inline void SetOpt(uint32_t f, bool on)
{
    const uint32_t prev = g_cfg.reserved;
    g_cfg.reserved = on ? (g_cfg.reserved | f) : (g_cfg.reserved & ~f);
    if (g_cfg.reserved != prev)
        g_cfg_dirty = true;
}

inline void UiSyncFromCfg(bool first)
{
    if (!g_ui)
        return;
    AppState &st = g_ui->st;
    BsUi &b = st.bs;

    b.esp = Has(F_ESP);
    b.radar = HasOpt(OPT_ESP_RADAR);
    b.box = Has(F_ESP_BOX);
    b.skeleton = Has(F_ESP_SKELETON);
    b.line = Has(F_ESP_LINE);
    b.name = Has(F_ESP_NAME);
    b.gun = Has(F_ESP_GUN);
    b.distance = Has(F_ESP_DISTANCE);
    b.health = Has(F_ESP_HEALTH);
    b.armor = Has(F_ESP_ARMOR);
    b.headdot = Has(F_ESP_HEADDOT);
    b.count = Has(F_ESP_COUNT);
    b.team = Has(F_ESP_TEAM);
    b.visibleOnly = Has(F_ESP_VISIBLE);
    b.offscreenArrow = (g_cfg.esp_style & ESP_OFFSCREEN_ARROW) != 0;
    b.lineOrigin = static_cast<int>(g_cfg.esp_style & ESP_LINE_ORIGIN_MASK);
    b.boxStyle = b.lineOrigin;
    b.corner = Has(F_ESP_CORNER);
    b.outline = Has(F_ESP_OUTLINE);
    b.filled = Has(F_ESP_FILLED);
    b.gradient = Has(F_ESP_GRADIENT);
    b.shadow = Has(F_ESP_SHADOW);

    b.colBox = UnpackCfgColor(g_cfg.col_box);
    b.colBoxHidden = UnpackCfgColor(g_cfg.col_box_hidden);
    b.colTeam = UnpackCfgColor(g_cfg.col_team);
    b.colMonster = UnpackCfgColor(g_cfg.col_monster);
    b.colSkel = UnpackCfgColor(g_cfg.col_skel);
    b.colLine = UnpackCfgColor(g_cfg.col_line);
    b.colName = UnpackCfgColor(g_cfg.col_name);
    b.colGun = UnpackCfgColor(g_cfg.col_gun);
    b.colDist = UnpackCfgColor(g_cfg.col_dist);
    b.colHealth = UnpackCfgColor(g_cfg.col_health);
    b.colArmor = UnpackCfgColor(g_cfg.col_armor);
    b.colHeaddot = UnpackCfgColor(g_cfg.col_headdot);
    b.colCount = UnpackCfgColor(g_cfg.col_count);

    b.boxThickness = g_cfg.box_thickness;
    b.espMaxDist = static_cast<float>(g_cfg.esp_max_dist);

    b.aim = Has(F_AIM);
    b.aimSilent = HasOpt(OPT_AIM_SILENT);
    b.aimVisibleOnly = Has(F_AIM_VISIBLE);
    b.aimTeam = Has(F_AIM_TEAM);
    b.ignoreKnocked = HasOpt(OPT_AIM_IGNORE_KNOCKED);
    b.fovCircle = Has(F_AIM_FOV_CIRCLE);
    b.colFov = UnpackCfgColor(g_cfg.col_fov);
    b.humanize = Has(F_AIM_HUMANIZE);
    b.predict = Has(F_AIM_PREDICT);
    b.recoil = Has(F_RECOIL);
    b.boneHead = HasOpt(OPT_AIM_HEAD);
    b.boneNeck = HasOpt(OPT_AIM_NECK);
    b.boneBody = HasOpt(OPT_AIM_BODY);
    b.aimFov = g_cfg.aim_fov;
    b.aimSmooth = g_cfg.aim_smooth;
    b.aimMaxDist = g_cfg.aim_max_dist;
    b.humanSmooth = g_cfg.human_smooth;
    b.humanizeAmt = g_cfg.humanize;
    b.aimKey = g_cfg.aim_key;
    b.aimToggle = OptAimToggle();
    b.menuKey = g_cfg.menu_key;

    b.blockReport = Has(F_BLOCK_REPORT);
    b.unlockEffects = Has(F_UNLOCK_EFFECTS);
    b.forceKillFx = Has(F_FORCE_KILLFX);
    b.themeIdx = (g_cfg.pad[0] == CFG_UI_TAG && g_cfg.pad[1] <= 4) ? static_cast<int>(g_cfg.pad[1]) : 2;
    b.reducedMotion = (g_cfg.pad[0] == CFG_UI_TAG) && g_cfg.pad[2] != 0;

    b.aimBinding = g_bind_slot == 1;
    b.menuBinding = g_bind_slot == 3;

    b.autoSkin = g_cfg.auto_skin != 0;
    b.skinCurrent = Has(F_SKIN_CURRENT);
    b.skinPage = st.skinsPage;
    b.skinError = g_inventory_error;
    st.skinAutoApply = b.autoSkin;
    st.skinCurrentOnly = b.skinCurrent;
    st.skinCatalogReady = g_catalog_ready;
    st.skinStatus = g_cfg_error.empty() ? g_inventory_error : g_cfg_error;

    if (first)
    {
        b.scaleMul = 1.f;
        b.blur = 24.f;
        b.glassAlpha = 1.f;
        b.bgPreset = 0;
        st.lastCfgSeq = g_cfg.seq;
    }
}

// ---------------------------------------------------------------------------
// UI mirror -> cfg. Every write is compare-before-write; SetF already is.
// ---------------------------------------------------------------------------
inline void UiSyncToCfg()
{
    if (!g_ui)
        return;
    AppState &st = g_ui->st;
    BsUi &b = st.bs;

    SetF(F_ESP, b.esp);
    SetOpt(OPT_ESP_RADAR, b.radar);
    SetF(F_ESP_BOX, b.box);
    SetF(F_ESP_SKELETON, b.skeleton);
    SetF(F_ESP_LINE, b.line);
    SetF(F_ESP_NAME, b.name);
    SetF(F_ESP_GUN, b.gun);
    SetF(F_ESP_DISTANCE, b.distance);
    SetF(F_ESP_HEALTH, b.health);
    SetF(F_ESP_ARMOR, b.armor);
    SetF(F_ESP_HEADDOT, b.headdot);
    SetF(F_ESP_COUNT, b.count);
    SetF(F_ESP_TEAM, b.team);
    SetF(F_ESP_VISIBLE, b.visibleOnly);
    SetF(F_ESP_CORNER, b.corner);
    SetF(F_ESP_OUTLINE, b.outline);
    SetF(F_ESP_FILLED, b.filled);
    SetF(F_ESP_GRADIENT, b.gradient);
    SetF(F_ESP_SHADOW, b.shadow);

    {
        uint32_t style = g_cfg.esp_style & ~(ESP_LINE_ORIGIN_MASK | ESP_OFFSCREEN_ARROW);
        style |= static_cast<uint32_t>(b.lineOrigin) & ESP_LINE_ORIGIN_MASK;
        if (b.offscreenArrow)
            style |= ESP_OFFSCREEN_ARROW;
        if (style != g_cfg.esp_style)
        {
            g_cfg.esp_style = style;
            g_cfg_dirty = true;
        }
    }

    SetColor(g_cfg.col_box, b.colBox);
    SetColor(g_cfg.col_box_hidden, b.colBoxHidden);
    SetColor(g_cfg.col_team, b.colTeam);
    SetColor(g_cfg.col_monster, b.colMonster);
    SetColor(g_cfg.col_skel, b.colSkel);
    SetColor(g_cfg.col_line, b.colLine);
    SetColor(g_cfg.col_name, b.colName);
    SetColor(g_cfg.col_gun, b.colGun);
    SetColor(g_cfg.col_dist, b.colDist);
    SetColor(g_cfg.col_health, b.colHealth);
    SetColor(g_cfg.col_armor, b.colArmor);
    SetColor(g_cfg.col_headdot, b.colHeaddot);
    SetColor(g_cfg.col_count, b.colCount);

    SetF32(g_cfg.box_thickness, std::clamp(b.boxThickness, 0.5f, 5.f));
    {
        const int d = static_cast<int>(std::lround(std::clamp(b.espMaxDist, 50.f, 2000.f)));
        if (d != g_cfg.esp_max_dist)
        {
            g_cfg.esp_max_dist = d;
            g_cfg_dirty = true;
        }
    }

    SetF(F_AIM, b.aim);
    SetOpt(OPT_AIM_SILENT, b.aimSilent);
    SetF(F_AIM_VISIBLE, b.aimVisibleOnly);
    SetF(F_AIM_TEAM, b.aimTeam);
    SetOpt(OPT_AIM_IGNORE_KNOCKED, b.ignoreKnocked);
    SetF(F_AIM_FOV_CIRCLE, b.fovCircle);
    SetColor(g_cfg.col_fov, b.colFov);
    SetF(F_AIM_HUMANIZE, b.humanize);
    SetF(F_AIM_PREDICT, b.predict);
    SetF(F_RECOIL, b.recoil);

    {
        bool head = b.boneHead, neck = b.boneNeck, body = b.boneBody;
        if (!head && !neck && !body)
            head = true;
        SetOpt(OPT_AIM_HEAD, head);
        SetOpt(OPT_AIM_NECK, neck);
        SetOpt(OPT_AIM_BODY, body);
        SetOpt(OPT_AIM_BONES_SET, true);
        if (b.boneHead != head)
            b.boneHead = head;
    }

    SetF32(g_cfg.aim_fov, std::clamp(b.aimFov, 1.f, 40.f));
    SetF32(g_cfg.aim_smooth, std::clamp(b.aimSmooth, 0.f, 1.f));
    SetF32(g_cfg.aim_max_dist, std::clamp(b.aimMaxDist, 10.f, 1000.f));
    SetF32(g_cfg.human_smooth, std::clamp(b.humanSmooth, 0.f, 1.f));
    SetF32(g_cfg.humanize, std::clamp(b.humanizeAmt, 0.f, 2.f));

    if (b.aimToggle != OptAimToggle())
        SetOptAimToggle(b.aimToggle);

    SetF(F_BLOCK_REPORT, b.blockReport);
    SetF(F_UNLOCK_EFFECTS, b.unlockEffects);
    SetF(F_FORCE_KILLFX, b.forceKillFx);

    SetF(F_SKIN_CURRENT, b.skinCurrent);
    {
        const uint32_t autoSkin = b.autoSkin ? 1u : 0u;
        if (g_cfg.auto_skin != autoSkin)
        {
            g_cfg.auto_skin = autoSkin;
            g_cfg_dirty = true;
        }
    }

    bool prefsChanged = false;
    if (g_cfg.pad[0] != CFG_UI_TAG)
    {
        g_cfg.pad[0] = CFG_UI_TAG;
        g_cfg_dirty = true;
        prefsChanged = true;
    }
    const uint32_t theme = static_cast<uint32_t>(std::clamp(b.themeIdx, 0, 4));
    if (g_cfg.pad[1] != theme)
    {
        g_cfg.pad[1] = theme;
        g_cfg_dirty = true;
        prefsChanged = true;
    }
    const uint32_t motion = b.reducedMotion ? 1u : 0u;
    if (g_cfg.pad[2] != motion)
    {
        g_cfg.pad[2] = motion;
        g_cfg_dirty = true;
        prefsChanged = true;
    }
    if (prefsChanged)
        ApplyMenuPreferences();

    st.lastCfgSeq = g_cfg.seq;
}

// ---------------------------------------------------------------------------
// WndProc feeding. Called from the menu branch only.
// ---------------------------------------------------------------------------
inline bool IsKeyboardMsg(UINT m)
{
    switch (m)
    {
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
    case WM_CHAR:
    case WM_SYSCHAR:
        return true;
    default:
        return false;
    }
}

inline void FeedMessage(UINT m, WPARAM w, LPARAM l)
{
    if (IsKeyboardMsg(m) && g_bind_slot)
        return; // host owns the keyboard while capturing a bind

    switch (m)
    {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP:
        if (!(l & (1ll << 30)))
        {
            const int next = (g_keyTail + 1) % kKeyQueue;
            if (next != g_keyHead)
            {
                g_keyQ[g_keyTail] = MsgRec{m, w, l};
                g_keyTail = next;
            }
        }
        break;

    case WM_CHAR:
    case WM_SYSCHAR:
        if (w >= 32 && w < 0x10000)
        {
            const int next = (g_charTail + 1) % kCharQueue;
            if (next != g_charHead)
            {
                g_charQ[g_charTail] = static_cast<wchar_t>(w);
                g_charTail = next;
            }
        }
        break;

    case WM_LBUTTONDOWN:
        ++g_leftDownPend;
        break;
    case WM_LBUTTONUP:
        ++g_leftUpPend;
        break;
    case WM_RBUTTONDOWN:
        ++g_rightDownPend;
        break;
    case WM_RBUTTONUP:
        ++g_rightUpPend;
        break;
    case WM_MOUSEWHEEL:
        g_wheelPend += GET_WHEEL_DELTA_WPARAM(w);
        break;
    default:
        break;
    }
}

// ---------------------------------------------------------------------------
// Per-frame input snapshot.
// ---------------------------------------------------------------------------
inline void PumpInput(float dt)
{
    if (!g_ui)
        return;
    Bridge &b = *g_ui;
    InputState &in = b.inp;
    in.beginFrame();
    in.dt = dt;

    if (b.hwnd)
    {
        POINT p{};
        if (GetCursorPos(&p) && ScreenToClient(b.hwnd, &p))
        {
            const float s = std::max(0.01f, b.st.uiScale);
            in.mx = static_cast<float>(p.x) / s;
            in.my = static_cast<float>(p.y) / s;
        }
    }

    const bool ld = (RawAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    const bool rd = (RawAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
    in.leftDown = ld;
    in.rightDown = rd;
    if (ld && !b.prevLeft)
        in.leftPressed = true;
    if (!ld && b.prevLeft)
        in.leftReleased = true;
    if (rd && !b.prevRight)
        in.rightPressed = true;
    if (!rd && b.prevRight)
        in.rightReleased = true;
    b.prevLeft = ld;
    b.prevRight = rd;

    if (g_leftDownPend > 0)
    {
        in.leftPressed = true;
        g_leftDownPend = 0;
    }
    if (g_leftUpPend > 0)
    {
        in.leftReleased = true;
        g_leftUpPend = 0;
    }
    if (g_rightDownPend > 0)
    {
        in.rightPressed = true;
        g_rightDownPend = 0;
    }
    if (g_rightUpPend > 0)
    {
        in.rightReleased = true;
        g_rightUpPend = 0;
    }

    if (g_wheelPend != 0)
    {
        const int notches = g_wheelPend / WHEEL_DELTA;
        if (notches != 0)
        {
            in.wheelDelta = static_cast<float>(notches);
            g_wheelPend -= notches * WHEEL_DELTA;
        }
    }

    const bool shift = (RawAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool ctrl = (RawAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    in.shiftDown = shift;
    in.ctrlDown = ctrl;
    in.keysDown[VK_SHIFT] = shift;
    in.keysDown[VK_CONTROL] = ctrl;

    while (g_keyHead != g_keyTail)
    {
        const MsgRec r = g_keyQ[g_keyHead];
        g_keyHead = (g_keyHead + 1) % kKeyQueue;
        const bool down = r.msg == WM_KEYDOWN || r.msg == WM_SYSKEYDOWN;
        if (!down)
            continue;
        const int vk = static_cast<int>(r.wp & 0xFF);
        if (vk <= 0)
            continue;
        in.keysPressed[vk] = true;
        in.lastKeyPressed = vk;
        switch (vk)
        {
        case VK_BACK:
            in.backspacePressed = true;
            break;
        case VK_DELETE:
            in.delPressed = true;
            break;
        case VK_RETURN:
            in.enterPressed = true;
            break;
        case VK_ESCAPE:
            in.escapePressed = true;
            break;
        case VK_TAB:
            in.tabPressed = true;
            break;
        case VK_UP:
            in.upPressed = true;
            break;
        case VK_DOWN:
            in.downPressed = true;
            break;
        case VK_LEFT:
            in.leftPressedK = true;
            break;
        case VK_RIGHT:
            in.rightPressedK = true;
            break;
        case VK_HOME:
            in.homePressed = true;
            break;
        case VK_END:
            in.endPressed = true;
            break;
        case VK_PRIOR:
            in.pageUpPressed = true;
            break;
        case VK_NEXT:
            in.pageDownPressed = true;
            break;
        default:
            break;
        }
    }

    while (g_charHead != g_charTail)
    {
        in.typedChars.push_back(g_charQ[g_charHead]);
        g_charHead = (g_charHead + 1) % kCharQueue;
    }
}

// ---------------------------------------------------------------------------
// Composite target. The swapchain buffer is wrapped as an IDXGISurface and
// bound as the D2D target every time (sc, w, h, format) changes.
// ---------------------------------------------------------------------------
inline bool PrepareTarget(IDXGISwapChain *sc)
{
    if (!g_ui || !sc || !g_ui->rnd.dc)
        return false;

    Bridge &b = *g_ui;

    ID3D11Texture2D *tex = nullptr;
    if (FAILED(sc->GetBuffer(0, IID_PPV_ARGS(&tex))) || !tex)
        return false;

    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(sc->GetDesc(&desc)))
    {
        tex->Release();
        return false;
    }

    const UINT w = std::max<UINT>(1, desc.BufferDesc.Width);
    const UINT h = std::max<UINT>(1, desc.BufferDesc.Height);
    const DXGI_FORMAT fmt = desc.BufferDesc.Format;

    if (!b.rnd.targetBmp || b.scKey != sc || b.tw != w || b.th != h || b.tf != fmt)
    {
        ComPtr<IDXGISurface> surf;
        if (FAILED(tex->QueryInterface(IID_PPV_ARGS(&surf))))
        {
            tex->Release();
            return false;
        }

        b.rnd.targetBmp.Reset();
        D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(fmt, D2D1_ALPHA_MODE_IGNORE));
        const HRESULT hr = b.rnd.dc->CreateBitmapFromDxgiSurface(surf.Get(), &props, &b.rnd.targetBmp);
        if (FAILED(hr) || !b.rnd.targetBmp)
        {
            b.scKey = nullptr;
            b.tf = DXGI_FORMAT_UNKNOWN;
            tex->Release();
            return false;
        }
        b.scKey = sc;
        b.tw = w;
        b.th = h;
        b.tf = fmt;
    }

    tex->Release();

    if (!b.rnd.bgBmp || b.rnd.surfaceW != w || b.rnd.surfaceH != h)
    {
        if (!b.rnd.createBackdropBitmap(w, h))
            return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Skins browser. Rebuilt only while the Skins tab is on screen.
// ---------------------------------------------------------------------------
inline void ClearSkinPane(AppState &st)
{
    st.skinOwners.clear();
    st.skinRows.clear();
}

inline SkinRow MakeRow(uint32_t item, const std::string &name, const std::string &sub,
                       bool isDefault, bool equipped, int type, bool locked)
{
    SkinRow r;
    r.item = item;
    r.name = name;
    r.sub = sub;
    r.swatch = HSVtoRGB(std::fmod(item * 0.1138f, 1.f), 0.55f, 0.86f);
    r.isDefault = isDefault;
    r.equipped = equipped;
    r.type = type;
    r.locked = locked;
    return r;
}

inline bool InventoryHas(int type, uint32_t item)
{
    for (const CatEntry &saved : g_skin_inventory)
    {
        if (saved.d && static_cast<int>(saved.a) == type && saved.c == item)
            return true;
    }
    return false;
}

inline std::string GunOwnerLabel(const std::vector<uint32_t> &ids, size_t i, int applyType)
{
    std::string label = "Weapon";
    auto found = g_gun_label.find(ids[i]);
    if (found != g_gun_label.end())
        label = found->second;
    if (applyType == 3)
    {
        switch (ids[i] / 100)
        {
        case 201:
            label = "Dagger & blades";
            break;
        case 202:
            label = "Axe & claymore";
            break;
        case 203:
            label = "Katana";
            break;
        case 206:
            label = "Bat & club";
            break;
        case 207:
            label = "Butterfly knife";
            break;
        default:
            break;
        }
    }
    else
    {
        const auto split = label.find(" - ");
        if (split != std::string::npos)
            label.resize(split);
    }
    return label;
}

inline void BuildHeroPane(AppState &st)
{
    st.skinOwners.clear();
    st.skinOwners.reserve(g_hero_ids.size());
    for (uint32_t id : g_hero_ids)
    {
        const CatEntry *first = nullptr;
        auto it = g_hero_skins.find(id);
        if (it != g_hero_skins.end() && !it->second.empty())
        {
            const int idx = it->second[0];
            if (idx >= 0 && static_cast<size_t>(idx) < g_heroes.size())
                first = &g_heroes[static_cast<size_t>(idx)];
        }
        st.skinOwners.push_back(HeroLabel(id, first));
    }

    if (st.skinOwners.empty())
    {
        st.skinOwnerSel = 0;
        st.skinOwnerTitle.clear();
        return;
    }
    st.skinOwnerSel = std::clamp(st.skinOwnerSel, 0, static_cast<int>(st.skinOwners.size()) - 1);
    st.skinOwnerTitle = st.skinOwners[static_cast<size_t>(st.skinOwnerSel)];
    const uint32_t owner = g_hero_ids[static_cast<size_t>(st.skinOwnerSel)];

    uint32_t defaultModel = 0;
    auto it = g_hero_skins.find(owner);
    if (it != g_hero_skins.end())
    {
        for (int idx : it->second)
        {
            if (idx < 0 || static_cast<size_t>(idx) >= g_heroes.size())
                continue;
            const CatEntry &e = g_heroes[static_cast<size_t>(idx)];
            if (e.b == 0)
            {
                defaultModel = e.c;
                break;
            }
        }
        if (!defaultModel && !it->second.empty())
        {
            const int idx = it->second[0];
            if (idx >= 0 && static_cast<size_t>(idx) < g_heroes.size())
                defaultModel = g_heroes[static_cast<size_t>(idx)].c;
        }
    }

    if (defaultModel && !InventoryHas(1, defaultModel))
    {
        // keep the default row visible even when the catalog does not list it
        bool present = false;
        if (it != g_hero_skins.end())
        {
            for (int idx : it->second)
                if (idx >= 0 && static_cast<size_t>(idx) < g_heroes.size() &&
                    g_heroes[static_cast<size_t>(idx)].c == defaultModel)
                {
                    present = true;
                    break;
                }
        }
        if (!present)
            st.skinRows.push_back(MakeRow(defaultModel, "Default skin", st.skinOwnerTitle, true,
                                           InventoryHas(1, defaultModel), 1, false));
    }

    if (it == g_hero_skins.end())
        return;
    for (int idx : it->second)
    {
        if (idx < 0 || static_cast<size_t>(idx) >= g_heroes.size())
            continue;
        const CatEntry &e = g_heroes[static_cast<size_t>(idx)];
        std::string name = NameOf(e);
        if (name.empty())
            name = "Default skin";
        const bool isDefault = e.b == 0 || name == "Default skin";
        st.skinRows.push_back(MakeRow(e.c, name, st.skinOwnerTitle, isDefault,
                                       InventoryHas(1, e.c), 1, false));
    }
}

inline void BuildGunPane(AppState &st, int page)
{
    const bool knives = page == 1;
    const int applyType = knives ? 3 : 2;
    const std::vector<uint32_t> &ids = knives ? g_knife_ids : g_weapon_ids;

    st.skinOwners.clear();
    st.skinOwners.reserve(ids.size());
    for (size_t i = 0; i < ids.size(); ++i)
    {
        // Artifact owners cannot be applied; do not offer them at all.
        if (knives && ids[i] / 100 == 210)
            continue;
        st.skinOwners.push_back(GunOwnerLabel(ids, i, applyType));
    }

    if (st.skinOwners.empty())
    {
        st.skinOwnerSel = 0;
        st.skinOwnerTitle.clear();
        return;
    }
    st.skinOwnerSel = std::clamp(st.skinOwnerSel, 0, static_cast<int>(st.skinOwners.size()) - 1);
    st.skinOwnerTitle = st.skinOwners[static_cast<size_t>(st.skinOwnerSel)];

    size_t ownerIndex = static_cast<size_t>(st.skinOwnerSel);
    size_t seen = 0;
    uint32_t owner = 0;
    for (size_t i = 0; i < ids.size(); ++i)
    {
        if (knives && ids[i] / 100 == 210)
            continue;
        if (seen++ == ownerIndex)
        {
            owner = ids[i];
            break;
        }
    }
    if (!owner)
        return;

    uint32_t defaultItem = 0;
    auto def = g_gun_default.find(owner);
    if (def != g_gun_default.end())
        defaultItem = def->second;

    auto found = g_gun_skins.find(owner);
    if (defaultItem && !InventoryHas(applyType, defaultItem))
    {
        bool present = false;
        if (found != g_gun_skins.end())
        {
            for (int idx : found->second)
                if (idx >= 0 && static_cast<size_t>(idx) < g_guns.size() &&
                    g_guns[static_cast<size_t>(idx)].a == defaultItem)
                {
                    present = true;
                    break;
                }
        }
        if (!present)
            st.skinRows.push_back(MakeRow(defaultItem, "Default skin", st.skinOwnerTitle, true,
                                           InventoryHas(applyType, defaultItem), applyType, false));
    }

    if (found == g_gun_skins.end())
        return;
    for (int idx : found->second)
    {
        if (idx < 0 || static_cast<size_t>(idx) >= g_guns.size())
            continue;
        const CatEntry &e = g_guns[static_cast<size_t>(idx)];
        if (e.a / 100 == 210)
            continue;
        std::string name = NameOf(e);
        if (name.empty())
            name = "Skin";
        const bool isDefault = defaultItem && e.a == defaultItem;
        st.skinRows.push_back(MakeRow(e.a, name, st.skinOwnerTitle, isDefault,
                                       InventoryHas(applyType, e.a), applyType, false));
    }
}

inline void BuildInventoryPane(AppState &st)
{
    st.skinOwners.clear();
    st.skinOwnerTitle = "Saved inventory";
    st.skinRows.clear();
    st.skinRows.reserve(g_skin_inventory.size());
    for (const CatEntry &saved : g_skin_inventory)
    {
        if (!saved.d)
            continue;
        std::string name = NameOf(saved);
        if (name.empty())
            name = saved.a == 1 ? "Character skin" : saved.a == 2 ? "Weapon skin"
                                                                 : "Knife skin";
        const int type = static_cast<int>(saved.a);
        const char *kind = type == 1 ? "Character" : type == 2 ? "Weapon"
                                                               : "Knife";
        st.skinRows.push_back(MakeRow(saved.c, name, kind, false, true, type,
                                      !g_inventory_writable));
    }
}

inline void BuildSkinPane(AppState &st)
{
    if (st.activeTab != 2)
        return;

    LoadSkinInventory();
    MigrateSkinInventory();

    if (st.skinsPage != g_ui->builtPage)
    {
        st.skinOwnerSel = 0;
        st.bs.skinSel = 0;
        st.bs.skinScroll = 0.f;
        g_ui->builtOwner = -1;
    }
    ClearSkinPane(st);

    if (!g_catalog_ready)
    {
        st.skinOwnerTitle = "Catalog not loaded";
        g_ui->builtPage = st.skinsPage;
        return;
    }

    switch (st.skinsPage)
    {
    case 0:
        BuildHeroPane(st);
        break;
    case 1:
    case 2:
        BuildGunPane(st, st.skinsPage);
        break;
    case 3:
        BuildInventoryPane(st);
        break;
    default:
        st.skinsPage = 0;
        BuildHeroPane(st);
        break;
    }

    st.bs.skinPage = st.skinsPage;
    st.bs.skinError = g_inventory_error;
    st.skinStatus = g_inventory_error.empty() ? g_cfg_error : g_inventory_error;

    const int ownerCount = static_cast<int>(st.skinOwners.size());
    if (st.skinsPage != g_ui->builtPage || st.skinOwnerSel != g_ui->builtOwner ||
        ownerCount != g_ui->builtOwnerCount)
    {
        st.bs.skinSel = 0;
        st.bs.skinScroll = 0.f;
        g_ui->builtPage = st.skinsPage;
        g_ui->builtOwner = st.skinOwnerSel;
        g_ui->builtOwnerCount = ownerCount;

        // Keep the configured selection visible when opening a page.
        if (st.skinsPage == 3)
        {
            st.bs.skinSel = 0;
        }
        else
        {
            const uint32_t want = st.skinsPage == 0 ? g_cfg.skin_hero_item
                                                     : st.skinsPage == 2 ? g_cfg.skin_gun_item
                                                                          : g_cfg.skin_knife_item;
            if (want)
            {
                for (size_t i = 0; i < st.skinRows.size(); ++i)
                    if (st.skinRows[i].item == want)
                    {
                        st.bs.skinSel = static_cast<int>(i);
                        break;
                    }
            }
        }
    }

    st.bs.skinSel = std::clamp(st.bs.skinSel, 0,
                               st.skinRows.empty() ? 0 : static_cast<int>(st.skinRows.size()) - 1);
}

// ---------------------------------------------------------------------------
// Python pane.
// ---------------------------------------------------------------------------
inline const char *PyStateText()
{
    switch (g_py_state)
    {
    case PyIdle:
        return "Ready";
    case PyRunning:
        return "Running...";
    case PyDone:
        return "Finished";
    case PyFailed:
        return "Failed";
    case PyDetached:
        return "Runner not attached";
    default:
        return "Unknown";
    }
}

inline void PreparePython(AppState &st)
{
    TextEditState &tx = st.pyEdit;
    tx.buf = g_py_script;
    tx.cap = sizeof(g_py_script);

    st.bs.pyRunning = g_py_state == PyRunning;
    st.bs.pyElapsed = 0.f;
    if (g_py_state == PyRunning)
        st.bs.pyElapsed = static_cast<float>(ImGui::GetTime() - g_py_submit_time);
    st.bs.pyStatus = PyStateText();

    if (st.activeTab == 4)
    {
        st.bs.pyOut.assign(g_py_out);
        if (g_py_scroll)
        {
            g_py_scroll = false;
            const int len = static_cast<int>(strnlen(g_py_script, sizeof(g_py_script)));
            tx.caret = len;
            tx.sel = len;
            tx.scroll = 1e9f; // clamped by the editor on the next draw
        }
    }
    else if (tx.focused)
    {
        tx.focused = false;
        tx.dragging = false;
    }
}

// ---------------------------------------------------------------------------
// Cross-boundary requests, drained after the D2D frame.
// ---------------------------------------------------------------------------
inline void RemoveSkin(int type, uint32_t item)
{
    auto it = std::find_if(g_skin_inventory.begin(), g_skin_inventory.end(),
                           [&](const CatEntry &e)
                           { return e.d && static_cast<int>(e.a) == type && e.c == item; });
    if (it == g_skin_inventory.end())
        return;
    std::vector<CatEntry> entries = g_skin_inventory;
    entries.erase(entries.begin() + (it - g_skin_inventory.begin()));
    if (!SaveSkinInventory(entries))
        return;

    uint32_t *slot = type == 1 ? &g_cfg.skin_hero_item : type == 2 ? &g_cfg.skin_gun_item
                                                                  : &g_cfg.skin_knife_item;
    if (*slot == item)
    {
        *slot = 0;
        g_cfg_dirty = true;
        SaveCfg();
    }
    if (g_ui)
        g_ui->st.toast("Removed from inventory");
}

inline void DrainRequests()
{
    if (!g_ui)
        return;
    AppState &st = g_ui->st;
    if (st.requests.empty())
        return;

    std::vector<UiRequest> reqs;
    reqs.swap(st.requests);

    for (const UiRequest &r : reqs)
    {
        switch (r.kind)
        {
        case UiRequestKind::ApplySkin:
            if (r.item)
            {
                ApplyItem(r.type, r.item);
                st.toast("Skin applied");
            }
            break;
        case UiRequestKind::RemoveSkin:
            RemoveSkin(r.type, r.item);
            break;
        case UiRequestKind::SaveConfig:
            SaveConfiguration();
            st.toast(g_cfg_error.empty() ? "Configuration saved" : "Save failed");
            break;
        case UiRequestKind::ResetConfig:
            ResetCfg();
            UiSyncFromCfg(false);
            st.toast("Defaults restored");
            break;
        case UiRequestKind::ReloadCatalog:
            LoadCatalog();
            st.toast("Catalog reloaded");
            break;
        case UiRequestKind::ReloadInventory:
            LoadSkinInventory(true);
            st.toast(g_inventory_error.empty() ? "Inventory reloaded" : "Inventory load failed");
            break;
        case UiRequestKind::RunScript:
            PySubmit();
            break;
        case UiRequestKind::ClearScript:
            g_py_script[0] = 0;
            st.pyEdit.caret = 0;
            st.pyEdit.sel = 0;
            st.pyEdit.scroll = 0.f;
            st.pyEdit.scrollX = 0.f;
            break;
        case UiRequestKind::StopScript:
            g_py_state = PyDetached;
            st.toast("Polling stopped");
            break;
        case UiRequestKind::CopyScript:
            ImGui::SetClipboardText(g_py_script);
            st.toast("Script copied");
            break;
        case UiRequestKind::CopyOutput:
            ImGui::SetClipboardText(g_py_out);
            st.toast("Output copied");
            break;
        case UiRequestKind::ClearOutput:
            g_py_out[0] = 0;
            st.bs.pyOut.clear();
            break;
        case UiRequestKind::Unload:
            UnloadOverlay();
            break;
        case UiRequestKind::ExitGame:
            SafeExitCheatAndGame();
            break;
        case UiRequestKind::ArmAimKey:
            BeginBind(1);
            break;
        case UiRequestKind::ArmMenuKey:
            BeginBind(3);
            break;
        default:
            break;
        }
    }
}

// ---------------------------------------------------------------------------
// Lifecycle.
// ---------------------------------------------------------------------------
static bool g_initFailLogged = false;

inline void EnsureInit()
{
    if (!g_hwnd || !g_device || !g_context)
        return;

    if (g_ui && (g_ui->device != g_device || g_ui->hwnd != g_hwnd))
    {
        // New device or window: throw the old renderer away first.
        if (g_ui->rnd.dc)
            g_ui->rnd.dc->SetTarget(nullptr);
        delete g_ui;
        g_ui = nullptr;
    }

    if (g_ui)
        return;

    Bridge *b = new Bridge();
    if (!b->rnd.initFromDevice(g_device, g_context))
    {
        delete b;
        if (!g_initFailLogged)
        {
            g_initFailLogged = true;
            Log("bsui: D2D device init failed; retrying each frame");
        }
        return;
    }
    g_initFailLogged = false;
    b->hwnd = g_hwnd;
    b->device = g_device;
    b->st.menuAnim = 0.f;
    b->st.menuInit = false;

    g_ui = b;
    UiSyncFromCfg(true);
    ApplyThemeNow();
}

inline void Shutdown()
{
    if (!g_ui)
        return;
    if (g_ui->rnd.dc)
        g_ui->rnd.dc->SetTarget(nullptr);
    delete g_ui;
    g_ui = nullptr;
    g_keyHead = g_keyTail = 0;
    g_charHead = g_charTail = 0;
    g_leftDownPend = g_leftUpPend = 0;
    g_rightDownPend = g_rightUpPend = 0;
    g_wheelPend = 0;
}

inline void CloseUI()
{
    if (!g_ui)
        return;
    AppState &st = g_ui->st;
    st.menuAnim = 0.f;
    st.menuDragging = false;
    st.searchOpen = false;
    st.searchText.clear();
    st.popup.kind = PopupKind::None;
    st.popup.waitingForKey = false;
    st.pyEdit.focused = false;
    st.pyEdit.dragging = false;
    st.requests.clear();

    if (g_bind_slot == 1 || g_bind_slot == 3)
    {
        g_bind_slot = 0;
        g_bind_armed = false;
    }
}

inline bool WantsTextInput()
{
    if (!g_ui)
        return false;
    const AppState &st = g_ui->st;
    return st.pyEdit.focused || st.searchOpen ||
           (st.popup.kind != PopupKind::None && st.popup.waitingForKey);
}

inline bool MenuEscapeWouldClose()
{
    if (!g_ui)
        return true;
    const AppState &st = g_ui->st;
    if (st.popup.kind != PopupKind::None)
        return false;
    if (st.pyEdit.focused)
        return false;
    if (st.searchOpen)
        return false;
    if (st.menuDragging)
        return false;
    return true;
}

// ---------------------------------------------------------------------------
// Frame. Called from the tail of RenderFrame, after ImGui's draw data.
// ---------------------------------------------------------------------------
inline void Render(IDXGISwapChain *sc, float dt)
{
    if (g_unloading)
        return;

    if (!Has(F_MENU_OPEN))
    {
        CloseUI();
        return;
    }

    EnsureInit();
    if (!g_ui)
        return;

    Bridge &b = *g_ui;
    AppState &st = b.st;

    const float pw = static_cast<float>(std::max(1u, g_client_w));
    const float ph = static_cast<float>(std::max(1u, g_client_h));
    st.physW = pw;
    st.physH = ph;

    float s = std::min(pw / 1920.f, ph / 1009.f);
    s = std::clamp(s, 0.65f, 2.2f) * std::clamp(st.bs.scaleMul, 0.5f, 2.f);
    st.uiScale = std::max(0.2f, s);

    st.layout(pw / st.uiScale, ph / st.uiScale, g_reset_menu_pos);
    g_reset_menu_pos = false;

    st.dt = dt;
    st.time += dt;

    PumpInput(dt);

    if (!PrepareTarget(sc))
        return;

    if (st.lastCfgSeq != g_cfg.seq)
        UiSyncFromCfg(false);

    ApplyThemeNow();
    BuildSkinPane(st);
    PreparePython(st);

    PyPollBridge();

    st.menuAnim = std::min(1.f, st.menuAnim + dt * 12.f);
    if (st.toastTimer > 0.f)
        st.toastTimer = std::max(0.f, st.toastTimer - dt);

    const float openT = st.menuAnim;

    // The swap chain's back buffer is about to become a D2D target: unbind the
    // OM render target and flush so no D3D work is still queued against it.
    // D2D shares this immediate context and overwrites OM/viewport state, so the
    // host's binding is saved and put back before the game's next frame.
    ID3D11RenderTargetView *prevRtv = nullptr;
    ID3D11DepthStencilView *prevDsv = nullptr;
    g_context->OMGetRenderTargets(1, &prevRtv, &prevDsv);
    UINT vpCount = 1;
    D3D11_VIEWPORT prevVp{};
    g_context->RSGetViewports(&vpCount, &prevVp);

    ID3D11RenderTargetView *nullRtv = nullptr;
    g_context->OMSetRenderTargets(1, &nullRtv, nullptr);
    g_context->Flush();

    b.rnd.beginBackdrop(st.uiScale);
    menu::renderBackdrop(b.rnd, st);
    b.rnd.endBackdrop();

    b.rnd.beginMain(st.uiScale);
    menu::render(b.rnd, st, b.inp, openT);
    ui::renderPopup(b.rnd, st, b.inp);
    const HRESULT hr = b.rnd.endMain();

    g_context->OMSetRenderTargets(1, prevRtv ? &prevRtv : &nullRtv, prevDsv);
    if (vpCount)
        g_context->RSSetViewports(1, &prevVp);
    if (prevRtv)
        prevRtv->Release();
    if (prevDsv)
        prevDsv->Release();

    if (hr == D2DERR_RECREATE_TARGET)
    {
        DrainRequests();
        b.rnd.targetBmp.Reset();
        b.rnd.bgBmp.Reset();
        b.rnd.surfaceW = 0;
        b.rnd.surfaceH = 0;
        b.scKey = nullptr;
        b.tf = DXGI_FORMAT_UNKNOWN;
        st.requests.clear();
        return;
    }

    DrainRequests();
    UiSyncToCfg();
}

} // namespace bsui
