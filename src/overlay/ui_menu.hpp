
// ================================================================================
// Source published by: @imguisource_bot
// Follow: t.me/ImGui_Source_FIXNEY (ImGui Source)
// Backup: t.me/il2cpp_src (shit src 🧨)
// ================================================================================

#pragma once
#include "ui_logo.hpp"
#include "ui_renderer.hpp"
#include "ui_state.hpp"
#include "ui_widgets.hpp"
#include <cstdio>
#include <cmath>

namespace melora::menu
{

    // =========================================================================
    // RICH ATMOSPHERIC BACKDROP (Blurred LIVE through the melora frosted glass!)
    // =========================================================================
    inline void renderBackdrop(Renderer &r, const AppState &st)
    {
        float W = st.winW, H = st.winH;
        const auto &th = st.theme;
        const int preset = st.bs.bgPreset;

        if (preset == 0)
        {
            // Silky dreamy Mirage Purple-Nebula Twilight atmosphere (gorgeous sharp & live-blurred through glass!)
            r.fillLinearGrad({0, 0, W, H}, 0.f, Color::FromRGB(34, 20, 56), Color::FromRGB(46, 34, 42), true);

            // Glowing violet & lilac nebula clouds across upper sky
            r.drawRadialGlow(W * 0.28f, H * 0.16f, W * 0.36f, H * 0.28f, Color::FromRGB(168, 86, 250, 140), Color::FromRGB(168, 86, 250, 0));
            r.drawRadialGlow(W * 0.50f, H * 0.20f, W * 0.32f, H * 0.26f, Color::FromRGB(215, 165, 255, 92), Color::FromRGB(215, 165, 255, 0));
            r.drawRadialGlow(W * 0.72f, H * 0.15f, W * 0.30f, H * 0.24f, Color::FromRGB(136, 62, 218, 118), Color::FromRGB(136, 62, 218, 0));

            // Warm Mirage golden-sandstone sunset glow along right & lower horizon (soft radial, zero sharp blocks!)
            r.drawRadialGlow(W * 0.84f, H * 0.44f, W * 0.34f, H * 0.42f, Color::FromRGB(138, 96, 82, 115), Color::FromRGB(138, 96, 82, 0));
            r.drawRadialGlow(W * 0.14f, H * 0.52f, W * 0.30f, H * 0.38f, Color::FromRGB(108, 78, 78, 100), Color::FromRGB(108, 78, 78, 0));
            r.drawRadialGlow(W * 0.46f, H * 0.84f, W * 0.48f, H * 0.28f, Color::FromRGB(172, 122, 98, 95), Color::FromRGB(172, 122, 98, 0));
            // Pandora-violet ambient glow near bottom corners
            r.drawRadialGlow(W * 0.82f, H * 0.88f, W * 0.26f, H * 0.24f, Color::FromRGB(154, 76, 242, 125), Color::FromRGB(154, 76, 242, 0));
            r.drawRadialGlow(W * 0.18f, H * 0.86f, W * 0.24f, H * 0.20f, Color::FromRGB(128, 76, 210, 88), Color::FromRGB(128, 76, 210, 0));

            // Subtle twinkling nebula stars
            for (int i = 0; i < 42; ++i)
            {
                float sx = std::fmod((i * 197.3f + 53.f), W);
                float sy = std::fmod((i * 113.7f + 29.f), H * 0.55f);
                float tw = 0.45f + 0.55f * std::sin(st.time * (1.2f + (i % 4) * 0.4f) + i * 1.7f);
                r.fillCircle(sx, sy, (i % 5 == 0) ? 1.8f : 1.1f, Color::FromRGB(240, 224, 255, (uint8_t)(165 * tw)));
            }
        }
        else if (preset == 1)
        {
            r.fillLinearGrad({0, 0, W, H}, 0.f, Color::FromRGB(36, 18, 62), Color::FromRGB(14, 10, 22), true);
            r.drawRadialGlow(W * 0.30f, H * 0.26f, W * 0.40f, H * 0.38f, th.accent.withAlpha(0.42f), th.accent.withAlpha(0.f));
            r.drawRadialGlow(W * 0.75f, H * 0.72f, W * 0.38f, H * 0.34f, Color::FromRGB(232, 92, 180, 95), Color::FromRGB(232, 92, 180, 0));
        }
        else if (preset == 2)
        {
            r.fillLinearGrad({0, 0, W, H}, 0.f, Color::FromRGB(14, 22, 42), Color::FromRGB(10, 10, 18), true);
            r.drawRadialGlow(W * 0.32f, H * 0.30f, W * 0.42f, H * 0.32f, Color::FromRGB(56, 189, 248, 95), Color::FromRGB(56, 189, 248, 0));
            r.drawRadialGlow(W * 0.68f, H * 0.55f, W * 0.40f, H * 0.34f, th.accent.withAlpha(0.38f), th.accent.withAlpha(0.f));
        }
        else
        {
            r.fillLinearGrad({0, 0, W, H}, 0.f, Color::FromRGB(20, 17, 25), Color::FromRGB(9, 8, 12), true);
            r.drawRadialGlow(W * 0.5f, H * 0.45f, W * 0.45f, H * 0.42f, th.accent.withAlpha(0.16f), th.accent.withAlpha(0.f));
        }
    }

    // =========================================================================
    // SMALL SHARED PIECES FOR THE BLOOD STRIKE BODIES
    // =========================================================================
    inline bool bindRow(Renderer &r, AppState &st, const InputState &inp,
                        const std::string &label, int vk, bool binding,
                        float x, float y, float w, float alpha)
    {
        const auto &th = st.theme;
        Rect box = {x, y + 3.f, w, 32.f};
        bool canAct = !ui::blocked(st) && alpha > 0.5f;
        bool hov = canAct && box.contains(inp.mx, inp.my);
        r.fillRoundedRect(box, 9.f, Color::FromRGB(255, 255, 255, hov ? 24 : 13).mulAlpha(alpha));
        r.strokeRoundedRect(box, 9.f, Color::FromRGB(255, 255, 255, hov ? 46 : 24).mulAlpha(alpha), 1.f);
        r.drawText(label, {box.x + 12.f, box.y, box.w - 130.f, box.h},
                   (hov ? th.textBright : th.textBody).withAlpha(alpha), Font::Body14, Align::Left, true);
        r.drawText(binding ? "Press a key..." : KeyName(vk),
                   {box.x + 120.f, box.y, box.w - 132.f, box.h},
                   (binding ? th.accentHi : th.textMuted).withAlpha(alpha), Font::Body14Med, Align::Right);
        return hov && inp.leftPressed;
    }

