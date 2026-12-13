#include "overlay_ui.h"
#include <windows.h>
#include <imgui.h>
#include <cstring>
#include <algorithm>

void OverlayUI::SendVKey(WORD vk) {
    INPUT inputs[2] = {};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = vk;
    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = vk;
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, inputs, sizeof(INPUT));
}

void OverlayUI::CaptureHashFromClipboard() {
    if (!OpenClipboard(nullptr)) return;
    HANDLE hData = GetClipboardData(CF_TEXT);
    if (hData) {
        const char* txt = static_cast<const char*>(GlobalLock(hData));
        if (txt) {
            std::string s(txt);
            s.erase(std::remove_if(s.begin(), s.end(), [](unsigned char c) { return c == '\r' || c == '\n' || c == ' '; }), s.end());
            if (s.size() >= 6 && s.size() <= 32) {
                strncpy(m_hashBuf, s.c_str(), sizeof(m_hashBuf) - 1);
                m_hashBuf[sizeof(m_hashBuf) - 1] = '\0';
            }
            GlobalUnlock(hData);
        }
    }
    CloseClipboard();
}

void OverlayUI::SetToast(const std::string& msg) {
    m_toast = msg;
    m_toastUntil = ImGui::GetTime() + 2.5;
}

void OverlayUI::ApplyFrostedTheme(float opacity) {
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 14.0f;
    st.ChildRounding = 10.0f;
    st.FrameRounding = 8.0f;
    st.GrabRounding = 8.0f;
    st.PopupRounding = 10.0f;
    st.ScrollbarRounding = 8.0f;
    st.WindowBorderSize = 1.0f;
    st.WindowPadding = ImVec2(16.0f, 14.0f);
    st.ItemSpacing = ImVec2(8.0f, 9.0f);
    st.FramePadding = ImVec2(10.0f, 6.0f);

    float a = std::clamp(opacity, 0.25f, 0.92f);
    ImVec4* c = st.Colors;
    c[ImGuiCol_WindowBg]        = ImVec4(0.07f, 0.09f, 0.14f, a);
    c[ImGuiCol_ChildBg]         = ImVec4(0.00f, 0.00f, 0.00f, 0.22f);
    c[ImGuiCol_Border]          = ImVec4(1.00f, 1.00f, 1.00f, 0.16f);
    c[ImGuiCol_Text]            = ImVec4(0.97f, 0.98f, 0.99f, 1.00f);
    c[ImGuiCol_TextDisabled]    = ImVec4(0.68f, 0.75f, 0.84f, 0.72f);
    c[ImGuiCol_FrameBg]         = ImVec4(1.00f, 1.00f, 1.00f, 0.08f);
    c[ImGuiCol_FrameBgHovered]  = ImVec4(1.00f, 1.00f, 1.00f, 0.14f);
    c[ImGuiCol_FrameBgActive]   = ImVec4(0.22f, 0.74f, 0.97f, 0.28f);
    c[ImGuiCol_Button]          = ImVec4(1.00f, 1.00f, 1.00f, 0.09f);
    c[ImGuiCol_ButtonHovered]   = ImVec4(1.00f, 1.00f, 1.00f, 0.17f);
    c[ImGuiCol_ButtonActive]    = ImVec4(0.22f, 0.74f, 0.97f, 0.35f);
    c[ImGuiCol_SliderGrab]      = ImVec4(0.22f, 0.74f, 0.97f, 1.00f);
    c[ImGuiCol_SliderGrabActive]= ImVec4(0.42f, 0.84f, 1.00f, 1.00f);
    c[ImGuiCol_CheckMark]       = ImVec4(0.22f, 0.74f, 0.97f, 1.00f);
    c[ImGuiCol_Separator]       = ImVec4(1.00f, 1.00f, 1.00f, 0.12f);
}

