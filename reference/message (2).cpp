if (ImGui::BeginTabItem(_("Characters##tab"))) {
    EnsureCharSkinIdxInit();

    if (ImGui::Checkbox(_("Character Changer##cs"), &bCharSkinChanger)) {
        if (!bCharSkinChanger)
            QueuePyCommand(
                "try:\n"
                "    CharSkin_ClearSkin()\n"
                "except: pass");
    }
    ImGui::SameLine();
    if (ImGui::Checkbox(_("Unlock All Skins##cs"), &bCharUnlockAll))
        SendCharUnlockAll(bCharUnlockAll);

    ImGui::Separator();

    if (bCharSkinChanger) {

        // ── Poll current hero from Python every 60 frames ─────────────────────
        static int  s_frame = 0;
        static int  s_heroId = 0;   // detected hero_id (e.g. 115)
        static int  s_charIdx = -1;  // index in g_Characters
        s_frame++;

        if (s_frame % 60 == 1 && g_bPythonReady) {
            QueuePyCommand(
                "try:\n"
                "    h = CharSkin_GetMatchHero()\n"
                "    if not h: h = CharSkin_GetLobbyHero()\n"
                "    CheatConfig._cs_hero = int(h)\n"
                "except: pass");
        }

        // ── Map detected hero to character index ──────────────────────────────
        // We piggyback hero detection onto g_SelCharIdx
        // When hero changes, auto-select the matching character
        // CheatConfig._cs_hero is written by Python above but we read it
        // by having the user confirm their character once
        // Practical: use g_SelCharIdx but filter skins by hero validation

        // Show character selector
        ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f),
            _("Select YOUR striker (must match current)"));

        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##CharSel",
            (g_SelCharIdx >= 0 && g_SelCharIdx < (int)g_Characters.size())
            ? g_Characters[g_SelCharIdx].name.c_str() : "Select Character"))
        {
            for (int i = 0; i < (int)g_Characters.size(); i++) {
                bool sel = (g_SelCharIdx == i);
                if (ImGui::Selectable(g_Characters[i].name.c_str(), sel))
                    g_SelCharIdx = i;
                if (sel) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }

        ImGui::Spacing();

        if (g_SelCharIdx >= 0 && g_SelCharIdx < (int)g_Characters.size()) {
            auto& cur = g_Characters[g_SelCharIdx];
            int& curSkinIdx = g_CharSkinIdx[g_SelCharIdx];

            if (curSkinIdx >= 0 && curSkinIdx < (int)cur.skins.size()) {
                ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f),
                    "Active: %s", cur.skins[curSkinIdx].name.c_str());
            }

            ImGui::Separator();
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, 6));
            float btnW = (ImGui::GetContentRegionAvail().x - 14.0f) / 2.0f;

            for (int s = 0; s < (int)cur.skins.size(); s++) {
                bool isSelected = (curSkinIdx == s);

                if (isSelected) {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1.0f, 1.0f, 1.0f, 0.22f));
                    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1.0f, 1.0f, 1.0f, 0.80f));
                    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
                }
                else {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.12f, 0.12f, 0.14f, 1.0f));
                    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
                }

                char btnId[128];
                snprintf(btnId, sizeof(btnId), "%s##cskin%d",
                    cur.skins[s].name.c_str(), s);

                if (ImGui::Button(btnId, ImVec2(btnW, 30))) {
                    curSkinIdx = s;
                    // Python will validate hero match internally
                    // If wrong hero selected, Python silently rejects it
                    char cmd[256];
                    sprintf_s(cmd,
                        "try:\n"
                        "    CharSkin_SetSkin(%llu, %llu)\n"
                        "except: pass",
                        cur.hero_id,
                        cur.skins[s].id);
                    QueuePyCommand(cmd);
                }

                if (isSelected) {
                    ImGui::PopStyleColor(2);
                    ImGui::PopStyleVar();
                }
                else {
                    ImGui::PopStyleColor(1);
                    ImGui::PopStyleVar();
                }

                if ((s + 1) % 2 != 0 && (s + 1) < (int)cur.skins.size())
                    ImGui::SameLine();
            }

            ImGui::PopStyleVar();
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::Button(_("FORCE RELOAD##cs"), ImVec2(-1, 36))) {
                if (curSkinIdx >= 0 && curSkinIdx < (int)cur.skins.size()) {
                    char cmd[256];
                    sprintf_s(cmd,
                        "try:\n"
                        "    CharSkin_SetSkin(%llu, %llu)\n"
                        "    CharSkin_ForceRefresh()\n"
                        "except: pass",
                        cur.hero_id,
                        cur.skins[curSkinIdx].id);
                    QueuePyCommand(cmd);
                }
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip(
                    _("Applies skin. If wrong character selected, Python will reject it."));

            ImGui::Spacing();
            ImGui::TextDisabled(_("Client-side visual only"));
        }
    }
    ImGui::EndTabItem();
}