    // =========================================================================
    // TAB BODY RENDERERS (Visuals | Aim | Skins | Settings | Python)
    // =========================================================================
    inline void renderTabBody(Renderer &r, AppState &st, const InputState &inp,
                              const Rect &body, float alpha)
    {
        auto &b = st.bs;
        const auto &th = st.theme;

        const float colGap = 44.f;
        const float colW = (body.w - colGap) * 0.5f;
        const float lx = body.x;
        const float rx = body.x + colW + colGap;

        if (st.activeTab == 0)
        {
            // =================================================================
            // TAB 0: VISUALS (ESP + box styling + colours + radar)
            // =================================================================
            static const char *kOrigins[3] = {"Bottom", "Top", "Middle"};
            std::vector<std::string> origins(kOrigins, kOrigins + 3);

            // The stock 44 px pitch puts 13 rows ~50 px past body.bottom().
            // This tab runs a 34 px row on a 2 px gap so both columns fit.
            const float rowH = 34.f, rowGap = 2.f;
            float ly = body.y + 8.f, ry = body.y + 8.f;

            ui::sectionHeaderToggle(r, st, inp, "esp_master", "Players ESP",
                                    "Draw opponents on screen", b.esp, lx, ly, colW, alpha, false);
            ui::featureToggleRow(r, st, inp, "esp_box", "Bounding box", b.box, lx, ly, colW, alpha, false, &b.colBox, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "esp_name", "Player name", b.name, lx, ly, colW, alpha, false, &b.colName, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "esp_health", "Health bar", b.health, lx, ly, colW, alpha, false, &b.colHealth, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "esp_armor", "Armor bar", b.armor, lx, ly, colW, alpha, false, &b.colArmor, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "esp_gun", "Weapon", b.gun, lx, ly, colW, alpha, false, &b.colGun, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "esp_dist", "Distance", b.distance, lx, ly, colW, alpha, false, &b.colDist, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "esp_skel", "Skeleton", b.skeleton, lx, ly, colW, alpha, false, &b.colSkel, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "esp_headdot", "Head dot", b.headdot, lx, ly, colW, alpha, false, &b.colHeaddot, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "esp_count", "Player count", b.count, lx, ly, colW, alpha, false, &b.colCount, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "esp_team", "Team colours", b.team, lx, ly, colW, alpha, false, &b.colTeam, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "esp_visible", "Visible only", b.visibleOnly, lx, ly, colW, alpha, false, nullptr, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "esp_arrow", "Off-screen arrow", b.offscreenArrow, lx, ly, colW, alpha, false, nullptr, rowH, rowGap);

            ui::sectionHeaderToggle(r, st, inp, "esp_world", "Radar",
                                    "Minimap player positions", b.radar, rx, ry, colW, alpha, false);
            ui::featureToggleRow(r, st, inp, "esp_line", "Snapline", b.line, rx, ry, colW, alpha, false, &b.colLine, rowH, rowGap);
            ui::dropdownRow(r, st, inp, "esp_origin", "Line origin", b.lineOrigin, origins, rx, ry, colW, alpha, 178.f, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "esp_monster", "Monster colour", b.team, rx, ry, colW, alpha, false, &b.colMonster, rowH, rowGap);
            ui::sliderRow(r, st, inp, "esp_range", "Max distance", b.espMaxDist, 50.f, 2000.f, "%.0f", "m", rx, ry, colW, alpha, 178.f, 184.f, rowH, rowGap);
            ui::sliderRow(r, st, inp, "esp_thick", "Box thickness", b.boxThickness, 0.5f, 5.f, "%.1f", "px", rx, ry, colW, alpha, 178.f, 184.f, rowH, rowGap);

            ui::sectionHeaderToggle(r, st, inp, "esp_style", "Box styling",
                                    "Independent box extras", b.outline, rx, ry, colW, alpha, false);
            ui::featureToggleRow(r, st, inp, "box_corner", "Corner box", b.corner, rx, ry, colW, alpha, false, nullptr, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "box_outline", "Outline", b.outline, rx, ry, colW, alpha, false, nullptr, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "box_filled", "Filled", b.filled, rx, ry, colW, alpha, false, nullptr, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "box_gradient", "Gradient", b.gradient, rx, ry, colW, alpha, false, nullptr, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "box_shadow", "Shadow", b.shadow, rx, ry, colW, alpha, false, nullptr, rowH, rowGap);
            ui::featureToggleRow(r, st, inp, "box_hidden", "Hidden colour", b.shadow, rx, ry, colW, alpha, false, &b.colBoxHidden, rowH, rowGap);
        }
        else if (st.activeTab == 1)
        {
            // =================================================================
            // TAB 1: AIM (aimbot + bones + recoil + per-mode silent settings)
            // =================================================================
            constexpr float kRow = 44.f;
            constexpr float kModeBlockH = 26.f + 5.f * kRow;
            const float leftH = 52.f + 40.f + 8.f * kRow + 2.f * kRow + 8.f + kModeBlockH;
            const float rightH = 52.f + kRow + 4.f * kRow + 10.f + 52.f + kRow + 12.f + kModeBlockH;
            const float contentH = std::max(leftH, rightH) + 8.f;
            const bool overBody = body.contains(inp.mx, inp.my);
            st.scrollBy("aim_tab", (overBody && !ui::blocked(st)) ? -inp.wheelDelta * 48.f : 0.f,
                        contentH, body.h);
            const float scroll = st.scrollOffset("aim_tab", contentH, body.h);

            r.pushClip(body);
            InputState tabInp = inp;
            const bool dragging = inp.leftDown && !st.activeSliderId.empty();
            if (!overBody && !dragging)
            {
                tabInp.mx = -1e6f;
                tabInp.my = -1e6f;
            }

            float ly = body.y + 8.f - scroll, ry = body.y + 8.f - scroll;

            ui::sectionHeaderToggle(r, st, tabInp, "aim_master", "Aimbot",
                                    "Move crosshair onto the target", b.aim, lx, ly, colW, alpha, false);
            if (bindRow(r, st, tabInp, "Aim key", b.aimKey, b.aimBinding, lx, ly, colW, alpha))
                st.request(UiRequestKind::ArmAimKey);
            ly += 40.f;
            ui::featureToggleRow(r, st, tabInp, "aim_toggle", "Toggle mode", b.aimToggle, lx, ly, colW, alpha);
            ui::featureToggleRow(r, st, tabInp, "aim_silent", "Silent aim", b.aimSilent, lx, ly, colW, alpha);
            ui::featureToggleRow(r, st, tabInp, "aim_silent_v2", "Silent aim v2", b.aimSilentV2, lx, ly, colW, alpha);
            ui::featureToggleRow(r, st, tabInp, "aim_visible", "Visible only", b.aimVisibleOnly, lx, ly, colW, alpha);
            ui::featureToggleRow(r, st, tabInp, "aim_team", "Team check", b.aimTeam, lx, ly, colW, alpha);
            ui::featureToggleRow(r, st, tabInp, "aim_knocked", "Ignore knocked", b.ignoreKnocked, lx, ly, colW, alpha);
            ui::featureToggleRow(r, st, tabInp, "aim_predict", "Prediction", b.predict, lx, ly, colW, alpha);
            ui::featureToggleRow(r, st, tabInp, "aim_human", "Humanize", b.humanize, lx, ly, colW, alpha);
            ui::sliderRow(r, st, tabInp, "aim_human_s", "Humanize smooth", b.humanSmooth, 0.f, 1.f, "%.2f", "", lx, ly, colW, alpha, 178.f, 184.f);
            ui::sliderRow(r, st, tabInp, "aim_human_a", "Humanize amount", b.humanizeAmt, 0.f, 2.f, "%.2f", "", lx, ly, colW, alpha, 178.f, 184.f);

            ui::sectionHeaderToggle(r, st, tabInp, "aim_tuning", "Targeting",
                                    "Field of view, speed, bones", b.fovCircle, rx, ry, colW, alpha, false);
            ui::featureToggleRow(r, st, tabInp, "aim_fovc", "FOV circle", b.fovCircle, rx, ry, colW, alpha, false, &b.colFov);
            ui::sliderRow(r, st, tabInp, "aim_fov", "FOV", b.aimFov, 1.f, 40.f, "%.1f", "deg", rx, ry, colW, alpha, 178.f, 184.f);
            ui::sliderRow(r, st, tabInp, "aim_smooth", "Smooth", b.aimSmooth, 0.f, 1.f, "%.2f", "", rx, ry, colW, alpha, 178.f, 184.f);
            ui::sliderRow(r, st, tabInp, "aim_range", "Max distance", b.aimMaxDist, 10.f, 1000.f, "%.0f", "m", rx, ry, colW, alpha, 178.f, 184.f);
            {
                static const char *kBones[3] = {"Head", "Neck", "Body"};
                std::vector<std::string> bones(kBones, kBones + 3);
                ui::dropdownRow(r, st, tabInp, "aim_bone", "Target bone", b.boneSel, bones, rx, ry, colW, alpha, 178.f);
            }

            ry += 10.f;
            ui::sectionHeaderToggle(r, st, tabInp, "aim_recoil", "Recoil control",
                                    "Counter the weapon kick", b.recoil, rx, ry, colW, alpha, false);
            ui::sliderRow(r, st, tabInp, "rcs_amount", "RCS amount", b.humanizeAmt, 0.f, 2.f, "%.2f", "", rx, ry, colW, alpha, 178.f, 184.f);

            static const char *kModeBones[6] = {"Default", "Head", "Neck", "Body", "Multipoint", "Random"};
            static const char *kModePrios[5] = {"Balanced", "Distance", "FOV / center", "Health", "Random"};
            auto drawModeSettings = [&](const char *title, const char *prefix, float x, float &y,
                                        bool &vis, int &bone, int &prio, float &fov, int &hit) {
                r.drawText(title, {x, y, colW, 22.f}, th.textBright.withAlpha(alpha),
                           Font::Body14Med, Align::Left);
                y += 26.f;
                ui::featureToggleRow(r, st, tabInp, std::string(prefix) + "_vis", "Check visibility",
                                     vis, x, y, colW, alpha);
                {
                    std::vector<std::string> opts(kModeBones, kModeBones + 6);
                    ui::dropdownRow(r, st, tabInp, std::string(prefix) + "_bone", "Target bone",
                                    bone, opts, x, y, colW, alpha, 178.f);
                }
                {
                    std::vector<std::string> opts(kModePrios, kModePrios + 5);
                    ui::dropdownRow(r, st, tabInp, std::string(prefix) + "_prio", "Priority",
                                    prio, opts, x, y, colW, alpha, 178.f);
                }
                if (ui::sliderRow(r, st, tabInp, std::string(prefix) + "_fov", "FOV (0 = shared)",
                                  fov, 0.f, 40.f, "%.1f", "deg", x, y, colW, alpha, 178.f, 184.f))
                {
                    fov = std::clamp(std::round(fov * 4.f) / 4.f, 0.f, 40.f);
                }
                float hitVal = static_cast<float>(hit);
                if (ui::sliderRow(r, st, tabInp, std::string(prefix) + "_hit", "Hit chance",
                                  hitVal, 1.f, 100.f, "%.0f", "%", x, y, colW, alpha, 178.f, 184.f))
                {
                    hit = std::clamp(static_cast<int>(std::lround(hitVal)), 1, 100);
                }
            };

            ly += 8.f;
            drawModeSettings("Silent aim v1", "aim_v1", lx, ly,
                             b.aimV1Visible, b.aimV1Bone, b.aimV1Priority, b.aimV1Fov, b.aimV1HitChance);
            ry += 12.f;
            drawModeSettings("Silent aim v2", "aim_v2", rx, ry,
                             b.aimV2Visible, b.aimV2Bone, b.aimV2Priority, b.aimV2Fov, b.aimV2HitChance);
            r.popClip();
        }
        else if (st.activeTab == 2)
        {
            // =================================================================
            // TAB 2: SKINS (Characters | Knives | Guns | Inventory)
            // =================================================================
            static const char *kPages[4] = {"Characters", "Knives", "Guns", "Inventory"};
            float py = body.y + 6.f;

            float pw = 128.f;
            for (int i = 0; i < 4; ++i)
            {
                Rect pill = {lx + i * (pw + 8.f), py, pw, 32.f};
                bool canAct = !ui::blocked(st) && alpha > 0.5f;
                bool hov = canAct && pill.contains(inp.mx, inp.my);
                bool sel = st.skinsPage == i;
                r.fillRoundedRect(pill, 10.f, sel ? th.accent.withAlpha(0.30f * alpha) : Color::FromRGB(255, 255, 255, hov ? 24 : 13).mulAlpha(alpha));
                r.strokeRoundedRect(pill, 10.f, sel ? th.accentHi.withAlpha(0.55f * alpha) : Color::FromRGB(255, 255, 255, 22).mulAlpha(alpha), 1.f);
                r.drawText(kPages[i], pill, (sel ? th.textBright : th.textBody).withAlpha(alpha),
                           Font::Body14Med, Align::Center);
                if (hov && inp.leftPressed && st.skinsPage != i)
                {
                    st.skinsPage = i;
                    st.skinOwnerSel = 0;
                    b.skinSel = 0;
                    b.skinPreview = -1;
                    b.skinScroll = 0.f;
                    st.toast(std::string("Page: ") + kPages[i]);
                }
            }

            // Auto-apply / current-only switches share one line on the right of the page row
            {
                const float togY = py + 5.f;
                const float togCurrentX = body.right() - 42.f;
                const float lblCurrentX = togCurrentX - 8.f - 96.f;
                const float togAutoX = lblCurrentX - 18.f - 42.f;
                const float lblAutoX = togAutoX - 8.f - 86.f;

                ui::toggleSwitch(r, st, inp, "skin_auto", b.autoSkin, togAutoX, togY, alpha);
                r.drawText("Auto-apply", {lblAutoX, togY, 86.f, 22.f},
                           th.textBody.withAlpha(alpha), Font::Body14, Align::Right);
                if (st.skinsPage != 3)
                {
                    ui::toggleSwitch(r, st, inp, "skin_current", b.skinCurrent, togCurrentX, togY, alpha);
                    r.drawText("Current only", {lblCurrentX, togY, 96.f, 22.f},
                               th.textBody.withAlpha(alpha), Font::Body14, Align::Right);
                }
            }

            float top = py + 44.f;
            // Leave the status strip its own band so it never sits on the list.
            float paneH = body.bottom() - top - (st.skinStatus.empty() ? 0.f : 22.f);
            const float ownerW = 240.f;
            const float listX = lx + ownerW + 18.f;
            // The preview panel is part of the layout, not an overlay: the list
            // gives up its right edge so no card ends up underneath the art.
            const float pvW = 300.f, pvGap = 14.f;
            const int pvIdx = b.skinPreview;
            const bool pvOpen = pvIdx >= 0 && pvIdx < static_cast<int>(st.skinRows.size());
            const float listW = body.right() - listX - (pvOpen ? pvW + pvGap : 0.f);

            // ---- Owner column ----
            Rect ownerBox = {lx, top, ownerW, paneH};
            r.fillRoundedRect(ownerBox, 14.f, Color::FromRGB(255, 255, 255, 9).mulAlpha(alpha));
            r.strokeRoundedRect(ownerBox, 14.f, Color::FromRGB(255, 255, 255, 18).mulAlpha(alpha), 1.f);
            r.pushClip(ownerBox);

            bool wheelHere = !ui::blocked(st) && ownerBox.contains(inp.mx, inp.my);
            float &ownerScroll = st.scrolls["skin_owners"];
            float contentH = st.skinOwners.size() * 38.f;
            st.scrollBy("skin_owners", wheelHere ? -inp.wheelDelta * 46.f : 0.f,
                        contentH, paneH - 16.f);
            const bool overOwners = !ui::blocked(st) && ownerBox.contains(inp.mx, inp.my);

            float oy = top + 8.f - ownerScroll;
            int ownerCount = static_cast<int>(st.skinOwners.size());
            for (int i = 0; i < ownerCount; ++i)
            {
                Rect row = {lx + 8.f, oy, ownerW - 16.f, 34.f};
                if (row.bottom() < top + 8.f || row.y > top + paneH - 8.f)
                {
                    oy += 38.f;
                    continue;
                }
                bool sel = i == st.skinOwnerSel;
                bool canAct = !ui::blocked(st) && alpha > 0.5f;
                bool hov = canAct && overOwners && row.contains(inp.mx, inp.my);
                r.fillRoundedRect(row, 9.f, sel ? th.accent.withAlpha(0.26f * alpha) : Color::FromRGB(255, 255, 255, hov ? 18 : 0).mulAlpha(alpha));
                r.drawText(st.skinOwners[(size_t)i], {row.x + 12.f, row.y, row.w - 20.f, row.h},
                           (sel ? th.textBright : th.textBody).withAlpha(alpha),
                           sel ? Font::Body14Med : Font::Body14, Align::Left, true);
                if (hov && inp.leftPressed && !sel)
                {
                    st.skinOwnerSel = i;
                    b.skinSel = 0;
                    b.skinPreview = -1;
                    b.skinScroll = 0.f;
                }
                oy += 38.f;
            }
            if (ownerCount == 0)
            {
                r.drawText(st.skinCatalogReady ? "No entries" : "Catalog not loaded",
                           {ownerBox.x, ownerBox.y, ownerBox.w, ownerBox.h},
                           th.textMuted.withAlpha(alpha), Font::Body14, Align::Center);
            }
            r.popClip();

            // ---- Skin list ----
            Rect listBox = {listX, top, listW, paneH};
            r.fillRoundedRect(listBox, 14.f, Color::FromRGB(255, 255, 255, 9).mulAlpha(alpha));
            r.strokeRoundedRect(listBox, 14.f, Color::FromRGB(255, 255, 255, 18).mulAlpha(alpha), 1.f);

            std::string filter = st.searchText;
            auto matches = [&](const SkinRow &row)
            {
                if (filter.empty())
                    return true;
                std::string hay = row.name + " " + row.sub;
                std::string needle = filter;
                for (char &c : hay)
                    c = (char)tolower((unsigned char)c);
                for (char &c : needle)
                    c = (char)tolower((unsigned char)c);
                return hay.find(needle) != std::string::npos;
            };

            std::vector<int> shown;
            shown.reserve(st.skinRows.size());
            for (int i = 0; i < (int)st.skinRows.size(); ++i)
                if (matches(st.skinRows[(size_t)i]))
                    shown.push_back(i);

            const float rowH = 56.f;
            const float listViewH = paneH - 16.f;
            bool wheelList = !ui::blocked(st) && listBox.contains(inp.mx, inp.my);
            float listContent = shown.size() * (rowH + 6.f);
            float maxScroll = std::max(0.f, listContent - listViewH);
            b.skinScroll = std::clamp(b.skinScroll + (wheelList ? -inp.wheelDelta * 52.f : 0.f),
                                      0.f, maxScroll);

            r.pushClip(listBox);
            // Clicks land only when the pointer is over the visible viewport.
            InputState rowInp = inp;
            if (!wheelList)
            {
                rowInp.mx = -1e6f;
                rowInp.my = -1e6f;
            }

            float ry2 = top + 8.f - b.skinScroll;
            for (int si : shown)
            {
                SkinRow &row = st.skinRows[(size_t)si];
                Rect card = {listX + 8.f, ry2, listW - 16.f, rowH};
                ry2 += rowH + 6.f;
                if (card.bottom() < top + 8.f || card.y > top + paneH - 8.f)
                    continue;

                bool sel = b.skinSel == si;
                bool canAct = !ui::blocked(st) && alpha > 0.5f;
                bool hov = canAct && wheelList && card.contains(inp.mx, inp.my);

                r.fillRoundedRect(card, 12.f, sel ? th.accent.withAlpha(0.22f * alpha) : Color::FromRGB(255, 255, 255, hov ? 20 : 10).mulAlpha(alpha));
                r.strokeRoundedRect(card, 12.f, sel ? th.accentHi.withAlpha(0.55f * alpha) : Color::FromRGB(255, 255, 255, 20).mulAlpha(alpha), 1.f);
                // Real skin art when the fetcher has it, generated swatch when not.
                Rect thumb = {card.x + 8.f, card.y + 8.f, 64.f, rowH - 16.f};
                r.fillRoundedRect(thumb, 8.f, Color::FromRGB(0, 0, 0, 70).mulAlpha(alpha));
                if (!r.drawSkinIcon(row.type, row.item, thumb, alpha))
                {
                    r.fillRoundedRect({thumb.x + 2.f, thumb.y + 4.f, 4.f, thumb.h - 8.f}, 2.f,
                                      row.swatch.withAlpha(alpha));
                }
                r.drawText(row.name, {card.x + 82.f, card.y + 6.f, card.w - 292.f, 22.f},
                           th.textBright.withAlpha(alpha), Font::Body14Med, Align::Left, true);
                r.drawText(row.sub, {card.x + 82.f, card.y + 28.f, card.w - 292.f, 18.f},
                           th.textMuted.withAlpha(alpha), Font::Sub12, Align::Left, true);

                if (row.equipped)
                    r.drawText("Active", {card.right() - 206.f, card.y, 54.f, card.h},
                               th.accentHi.withAlpha(alpha), Font::Sub12, Align::Right);

                Rect applyBtn = {card.right() - 132.f, card.y + 10.f, 72.f, 34.f};
                Rect removeBtn = {card.right() - 54.f, card.y + 10.f, 44.f, 34.f};
                if (ui::glassButton(r, st, rowInp, row.isDefault ? "Default" : "Apply",
                                    applyBtn, alpha, true))
                {
                    st.request(UiRequestKind::ApplySkin, row.item, row.type);
                    b.skinSel = si;
                }
                if (st.skinsPage == 3)
                {
                    if (!row.locked)
                    {
                        if (ui::glassButton(r, st, rowInp, "X", removeBtn, alpha, false))
                        {
                            st.request(UiRequestKind::RemoveSkin, row.item, row.type);
                        }
                    }
                }
                else if (ui::glassButton(r, st, rowInp, "Set", removeBtn, alpha, false))
                {
                    st.request(UiRequestKind::ApplySkin, row.item, row.type);
                    b.skinSel = si;
                }

                if (hov && inp.leftPressed)
                {
                    b.skinSel = si;
                    b.skinPreview = si;
                }
            }

            if (shown.empty())
            {
                const char *empty = !st.skinCatalogReady  ? "Catalog not loaded"
                                    : st.skinRows.empty() ? "No skins for this entry"
                                                          : "No matches";
                r.drawText(empty, listBox, th.textMuted.withAlpha(alpha), Font::Body14, Align::Center);
            }
            r.popClip();

            // Right-side preview: the full art of the clicked row at a size you
            // can actually read, with the row's own actions next to it.
            if (pvOpen)
            {
                const SkinRow &pr = st.skinRows[(size_t)pvIdx];
                Rect pv = {body.right() - pvW, top, pvW, paneH};
                r.fillRoundedRect(pv, 14.f, Color::FromRGB(255, 255, 255, 9).mulAlpha(alpha));
                r.strokeRoundedRect(pv, 14.f, Color::FromRGB(255, 255, 255, 18).mulAlpha(alpha), 1.f);
                r.pushClip(pv);

                const float pad = 14.f;
                // The art box is sized from the bitmap that is really on disk,
                // not from a guessed shape: hero promos land at 1752x1000 and
                // cards at 128x128, and either can be missing while Python is
                // still fetching. The classic shapes below only drive the
                // placeholder before the file exists.
                Rect slot = {pv.x + pad, pv.y + pad, pv.w - pad * 2.f, pv.h * 0.62f};
                Rect img = slot;
                if (!r.skinIconFit(pr.type, pr.item, slot, img))
                {
                    const float artAr = pr.type == 1 ? 1.752f : 3.09f;
                    float imgH = slot.w / artAr;
                    if (imgH > slot.h) imgH = slot.h;
                    img = {slot.x, slot.y, slot.w, imgH};
                    r.fillRoundedRect(img, 12.f, Color::FromRGB(0, 0, 0, 80).mulAlpha(alpha));
                    r.fillRoundedRect({img.x + img.w * .38f, img.y + 20.f, img.w * .24f, img.h - 40.f},
                                      8.f, pr.swatch.withAlpha(alpha));
                }
                else
                {
                    r.fillRoundedRect({img.x - 10.f, img.y - 10.f, img.w + 20.f, img.h + 20.f},
                                      14.f, Color::FromRGB(0, 0, 0, 80).mulAlpha(alpha));
                    r.drawSkinIconLarge(pr.type, pr.item, img, alpha);
                }

                const char *kind = pr.type == 1   ? "Character"
                                   : pr.type == 2 ? "Gun"
                                   : pr.type == 3 ? "Knife"
                                                  : "Item";
                Rect badge = {img.x + 10.f, img.y + 10.f, 88.f, 22.f};
                r.fillRoundedRect(badge, 8.f, Color::FromRGB(0, 0, 0, 130).mulAlpha(alpha));
                r.drawText(kind, badge, th.textBright.withAlpha(alpha), Font::Sub12, Align::Center);

                Rect closeBtn = {img.right() - 34.f, img.y + 10.f, 24.f, 24.f};
                if (ui::glassButton(r, st, inp, "X", closeBtn, alpha, false))
                    b.skinPreview = -1;

                float ty = img.bottom() + 12.f;
                r.drawText(pr.name, {pv.x + pad, ty, pv.w - pad * 2.f, 22.f},
                           th.textBright.withAlpha(alpha), Font::Body14Med, Align::Left, true);
                ty += 22.f;
                r.drawText(pr.sub, {pv.x + pad, ty, pv.w - pad * 2.f, 18.f},
                           th.textMuted.withAlpha(alpha), Font::Sub12, Align::Left, true);
                ty += 24.f;
                if (pr.equipped)
                {
                    r.drawText("Active in game", {pv.x + pad, ty, pv.w - pad * 2.f, 18.f},
                               th.accentHi.withAlpha(alpha), Font::Sub12, Align::Left);
                }

                Rect applyBtn = {pv.x + pad, pv.bottom() - pad - 38.f, pv.w - pad * 2.f, 38.f};
                if (ui::glassButton(r, st, inp, pr.isDefault ? "Restore default" : "Apply skin",
                                    applyBtn, alpha, true))
                {
                    st.request(UiRequestKind::ApplySkin, pr.item, pr.type);
                    b.skinSel = pvIdx;
                }
                r.popClip();
            }

            if (!st.skinStatus.empty())
            {
                r.drawText(st.skinStatus, {lx, body.bottom() - 18.f, body.w, 16.f},
                           Color::FromHex(0xF05A5A).withAlpha(alpha), Font::Sub12, Align::Left, true);
            }
        }
        else if (st.activeTab == 3)
        {

            float ly = body.y + 8.f, ry = body.y + 8.f;

            r.drawText("Liquid glass & theme", {lx, ly, colW, 24.f},
                       th.textBright.withAlpha(alpha), Font::Head16Med, Align::Left);

            ly += 52.f;

            {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%.0f", b.blur);
                if (ui::sliderRow(r, st, inp, "set_blur", "Glass blur", b.blur, 0.f, 40.f, "%.0f", "px",
                                  lx, ly, colW, alpha, 155.f, 195.f))
                {
                    (void)buf;
                }
                std::snprintf(buf, sizeof(buf), "%.0f%%", b.glassAlpha * 100.f);
                ui::sliderRow(r, st, inp, "set_opac", "Glass opacity", b.glassAlpha, 0.2f, 1.f, "%.2f", "",
                              lx, ly, colW, alpha, 155.f, 195.f);
            }
            ly += 40.f;

            ui::featureToggleRow(r, st, inp, "set_motion", "Reduced motion", b.reducedMotion,
                                 lx, ly, colW, alpha);

            Color accents[5] = {
                Color::FromHex(0xA855F7), Color::FromHex(0xF43F5E), Color::FromHex(0x38BDF8),
                Color::FromHex(0x34D399), Color::FromHex(0xE2E8F0)};
            float sw = (colW - 4.f * 10.f) / 5.f;
            for (int i = 0; i < 5; ++i)
            {
                Rect pr = {lx + i * (sw + 10.f), ly, sw, 34.f};
                bool canAct = !ui::blocked(st) && alpha > 0.5f;
                bool h = canAct && pr.contains(inp.mx, inp.my);
                r.fillRoundedRect(pr, 10.f, accents[i].withAlpha(alpha));
                if (b.themeIdx == i)
                    r.strokeRoundedRect(pr, 10.f, Color::FromHex(0xFFFFFF, 0.9f * alpha), 2.f);
                else if (h)
                    r.strokeRoundedRect(pr, 10.f, Color::FromHex(0xFFFFFF, 0.5f * alpha), 1.f);
                if (h && inp.leftPressed)
                {
                    b.themeIdx = i;
                    st.toast("Accent updated");
                }
            }
            ly += 46.f;

            // Movement: the overlay only flips OPT_MOVE_* bits; the behaviour
            // lives in pyexec\bs_movement.py on the game's own tick.
            r.drawText("Movement", {lx, ly, colW, 24.f}, th.textBright.withAlpha(alpha),
                       Font::Head16Med, Align::Left);
            r.drawText("Driven by pyexec/bs_movement.py", {lx, ly + 25.f, colW, 18.f},
                       th.textMuted.withAlpha(alpha), Font::Sub12, Align::Left, true);
            ly += 48.f;
            // Tighter pitch than the stock row: four rows would run past
            // body.bottom() at the stock 38/6.
            ui::featureToggleRow(r, st, inp, "move_fly", "Fly / noclip", b.fly,
                                 lx, ly, colW, alpha, false, nullptr, 34.f, 4.f);
            ui::featureToggleRow(r, st, inp, "move_jump", "High jump", b.highJump,
                                 lx, ly, colW, alpha, false, nullptr, 34.f, 4.f);
            ui::featureToggleRow(r, st, inp, "move_speed", "Speedhack", b.speedhack,
                                 lx, ly, colW, alpha, false, nullptr, 34.f, 4.f);
            ui::featureToggleRow(r, st, inp, "move_tk", "Telekill", b.telekill,
                                 lx, ly, colW, alpha, false, nullptr, 34.f, 4.f);

            r.drawText("Session", {rx, ry, colW, 24.f}, th.textBright.withAlpha(alpha),
                       Font::Head16Med, Align::Left);
            r.drawText("Config, binds and exit", {rx, ry + 25.f, colW, 18.f},
                       th.textMuted.withAlpha(alpha), Font::Sub12, Align::Left);
            ry += 52.f;

            if (bindRow(r, st, inp, "Menu key", b.menuKey, b.menuBinding, rx, ry, colW, alpha))
                st.request(UiRequestKind::ArmMenuKey);
            ry += 40.f;

            ui::featureToggleRow(r, st, inp, "set_block", "Block reports", b.blockReport, rx, ry, colW, alpha);
            ui::featureToggleRow(r, st, inp, "set_fx", "Unlock effects", b.unlockEffects, rx, ry, colW, alpha);
            ui::featureToggleRow(r, st, inp, "set_killfx", "Force kill effects", b.forceKillFx, rx, ry, colW, alpha);

            float bw = (colW - 12.f) * 0.5f;
            if (ui::glassButton(r, st, inp, "Save config", {rx, ry, bw, 38.f}, alpha, true))
                st.request(UiRequestKind::SaveConfig);
            if (ui::glassButton(r, st, inp, "Reset config", {rx + bw + 12.f, ry, bw, 38.f}, alpha, false))
                st.request(UiRequestKind::ResetConfig);
            ry += 50.f;
            if (ui::glassButton(r, st, inp, "Reload catalog", {rx, ry, bw, 38.f}, alpha, false))
                st.request(UiRequestKind::ReloadCatalog);
            if (ui::glassButton(r, st, inp, "Reload inventory", {rx + bw + 12.f, ry, bw, 38.f}, alpha, false))
                st.request(UiRequestKind::ReloadInventory);
            ry += 50.f;
            if (ui::glassButton(r, st, inp, "Unload overlay", {rx, ry, bw, 38.f}, alpha, false))
                st.request(UiRequestKind::Unload);
            if (ui::glassButton(r, st, inp, "Exit game", {rx + bw + 12.f, ry, bw, 38.f}, alpha, false))
                st.request(UiRequestKind::ExitGame);
        }
        else
        {
            // =================================================================
            // TAB 4: PYTHON (script editor + output console)
            // =================================================================
            float top = body.y + 6.f;
            float paneH = body.bottom() - top - 46.f;
            const float gap = 18.f;
            const float editW = (body.w - gap) * 0.55f;
            const float outW = body.w - gap - editW;

            // Status chip
            {
                const char *status = b.pyStatus.empty() ? "Ready" : b.pyStatus.c_str();
                Color chip = b.pyRunning ? Color::FromHex(0xFBBF24) : Color::FromHex(0x34D399);
                float sw = r.measureW(status, Font::Sub12) + 30.f;
                Rect chipBox = {body.right() - sw, top, sw, 24.f};
                r.fillRoundedRect(chipBox, 12.f, chip.withAlpha(0.20f * alpha));
                r.fillCircle(chipBox.x + 11.f, chipBox.y + 12.f, 3.5f, chip.withAlpha(alpha));
                r.drawText(status, {chipBox.x + 20.f, chipBox.y, chipBox.w - 24.f, chipBox.h},
                           chip.withAlpha(alpha), Font::Sub12, Align::Left);
            }

            Rect editBox = {lx, top + 30.f, editW, paneH - 30.f};
            r.fillRoundedRect(editBox, 14.f, Color::FromRGB(255, 255, 255, 9).mulAlpha(alpha));
            r.strokeRoundedRect(editBox, 14.f, Color::FromRGB(255, 255, 255, 18).mulAlpha(alpha), 1.f);
            r.drawText("Editor", {editBox.x + 14.f, editBox.y + 6.f, 120.f, 20.f},
                       th.textMuted.withAlpha(alpha), Font::Sub12, Align::Left);

            Rect textBox = {editBox.x + 10.f, editBox.y + 26.f, editBox.w - 20.f, editBox.h - 96.f};
            if (st.pyEdit.buf)
                ui::textEditor(r, st.pyEdit, inp, textBox, "# Blood Strike Python bridge", th);
            else
                r.drawText("Editor unavailable", textBox, th.textMuted.withAlpha(alpha), Font::Body14, Align::Center);
            if (inp.escapePressed)
                st.pyEdit.focused = false;

            float btnY = editBox.bottom() - 60.f;
            float bw2 = (editBox.w - 20.f - 3.f * 10.f) / 4.f;
            if (ui::glassButton(r, st, inp, b.pyRunning ? "Running" : "Run",
                                {editBox.x + 10.f, btnY, bw2, 38.f}, alpha, true))
                st.request(UiRequestKind::RunScript);
            if (ui::glassButton(r, st, inp, "Stop",
                                {editBox.x + 10.f + (bw2 + 10.f), btnY, bw2, 38.f}, alpha, false))
                st.request(UiRequestKind::StopScript);
            if (ui::glassButton(r, st, inp, "Clear",
                                {editBox.x + 10.f + 2.f * (bw2 + 10.f), btnY, bw2, 38.f}, alpha, false))
                st.request(UiRequestKind::ClearScript);
            if (ui::glassButton(r, st, inp, "Copy",
                                {editBox.x + 10.f + 3.f * (bw2 + 10.f), btnY, bw2, 38.f}, alpha, false))
            {
                st.request(UiRequestKind::CopyScript);
            }

            Rect outBox = {body.right() - outW, top + 30.f, outW, paneH - 30.f};
            r.fillRoundedRect(outBox, 14.f, Color::FromRGB(12, 10, 16, (uint8_t)(210 * alpha)));
            r.strokeRoundedRect(outBox, 14.f, Color::FromRGB(255, 255, 255, 18).mulAlpha(alpha), 1.f);
            r.drawText("Output", {outBox.x + 14.f, outBox.y + 6.f, 120.f, 20.f},
                       th.textMuted.withAlpha(alpha), Font::Sub12, Align::Left);
            if (ui::glassButton(r, st, inp, "Clear output",
                                {outBox.right() - 112.f, outBox.y + 2.f, 100.f, 24.f}, alpha, false))
                st.request(UiRequestKind::ClearOutput);

            Rect console = {outBox.x + 12.f, outBox.y + 30.f, outBox.w - 24.f, outBox.h - 42.f};
            const float lineH = 17.f;
            const float cw = std::max(1.f, r.measureW("M", Font::Mono13));
            // Reserve room for the scrollbar so a wrapped line never clips its last glyph.
            const float textW = console.w - 10.f;
            const size_t maxChars = (size_t)std::max(1.f, textW / cw);

            // Hard-wrap by column count so long lines stay readable, then scroll
            // instead of dropping the older output.
            std::vector<std::string> lines;
            lines.reserve(256);
            {
                const std::string &src = b.pyOut;
                size_t start = 0;
                while (start < src.size() && lines.size() < 4096)
                {
                    size_t nl = src.find('\n', start);
                    std::string logical = (nl == std::string::npos)
                                              ? src.substr(start)
                                              : src.substr(start, nl - start);
                    if (!logical.empty() && logical.back() == '\r')
                        logical.pop_back();
                    if (logical.empty())
                    {
                        lines.emplace_back();
                    }
                    else
                    {
                        for (size_t o = 0; o < logical.size() && lines.size() < 4096; o += maxChars)
                            lines.push_back(logical.substr(o, maxChars));
                    }
                    if (nl == std::string::npos)
                        break;
                    start = nl + 1;
                }
            }

            const float contentH = (float)lines.size() * lineH;
            const float maxScroll = std::max(0.f, contentH - console.h);
            // Distance from the newest line: 0 follows the tail, wheel raises it.
            float &outBack = st.scrolls["py_console"];
            if (!ui::blocked(st) && console.contains(inp.mx, inp.my))
                outBack = std::clamp(outBack - inp.wheelDelta * 44.f, 0.f, maxScroll);
            outBack = std::clamp(outBack, 0.f, maxScroll);

            r.pushClip(console);
            float ty = console.bottom() - contentH + outBack;
            for (const std::string &line : lines)
            {
                if (ty + lineH > console.y && ty < console.bottom())
                {
                    r.drawText(line, {console.x, ty, console.w - 6.f, lineH},
                               Color::FromHex(0xC8C1D4).withAlpha(alpha), Font::Mono13, Align::Left);
                }
                ty += lineH;
            }
            if (maxScroll > 0.5f)
            {
                const float trackH = console.h - 8.f;
                const float thumbH = std::max(18.f, trackH * (console.h / contentH));
                const float t = 1.f - outBack / maxScroll;
                const float thumbY = console.y + 4.f + (trackH - thumbH) * t;
                r.fillRoundedRect({console.right() - 4.f, console.y + 4.f, 3.f, trackH}, 1.5f,
                                  Color::FromRGB(255, 255, 255, 14).mulAlpha(alpha));
                r.fillRoundedRect({console.right() - 4.f, thumbY, 3.f, thumbH}, 1.5f,
                                  Color::FromRGB(255, 255, 255, 60).mulAlpha(alpha));
            }
            r.popClip();

            if (lines.empty())
            {
                r.drawText("No output yet. Run a script to see it here.",
                           console, th.textMuted.withAlpha(alpha), Font::Body14, Align::Left);
            }
        }
    }

