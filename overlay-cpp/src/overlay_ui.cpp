#include "overlay_ui.h"
#include <imgui.h>
#include <algorithm>
#include <cstdio>

void OverlayUI::SetToast(const std::string& msg) {
    m_toast = msg;
    m_toastUntil = ImGui::GetTime() + 2.4;
}

bool OverlayUI::GlassToggle(const char* id, const char* label, bool* v) {
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float availW = ImGui::GetContentRegionAvail().x;
    ImVec2 p = ImGui::GetCursorScreenPos();
    float rowH = 26.0f;

    bool clicked = ImGui::InvisibleButton("##tog", ImVec2(availW, rowH));
    if (clicked) *v = !(*v);
    bool hovered = ImGui::IsItemHovered();

    // Label on left
    ImU32 txtCol = hovered ? IM_COL32(255, 255, 255, 255) : IM_COL32(226, 232, 240, 235);
    dl->AddText(ImVec2(p.x, p.y + (rowH - ImGui::GetFontSize()) * 0.5f), txtCol, label);

    // Sleek iOS/Fluent pill switch on right (38x20)
    float swW = 38.0f, swH = 20.0f;
    ImVec2 swMin(p.x + availW - swW, p.y + (rowH - swH) * 0.5f);
    ImVec2 swMax(swMin.x + swW, swMin.y + swH);
    ImU32 trackCol = *v ? IM_COL32(56, 189, 248, 240) : IM_COL32(255, 255, 255, hovered ? 65 : 44);
    dl->AddRectFilled(swMin, swMax, trackCol, swH * 0.5f);

    float knobR = 7.5f;
    float knobX = *v ? (swMax.x - swH * 0.5f) : (swMin.x + swH * 0.5f);
    dl->AddCircleFilled(ImVec2(knobX, swMin.y + swH * 0.5f), knobR, IM_COL32(255, 255, 255, 255), 20);

    ImGui::PopID();
    return clicked;
}

bool OverlayUI::GlassSlider(const char* id, const char* label, float* v, float vmin, float vmax, const char* fmt) {
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float availW = ImGui::GetContentRegionAvail().x;
    ImVec2 p = ImGui::GetCursorScreenPos();

    // Top row: label left + cyan value right
    char valBuf[32];
    std::snprintf(valBuf, sizeof(valBuf), fmt, *v);
    ImVec2 valSz = ImGui::CalcTextSize(valBuf);
    dl->AddText(p, IM_COL32(215, 225, 238, 230), label);
    dl->AddText(ImVec2(p.x + availW - valSz.x, p.y), IM_COL32(56, 189, 248, 255), valBuf);

    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 20.0f));
    ImVec2 barPos = ImGui::GetCursorScreenPos();
    float barH = 18.0f;
    ImGui::InvisibleButton("##sld", ImVec2(availW, barH));

    bool changed = false;
    if (ImGui::IsItemActive()) {
        float t = std::clamp((ImGui::GetIO().MousePos.x - barPos.x) / std::max(1.0f, availW), 0.0f, 1.0f);
        float nv = vmin + t * (vmax - vmin);
        if (nv != *v) {
            *v = nv;
            changed = true;
        }
    }

    float t = std::clamp((*v - vmin) / std::max(0.0001f, vmax - vmin), 0.0f, 1.0f);
    float cy = barPos.y + barH * 0.5f;
    dl->AddRectFilled(ImVec2(barPos.x, cy - 2.5f), ImVec2(barPos.x + availW, cy + 2.5f), IM_COL32(255, 255, 255, 38), 3.0f);
    if (t > 0.001f) {
        dl->AddRectFilled(ImVec2(barPos.x, cy - 2.5f), ImVec2(barPos.x + availW * t, cy + 2.5f), IM_COL32(56, 189, 248, 240), 3.0f);
    }
    dl->AddCircleFilled(ImVec2(barPos.x + availW * t, cy), 7.0f, IM_COL32(255, 255, 255, 255), 20);
    dl->AddCircle(ImVec2(barPos.x + availW * t, cy), 7.0f, IM_COL32(56, 189, 248, 200), 20, 1.5f);

    ImGui::PopID();
    return changed;
}

