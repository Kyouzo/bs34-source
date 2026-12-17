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

#include <d3dcompiler.h>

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

    // Shared D2D layer, opened on the game device for sampling.
    ID3D11Texture2D *gameTex = nullptr;
    ID3D11ShaderResourceView *srv = nullptr;
    IDXGIKeyedMutex *gameMutex = nullptr;
    ID3D11Device *texDevice = nullptr;
    UINT texW = 0, texH = 0;

    // Premultiplied fullscreen-triangle compositor on the game device.
    ID3D11VertexShader *quadVs = nullptr;
    ID3D11PixelShader *quadPs = nullptr;
    ID3D11SamplerState *quadSampler = nullptr;
    ID3D11BlendState *quadBlend = nullptr;
    ID3D11RasterizerState *quadRs = nullptr;
    bool quadFailed = false;

    // Back buffer mirror, opened on the game device. The scene is copied here
    // and the UI device blurs it behind the glass panels.
    ID3D11Texture2D *gameCaptureTex = nullptr;
    IDXGIKeyedMutex *gameCaptureMutex = nullptr;
    UINT capW = 0, capH = 0;
    DXGI_FORMAT capFmt = DXGI_FORMAT_UNKNOWN;

    bool prevLeft = false;
    bool prevRight = false;

    int builtPage = -1;
    int builtOwner = -1;
    int builtOwnerCount = -1;

    void ReleaseCaptureGame()
    {
        if (gameCaptureMutex) { gameCaptureMutex->Release(); gameCaptureMutex = nullptr; }
        if (gameCaptureTex) { gameCaptureTex->Release(); gameCaptureTex = nullptr; }
        rnd.releaseCaptureSource();
        capW = capH = 0;
        capFmt = DXGI_FORMAT_UNKNOWN;
    }

    void ReleaseSurface()
    {
        if (srv) { srv->Release(); srv = nullptr; }
        if (gameMutex) { gameMutex->Release(); gameMutex = nullptr; }
        if (gameTex) { gameTex->Release(); gameTex = nullptr; }
        rnd.releaseSharedTarget();
        texDevice = nullptr;
        texW = texH = 0;
    }

    ~Bridge()
    {
        ReleaseSurface();
        ReleaseCaptureGame();
        if (quadVs) quadVs->Release();
        if (quadPs) quadPs->Release();
        if (quadSampler) quadSampler->Release();
        if (quadBlend) quadBlend->Release();
        if (quadRs) quadRs->Release();
    }
};

static Bridge *g_ui = nullptr;

// Set by overlay.cpp once the IPC root resolves. Renderer reads thumbnails
// from `<ipc>\skin_icons` on demand.
static std::wstring g_icon_dir;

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
    const uint32_t theme = Pad1Theme(g_cfg.pad[1]);
    const bool valid = g_cfg.pad[0] == CFG_UI_TAG && theme <= 4;
    const int idx = valid ? static_cast<int>(theme) : 2;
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

// v2 overrides v1 when both silent bits are set.
inline bool SilentV1Active()
{
    return HasOpt(OPT_AIM_SILENT) && !HasOpt(OPT_AIM_SILENT_V2);
}
inline bool SilentV2Active()
{
    return HasOpt(OPT_AIM_SILENT_V2);
}

// Effective per-mode vischeck for the current config. Mode 1 falls back to
// the shared F_AIM_VISIBLE flag; mode 2 legacy has no visibility check.
inline bool EffectiveModeVisibility(int mode)
{
    if (mode == 1)
    {
        if (SilentV1Active())
        {
            const uint32_t code = ModeVisCode(g_cfg.reserved, 1);
            if (code == 1)
                return false;
            if (code == 2)
                return true;
        }
        return Has(F_AIM_VISIBLE);
    }
    if (SilentV2Active())
    {
        const uint32_t code = ModeVisCode(g_cfg.reserved, 2);
        if (code == 1)
            return false;
        if (code == 2)
            return true;
    }
    return false;
}