void OverlayUI::Render(
    ProfileStore& store,
    ID3D11ShaderResourceView* blurSrv,
    float screenW,
    float screenH,
    bool& isOpen) {
    if (!isOpen) return;

    ApplyFrostedTheme(store.profile.glass_opacity);

    const float panelW = 348.0f;
    ImGui::SetNextWindowPos(ImVec2(screenW - panelW - 24.0f, 24.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(panelW, 0.0f), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;
    if (ImGui::Begin("##MigotoStudioGlass", &isOpen, flags)) {
        // Draw real-time blurred game frame behind the frosted glass window!
        if (blurSrv && screenW > 1.0f && screenH > 1.0f) {
            ImVec2 pMin = ImGui::GetWindowPos();
            ImVec2 pSz = ImGui::GetWindowSize();
            ImVec2 pMax(pMin.x + pSz.x, pMin.y + pSz.y);
            ImVec2 uvMin(pMin.x / screenW, pMin.y / screenH);
            ImVec2 uvMax(pMax.x / screenW, pMax.y / screenH);
            ImGui::GetBackgroundDrawList()->AddImageRounded(
                (ImTextureID)blurSrv, pMin, pMax, uvMin, uvMax, IM_COL32(255, 255, 255, 255), 14.0f);
        }

        // Header
        ImGui::TextColored(ImVec4(0.22f, 0.74f, 0.97f, 1.0f), "MigotoStudio");
        ImGui::SameLine();
        ImGui::TextDisabled("DX11 无绿字控制台");
        ImGui::SameLine(panelW - 42.0f);
        if (ImGui::SmallButton("×")) {
            isOpen = false;
        }

        ImGui::Separator();

        // 4 Clean Tabs
        const char* tabNames[4] = { "排查", "规则/Mod", "3D渲染", "设置" };
        float tabW = (panelW - 32.0f - 18.0f) / 4.0f;
        for (int i = 0; i < 4; ++i) {
            if (i > 0) ImGui::SameLine(0.0f, 6.0f);
            bool active = (m_activeTab == i);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.22f, 0.74f, 0.97f, 0.28f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.88f, 1.0f, 1.0f));
            }
            if (ImGui::Button(tabNames[i], ImVec2(tabW, 28.0f))) {
                m_activeTab = i;
                if (i == 1) store.RefreshMods();
            }
            if (active) ImGui::PopStyleColor(2);
        }

        ImGui::Spacing();

        // ==================== Tab 0: 排查与去除 ====================
        if (m_activeTab == 0) {
            const char* kinds[3] = { "像素 PS", "顶点 VS", "网格 IB" };
            float kw = (panelW - 32.0f - 12.0f) / 3.0f;
            for (int k = 0; k < 3; ++k) {
                if (k > 0) ImGui::SameLine(0.0f, 6.0f);
                bool sel = (m_huntKind == k);
                if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.22f, 0.74f, 0.97f, 0.25f));
                if (ImGui::Button(kinds[k], ImVec2(kw, 26.0f))) m_huntKind = k;
                if (sel) ImGui::PopStyleColor();
            }

            // Transport bar: Prev / Copy Hash / Next / Reset
            float bw = (panelW - 32.0f - 18.0f) / 4.0f;
            WORD prevVk = (m_huntKind == 0) ? VK_NUMPAD1 : (m_huntKind == 1 ? VK_NUMPAD4 : VK_NUMPAD7);
            WORD nextVk = (m_huntKind == 0) ? VK_NUMPAD2 : (m_huntKind == 1 ? VK_NUMPAD5 : VK_NUMPAD8);
            WORD copyVk = (m_huntKind == 0) ? VK_NUMPAD3 : (m_huntKind == 1 ? VK_NUMPAD6 : VK_NUMPAD9);

            if (ImGui::Button("上个", ImVec2(bw, 32.0f))) { SendVKey(prevVk); }
            ImGui::SameLine(0.0f, 6.0f);
            if (ImGui::Button("取Hash", ImVec2(bw, 32.0f))) {
                SendVKey(copyVk);
                Sleep(40);
                CaptureHashFromClipboard();
                SetToast("已抓取当前着色器 Hash");
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (ImGui::Button("下个", ImVec2(bw, 32.0f))) { SendVKey(nextVk); }
            ImGui::SameLine(0.0f, 6.0f);
            if (ImGui::Button("重置", ImVec2(bw, 32.0f))) {
                SendVKey(VK_ADD);
                SetToast("已重置排查状态");
            }

            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputTextWithHint("##hash", "Hash（点上方「取Hash」自动填入）", m_hashBuf, sizeof(m_hashBuf));
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputTextWithHint("##note", "备注名（可选，如：去除刺眼雾气）", m_noteBuf, sizeof(m_noteBuf));

            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.68f, 0.94f, 0.92f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f, 0.76f, 0.98f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.04f, 0.08f, 0.14f, 1.0f));
            if (ImGui::Button("永久隐藏并保存（启动自动载入）", ImVec2(-1.0f, 34.0f))) {
                if (m_hashBuf[0] == '\0') {
                    SendVKey(copyVk);
                    Sleep(40);
                    CaptureHashFromClipboard();
                }
                if (m_hashBuf[0] != '\0') {
                    const char* kStr = (m_huntKind == 0) ? "PS" : (m_huntKind == 1 ? "VS" : "IB");
                    store.AddHiddenRule(kStr, m_hashBuf, m_noteBuf);
                    m_hashBuf[0] = '\0';
                    m_noteBuf[0] = '\0';
                    SetToast("已保存并写入自动载入规则！");
                } else {
                    SetToast("请先点「上个/下个」选中目标并「取Hash」");
                }
            }
            ImGui::PopStyleColor(3);
        }
        // ==================== Tab 1: 规则与 Mod ====================
        else if (m_activeTab == 1) {
            if (ImGui::Checkbox("全部隐藏规则总开关（一键对比原画）", &store.profile.master_rules_enabled)) {
                store.SaveAndApply();
            }
            ImGui::Separator();

            if (store.profile.hidden_rules.empty()) {
                ImGui::TextDisabled("暂无已保存的隐藏规则。");
            } else {
                for (size_t i = 0; i < store.profile.hidden_rules.size(); ++i) {
                    auto& r = store.profile.hidden_rules[i];
                    ImGui::PushID((int)i);
                    if (ImGui::Checkbox(r.name.c_str(), &r.enabled)) {
                        store.SaveAndApply();
                    }
                    ImGui::SameLine(panelW - 62.0f);
                    if (ImGui::SmallButton("删除")) {
                        store.RemoveHiddenRule(i);
                        ImGui::PopID();
                        break;
                    }
                    ImGui::PopID();
                }
            }

            if (!store.mods.empty()) {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.65f, 0.55f, 0.98f, 1.0f), "Mods 目录扩展");
                for (size_t i = 0; i < store.mods.size(); ++i) {
                    bool en = store.mods[i].enabled;
                    ImGui::PushID(10000 + (int)i);
                    if (ImGui::Checkbox(store.mods[i].name.c_str(), &en)) {
                        store.ToggleMod(i);
                    }
                    ImGui::PopID();
                }
            }
        }
        // ==================== Tab 2: 渲染与 3D ====================
        else if (m_activeTab == 2) {
            bool changed = false;
            changed |= ImGui::Checkbox("启用立体 3D 输出", &store.profile.stereo_enabled);
            changed |= ImGui::SliderFloat("分离度 (Sep)", &store.profile.separation, 0.0f, 100.0f, "%.0f%%");
            changed |= ImGui::SliderFloat("汇聚度 (Conv)", &store.profile.convergence, 0.0f, 10.0f, "%.2f");
            if (ImGui::Button("保存渲染设置并重载", ImVec2(-1.0f, 32.0f)) || changed) {
                if (!changed) {
                    store.SaveAndApply();
                    SetToast("渲染设置已保存！");
                }
            }
        }
        // ==================== Tab 3: 设置 ====================
        else if (m_activeTab == 3) {
            ImGui::SliderFloat("毛玻璃透明度", &store.profile.glass_opacity, 0.25f, 0.90f, "%.2f");
            ImGui::SliderFloat("高斯模糊强度", &store.profile.glass_blur, 0.0f, 40.0f, "%.0f px");
            ImGui::Checkbox("静默屏蔽原版绿字", &store.profile.hide_green_text);
            ImGui::Checkbox("下次启动自动载入", &store.profile.auto_load_on_start);
            if (ImGui::Button("保存外观与偏好", ImVec2(-1.0f, 30.0f))) {
                store.SaveAndApply();
                SetToast("面板外观已保存");
            }
        }

        if (!m_toast.empty() && ImGui::GetTime() < m_toastUntil) {
            ImGui::TextColored(ImVec4(0.20f, 0.83f, 0.60f, 1.0f), "%s", m_toast.c_str());
        }

        ImGui::Separator();
        ImGui::TextColored(ImVec4(0.20f, 0.83f, 0.60f, 1.0f), "●");
        ImGui::SameLine();
        ImGui::TextDisabled("启动自动载入");
        ImGui::SameLine(panelW - 96.0f);
        if (ImGui::SmallButton("热重载 F10")) {
            store.TriggerF10Reload();
            SetToast("已触发 F10 热重载");
        }
    }
    ImGui::End();
}