bool OverlayUI::GlassSegmented(const char* id, const char* const* labels, int count, int* current, float totalW) {
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = 32.0f;

    // Translucent track
    dl->AddRectFilled(p, ImVec2(p.x + totalW, p.y + h), IM_COL32(255, 255, 255, 18), 10.0f);
    dl->AddRect(p, ImVec2(p.x + totalW, p.y + h), IM_COL32(255, 255, 255, 24), 10.0f, 0, 1.0f);

    float pad = 3.0f;
    float itemW = (totalW - pad * 2.0f) / (float)count;
    bool changed = false;

    for (int i = 0; i < count; ++i) {
        ImVec2 ip(p.x + pad + itemW * i, p.y + pad);
        ImVec2 ipMax(ip.x + itemW, p.y + h - pad);
        ImGui::SetCursorScreenPos(ip);
        ImGui::PushID(i);
        bool clicked = ImGui::InvisibleButton("##seg", ImVec2(itemW, h - pad * 2.0f));
        bool hov = ImGui::IsItemHovered();
        ImGui::PopID();

        if (clicked && *current != i) {
            *current = i;
            changed = true;
        }
        bool active = (*current == i);
        if (active) {
            dl->AddRectFilled(ip, ipMax, IM_COL32(255, 255, 255, 42), 8.0f);
            dl->AddRect(ip, ipMax, IM_COL32(255, 255, 255, 38), 8.0f, 0, 1.0f);
        } else if (hov) {
            dl->AddRectFilled(ip, ipMax, IM_COL32(255, 255, 255, 18), 8.0f);
        }
        ImVec2 ts = ImGui::CalcTextSize(labels[i]);
        ImU32 tc = active ? IM_COL32(255, 255, 255, 255) : IM_COL32(203, 213, 225, hov ? 240 : 185);
        dl->AddText(ImVec2(ip.x + (itemW - ts.x) * 0.5f, ip.y + ((h - pad * 2.0f) - ts.y) * 0.5f), tc, labels[i]);
    }

    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h + 4.0f));
    ImGui::Dummy(ImVec2(0, 0));
    ImGui::PopID();
    return changed;
}

bool OverlayUI::GlassButton(const char* label, float w, float h, bool primary, bool activeTint) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    if (w <= 0.0f) w = ImGui::GetContentRegionAvail().x;
    bool clicked = ImGui::InvisibleButton(label, ImVec2(w, h));
    bool hov = ImGui::IsItemHovered();
    bool down = ImGui::IsItemActive();

    ImVec2 pMax(p.x + w, p.y + h);
    if (primary) {
        ImU32 cL = down ? IM_COL32(14, 150, 215, 255) : (hov ? IM_COL32(72, 202, 255, 255) : IM_COL32(56, 189, 248, 248));
        ImU32 cR = down ? IM_COL32(2, 132, 199, 255) : (hov ? IM_COL32(24, 178, 244, 255) : IM_COL32(14, 165, 233, 248));
        dl->AddRectFilledMultiColor(p, pMax, cL, cR, cR, cL);
        dl->AddRect(p, pMax, IM_COL32(255, 255, 255, 65), 10.0f, 0, 1.0f);
    } else if (activeTint) {
        dl->AddRectFilled(p, pMax, IM_COL32(56, 189, 248, hov ? 78 : 56), 10.0f);
        dl->AddRect(p, pMax, IM_COL32(56, 189, 248, 130), 10.0f, 0, 1.0f);
    } else {
        dl->AddRectFilled(p, pMax, IM_COL32(255, 255, 255, down ? 46 : (hov ? 36 : 22)), 10.0f);
        dl->AddRect(p, pMax, IM_COL32(255, 255, 255, 28), 10.0f, 0, 1.0f);
    }

    // Strip ##id suffix for display text
    const char* end = std::strstr(label, "##");
    ImVec2 ts = end ? ImGui::CalcTextSize(label, end) : ImGui::CalcTextSize(label);
    ImU32 tc = primary ? IM_COL32(11, 17, 32, 255) : IM_COL32(248, 250, 252, 245);
    dl->AddText(ImVec2(p.x + (w - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f), tc, label, end);
    return clicked;
}

