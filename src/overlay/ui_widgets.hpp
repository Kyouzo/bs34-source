
// ================================================================================
// [Telegram] Bot: @imguisource_bot | Channel: @ImGui_Source_FIXNEY (ImGui Source) | Second: @il2cpp_src (shit src 🧨)
// ================================================================================

#pragma once
#include "ui_logo.hpp"
#include "ui_renderer.hpp"
#include "ui_state.hpp"
#include <cmath>

namespace melora::ui {

inline bool blocked(const AppState& st) {
    return st.popup.kind != PopupKind::None;
}

// =========================================================================
// CRISP VECTOR ICONS (Matching melora photo 1:1!)
// =========================================================================
inline void drawMeloraGem(Renderer& r, float cx, float cy, float sz, const Color& acc, float alpha) {
    // Soft violet aura behind brand crystal
    r.drawRadialGlow(cx, cy, sz * 1.45f, sz * 1.45f, acc.withAlpha(0.45f * alpha), acc.withAlpha(0.f));
    // Faceted vertical gem / diamond crystal
    std::vector<Vec2> gem = {
        { cx,            cy - sz * 0.62f },
        { cx + sz * 0.40f, cy - sz * 0.16f },
        { cx + sz * 0.34f, cy + sz * 0.42f },
        { cx,            cy + sz * 0.64f },
        { cx - sz * 0.34f, cy + sz * 0.42f },
        { cx - sz * 0.40f, cy - sz * 0.16f }
    };
    r.fillPolygon(gem, acc.withAlpha(alpha));
    // Bright top facet gleam
    std::vector<Vec2> facet = {
        { cx,            cy - sz * 0.62f },
        { cx + sz * 0.36f, cy - sz * 0.14f },
        { cx,            cy + sz * 0.05f },
        { cx - sz * 0.36f, cy - sz * 0.14f }
    };
    r.fillPolygon(facet, Color::Lerp(acc, Color::FromHex(0xFFFFFF), 0.38f).withAlpha(0.75f * alpha));
}

inline void drawMouseIcon(Renderer& r, float cx, float cy, float sz, const Color& c) {
    float w = sz * 0.68f, h = sz * 1.02f;
    r.fillRoundedRect({ cx - w * 0.5f, cy - h * 0.5f, w, h }, w * 0.48f, c);
    // Tiny dark scroll-wheel dot near top center
    r.fillRoundedRect({ cx - 1.1f, cy - h * 0.30f, 2.2f, 3.6f }, 1.f, Color::FromRGB(28, 22, 36, (uint8_t)(c.a * 255)));
}

inline void drawEyeIcon(Renderer& r, float cx, float cy, float sz, const Color& c) {
    // Clean almond eye outline + pupil
    std::vector<Vec2> top = {
        { cx - sz * 0.54f, cy },
        { cx - sz * 0.25f, cy - sz * 0.30f },
        { cx,              cy - sz * 0.36f },
        { cx + sz * 0.25f, cy - sz * 0.30f },
        { cx + sz * 0.54f, cy }
    };
    std::vector<Vec2> bot = {
        { cx - sz * 0.54f, cy },
        { cx - sz * 0.25f, cy + sz * 0.30f },
        { cx,              cy + sz * 0.36f },
        { cx + sz * 0.25f, cy + sz * 0.30f },
        { cx + sz * 0.54f, cy }
    };
    r.strokePolyline(top, c, 1.45f, false);
    r.strokePolyline(bot, c, 1.45f, false);
    r.fillCircle(cx, cy, sz * 0.18f, c);
}

inline void drawGridIcon(Renderer& r, float cx, float cy, float sz, const Color& c) {
    float cell = sz * 0.36f, gap = sz * 0.14f;
    float ox = cx - cell - gap * 0.5f, oy = cy - cell - gap * 0.5f;
    r.fillRoundedRect({ ox, oy, cell, cell }, 1.6f, c);
    r.fillRoundedRect({ ox + cell + gap, oy, cell, cell }, 1.6f, c);
    r.fillRoundedRect({ ox, oy + cell + gap, cell, cell }, 1.6f, c);
    r.fillRoundedRect({ ox + cell + gap, oy + cell + gap, cell, cell }, 1.6f, c);
}

inline void drawBrushIcon(Renderer& r, float cx, float cy, float sz, const Color& c) {
    // Angled sleek paintbrush silhouette
    r.drawLine(cx - sz * 0.38f, cy + sz * 0.38f, cx + sz * 0.38f, cy - sz * 0.38f, c, 2.2f);
    r.fillCircle(cx - sz * 0.36f, cy + sz * 0.36f, sz * 0.16f, c);
}

inline void drawFolderIcon(Renderer& r, float cx, float cy, float sz, const Color& c) {
    float w = sz * 0.96f, h = sz * 0.68f;
    r.fillRoundedRect({ cx - w * 0.5f, cy - h * 0.5f - 1.5f, w * 0.44f, h * 0.36f }, 1.8f, c);
    r.fillRoundedRect({ cx - w * 0.5f, cy - h * 0.30f, w, h * 0.85f }, 2.2f, c);
}

inline void drawSearchIcon(Renderer& r, float cx, float cy, float sz, const Color& c) {
    float rad = sz * 0.34f;
    r.strokeCircle(cx - sz * 0.08f, cy - sz * 0.08f, rad, c, 1.6f);
    r.drawLine(cx + sz * 0.16f, cy + sz * 0.16f, cx + sz * 0.44f, cy + sz * 0.44f, c, 1.8f);
}

inline void drawGearIcon(Renderer& r, float cx, float cy, float sz, const Color& c) {
    float rOut = sz * 0.44f, rIn = sz * 0.20f;
    r.strokeCircle(cx, cy, sz * 0.28f, c, 1.55f);
    for (int i = 0; i < 8; ++i) {
        float a = i * (3.14159265f * 0.25f);
        r.drawLine(cx + std::cos(a) * (sz * 0.32f), cy + std::sin(a) * (sz * 0.32f),
                   cx + std::cos(a) * rOut,          cy + std::sin(a) * rOut, c, 1.7f);
    }
    (void)rIn;
}

inline void drawDotsIcon(Renderer& r, float cx, float cy, const Color& c) {
    r.fillCircle(cx - 5.f, cy, 1.35f, c);
    r.fillCircle(cx,       cy, 1.35f, c);
    r.fillCircle(cx + 5.f, cy, 1.35f, c);
}

inline void drawChevronDown(Renderer& r, float cx, float cy, float sz, const Color& c) {
    r.strokePolyline({
        { cx - sz * 0.45f, cy - sz * 0.20f },
        { cx,              cy + sz * 0.26f },
        { cx + sz * 0.45f, cy - sz * 0.20f }
    }, c, 1.5f, false);
}

// =========================================================================
// POPUP OPENERS
// =========================================================================
inline void openDropdown(AppState& st, const std::string& id, int* ptr,
                         const std::vector<std::string>& opts, float px, float py, float w) {
    st.popup = PopupState{};
    st.popup.kind = PopupKind::Dropdown;
    st.popup.justOpened = true;
    st.popup.id = id;
    st.popup.intPtr = ptr;
    st.popup.options = opts;
    st.popup.w = w;
    st.popup.h = 12.f + opts.size() * 32.f;
    st.popup.x = std::clamp(px, 12.f, std::max(12.f, st.winW - st.popup.w - 12.f));
    st.popup.y = std::clamp(py, 12.f, std::max(12.f, st.winH - st.popup.h - 12.f));
}

inline void openMultiHitbox(AppState& st, const std::string& id,
                            bool* h0, bool* h1, bool* h2, bool* h3, bool* h4,
                            float px, float py, float w) {
    st.popup = PopupState{};
    st.popup.kind = PopupKind::MultiHitbox;
    st.popup.justOpened = true;
    st.popup.id = id;
    st.popup.hbPtrs[0] = h0; st.popup.hbPtrs[1] = h1; st.popup.hbPtrs[2] = h2;
    st.popup.hbPtrs[3] = h3; st.popup.hbPtrs[4] = h4;
    st.popup.w = w;
    st.popup.h = 12.f + 5 * 32.f;
    st.popup.x = std::clamp(px, 12.f, std::max(12.f, st.winW - st.popup.w - 12.f));
    st.popup.y = std::clamp(py, 12.f, std::max(12.f, st.winH - st.popup.h - 12.f));
}

inline void openColorPicker(AppState& st, const std::string& id, const std::string& title, Color* col, float px, float py) {
    st.popup = PopupState{};
    st.popup.kind = PopupKind::ColorPicker;
    st.popup.justOpened = true;
    st.popup.id = id;
    st.popup.title = title;
    st.popup.colorPtr = col;
    st.popup.w = 248.f;
    st.popup.h = 264.f;
    st.popup.x = std::clamp(px, 12.f, std::max(12.f, st.winW - st.popup.w - 12.f));
    st.popup.y = std::clamp(py, 12.f, std::max(12.f, st.winH - st.popup.h - 12.f));
    RGBtoHSV(col->r, col->g, col->b, st.popup.cpH, st.popup.cpS, st.popup.cpV);
    st.popup.cpA = col->a;
}

inline void openGearPopup(AppState& st, const std::string& id, const std::string& title, float px, float py) {
    st.popup = PopupState{};
    st.popup.kind = PopupKind::GearSettings;
    st.popup.justOpened = true;
    st.popup.id = id;
    st.popup.title = title;
    st.popup.w = 230.f;
    st.popup.h = (id == "rcs_gear" || id == "humanize_dots" || id == "autofire_dots") ? 128.f : 194.f;
    st.popup.x = std::clamp(px, 12.f, std::max(12.f, st.winW - st.popup.w - 12.f));
    st.popup.y = std::clamp(py, 12.f, std::max(12.f, st.winH - st.popup.h - 12.f));
}

inline void openProfileMenu(AppState& st, float px, float py) {
    st.popup = PopupState{};
    st.popup.kind = PopupKind::ProfileMenu;
    st.popup.justOpened = true;
    st.popup.id = "profile_v";
    st.popup.w = 240.f;
    st.popup.h = 232.f;
    st.popup.x = std::clamp(px, 12.f, std::max(12.f, st.winW - st.popup.w - 12.f));
    st.popup.y = std::clamp(py, 12.f, std::max(12.f, st.winH - st.popup.h - 12.f));
}

inline std::string formatHitboxes(bool h, bool c, bool s, bool a, bool l) {
    const char* names[5] = { "Head", "Chest", "Stomach", "Arms", "Legs" };
    bool vals[5] = { h, c, s, a, l };
    std::vector<const char*> picked;
    for (int i = 0; i < 5; ++i) if (vals[i]) picked.push_back(names[i]);
    if (picked.empty()) return "None";
    if (picked.size() == 5) return "All";
    if (picked.size() == 1) return picked[0];
    if (picked.size() == 2) return std::string(picked[0]) + ", " + picked[1];
    return std::string(picked[0]) + ", " + picked[1] + " +" + std::to_string(picked.size() - 2);
}

// =========================================================================
// SIGNATURE melora PILL TOGGLE SWITCH
// =========================================================================
inline bool toggleSwitch(Renderer& r, AppState& st, const InputState& inp,
                         const std::string& id, bool& val, float x, float y,
                         float alpha = 1.f, bool insidePopup = false) {
    const auto& th = st.theme;
    const float w = 42.f, h = 22.f, rad = 11.f;
    Rect pill = { x, y, w, h };
    bool canAct = (insidePopup || !blocked(st)) && alpha > 0.5f;
    bool hov = canAct && pill.contains(inp.mx, inp.my);

    float t = st.animate("tg_" + id, val ? 1.f : 0.f, 16.f);

    // Subtle lavender glow behind active toggle
    if (t > 0.05f) {
        r.drawRadialGlow(pill.x + w * 0.5f, pill.y + h * 0.5f, w * 0.72f, h * 0.95f,
            th.accent.withAlpha(0.32f * t * alpha), th.accent.withAlpha(0.f));
    }

    // Track pill background
    Color offBg = Color::FromRGB(255, 255, 255, hov ? 48 : 34);
    if (t < 0.02f) {
        r.fillRoundedRect(pill, rad, offBg.withAlpha(offBg.a * alpha));
    } else if (t > 0.98f) {
        Color cL = th.accent.scaled(0.92f).withAlpha(alpha);
        Color cR = th.accentHi.withAlpha(alpha);
        r.fillLinearGrad(pill, rad, cL, cR, false);
    } else {
        Color blend = Color::Lerp(offBg, th.accent, t);
        r.fillRoundedRect(pill, rad, blend.withAlpha(std::max(offBg.a, t) * alpha));
    }

    // Sliding crisp white circular knob
    float kx = pill.x + 11.f + t * (w - 22.f);
    float ky = pill.y + h * 0.5f;
    r.fillCircle(kx, ky, 7.8f, Color::FromHex(0xF6F4FA, alpha));

    if (hov && inp.leftPressed) {
        val = !val;
        melora::DiagNote("bsui: toggle %s -> %d", id.c_str(), val ? 1 : 0);
        return true;
    }
    return false;
}

// =========================================================================
// SECTION HEADER WITH GEAR + TOGGLE + RUSSIAN SUBTITLE
// =========================================================================
inline void sectionHeaderToggle(Renderer& r, AppState& st, const InputState& inp,
                                const std::string& id, const std::string& title,
                                const std::string& subtitle, bool& val,
                                float x, float& y, float w, float alpha = 1.f,
                                bool showGear = true) {
    const auto& th = st.theme;
    bool canAct = !blocked(st) && alpha > 0.5f;

    r.drawText(title, { x, y, w - 90.f, 24.f }, th.textBright.withAlpha(alpha), Font::Head16Med, Align::Left);

    float tx = x + w - 42.f;
    toggleSwitch(r, st, inp, id, val, tx, y + 1.f, alpha);

    if (showGear) {
        Rect gearBox = { tx - 32.f, y, 24.f, 24.f };
        bool hGear = canAct && gearBox.contains(inp.mx, inp.my);
        drawGearIcon(r, gearBox.x + 12.f, gearBox.y + 12.f, 14.5f,
            (hGear ? th.textBright : Color::FromRGB(215, 208, 228, 155)).mulAlpha(alpha));
        if (hGear && inp.leftPressed) {
            openGearPopup(st, id + "_gear", title, gearBox.x - 160.f, y + 28.f);
        }
    }

    if (!subtitle.empty()) {
        r.drawText(subtitle, { x, y + 25.f, w - 10.f, 18.f }, th.textMuted.withAlpha(0.86f * alpha), Font::Sub12, Align::Left, true);
        y += 52.f;
    } else {
        y += 34.f;
    }
}

// =========================================================================
// FEATURE TOGGLE ROW (with optional "..." dots or color swatch)
// =========================================================================
inline void featureToggleRow(Renderer& r, AppState& st, const InputState& inp,
                             const std::string& id, const std::string& label, bool& val,
                             float x, float& y, float w, float alpha = 1.f,
                             bool hasDots = false, Color* swatchCol = nullptr,
                             float rowH = 38.f, float rowGap = 6.f) {
    const auto& th = st.theme;
    bool canAct = !blocked(st) && alpha > 0.5f;

    Rect row = { x, y, w, rowH };
    bool hovRow = canAct && row.contains(inp.mx, inp.my);

    r.drawText(label, { x, y, w - 100.f, rowH },
        (hovRow ? th.textBright : th.textBody).withAlpha(alpha), Font::Body14, Align::Left, true);

    float tx = x + w - 42.f;
    toggleSwitch(r, st, inp, id, val, tx, y + (rowH - 22.f) * 0.5f, alpha);

    if (hasDots) {
        Rect dBox = { tx - 30.f, y + 7.f, 24.f, 24.f };
        bool hDots = canAct && dBox.contains(inp.mx, inp.my);
        drawDotsIcon(r, dBox.x + 12.f, dBox.y + 12.f,
            (hDots ? th.textBright : Color::FromRGB(205, 198, 220, 145)).mulAlpha(alpha));
        if (hDots && inp.leftPressed) {
            openGearPopup(st, id + "_dots", label, dBox.x - 160.f, y + rowH);
        }
    } else if (swatchCol) {
        Rect sw = { tx - 34.f, y + (rowH - 18.f) * 0.5f, 22.f, 18.f };
        bool hSw = canAct && sw.contains(inp.mx, inp.my);
        r.fillRoundedRect(sw, 6.f, swatchCol->withAlpha(alpha));
        r.strokeRoundedRect(sw, 6.f, Color::FromRGB(255, 255, 255, hSw ? 170 : 65).mulAlpha(alpha), 1.f);
        if (hSw && inp.leftPressed) {
            openColorPicker(st, id + "_col", label, swatchCol, sw.x - 180.f, y + rowH);
        }
    }

    y += rowH + rowGap;
}

// =========================================================================
// SIGNATURE melora HORIZONTAL CAPSULE SLIDER (Label Left | Bar Center | Value Right)
// =========================================================================
inline bool sliderRow(Renderer& r, AppState& st, const InputState& inp,
                      const std::string& id, const std::string& label,
                      float& val, float minV, float maxV,
                      const char* fmt, const std::string& unitSuffix,
                      float x, float& y, float w, float alpha = 1.f,
                      float barOffset = 152.f, float barW = 186.f,
                      float rowH = 38.f, float rowGap = 6.f) {
    const auto& th = st.theme;
    bool canAct = !blocked(st) && alpha > 0.5f;

    Rect track = { x + barOffset, y + (rowH - 6.f) * 0.5f, barW, 6.f };
    Rect hit   = { track.x - 6.f, y + 6.f, track.w + 12.f, rowH - 12.f };

    bool hov = canAct && hit.contains(inp.mx, inp.my);
    bool changed = false;
    if (hov && inp.leftPressed) st.activeSliderId = id;
    if (st.activeSliderId == id) {
        if (inp.leftDown) {
            float t = std::clamp((inp.mx - track.x) / std::max(1.f, track.w), 0.f, 1.f);
            val = minV + t * (maxV - minV);
            changed = true;
        } else {
            st.activeSliderId.clear();
        }
    }

    bool active = (hov || st.activeSliderId == id);
    r.drawText(label, { x, y, barOffset - 10.f, rowH },
        (active ? th.textBright : th.textBody).withAlpha(alpha), Font::Body14, Align::Left, true);

    float pct = std::clamp((val - minV) / std::max(0.0001f, maxV - minV), 0.f, 1.f);
    r.fillRoundedRect(track, 3.f, th.trackBg.withAlpha(th.trackBg.a * alpha));
    if (pct > 0.004f) {
        float fw = std::max(7.f, track.w * pct);
        Color cL = th.accent.withAlpha(alpha);
        Color cR = Color::Lerp(th.accentHi, Color::FromHex(0xFFFFFF), active ? 0.16f : 0.05f).withAlpha(alpha);
        r.fillLinearGrad({ track.x, track.y, fw, track.h }, 3.f, cL, cR, false);
    }

    // Right-aligned value + optional muted unit suffix (e.g., "100" bright + " hp" muted)
    char buf[32]; std::snprintf(buf, sizeof(buf), fmt, val);
    float valAreaX = track.right() + 10.f;
    float valAreaW = (x + w) - valAreaX;
    if (!unitSuffix.empty()) {
        float uw = r.measureW(unitSuffix, Font::Body14);
        r.drawText(unitSuffix, { x + w - uw, y, uw, rowH }, th.textMuted.withAlpha(alpha), Font::Body14, Align::Right);
        r.drawText(buf, { valAreaX, y, std::max(10.f, valAreaW - uw - 3.f), rowH },
            (active ? th.textBright : th.textBody).withAlpha(alpha), Font::Body14Med, Align::Right);
    } else {
        r.drawText(buf, { valAreaX, y, valAreaW, rowH },
            (active ? th.textBright : th.textBody).withAlpha(alpha), Font::Body14Med, Align::Right);
    }

    y += rowH + rowGap;
    return changed;
}

// =========================================================================
// SIGNATURE melora DUAL-THUMB RANGE SLIDER ("0–0 ms", "306–353 ms")
// =========================================================================
inline bool rangeSliderRow(Renderer& r, AppState& st, const InputState& inp,
                           const std::string& id, const std::string& label,
                           float& minVal, float& maxVal, float minLim, float maxLim,
                           const std::string& unitSuffix,
                           float x, float& y, float w, float alpha = 1.f,
                           float barOffset = 152.f, float barW = 186.f,
                           float rowH = 38.f, float rowGap = 6.f) {
    const auto& th = st.theme;
    bool canAct = !blocked(st) && alpha > 0.5f;

    Rect track = { x + barOffset, y + (rowH - 6.f) * 0.5f, barW, 6.f };
    Rect hit   = { track.x - 6.f, y + 6.f, track.w + 12.f, rowH - 12.f };

    float p0 = std::clamp((minVal - minLim) / std::max(0.0001f, maxLim - minLim), 0.f, 1.f);
    float p1 = std::clamp((maxVal - minLim) / std::max(0.0001f, maxLim - minLim), 0.f, 1.f);

    bool hov = canAct && hit.contains(inp.mx, inp.my);
    bool changed = false;
    if (hov && inp.leftPressed) {
        st.activeSliderId = id;
        float t = std::clamp((inp.mx - track.x) / std::max(1.f, track.w), 0.f, 1.f);
        st.activeRangeThumb = (std::fabs(t - p0) <= std::fabs(t - p1)) ? 1 : 2;
    }
    if (st.activeSliderId == id) {
        if (inp.leftDown) {
            float t = std::clamp((inp.mx - track.x) / std::max(1.f, track.w), 0.f, 1.f);
            float v = std::round(minLim + t * (maxLim - minLim));
            if (st.activeRangeThumb == 1) minVal = std::min(v, maxVal);
            else maxVal = std::max(v, minVal);
            changed = true;
        } else {
            st.activeSliderId.clear();
            st.activeRangeThumb = 0;
        }
    }

    p0 = std::clamp((minVal - minLim) / std::max(0.0001f, maxLim - minLim), 0.f, 1.f);
    p1 = std::clamp((maxVal - minLim) / std::max(0.0001f, maxLim - minLim), 0.f, 1.f);

    bool active = (hov || st.activeSliderId == id);
    r.drawText(label, { x, y, barOffset - 10.f, rowH },
        (active ? th.textBright : th.textBody).withAlpha(alpha), Font::Body14, Align::Left, true);

    r.fillRoundedRect(track, 3.f, th.trackBg.withAlpha(th.trackBg.a * alpha));
    if (maxVal > minLim + 0.5f || minVal > minLim + 0.5f) {
        float x0 = track.x + track.w * p0;
        float x1 = track.x + track.w * p1;
        float fw = std::max(6.f, x1 - x0);
        r.fillLinearGrad({ x0, track.y, fw, track.h }, 3.f, th.accent.withAlpha(alpha), th.accentHi.withAlpha(alpha), false);
    }

    char buf[40];
    std::snprintf(buf, sizeof(buf), "%.0f\xE2\x80\x93%.0f", minVal, maxVal); // en-dash "306–353"
    float uw = r.measureW(unitSuffix, Font::Body14);
    float valAreaX = track.right() + 8.f;
    float valAreaW = (x + w) - valAreaX;
    r.drawText(unitSuffix, { x + w - uw, y, uw, rowH }, th.textMuted.withAlpha(alpha), Font::Body14, Align::Right);
    r.drawText(buf, { valAreaX, y, std::max(10.f, valAreaW - uw - 4.f), rowH },
        (active ? th.textBright : th.textBody).withAlpha(alpha), Font::Body14Med, Align::Right);

    y += rowH + rowGap;
    return changed;
}

// =========================================================================
// SIGNATURE melora FROSTED GLASS DROPDOWN & HITBOX SELECTOR
// =========================================================================
inline void dropdownRow(Renderer& r, AppState& st, const InputState& inp,
                        const std::string& id, const std::string& label,
                        int& val, const std::vector<std::string>& opts,
                        float x, float& y, float w, float alpha = 1.f,
                        float boxOffset = 152.f,
                        float rowH = 38.f, float rowGap = 6.f) {
    const auto& th = st.theme;
    bool canAct = !blocked(st) && alpha > 0.5f;

    r.drawText(label, { x, y, boxOffset - 10.f, rowH }, th.textBody.withAlpha(alpha), Font::Body14, Align::Left, true);

    Rect box = { x + boxOffset, y + 3.f, w - boxOffset, rowH - 6.f };
    bool hov = canAct && box.contains(inp.mx, inp.my);

    r.fillRoundedRect(box, 9.f, Color::FromRGB(255, 255, 255, hov ? 24 : 13).mulAlpha(alpha));
    r.strokeRoundedRect(box, 9.f, Color::FromRGB(255, 255, 255, hov ? 46 : 24).mulAlpha(alpha), 1.f);

    std::string cur = (val >= 0 && val < (int)opts.size()) ? opts[val] : "";
    r.drawText(cur, { box.x + 12.f, box.y, box.w - 34.f, box.h },
        (hov ? th.textBright : th.textBody).withAlpha(alpha), Font::Body14, Align::Left, true);
    drawChevronDown(r, box.right() - 14.f, box.y + box.h * 0.5f, 7.5f,
        (hov ? th.textBright : th.textMuted).withAlpha(alpha));

    if (hov && inp.leftPressed) {
        openDropdown(st, id, &val, opts, box.x, box.bottom() + 4.f, box.w);
    }

    y += rowH + rowGap;
}

inline void hitboxRow(Renderer& r, AppState& st, const InputState& inp,
                      const std::string& id, const std::string& label,
                      bool& h0, bool& h1, bool& h2, bool& h3, bool& h4,
                      float x, float& y, float w, float alpha = 1.f,
                      float boxOffset = 152.f,
                      float rowH = 38.f, float rowGap = 6.f) {
    const auto& th = st.theme;
    bool canAct = !blocked(st) && alpha > 0.5f;

    r.drawText(label, { x, y, boxOffset - 10.f, rowH }, th.textBody.withAlpha(alpha), Font::Body14, Align::Left, true);

    Rect box = { x + boxOffset, y + 3.f, w - boxOffset, rowH - 6.f };
    bool hov = canAct && box.contains(inp.mx, inp.my);

    r.fillRoundedRect(box, 9.f, Color::FromRGB(255, 255, 255, hov ? 24 : 13).mulAlpha(alpha));
    r.strokeRoundedRect(box, 9.f, Color::FromRGB(255, 255, 255, hov ? 46 : 24).mulAlpha(alpha), 1.f);

    std::string summary = formatHitboxes(h0, h1, h2, h3, h4);
    r.drawText(summary, { box.x + 12.f, box.y, box.w - 34.f, box.h },
        (hov ? th.textBright : th.textBody).withAlpha(alpha), Font::Body14, Align::Left, true);
    drawChevronDown(r, box.right() - 14.f, box.y + box.h * 0.5f, 7.5f,
        (hov ? th.textBright : th.textMuted).withAlpha(alpha));

    if (hov && inp.leftPressed) {
        openMultiHitbox(st, id, &h0, &h1, &h2, &h3, &h4, box.x, box.bottom() + 4.f, box.w);
    }

    y += rowH + rowGap;
}

inline bool glassButton(Renderer& r, AppState& st, const InputState& inp,
                        const std::string& label, const Rect& rect,
                        float alpha = 1.f, bool primary = false, bool insidePopup = false) {
    const auto& th = st.theme;
    bool canAct = (insidePopup || !blocked(st)) && alpha > 0.5f;
    bool hov = canAct && rect.contains(inp.mx, inp.my);
    if (primary) {
        r.fillLinearGrad(rect, 10.f, th.accent.withAlpha((hov ? 1.f : 0.88f) * alpha),
            th.accentHi.withAlpha((hov ? 1.f : 0.88f) * alpha), false);
    } else {
        r.fillRoundedRect(rect, 10.f, Color::FromRGB(255, 255, 255, hov ? 30 : 16).mulAlpha(alpha));
        r.strokeRoundedRect(rect, 10.f, Color::FromRGB(255, 255, 255, hov ? 54 : 26).mulAlpha(alpha), 1.f);
    }
    r.drawText(label, rect, (primary ? Color::FromHex(0xFFFFFF) : (hov ? th.textBright : th.textBody)).withAlpha(alpha),
        Font::Body14Med, Align::Center);
    return hov && inp.leftPressed;
}

// =========================================================================
// LIVE FROSTED-GLASS POPUPS
// =========================================================================
inline void renderPopup(Renderer& r, AppState& st, const InputState& rawInp) {
    if (st.popup.kind == PopupKind::None) return;
    const auto& th = st.theme;

    bool openedThisFrame = st.popup.justOpened;
    st.popup.justOpened = false;
    st.popup.keyWaitJustStarted = false;

    InputState inp = rawInp;
    if (openedThisFrame) {
        inp.leftPressed = inp.rightPressed = inp.leftDown = inp.rightDown = false;
        inp.lastKeyPressed = 0;
    }

    st.popup.openAnim = st.captureMode ? 1.f : std::min(1.f, st.popup.openAnim + st.dt * 16.f);
    float a = st.popup.openAnim;
    Rect box = { st.popup.x, st.popup.y, st.popup.w, st.popup.h };

    if (inp.escapePressed) {
        if (st.popup.waitingForKey) { st.popup.waitingForKey = false; return; }
        st.popup.kind = PopupKind::None;
        return;
    }

    bool dragCP = (st.popup.kind == PopupKind::ColorPicker) && (st.popup.dragSV || st.popup.dragHue || st.popup.dragAlpha);
    if (!openedThisFrame && !dragCP && !st.popup.waitingForKey && (inp.leftPressed || inp.rightPressed) && !box.contains(inp.mx, inp.my)) {
        st.popup.kind = PopupKind::None;
        return;
    }

    // Real frosted glass panel for popups!
    r.drawFrostedGlass(box, 14.f, th.blurAmount * 0.85f, st.uiScale,
        Color::FromRGB(32, 24, 44, 212), Color::FromRGB(18, 14, 26, 232),
        Color::FromRGB(255, 255, 255, 58), Color::FromRGB(255, 255, 255, 18), a);

    if (st.popup.kind == PopupKind::Dropdown && st.popup.intPtr) {
        float py = box.y + 6.f;
        for (int i = 0; i < (int)st.popup.options.size(); ++i) {
            Rect ir = { box.x + 6.f, py, box.w - 12.f, 28.f };
            bool h = ir.contains(inp.mx, inp.my);
            bool sel = (*st.popup.intPtr == i);
            if (sel) r.fillRoundedRect(ir, 8.f, th.accent.withAlpha(0.28f * a));
            else if (h) r.fillRoundedRect(ir, 8.f, Color::FromRGB(255, 255, 255, 20).mulAlpha(a));
            r.drawText(st.popup.options[i], { ir.x + 10.f, ir.y, ir.w - 20.f, ir.h },
                (sel ? th.textBright : th.textBody).withAlpha(a), sel ? Font::Body14Med : Font::Body14, Align::Left);
            if (sel) r.fillCircle(ir.right() - 10.f, ir.y + ir.h * 0.5f, 3.2f, th.accentHi.withAlpha(a));
            if (h && inp.leftPressed) { *st.popup.intPtr = i; st.popup.kind = PopupKind::None; return; }
            py += 32.f;
        }
    }
    else if (st.popup.kind == PopupKind::MultiHitbox) {
        static const char* kNames[5] = { "Head", "Chest", "Stomach", "Arms", "Legs" };
        float py = box.y + 6.f;
        for (int i = 0; i < 5; ++i) {
            if (!st.popup.hbPtrs[i]) continue;
            bool& v = *st.popup.hbPtrs[i];
            Rect ir = { box.x + 6.f, py, box.w - 12.f, 28.f };
            bool h = ir.contains(inp.mx, inp.my);
            if (h) r.fillRoundedRect(ir, 8.f, Color::FromRGB(255, 255, 255, 20).mulAlpha(a));
            r.drawText(kNames[i], { ir.x + 10.f, ir.y, ir.w - 30.f, ir.h },
                (v ? th.textBright : th.textMuted).withAlpha(a), v ? Font::Body14Med : Font::Body14, Align::Left);
            r.fillCircle(ir.right() - 12.f, ir.y + ir.h * 0.5f, 4.f,
                (v ? th.accentHi : Color::FromRGB(255, 255, 255, 30)).mulAlpha(a));
            if (h && inp.leftPressed) v = !v;
            py += 32.f;
        }
    }
    else if (st.popup.kind == PopupKind::ProfileMenu) {
        r.fillCircle(box.x + 30.f, box.y + 32.f, 16.f, th.accent.withAlpha(a));
        r.drawBitmapBGRA(logo::kLogoBGRA, logo::kLogoW, logo::kLogoH,
                         {box.x + 30.f - 15.5f, box.y + 32.f - 15.5f, 31.f, 31.f}, a);
        r.drawText("blood strike", { box.x + 56.f, box.y + 15.f, 130.f, 20.f }, th.textBright.withAlpha(a), Font::Body14Med, Align::Left);
        r.drawText("session controls", { box.x + 56.f, box.y + 34.f, 140.f, 18.f }, th.textMuted.withAlpha(a), Font::Sub12, Align::Left);
        r.drawLine(box.x + 14.f, box.y + 62.f, box.right() - 14.f, box.y + 62.f, Color::FromRGB(255, 255, 255, 24).mulAlpha(a), 1.f);
        if (glassButton(r, st, inp, "Save configuration", { box.x + 14.f, box.y + 74.f, box.w - 28.f, 32.f }, a, false, true)) {
            st.request(UiRequestKind::SaveConfig); st.popup.kind = PopupKind::None;
        }
        if (glassButton(r, st, inp, "Reset configuration", { box.x + 14.f, box.y + 112.f, box.w - 28.f, 32.f }, a, false, true)) {
            st.request(UiRequestKind::ResetConfig); st.popup.kind = PopupKind::None;
        }
        if (glassButton(r, st, inp, "Unload overlay", { box.x + 14.f, box.y + 150.f, box.w - 28.f, 32.f }, a, false, true)) {
            st.request(UiRequestKind::Unload); st.popup.kind = PopupKind::None;
        }
        if (glassButton(r, st, inp, "Safe exit", { box.x + 14.f, box.y + 188.f, box.w - 28.f, 32.f }, a, false, true)) {
            st.request(UiRequestKind::ExitGame); st.popup.kind = PopupKind::None;
        }
    }
    else if (st.popup.kind == PopupKind::ColorPicker && st.popup.colorPtr) {
        Color* col = st.popup.colorPtr;
        r.drawText(st.popup.title, { box.x + 14.f, box.y + 8.f, box.w - 28.f, 22.f }, th.textBright.withAlpha(a), Font::Body14Med, Align::Left);

        Rect sv  = { box.x + 14.f, box.y + 38.f, 174.f, 142.f };
        Rect hue = { sv.right() + 10.f, sv.y, 16.f, sv.h };
        Rect alp = { hue.right() + 8.f, sv.y, 14.f, sv.h };

        Color pure = HSVtoRGB(st.popup.cpH, 1.f, 1.f, 1.f);
        r.fillRect(sv, pure.withAlpha(a));
        r.fillLinearGrad(sv, 0.f, Color::FromHex(0xFFFFFF, a), Color::FromHex(0xFFFFFF, 0.f), false);
        r.fillLinearGrad(sv, 0.f, Color::FromHex(0x000000, 0.f), Color::FromHex(0x000000, a), true);

        Color hs[7] = { {1,0,0,a},{1,1,0,a},{0,1,0,a},{0,1,1,a},{0,0,1,a},{1,0,1,a},{1,0,0,a} };
        float sh = hue.h / 6.f;
        for (int i = 0; i < 6; ++i) r.fillLinearGrad({ hue.x, hue.y + i * sh, hue.w, sh + 0.5f }, 0.f, hs[i], hs[i + 1], true);

        Color noA = HSVtoRGB(st.popup.cpH, st.popup.cpS, st.popup.cpV, 1.f);
        r.fillRect(alp, Color::FromHex(0x241F2E, a));
        r.fillLinearGrad(alp, 0.f, noA.withAlpha(a), noA.withAlpha(0.f), true);

        if (inp.leftPressed) {
            if (sv.contains(inp.mx, inp.my)) st.popup.dragSV = true;
            else if (hue.contains(inp.mx, inp.my)) st.popup.dragHue = true;
            else if (alp.contains(inp.mx, inp.my)) st.popup.dragAlpha = true;
        }
        if (!inp.leftDown) st.popup.dragSV = st.popup.dragHue = st.popup.dragAlpha = false;
        if (st.popup.dragSV) {
            st.popup.cpS = std::clamp((inp.mx - sv.x) / sv.w, 0.f, 1.f);
            st.popup.cpV = 1.f - std::clamp((inp.my - sv.y) / sv.h, 0.f, 1.f);
        }
        if (st.popup.dragHue) st.popup.cpH = std::clamp((inp.my - hue.y) / hue.h, 0.f, 0.999f);
        if (st.popup.dragAlpha) st.popup.cpA = 1.f - std::clamp((inp.my - alp.y) / alp.h, 0.f, 1.f);
        *col = HSVtoRGB(st.popup.cpH, st.popup.cpS, st.popup.cpV, st.popup.cpA);
        if (col == &st.theme.accent) st.theme.applyAccent(*col);

        r.strokeCircle(sv.x + st.popup.cpS * sv.w, sv.y + (1.f - st.popup.cpV) * sv.h, 5.f, Color::FromHex(0xFFFFFF, a), 1.8f);
        r.strokeRect({ hue.x - 1.f, hue.y + st.popup.cpH * hue.h - 2.f, hue.w + 2.f, 4.f }, Color::FromHex(0xFFFFFF, a), 1.4f);
        r.strokeRect({ alp.x - 1.f, alp.y + (1.f - st.popup.cpA) * alp.h - 2.f, alp.w + 2.f, 4.f }, Color::FromHex(0xFFFFFF, a), 1.4f);

        float by = sv.bottom() + 12.f;
        r.fillRoundedRect({ box.x + 14.f, by, 26.f, 22.f }, 6.f, *col);
        r.drawText(col->toHex(), { box.x + 48.f, by, 90.f, 22.f }, th.textBright.withAlpha(a), Font::Body14Med, Align::Left);
        if (glassButton(r, st, inp, "Copy",  { box.x + 14.f,  by + 30.f, 106.f, 28.f }, a, false, true)) {
            st.copiedColor = *col; st.hasCopiedColor = true; st.toast("Copied " + col->toHex());
        }
        if (glassButton(r, st, inp, "Paste", { box.x + 128.f, by + 30.f, 106.f, 28.f }, a, false, true)) {
            if (st.hasCopiedColor) {
                *col = st.copiedColor;
                RGBtoHSV(col->r, col->g, col->b, st.popup.cpH, st.popup.cpS, st.popup.cpV);
                st.popup.cpA = col->a;
                if (col == &st.theme.accent) st.theme.applyAccent(*col);
            }
        }
    }
}

} // namespace melora::ui