inline void UiSyncFromCfg(bool first)
{
    if (!g_ui)
        return;
    AppState &st = g_ui->st;
    BsUi &b = st.bs;
    const uint32_t prevFlags = g_cfg.flags;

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
    b.aimSilentV2 = HasOpt(OPT_AIM_SILENT_V2);
    b.aimV1Visible = EffectiveModeVisibility(1);
    b.aimV2Visible = EffectiveModeVisibility(2);
    {
        const uint32_t bone1 = ModeBoneCode(g_cfg.reserved, 1);
        const uint32_t bone2 = ModeBoneCode(g_cfg.reserved, 2);
        b.aimV1Bone = bone1 <= 5 ? static_cast<int>(bone1) : 0;
        b.aimV2Bone = bone2 <= 5 ? static_cast<int>(bone2) : 0;
        const uint32_t prio1 = ModePriorityCode(g_cfg.reserved, 1);
        const uint32_t prio2 = ModePriorityCode(g_cfg.reserved, 2);
        b.aimV1Priority = prio1 <= 4 ? static_cast<int>(prio1) : 0;
        b.aimV2Priority = prio2 <= 4 ? static_cast<int>(prio2) : 0;
    }
    {
        const uint32_t fov1 = Pad1FovByte(g_cfg.pad[1], 1);
        const uint32_t fov2 = Pad1FovByte(g_cfg.pad[1], 2);
        b.aimV1Fov = fov1 ? DecodeFovOverrideByte(fov1) : 0.f;
        b.aimV2Fov = fov2 ? DecodeFovOverrideByte(fov2) : 0.f;
        const uint32_t hit1 = Pad2HitByte(g_cfg.pad[2], 1);
        const uint32_t hit2 = Pad2HitByte(g_cfg.pad[2], 2);
        b.aimV1HitChance = hit1 ? static_cast<int>(std::clamp(hit1, 1u, 100u)) : 100;
        b.aimV2HitChance = hit2 ? static_cast<int>(std::clamp(hit2, 1u, 100u)) : 100;
    }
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
    b.boneSel = b.boneHead ? 0 : b.boneNeck ? 1 : b.boneBody ? 2 : 0;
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
    {
        const bool validTag = g_cfg.pad[0] == CFG_UI_TAG;
        const uint32_t theme = Pad1Theme(g_cfg.pad[1]);
        b.themeIdx = validTag && theme <= 4 ? static_cast<int>(theme) : 2;
        b.reducedMotion = validTag && Pad2Motion(g_cfg.pad[2]);
    }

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

    b.fly = HasOpt(OPT_MOVE_FLY);
    b.highJump = HasOpt(OPT_MOVE_HIGHJUMP);
    b.speedhack = HasOpt(OPT_MOVE_SPEED);
    b.telekill = HasOpt(OPT_MOVE_TELEKILL);

    if (first)
    {
        b.scaleMul = 1.f;
        b.blur = 24.f;
        b.glassAlpha = 1.f;
        b.bgPreset = 0;
        st.lastCfgSeq = g_cfg.seq;
    }
    else if (prevFlags != g_cfg.flags)
    {
        melora::DiagNote("bsui: cfg->ui flags %08x -> %08x seq=%u", prevFlags, g_cfg.flags, g_cfg.seq);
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
    const uint32_t prevFlags = g_cfg.flags;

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
    SetOpt(OPT_AIM_SILENT_V2, b.aimSilentV2);
    SetF(F_AIM_VISIBLE, b.aimVisibleOnly);
    SetF(F_AIM_TEAM, b.aimTeam);
    SetOpt(OPT_AIM_IGNORE_KNOCKED, b.ignoreKnocked);
    SetF(F_AIM_FOV_CIRCLE, b.fovCircle);
    SetColor(g_cfg.col_fov, b.colFov);
    SetF(F_AIM_HUMANIZE, b.humanize);
    SetF(F_AIM_PREDICT, b.predict);
    SetF(F_RECOIL, b.recoil);

    {
        // One bone at a time: the dropdown picks it, the OPT bits follow.
        const int sel = std::clamp(b.boneSel, 0, 2);
        const bool head = sel == 0, neck = sel == 1, body = sel == 2;
        SetOpt(OPT_AIM_HEAD, head);
        SetOpt(OPT_AIM_NECK, neck);
        SetOpt(OPT_AIM_BODY, body);
        SetOpt(OPT_AIM_BONES_SET, true);
        b.boneHead = head;
        b.boneNeck = neck;
        b.boneBody = body;
        if (g_cfg.aim_bone != sel)
        {
            g_cfg.aim_bone = sel;
            g_cfg_dirty = true;
        }
    }

    SetF32(g_cfg.aim_fov, std::clamp(b.aimFov, 1.f, 40.f));
    SetF32(g_cfg.aim_smooth, std::clamp(b.aimSmooth, 0.f, 1.f));
    SetF32(g_cfg.aim_max_dist, std::clamp(b.aimMaxDist, 10.f, 1000.f));
    SetF32(g_cfg.human_smooth, std::clamp(b.humanSmooth, 0.f, 1.f));
    SetF32(g_cfg.humanize, std::clamp(b.humanizeAmt, 0.f, 2.f));

    {
        // Per-mode silent settings. Write only when the mirror differs from
        // the effective decoded value so untouched legacy configs stay byte-identical.
        const bool vis1 = b.aimV1Visible;
        if (vis1 != EffectiveModeVisibility(1))
        {
            const uint32_t next = WithModeVis(g_cfg.reserved, 1, vis1 ? 2u : 1u);
            if (next != g_cfg.reserved)
            {
                g_cfg.reserved = next;
                g_cfg_dirty = true;
            }
        }
        const bool vis2 = b.aimV2Visible;
        if (vis2 != EffectiveModeVisibility(2))
        {
            const uint32_t next = WithModeVis(g_cfg.reserved, 2, vis2 ? 2u : 1u);
            if (next != g_cfg.reserved)
            {
                g_cfg.reserved = next;
                g_cfg_dirty = true;
            }
        }
        const uint32_t bone1 = static_cast<uint32_t>(std::clamp(b.aimV1Bone, 0, 5));
        const uint32_t curBone1 = ModeBoneCode(g_cfg.reserved, 1);
        if (bone1 != (curBone1 <= 5 ? curBone1 : 0u))
        {
            const uint32_t next = WithModeBone(g_cfg.reserved, 1, bone1);
            if (next != g_cfg.reserved)
            {
                g_cfg.reserved = next;
                g_cfg_dirty = true;
            }
        }
        const uint32_t bone2 = static_cast<uint32_t>(std::clamp(b.aimV2Bone, 0, 5));
        const uint32_t curBone2 = ModeBoneCode(g_cfg.reserved, 2);
        if (bone2 != (curBone2 <= 5 ? curBone2 : 0u))
        {
            const uint32_t next = WithModeBone(g_cfg.reserved, 2, bone2);
            if (next != g_cfg.reserved)
            {
                g_cfg.reserved = next;
                g_cfg_dirty = true;
            }
        }
        const uint32_t prio1 = static_cast<uint32_t>(std::clamp(b.aimV1Priority, 0, 4));
        const uint32_t curPrio1 = ModePriorityCode(g_cfg.reserved, 1);
        if (prio1 != (curPrio1 <= 4 ? curPrio1 : 0u))
        {
            const uint32_t next = WithModePriority(g_cfg.reserved, 1, prio1);
            if (next != g_cfg.reserved)
            {
                g_cfg.reserved = next;
                g_cfg_dirty = true;
            }
        }
        const uint32_t prio2 = static_cast<uint32_t>(std::clamp(b.aimV2Priority, 0, 4));
        const uint32_t curPrio2 = ModePriorityCode(g_cfg.reserved, 2);
        if (prio2 != (curPrio2 <= 4 ? curPrio2 : 0u))
        {
            const uint32_t next = WithModePriority(g_cfg.reserved, 2, prio2);
            if (next != g_cfg.reserved)
            {
                g_cfg.reserved = next;
                g_cfg_dirty = true;
            }
        }
        for (int mode = 1; mode <= 2; ++mode)
        {
            const float wantedFov = std::clamp(mode == 1 ? b.aimV1Fov : b.aimV2Fov, 0.f, 40.f);
            const uint32_t byte = Pad1FovByte(g_cfg.pad[1], mode);
            const float currentFov = byte ? DecodeFovOverrideByte(byte) : 0.f;
            uint32_t nextPad1 = g_cfg.pad[1];
            if (wantedFov <= 0.f)
            {
                if (byte != 0)
                    nextPad1 = WithPad1FovByte(nextPad1, mode, 0);
            }
            else if (std::fabs(wantedFov - currentFov) >= 0.001f)
            {
                nextPad1 = WithPad1FovByte(nextPad1, mode, EncodeFovOverrideByte(wantedFov));
            }
            if (nextPad1 != g_cfg.pad[1])
            {
                g_cfg.pad[1] = nextPad1;
                g_cfg_dirty = true;
            }

            const int wantedHit = std::clamp(mode == 1 ? b.aimV1HitChance : b.aimV2HitChance, 1, 100);
            const uint32_t hitByte = Pad2HitByte(g_cfg.pad[2], mode);
            const int currentHit = hitByte ? static_cast<int>(std::clamp(hitByte, 1u, 100u)) : 100;
            if (wantedHit != currentHit)
            {
                const uint32_t encoded = wantedHit >= 100 ? 0u : static_cast<uint32_t>(wantedHit);
                const uint32_t nextPad2 = WithPad2HitByte(g_cfg.pad[2], mode, encoded);
                if (nextPad2 != g_cfg.pad[2])
                {
                    g_cfg.pad[2] = nextPad2;
                    g_cfg_dirty = true;
                }
            }
        }
    }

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

    SetOpt(OPT_MOVE_FLY, b.fly);
    SetOpt(OPT_MOVE_HIGHJUMP, b.highJump);
    SetOpt(OPT_MOVE_SPEED, b.speedhack);
    SetOpt(OPT_MOVE_TELEKILL, b.telekill);

    bool prefsChanged = false;
    if (g_cfg.pad[0] != CFG_UI_TAG)
    {
        g_cfg.pad[0] = CFG_UI_TAG;
        g_cfg_dirty = true;
        prefsChanged = true;
    }
    const uint32_t theme = static_cast<uint32_t>(std::clamp(b.themeIdx, 0, 4));
    {
        const uint32_t next = WithPad1Theme(g_cfg.pad[1], theme);
        if (next != g_cfg.pad[1])
        {
            g_cfg.pad[1] = next;
            g_cfg_dirty = true;
            prefsChanged = true;
        }
    }
    {
        const uint32_t next = WithPad2Motion(g_cfg.pad[2], b.reducedMotion);
        if (next != g_cfg.pad[2])
        {
            g_cfg.pad[2] = next;
            g_cfg_dirty = true;
            prefsChanged = true;
        }
    }
    if (prefsChanged)
        ApplyMenuPreferences();

    st.lastCfgSeq = g_cfg.seq;
    if (prevFlags != g_cfg.flags)
        melora::DiagNote("bsui: ui->cfg flags %08x -> %08x seq=%u", prevFlags, g_cfg.flags, g_cfg.seq);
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
// Composite path.
//
// The engine's D3D11 device lacks D3D11_CREATE_DEVICE_BGRA_SUPPORT, so Direct2D
// cannot attach to it (D2D1CreateDevice -> E_INVALIDARG, measured). The UI
// renders on its own BGRA device into a keyed-mutex shared texture; this side
// opens that texture on the game device and draws it with a premultiplied
// fullscreen triangle after ImGui, which is where the old D2D layer sat.
// ---------------------------------------------------------------------------
// Rate-limited diagnostic: one line per failure site per second, with the
// number of repeats collapsed. No local statics (threadSafeInit- build).
struct UiDiagSlot {
    const char *key;
    ULONGLONG last;
    unsigned suppressed;
};
static UiDiagSlot g_uiDiagSlots[16] = {};

inline void UiDiag(const char *key, const char *fmt, ...)
{
    ULONGLONG now = GetTickCount64();
    int slot = -1;
    int oldest = 0;
    for (int i = 0; i < 16; ++i)
    {
        if (g_uiDiagSlots[i].key == key) { slot = i; break; }
        if (g_uiDiagSlots[i].last < g_uiDiagSlots[oldest].last) oldest = i;
    }
    if (slot < 0) slot = oldest;
    UiDiagSlot &s = g_uiDiagSlots[slot];
    if (s.key == key && now - s.last < 1000)
    {
        s.suppressed++;
        return;
    }
    const unsigned suppressed = (s.key == key) ? s.suppressed : 0;
    s.key = key;
    s.last = now;
    s.suppressed = 0;
    char msg[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);
    if (suppressed)
        Log("%s (x%u more)", msg, suppressed + 1);
    else
        Log("%s", msg);
}

inline bool EnsureCompositePipeline(Bridge &b)
{
    if (b.quadPs)
        return true;
    if (b.quadFailed)
        return false;

    static const char kSrc[] =
        "Texture2D uiTex : register(t0);\n"
        "SamplerState uiSmp : register(s0);\n"
        "struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
        "VSOut VSMain(uint id : SV_VertexID) {\n"
        "    VSOut o;\n"
        "    float2 uv = float2((id << 1) & 2, id & 2);\n"
        "    o.uv = uv;\n"
        "    o.pos = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);\n"
        "    return o;\n"
        "}\n"
        "float4 PSMain(VSOut i) : SV_Target { return uiTex.Sample(uiSmp, i.uv); }\n";

    ID3DBlob *vsBlob = nullptr;
    ID3DBlob *psBlob = nullptr;
    ID3DBlob *err = nullptr;
    HRESULT hr = D3DCompile(kSrc, sizeof(kSrc) - 1, "bsui_composite", nullptr, nullptr,
                            "VSMain", "vs_4_0", 0, 0, &vsBlob, &err);
    if (err) { err->Release(); err = nullptr; }
    if (FAILED(hr))
    {
        b.quadFailed = true;
        Log("bsui: composite VS compile failed hr=%08lx", static_cast<unsigned long>(hr));
        return false;
    }
    hr = D3DCompile(kSrc, sizeof(kSrc) - 1, "bsui_composite", nullptr, nullptr,
                    "PSMain", "ps_4_0", 0, 0, &psBlob, &err);
    if (err) { err->Release(); err = nullptr; }
    if (FAILED(hr) || !psBlob)
    {
        if (vsBlob) vsBlob->Release();
        if (psBlob) psBlob->Release();
        b.quadFailed = true;
        Log("bsui: composite PS compile failed hr=%08lx", static_cast<unsigned long>(hr));
        return false;
    }
    hr = g_device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(),
                                      nullptr, &b.quadVs);
    if (SUCCEEDED(hr))
        hr = g_device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(),
                                         nullptr, &b.quadPs);
    if (vsBlob) vsBlob->Release();
    if (psBlob) psBlob->Release();
    if (FAILED(hr))
    {
        b.quadFailed = true;
        Log("bsui: composite shaders failed hr=%08lx", static_cast<unsigned long>(hr));
        return false;
    }

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    hr = g_device->CreateSamplerState(&sd, &b.quadSampler);
    if (FAILED(hr))
    {
        b.quadFailed = true;
        Log("bsui: composite sampler failed hr=%08lx", static_cast<unsigned long>(hr));
        return false;
    }

    // The D2D layer is premultiplied: ONE / INV_SRC_ALPHA, not ImGui's blend.
    D3D11_BLEND_DESC bd{};
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    hr = g_device->CreateBlendState(&bd, &b.quadBlend);
    if (FAILED(hr))
    {
        b.quadFailed = true;
        Log("bsui: composite blend failed hr=%08lx", static_cast<unsigned long>(hr));
        return false;
    }

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    hr = g_device->CreateRasterizerState(&rd, &b.quadRs);
    if (FAILED(hr))
    {
        b.quadFailed = true;
        Log("bsui: composite rasterizer failed hr=%08lx", static_cast<unsigned long>(hr));
        return false;
    }
    return true;
}