    // =========================================================================
    // MAIN melora FROSTED LIQUID-GLASS WINDOW
    // =========================================================================
    inline void render(Renderer &r, AppState &st, const InputState &inp, float openT)
    {
        if (openT <= 0.01f)
            return;
        const auto &th = st.theme;

        // Smooth VisionOS-style scale-in + fade animation (like 00:03.5 in the reference video!)
        float scaleAnim = 0.94f + 0.06f * openT;
        float cx = st.menuX + st.menuW * 0.5f;
        float cy = st.menuY + st.menuH * 0.5f;

        D2D1_MATRIX_3X2_F prevTf;
        r.dc->GetTransform(&prevTf);
        if (!st.captureMode && openT < 0.998f)
        {
            r.dc->SetTransform(D2D1::Matrix3x2F::Scale(scaleAnim, scaleAnim, D2D1::Point2F(cx, cy)) * prevTf);
        }

        Rect win = {st.menuX, st.menuY, st.menuW, st.menuH};
        const float rad = 42.f;

        // 1. REAL GPU-BLURRED LIQUID GLASS PANEL!
        Color gTop = th.glassTop.withAlpha(th.glassTop.a * th.glassAlpha);
        Color gBot = th.glassBot.withAlpha(th.glassBot.a * th.glassAlpha);
        r.drawFrostedGlass(win, rad, th.blurAmount, st.uiScale,
                           gTop, gBot,
                           Color::FromRGB(255, 255, 255, 52),
                           Color::FromRGB(255, 255, 255, 16), openT);

        // 2. TOP HEADER BAR (melora gem left | floating glass tab pill center | search, gear, V avatar right)
        const float headerY = win.y + 22.f;
        const float headerH = 44.f;
        const float padX = 36.f;

        // Left Brand: glowing purple crystal + brand
        ui::drawMeloraGem(r, win.x + padX + 8.f, headerY + headerH * 0.5f, 13.f, th.accentHi, openT);
        r.drawText("l7cas", {win.x + padX + 26.f, headerY, 160.f, headerH}, th.textBright.withAlpha(openT), Font::Brand17, Align::Left);

        // Center Floating Frosted Pill Container
        static const char *kTabs[5] = {"Visuals", "Aim", "Skins", "Settings", "Python"};
        float tabW[5] = {102.f, 88.f, 94.f, 104.f, 104.f};
        float pillW = 12.f;
        for (int i = 0; i < 5; ++i)
            pillW += tabW[i] + 4.f;
        pillW += 8.f;

        Rect navPill = {std::floor(win.x + (win.w - pillW) * 0.5f - 6.f), headerY + 2.f, pillW, 40.f};
        r.fillRoundedRect(navPill, 15.f, Color::FromRGB(255, 255, 255, 15).mulAlpha(openT));
        r.strokeRoundedRect(navPill, 15.f, Color::FromRGB(255, 255, 255, 22).mulAlpha(openT), 1.f);

        // Compute tab rects + smooth sliding active tab pill
        Rect tabRects[5];
        float tx = navPill.x + 8.f;
        for (int i = 0; i < 5; ++i)
        {
            tabRects[i] = {tx, navPill.y + 4.f, tabW[i], navPill.h - 8.f};
            tx += tabW[i] + 4.f;
        }

        if (st.activeTab >= 0 && st.activeTab < 5)
        {
            Rect targetR = tabRects[st.activeTab];
            if (!st.tabPillInit || st.captureMode)
            {
                st.tabPillX = targetR.x;
                st.tabPillW = targetR.w;
                st.tabPillInit = true;
            }
            else
            {
                float sp = std::clamp(st.dt * 16.f, 0.f, 1.f);
                st.tabPillX += (targetR.x - st.tabPillX) * sp;
                st.tabPillW += (targetR.w - st.tabPillW) * sp;
            }
            Rect slideR = {st.tabPillX, navPill.y + 4.f, st.tabPillW, navPill.h - 8.f};
            r.fillRoundedRect(slideR, 12.f, Color::FromRGB(255, 255, 255, 24).mulAlpha(openT));
            r.strokeRoundedRect(slideR, 12.f, Color::FromRGB(255, 255, 255, 34).mulAlpha(openT), 1.f);
        }

        bool canAct = !ui::blocked(st) && openT > 0.5f;
        for (int i = 0; i < 5; ++i)
        {
            Rect tr = tabRects[i];
            bool active = (st.activeTab == i);
            bool hov = canAct && tr.contains(inp.mx, inp.my);
            Color tc = active ? th.textBright : (hov ? Color::FromHex(0xDFDAE8) : Color::FromHex(0xA49CB4));
            float icx = tr.x + 20.f, icy = tr.y + tr.h * 0.5f;
            if (i == 0)
                ui::drawEyeIcon(r, icx, icy, 14.f, tc.withAlpha(openT));
            else if (i == 1)
                ui::drawMouseIcon(r, icx, icy, 13.f, tc.withAlpha(openT));
            else if (i == 2)
                ui::drawBrushIcon(r, icx, icy, 13.f, tc.withAlpha(openT));
            else if (i == 3)
                ui::drawGearIcon(r, icx, icy, 14.f, tc.withAlpha(openT));
            else
                ui::drawFolderIcon(r, icx, icy, 13.5f, tc.withAlpha(openT));

            r.drawText(kTabs[i], {tr.x + 32.f, tr.y, tr.w - 36.f, tr.h}, tc.withAlpha(openT),
                       active ? Font::Body14Med : Font::Body14, Align::Left);
            if (hov && inp.leftPressed)
            {
                st.activeTab = i;
                st.popup.kind = PopupKind::None;
            }
        }

        // Right Utility Controls: Search icon, Settings gear, avatar "BS"
        float avCx = win.right() - padX - 15.f;
        float avCy = headerY + headerH * 0.5f;
        Rect avBox = {avCx - 15.f, avCy - 15.f, 30.f, 30.f};
        Rect gearBox = {avBox.x - 42.f, avCy - 15.f, 30.f, 30.f};
        Rect searchBox = {gearBox.x - 38.f, avCy - 15.f, 30.f, 30.f};

        bool hSearch = canAct && searchBox.contains(inp.mx, inp.my);
        bool hGear = canAct && gearBox.contains(inp.mx, inp.my);
        bool hAvatar = canAct && avBox.contains(inp.mx, inp.my);

        if (hSearch || st.searchOpen)
            r.fillRoundedRect(searchBox, 10.f, Color::FromRGB(255, 255, 255, 22).mulAlpha(openT));
        ui::drawSearchIcon(r, searchBox.x + 15.f, searchBox.y + 15.f, 15.f,
                           (hSearch || st.searchOpen ? th.textBright : Color::FromHex(0xC2BAD0)).withAlpha(openT));
        if (hSearch && inp.leftPressed)
        {
            st.searchOpen = !st.searchOpen;
            if (!st.searchOpen)
                st.searchText.clear();
        }

        if (hGear || st.activeTab == 3)
            r.fillRoundedRect(gearBox, 10.f, Color::FromRGB(255, 255, 255, 22).mulAlpha(openT));
        ui::drawGearIcon(r, gearBox.x + 15.f, gearBox.y + 15.f, 16.f,
                         (hGear || st.activeTab == 3 ? th.accentHi : Color::FromHex(0xC2BAD0)).withAlpha(openT));
        if (hGear && inp.leftPressed && st.activeTab != 3)
            st.activeTab = 3;

        // Glowing avatar badge: the l7cas monogram instead of a letter pair
        r.drawRadialGlow(avCx, avCy, 22.f, 22.f, th.accent.withAlpha(0.35f * openT), th.accent.withAlpha(0.f));
        r.fillCircle(avCx, avCy, 14.5f, (hAvatar ? th.accentHi : th.accent).withAlpha(openT));
        // The 32px asset carries its own padding; 29px lands the l7 at ~18px,
        // inside the 29px badge.
        r.drawBitmapBGRA(logo::kLogoBGRA, logo::kLogoW, logo::kLogoH,
                         {avCx - 14.5f, avCy - 14.5f, 29.f, 29.f}, openT);
        if (hAvatar && inp.leftPressed)
            ui::openProfileMenu(st, avBox.right() - 210.f, avBox.bottom() + 8.f);

        // Drag window by empty header regions (left of navPill or between navPill & search)
        Rect dragLeft = {win.x, win.y, navPill.x - win.x - 4.f, headerY + headerH - win.y + 8.f};
        Rect dragRight = {navPill.right() + 4.f, win.y, searchBox.x - navPill.right() - 8.f, headerY + headerH - win.y + 8.f};
        if (canAct && inp.leftPressed && (dragLeft.contains(inp.mx, inp.my) || dragRight.contains(inp.mx, inp.my)))
        {
            st.menuDragging = true;
            st.dragOffX = inp.mx - st.menuX;
            st.dragOffY = inp.my - st.menuY;
        }
        if (st.menuDragging)
        {
            if (inp.leftDown)
            {
                st.menuX = std::clamp(inp.mx - st.dragOffX, 10.f, std::max(10.f, st.winW - st.menuW - 10.f));
                st.menuY = std::clamp(inp.my - st.dragOffY, 10.f, std::max(10.f, st.winH - st.menuH - 10.f));
                st.menuUserMoved = true;
            }
            else
                st.menuDragging = false;
        }

        // Optional live search bar overlay if user toggled magnifying glass
        float bodyTopY = headerY + headerH + 22.f;
        if (st.searchOpen)
        {
            if (inp.escapePressed)
            {
                st.searchOpen = false;
                st.searchText.clear();
            }
            else
            {
                Rect sb = {win.x + padX, bodyTopY - 8.f, win.w - padX * 2.f, 34.f};
                r.fillRoundedRect(sb, 10.f, Color::FromRGB(255, 255, 255, 18).mulAlpha(openT));
                r.strokeRoundedRect(sb, 10.f, th.accent.withAlpha(0.55f * openT), 1.f);
                ui::drawSearchIcon(r, sb.x + 16.f, sb.y + 17.f, 13.f, th.textMuted.withAlpha(openT));
                if (inp.backspacePressed && !st.searchText.empty())
                    st.searchText.pop_back();
                for (wchar_t ch : inp.typedChars)
                {
                    if (ch >= 32 && ch < 127 && st.searchText.size() < 40)
                        st.searchText.push_back((char)ch);
                }
                std::string shown = st.searchText.empty() ? "Search features and skins..." : st.searchText;
                r.drawText(shown, {sb.x + 34.f, sb.y, sb.w - 44.f, sb.h},
                           (st.searchText.empty() ? th.textMuted : th.textBright).withAlpha(openT), Font::Body14, Align::Left);
                bodyTopY += 38.f;
            }
        }

        // 3. BODY CONTENT
        Rect body = {win.x + padX, bodyTopY, win.w - padX * 2.f, win.bottom() - bodyTopY - 26.f};
        renderTabBody(r, st, inp, body, openT);

        r.dc->SetTransform(prevTf);

        // Subtle frosted toast notification at bottom-right
        if (st.toastTimer > 0.f && !st.toastMsg.empty())
        {
            float a = std::clamp(st.toastTimer * 2.2f, 0.f, 1.f);
            float tw = r.measureW(st.toastMsg, Font::Body14Med) + 38.f;
            Rect tb = {st.winW - tw - 24.f, st.winH - 54.f, tw, 36.f};
            r.drawFrostedGlass(tb, 12.f, 16.f, st.uiScale,
                               Color::FromRGB(34, 24, 48, 210), Color::FromRGB(18, 14, 28, 226),
                               Color::FromRGB(255, 255, 255, 52), Color::FromRGB(255, 255, 255, 16), a);
            r.fillCircle(tb.x + 15.f, tb.y + tb.h * 0.5f, 4.f, th.accentHi.withAlpha(a));
            r.drawText(st.toastMsg, {tb.x + 26.f, tb.y, tb.w - 34.f, tb.h}, th.textBright.withAlpha(a), Font::Body14Med, Align::Left);
        }
    }

} // namespace melora::menu