void OverlayUI::RenderMiniHud(const ShaderTracker& tracker) {
    if (!tracker.showMiniFpsHud) return;
    auto st = tracker.GetStats();
    ImGui::SetNextWindowPos(ImVec2(18.0f, 18.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.55f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 12.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 6.0f));
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav;
    if (ImGui::Begin("##MigotoMiniHud", nullptr, flags)) {
        ImGui::TextColored(ImVec4(0.22f, 0.74f, 0.97f, 1.0f), "%.0f FPS", st.fps);
        ImGui::SameLine();
        ImGui::TextDisabled("%.1fms · Draw %u (跳过 %u)", st.frameMs, st.drawCalls, st.skippedDraws);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void OverlayUI::Render(
    ProfileStore& store,
    ShaderTracker& tracker,
    ID3D11ShaderResourceView* blurSrv,
    float screenW,
    float screenH,
    bool& isOpen) {
    if (!isOpen) return;

    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 16.0f;
    style.WindowBorderSize = 0.0f;
    style.WindowPadding = ImVec2(16.0f, 14.0f);
    style.ItemSpacing = ImVec2(8.0f, 10.0f);

    float alpha = std::clamp(store.profile.glass_opacity, 0.25f, 0.90f);
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.07f, 0.086f, 0.133f, alpha);
    style.Colors[ImGuiCol_Text] = ImVec4(0.97f, 0.98f, 0.99f, 1.0f);

    const float panelW = 348.0f;
    float targetX = (dockSide == 1) ? (screenW - panelW - 24.0f) : 24.0f;
    ImGui::SetNextWindowPos(ImVec2(targetX, 24.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(panelW, 0.0f), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;
    if (ImGui::Begin("##MigotoGlassRoot", &isOpen, flags)) {
        ImVec2 wMin = ImGui::GetWindowPos();
        ImVec2 wSz = ImGui::GetWindowSize();
        ImVec2 wMax(wMin.x + wSz.x, wMin.y + wSz.y);

        // Draw real-time blurred game frame directly behind the rounded glass panel!
        if (blurSrv && screenW > 1.0f && screenH > 1.0f) {
            ImVec2 uvMin(std::clamp(wMin.x / screenW, 0.0f, 1.0f), std::clamp(wMin.y / screenH, 0.0f, 1.0f));
            ImVec2 uvMax(std::clamp(wMax.x / screenW, 0.0f, 1.0f), std::clamp(wMax.y / screenH, 0.0f, 1.0f));
            ImGui::GetBackgroundDrawList()->AddImageRounded(
                (ImTextureID)blurSrv, wMin, wMax, uvMin, uvMax, IM_COL32(255, 255, 255, 255), 16.0f);
        }

        // Delicate luminous frosted glass rim + top specular edge
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRect(wMin, wMax, IM_COL32(255, 255, 255, 42), 16.0f, 0, 1.2f);
        dl->AddLine(ImVec2(wMin.x + 18.0f, wMin.y + 1.0f), ImVec2(wMax.x - 18.0f, wMin.y + 1.0f), IM_COL32(255, 255, 255, 58), 1.0f);

        float contentW = panelW - 32.0f;

        // ==================== 极简顶栏（棱镜矢量徽标 + 标题 + 关闭） ====================
        {
            ImVec2 hp = ImGui::GetCursorScreenPos();
            // Prism icon badge (28x28)
            dl->AddRectFilled(hp, ImVec2(hp.x + 28, hp.y + 28), IM_COL32(56, 189, 248, 52), 8.0f);
            dl->AddRect(hp, ImVec2(hp.x + 28, hp.y + 28), IM_COL32(56, 189, 248, 110), 8.0f, 0, 1.0f);
            dl->AddTriangle(
                ImVec2(hp.x + 14, hp.y + 6),
                ImVec2(hp.x + 22, hp.y + 21),
                ImVec2(hp.x + 6, hp.y + 21),
                IM_COL32(56, 189, 248, 255), 1.8f);

            dl->AddText(ImVec2(hp.x + 38, hp.y + 1), IM_COL32(248, 250, 252, 255), "MigotoStudio");
            dl->AddText(ImVec2(hp.x + 38, hp.y + 16), IM_COL32(180, 196, 215, 185), "DX11 · 原生无绿字毛玻璃");

            ImGui::SetCursorScreenPos(ImVec2(hp.x + contentW - 26.0f, hp.y + 1.0f));
            if (GlassButton("×##close", 26.0f, 26.0f)) isOpen = false;
            ImGui::SetCursorScreenPos(ImVec2(hp.x, hp.y + 34.0f));
        }

        // ==================== 4 分段毛玻璃主标签 ====================
        char ruleTabBuf[32];
        std::snprintf(ruleTabBuf, sizeof(ruleTabBuf), "规则(%zu)", store.profile.hidden_rules.size());
        const char* mainTabs[4] = { "排查", ruleTabBuf, "画面", "设置" };
        if (GlassSegmented("main_tabs", mainTabs, 4, &m_activeTab, contentW)) {
            if (m_activeTab == 1) store.RefreshMods();
        }

        // ==================== Tab 0: 实时排查（原生 DX11 即时隐藏预览） ====================
        if (m_activeTab == 0) {
            int kind = tracker.GetHuntKind();
            const char* kinds[3] = { "像素 PS", "顶点 VS", "网格 IB" };
            if (GlassSegmented("hunt_kind", kinds, 3, &kind, contentW)) {
                tracker.SetHuntKind(kind);
            }

            // Dark translucent readout card (#14 / 86 + cyan hash + status pill)
            size_t total = tracker.GetCurrentListSize();
            int curIdx = tracker.GetCurrentIndex();
            std::string curHash = tracker.GetCurrentHash();
            bool hunting = tracker.IsHuntingActive();
            bool comparing = tracker.IsComparingOriginal();
            bool alreadySaved = false;
            if (!curHash.empty()) {
                for (const auto& r : store.profile.hidden_rules) {
                    if (r.hash == curHash) { alreadySaved = true; break; }
                }
            }

            ImVec2 cp = ImGui::GetCursorScreenPos();
            float cardH = 60.0f;
            dl->AddRectFilled(cp, ImVec2(cp.x + contentW, cp.y + cardH), IM_COL32(0, 0, 0, 72), 11.0f);
            dl->AddRect(cp, ImVec2(cp.x + contentW, cp.y + cardH), IM_COL32(255, 255, 255, 24), 11.0f, 0, 1.0f);

            char idxBuf[48];
            if (total == 0) std::snprintf(idxBuf, sizeof(idxBuf), "0 / 0");
            else if (!hunting) std::snprintf(idxBuf, sizeof(idxBuf), "共 %zu 项（点下个开始）", total);
            else std::snprintf(idxBuf, sizeof(idxBuf), "%d / %zu", curIdx + 1, total);

            dl->AddText(ImVec2(cp.x + 12, cp.y + 10), IM_COL32(248, 250, 252, 255), idxBuf);
            std::string hashDisplay = curHash.empty() ? "未锁定（点击「上个 / 下个」实时隐藏预览）" : ("Hash: " + curHash);
            dl->AddText(ImVec2(cp.x + 12, cp.y + 34), curHash.empty() ? IM_COL32(160, 174, 192, 185) : IM_COL32(56, 189, 248, 255), hashDisplay.c_str());

            const char* pillTxt = comparing ? "原画对比" : (alreadySaved ? "已保存" : (hunting ? "预览隐藏" : "待机"));
            ImU32 pillBg = comparing ? IM_COL32(56, 189, 248, 52) : (alreadySaved ? IM_COL32(16, 185, 129, 52) : (hunting ? IM_COL32(245, 158, 11, 56) : IM_COL32(255, 255, 255, 26)));
            ImU32 pillFg = comparing ? IM_COL32(125, 211, 252, 255) : (alreadySaved ? IM_COL32(52, 211, 153, 255) : (hunting ? IM_COL32(251, 191, 36, 255) : IM_COL32(203, 213, 225, 190)));
            ImVec2 pts = ImGui::CalcTextSize(pillTxt);
            float pw = pts.x + 16.0f;
            dl->AddRectFilled(ImVec2(cp.x + contentW - pw - 10, cp.y + 9), ImVec2(cp.x + contentW - 10, cp.y + 31), pillBg, 11.0f);
            dl->AddText(ImVec2(cp.x + contentW - pw - 2, cp.y + 12), pillFg, pillTxt);

            ImGui::SetCursorScreenPos(ImVec2(cp.x, cp.y + cardH + 10.0f));

            // 4-button sleek media transport bar
            float bw = (contentW - 18.0f) / 4.0f;
            if (GlassButton("◀ 上个##prev", bw, 34.0f)) { tracker.StepPrev(); }
            ImGui::SameLine(0.0f, 6.0f);
            if (GlassButton(comparing ? "恢复##cmp" : "对比##cmp", bw, 34.0f, false, comparing)) { tracker.ToggleCompareOriginal(); }
            ImGui::SameLine(0.0f, 6.0f);
            if (GlassButton("下个 ▶##next", bw, 34.0f)) { tracker.StepNext(); }
            ImGui::SameLine(0.0f, 6.0f);
            if (GlassButton("重置##rst", bw, 34.0f)) { tracker.ResetHunt(); SetToast("已退出当前排查预览"); }

            // Single luminous primary CTA button (no clunky mandatory input box!)
            const char* cta = alreadySaved ? "已在永久隐藏清单中##save" : "永久隐藏并保存（下次启动自动生效）##save";
            if (GlassButton(cta, contentW, 38.0f, !alreadySaved, alreadySaved)) {
                if (!curHash.empty()) {
                    const char* kStr = (kind == 0) ? "PS" : (kind == 1 ? "VS" : "IB");
                    char autoName[64];
                    std::snprintf(autoName, sizeof(autoName), "隐藏 %s #%zu", kStr, store.profile.hidden_rules.size() + 1);
                    store.AddHiddenRule(kStr, curHash, autoName);
                    tracker.SyncSavedRules(store.profile);
                    SetToast("已永久保存，下次启动游戏自动生效！");
                } else {
                    SetToast("请先点击「上个 / 下个」定位要去除的画面效果");
                }
            }
        }
        // ==================== Tab 1: 规则与 Mod ====================
        else if (m_activeTab == 1) {
            if (GlassToggle("master_sw", "全部隐藏规则总开关（对比原画）", &store.profile.master_rules_enabled)) {
                store.SaveAndApply();
                tracker.SyncSavedRules(store.profile);
            }

            ImGui::Spacing();
            if (store.profile.hidden_rules.empty()) {
                ImGui::TextDisabled("暂无隐藏规则，切到「排查」找到目标点保存即可。");
            } else {
                for (size_t i = 0; i < store.profile.hidden_rules.size(); ++i) {
                    auto& r = store.profile.hidden_rules[i];
                    ImGui::PushID((int)i);
                    ImVec2 rp = ImGui::GetCursorScreenPos();
                    float rh = 42.0f;
                    dl->AddRectFilled(rp, ImVec2(rp.x + contentW, rp.y + rh), IM_COL32(255, 255, 255, 16), 10.0f);

                    // Kind pill
                    ImU32 kBg = (r.kind == "VS") ? IM_COL32(139, 92, 246, 65) : (r.kind == "IB" ? IM_COL32(245, 158, 11, 65) : IM_COL32(56, 189, 248, 55));
                    ImU32 kFg = (r.kind == "VS") ? IM_COL32(196, 181, 253, 255) : (r.kind == "IB" ? IM_COL32(252, 211, 77, 255) : IM_COL32(125, 211, 252, 255));
                    dl->AddRectFilled(ImVec2(rp.x + 10, rp.y + 11), ImVec2(rp.x + 38, rp.y + 31), kBg, 6.0f);
                    dl->AddText(ImVec2(rp.x + 16, rp.y + 13), kFg, r.kind.c_str());

                    dl->AddText(ImVec2(rp.x + 46, rp.y + 6), IM_COL32(248, 250, 252, 245), r.name.c_str());
                    std::string shortHash = r.hash.size() > 12 ? r.hash.substr(0, 12) : r.hash;
                    dl->AddText(ImVec2(rp.x + 46, rp.y + 23), IM_COL32(160, 174, 192, 175), shortHash.c_str());

                    // Toggle pill + Delete X
                    ImGui::SetCursorScreenPos(ImVec2(rp.x + contentW - 76.0f, rp.y + 8.0f));
                    if (GlassButton(r.enabled ? "开##t" : "关##t", 36.0f, 26.0f, false, r.enabled)) {
                        r.enabled = !r.enabled;
                        store.SaveAndApply();
                        tracker.SyncSavedRules(store.profile);
                    }
                    ImGui::SameLine(0.0f, 6.0f);
                    if (GlassButton("×##d", 26.0f, 26.0f)) {
                        store.RemoveHiddenRule(i);
                        tracker.SyncSavedRules(store.profile);
                        ImGui::PopID();
                        break;
                    }
                    ImGui::SetCursorScreenPos(ImVec2(rp.x, rp.y + rh + 6.0f));
                    ImGui::PopID();
                }
            }

            if (!store.mods.empty()) {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.65f, 0.55f, 0.98f, 1.0f), "Mods 目录扩展");
                for (size_t i = 0; i < store.mods.size(); ++i) {
                    bool en = store.mods[i].enabled;
                    ImGui::PushID(10000 + (int)i);
                    if (GlassToggle("mod", store.mods[i].name.c_str(), &en)) {
                        store.ToggleMod(i);
                    }
                    ImGui::PopID();
                }
            }
        }
        // ==================== Tab 2: 画面与实时诊断 ====================
        else if (m_activeTab == 2) {
            auto st = tracker.GetStats();
            ImVec2 sp = ImGui::GetCursorScreenPos();
            float sh = 54.0f;
            dl->AddRectFilled(sp, ImVec2(sp.x + contentW, sp.y + sh), IM_COL32(0, 0, 0, 68), 10.0f);
            char line1[96], line2[96];
            std::snprintf(line1, sizeof(line1), "实时帧率: %.0f FPS (%.1f ms)   DrawCalls: %u", st.fps, st.frameMs, st.drawCalls);
            std::snprintf(line2, sizeof(line2), "活跃 PS: %zu · VS: %zu · IB: %zu   已跳过: %u", st.psCount, st.vsCount, st.ibCount, st.skippedDraws);
            dl->AddText(ImVec2(sp.x + 12, sp.y + 8), IM_COL32(56, 189, 248, 255), line1);
            dl->AddText(ImVec2(sp.x + 12, sp.y + 30), IM_COL32(203, 213, 225, 210), line2);
            ImGui::SetCursorScreenPos(ImVec2(sp.x, sp.y + sh + 10.0f));

            GlassToggle("wire", "线框透视模式（Wireframe · 排查模型结构）", &tracker.wireframeMode);
            GlassToggle("hud", "角落迷你性能 HUD（收起面板时常驻显示）", &tracker.showMiniFpsHud);

            ImGui::Spacing();
            if (GlassToggle("stereo", "启用立体 3D 输出（3Dmigoto Stereo）", &store.profile.stereo_enabled)) {
                store.SaveAndApply();
            }
            if (store.profile.stereo_enabled) {
                GlassSlider("sep", "分离度 (Separation)", &store.profile.separation, 0.0f, 100.0f, "%.0f%%");
                GlassSlider("conv", "汇聚度 (Convergence)", &store.profile.convergence, 0.0f, 10.0f, "%.2f");
                if (GlassButton("保存 3D 参数并生效##s3d", contentW, 32.0f, true)) {
                    store.SaveAndApply();
                    SetToast("立体 3D 参数已保存！");
                }
            }
        }
        // ==================== Tab 3: 毛玻璃外观与偏好 ====================
        else if (m_activeTab == 3) {
            float opPct = store.profile.glass_opacity * 100.0f;
            if (GlassSlider("op", "毛玻璃背景透明度", &opPct, 25.0f, 90.0f, "%.0f%%")) {
                store.profile.glass_opacity = opPct / 100.0f;
            }
            GlassSlider("bl", "高斯模糊强度", &store.profile.glass_blur, 0.0f, 40.0f, "%.0f px");

            const char* sides[2] = { "停靠左侧", "停靠右侧" };
            GlassSegmented("dock", sides, 2, &dockSide, contentW);

            GlassToggle("green", "静默屏蔽原版亮绿调试字", &store.profile.hide_green_text);
            GlassToggle("autoload", "下次启动自动载入全部规则", &store.profile.auto_load_on_start);

            if (GlassButton("保存外观与偏好设置##savepref", contentW, 34.0f, true)) {
                store.SaveAndApply();
                SetToast("面板外观与偏好已保存");
            }
        }

        if (!m_toast.empty() && ImGui::GetTime() < m_toastUntil) {
            ImGui::TextColored(ImVec4(0.20f, 0.83f, 0.60f, 1.0f), "%s", m_toast.c_str());
        }

        // Minimal frosted footer
        ImVec2 fp = ImGui::GetCursorScreenPos();
        dl->AddLine(ImVec2(fp.x, fp.y + 2), ImVec2(fp.x + contentW, fp.y + 2), IM_COL32(255, 255, 255, 24), 1.0f);
        ImGui::SetCursorScreenPos(ImVec2(fp.x, fp.y + 10.0f));
        dl->AddCircleFilled(ImVec2(fp.x + 5, fp.y + 18), 3.5f, IM_COL32(52, 211, 153, 255));
        dl->AddText(ImVec2(fp.x + 15, fp.y + 11), IM_COL32(180, 196, 215, 195), "Insert 呼出/隐藏 · 启动自动载入");
        ImGui::SetCursorScreenPos(ImVec2(fp.x + contentW - 84.0f, fp.y + 8.0f));
        if (GlassButton("重载 F10##f10", 84.0f, 24.0f)) {
            store.TriggerF10Reload();
            SetToast("已触发 F10 热重载");
        }
    }
    ImGui::End();
}