inline bool EnsureSurface(Bridge &b, UINT w, UINT h)
{
    w = std::max<UINT>(1, w);
    h = std::max<UINT>(1, h);
    if (b.srv && b.texDevice == g_device && b.texW == w && b.texH == h)
        return true;

    b.ReleaseSurface();
    if (!b.rnd.createSharedTarget(w, h))
    {
        UiDiag("surface.shared", "bsui: createSharedTarget %ux%u failed", w, h);
        return false;
    }
    if (!b.rnd.sharedHnd)
    {
        UiDiag("surface.hnd", "bsui: shared target has no shared handle");
        return false;
    }

    HRESULT hr = g_device->OpenSharedResource(b.rnd.sharedHnd, __uuidof(ID3D11Texture2D),
                                              reinterpret_cast<void **>(&b.gameTex));
    if (FAILED(hr) || !b.gameTex)
    {
        Log("bsui: OpenSharedResource failed hr=%08lx", static_cast<unsigned long>(hr));
        b.ReleaseSurface();
        return false;
    }
    hr = g_device->CreateShaderResourceView(b.gameTex, nullptr, &b.srv);
    if (FAILED(hr) || !b.srv)
    {
        Log("bsui: CreateShaderResourceView(shared) failed hr=%08lx", static_cast<unsigned long>(hr));
        b.ReleaseSurface();
        return false;
    }
    hr = b.gameTex->QueryInterface(IID_PPV_ARGS(&b.gameMutex));
    if (FAILED(hr) || !b.gameMutex)
    {
        Log("bsui: QI shared mutex (host) failed hr=%08lx", static_cast<unsigned long>(hr));
        b.ReleaseSurface();
        return false;
    }
    if (!EnsureCompositePipeline(b))
    {
        b.ReleaseSurface();
        return false;
    }

    b.texDevice = g_device;
    b.texW = w;
    b.texH = h;
    return true;
}

// Mirrors the swap chain buffer into a shared texture on the UI device. The
// copy has to match the buffer size and format, so this follows the back buffer,
// not the client rect (the 1334x750 render scale case).
inline bool EnsureCapture(Bridge &b, IDXGISwapChain *sc)
{
    if (!sc || !g_device)
        return false;
    ID3D11Texture2D *back = nullptr;
    HRESULT hr = sc->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&back));
    if (FAILED(hr) || !back)
    {
        UiDiag("capture.getbuffer", "bsui: capture GetBuffer(0) failed hr=%08lx",
            static_cast<unsigned long>(hr));
        return false;
    }
    D3D11_TEXTURE2D_DESC bd{};
    back->GetDesc(&bd);
    back->Release();
    if (bd.Width == 0 || bd.Height == 0)
    {
        UiDiag("capture.zero", "bsui: capture backbuffer is %ux%u", bd.Width, bd.Height);
        return false;
    }

    if (b.gameCaptureTex && b.gameCaptureMutex &&
        b.capW == bd.Width && b.capH == bd.Height && b.capFmt == bd.Format)
        return true;

    b.ReleaseCaptureGame();
    if (!b.rnd.createCaptureSource(bd.Format, bd.Width, bd.Height) || !b.rnd.captureHnd)
    {
        Log("bsui: capture source failed fmt=%u %ux%u", static_cast<unsigned>(bd.Format),
            bd.Width, bd.Height);
        return false;
    }
    hr = g_device->OpenSharedResource(b.rnd.captureHnd, __uuidof(ID3D11Texture2D),
                                      reinterpret_cast<void **>(&b.gameCaptureTex));
    if (FAILED(hr) || !b.gameCaptureTex)
    {
        Log("bsui: OpenSharedResource(capture) failed hr=%08lx", static_cast<unsigned long>(hr));
        b.ReleaseCaptureGame();
        return false;
    }
    hr = b.gameCaptureTex->QueryInterface(IID_PPV_ARGS(&b.gameCaptureMutex));
    if (FAILED(hr) || !b.gameCaptureMutex)
    {
        Log("bsui: QI capture mutex (host) failed hr=%08lx", static_cast<unsigned long>(hr));
        b.ReleaseCaptureGame();
        return false;
    }
    b.capW = bd.Width;
    b.capH = bd.Height;
    b.capFmt = bd.Format;
    Log("bsui: capture mirror ready fmt=%u %ux%u", static_cast<unsigned>(bd.Format),
        bd.Width, bd.Height);
    return true;
}

inline void CaptureBackbuffer(Bridge &b, IDXGISwapChain *sc, bool doCopy)
{
    if (!b.gameCaptureTex || !b.gameCaptureMutex || !g_context)
        return;
    ID3D11Texture2D *back = nullptr;
    if (doCopy && (!sc || FAILED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&back))) || !back))
    {
        if (back) { back->Release(); back = nullptr; }
        UiDiag("capture.back", "bsui: capture backbuffer unavailable");
        return;
    }
    HRESULT hr = b.gameCaptureMutex->AcquireSync(0, 16);
    if (keyedAcquireHeld(hr))
    {
        if (hr == WAIT_ABANDONED) UiDiag("capture.abandoned", "bsui: capture host mutex abandoned, recovered");
        if (doCopy && back)
        {
            g_context->CopyResource(b.gameCaptureTex, back);
            g_context->Flush(); // cross-device visibility for the UI thread's read
        }
        // The key handoff runs even on a skipped copy: the consumer still
        // samples the previous frame's content through the same mutex.
        HRESULT rhr = b.gameCaptureMutex->ReleaseSync(1);
        if (FAILED(rhr))
            UiDiag("capture.rel1", "bsui: capture host ReleaseSync(1) hr=%08lx",
                static_cast<unsigned long>(rhr));
    }
    else
    {
        // Timeout: leave the key with the UI thread; it takes 1 next frame.
        UiDiag("capture.acq0", "bsui: capture host AcquireSync(0) hr=%08lx",
            static_cast<unsigned long>(hr));
    }
    if (back)
        back->Release();
}

inline void DrawComposite(Bridge &b)
{
    if (!b.srv || !b.gameMutex || !b.quadPs || !g_rtv || !g_width || !g_height)
    {
        UiDiag("comp.guard", "bsui: DrawComposite skipped srv=%d mutex=%d ps=%d rtv=%d %ux%u",
            b.srv ? 1 : 0, b.gameMutex ? 1 : 0, b.quadPs ? 1 : 0, g_rtv ? 1 : 0,
            g_width, g_height);
        return;
    }
    HRESULT hr = b.gameMutex->AcquireSync(1, 32);
    if (!keyedAcquireHeld(hr))
    {
        UiDiag("comp.acq1", "bsui: composite AcquireSync(1) hr=%08lx",
            static_cast<unsigned long>(hr));
        return;
    }
    if (hr == WAIT_ABANDONED) UiDiag("comp.abandoned", "bsui: composite mutex abandoned, recovered");

    g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
    D3D11_VIEWPORT vp{0.f, 0.f, static_cast<float>(g_width), static_cast<float>(g_height), 0.f, 1.f};
    g_context->RSSetViewports(1, &vp);
    g_context->RSSetState(b.quadRs);
    g_context->OMSetBlendState(b.quadBlend, nullptr, 0xFFFFFFFF);
    g_context->IASetInputLayout(nullptr);
    g_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g_context->VSSetShader(b.quadVs, nullptr, 0);
    g_context->PSSetShader(b.quadPs, nullptr, 0);
    g_context->PSSetShaderResources(0, 1, &b.srv);
    g_context->PSSetSamplers(0, 1, &b.quadSampler);
    g_context->Draw(3, 0);

    ID3D11ShaderResourceView *none = nullptr;
    g_context->PSSetShaderResources(0, 1, &none);
    hr = b.gameMutex->ReleaseSync(0);
    if (FAILED(hr))
        UiDiag("comp.rel0", "bsui: composite ReleaseSync(0) hr=%08lx",
            static_cast<unsigned long>(hr));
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
        st.bs.skinPreview = -1;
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
        st.bs.skinPreview = -1;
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
    if (st.bs.skinPreview >= static_cast<int>(st.skinRows.size()))
        st.bs.skinPreview = -1;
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
// One diagnostic line whenever the client/scale geometry changes.
static UINT g_diagW = 0, g_diagH = 0;
static int g_diagScale = 0;
// Back-buffer mirror pacing: a blurred backdrop one frame old is invisible
// behind the glass, so the copy runs on even ticks only.
static unsigned g_glass_tick = 0;
static int g_recreateCount = 0;
static bool g_firstFrameLogged = false;

static char g_uiLogRing[32][192];
static int g_uiLogNext = 0;
inline void UiDiagLogLine(const char *line)
{
    // Renderer diagnostics fire every frame while a failure persists; log a
    // line only when it differs from any of the last 32 seen.
    for (int i = 0; i < 32; ++i)
        if (g_uiLogRing[i][0] && strcmp(g_uiLogRing[i], line) == 0)
            return;
    strncpy_s(g_uiLogRing[g_uiLogNext], sizeof(g_uiLogRing[g_uiLogNext]), line, _TRUNCATE);
    g_uiLogNext = (g_uiLogNext + 1) & 31;
    Log("%s", line);
}

inline void EnsureInit()
{
    if (!g_hwnd || !g_device || !g_context)
        return;

    if (!g_ui)
        melora::DiagLog = &UiDiagLogLine;

    if (g_ui && (g_ui->device != g_device || g_ui->hwnd != g_hwnd))
    {
        // New device or window: throw the old renderer away first.
        if (g_ui->rnd.dc)
            g_ui->rnd.dc->SetTarget(nullptr);
        delete g_ui;
        g_ui = nullptr;
    }

    if (g_ui)
    {
        // The icon dir comes from the init thread; the render thread can win
        // that race, so re-arm it here. setIconDir is a no-op when unchanged.
        g_ui->rnd.setIconDir(g_icon_dir);
        return;
    }

    Bridge *b = new Bridge();
    if (!b->rnd.initDevice())
    {
        delete b;
        if (!g_initFailLogged)
        {
            g_initFailLogged = true;
            Log("bsui: D2D private device init failed; retrying each frame");
        }
        return;
    }
    g_initFailLogged = false;
    b->hwnd = g_hwnd;
    b->device = g_device;
    b->rnd.setIconDir(g_icon_dir);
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

    // Size the shared layer to the client area; the compositor stretches it to
    // the back buffer, so a resolution change only rebuilds this texture.
    if (!EnsureSurface(b, std::max(1u, g_client_w), std::max(1u, g_client_h)))
        return;

    if (g_diagW != g_client_w || g_diagH != g_client_h ||
        g_diagScale != static_cast<int>(st.uiScale * 1000.f))
    {
        g_diagW = g_client_w;
        g_diagH = g_client_h;
        g_diagScale = static_cast<int>(st.uiScale * 1000.f);
        Log("bsui geom client=%ux%u bb=%ux%u scale=%.3f win=%.0fx%.0f menu=%.0f,%.0f %.0fx%.0f",
            g_client_w, g_client_h, g_width, g_height, st.uiScale,
            st.winW, st.winH, st.menuX, st.menuY, st.menuW, st.menuH);
    }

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

    // D2D runs on its own device/context; the game context is untouched until
    // the composite below. A missed sync is a skipped frame, never a stall.
    if (!b.rnd.acquireShared())
        return;

    // The glass input is this frame's scene: capture before any D2D drawing.
    // The mirror is a full back-buffer copy plus a cross-device Flush, so pay
    // it only when a frosted panel is actually visible, and every other frame.
    b.rnd.blurSourceValid = false;
    const bool wantGlass = st.theme.blurAmount > 0.5f && openT > 0.01f;
    if (wantGlass && EnsureCapture(b, sc))
    {
        const bool doCopy = (g_glass_tick++ & 1u) == 0;
        CaptureBackbuffer(b, sc, doCopy);
        b.rnd.blurSourceValid = b.rnd.acquireCapture();
    }

    b.rnd.beginMain(st.uiScale);
    menu::render(b.rnd, st, b.inp, openT);
    ui::renderPopup(b.rnd, st, b.inp);
    const HRESULT hr = b.rnd.endMain();
    b.rnd.releaseCapture();
    b.rnd.releaseShared();

    if (hr == D2DERR_RECREATE_TARGET)
    {
        g_recreateCount++;
        Log("bsui: D2DERR_RECREATE_TARGET n=%d, rebuilding UI device", g_recreateCount);
        DrainRequests();
        st.requests.clear();
        b.ReleaseSurface();
        b.ReleaseCaptureGame();
        b.rnd.shutdown();
        if (!b.rnd.initDevice())
        {
            Log("bsui: UI device recreate failed; dropping bridge");
            Shutdown();
        }
        g_diagW = g_diagH = 0;
        g_diagScale = 0;
        return;
    }
    if (FAILED(hr))
    {
        UiDiag("endmain.fail", "bsui: endMain failed hr=%08lx, skipping composite",
            static_cast<unsigned long>(hr));
        DrainRequests();
        UiSyncToCfg();
        return;
    }

    DrawComposite(b);

    if (!g_firstFrameLogged)
    {
        g_firstFrameLogged = true;
        Log("bsui: first frame drawn %ux%u", g_client_w, g_client_h);
    }

    DrainRequests();
    UiSyncToCfg();
}

} // namespace bsui
