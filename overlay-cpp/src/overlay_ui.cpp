#include "overlay_ui.h"
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

void OverlayUI::SetToast(const std::string& msg) {
    m_toast = msg;
    m_toastUntil = ImGui::GetTime() + 2.8;
}

void OverlayUI::DrawTextCrisp(ImDrawList* dl, ImVec2 pos, unsigned int col, const char* text, const char* textEnd) {
    dl->AddText(ImVec2(pos.x, pos.y + 1.0f), IM_COL32(0, 0, 0, 175), text, textEnd);
    dl->AddText(pos, col, text, textEnd);
}

void OverlayUI::DrawVectorIcon(ImDrawList* dl, VecIcon icon, ImVec2 c, float r, unsigned int col) {
    switch (icon) {
    case VecIcon::Prev: {
        ImVec2 a(c.x - r * 0.65f, c.y);
        ImVec2 b(c.x + r * 0.55f, c.y - r * 0.72f);
        ImVec2 d(c.x + r * 0.55f, c.y + r * 0.72f);
        dl->AddTriangleFilled(a, b, d, col);
        break;
    }
    case VecIcon::Next: {
        ImVec2 a(c.x + r * 0.65f, c.y);
        ImVec2 b(c.x - r * 0.55f, c.y - r * 0.72f);
        ImVec2 d(c.x - r * 0.55f, c.y + r * 0.72f);
        dl->AddTriangleFilled(a, b, d, col);
        break;
    }
    case VecIcon::Compare: {
        // Split contrast circle icon (half filled, half outline)
        dl->AddCircle(c, r * 0.85f, col, 20, 1.4f);
        dl->PathClear();
        dl->PathArcTo(c, r * 0.80f, 1.5708f, 4.7124f, 12);
        dl->PathFillConvex(col);
        break;
    }
    case VecIcon::Reset: {
        // 260-degree circular arrow
        dl->PathClear();
        dl->PathArcTo(c, r * 0.78f, -1.2f, 3.65f, 16);
        dl->PathStroke(col, ImDrawFlags_None, 1.6f);
        // Arrowhead near top-right
        ImVec2 tip(c.x + r * 0.30f, c.y - r * 0.75f);
        dl->AddTriangleFilled(
            ImVec2(tip.x + 2.8f, tip.y - 2.2f),
            ImVec2(tip.x - 3.6f, tip.y - 1.2f),
            ImVec2(tip.x + 0.6f, tip.y + 3.4f),
            col);
        break;
    }
    case VecIcon::Close: {
        float s = r * 0.65f;
        dl->AddLine(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), col, 1.7f);
        dl->AddLine(ImVec2(c.x + s, c.y - s), ImVec2(c.x - s, c.y + s), col, 1.7f);
        break;
    }
    case VecIcon::Check: {
        ImVec2 pts[3] = {
            ImVec2(c.x - r * 0.72f, c.y + r * 0.05f),
            ImVec2(c.x - r * 0.16f, c.y + r * 0.62f),
            ImVec2(c.x + r * 0.76f, c.y - r * 0.56f)
        };
        dl->AddPolyline(pts, 3, col, ImDrawFlags_None, 1.9f);
        break;
    }
    case VecIcon::Reload: {
        dl->PathClear();
        dl->PathArcTo(c, r * 0.76f, -2.4f, 0.7f, 12);
        dl->PathStroke(col, ImDrawFlags_None, 1.5f);
        dl->PathClear();
        dl->PathArcTo(c, r * 0.76f, 0.75f, 3.85f, 12);
        dl->PathStroke(col, ImDrawFlags_None, 1.5f);
        break;
    }
    default:
        break;
    }
}

bool OverlayUI::GlassToggle(const char* id, const char* label, bool* v) {
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float availW = ImGui::GetContentRegionAvail().x;
    ImVec2 p = ImGui::GetCursorScreenPos();
    float rowH = 28.0f;

    bool clicked = ImGui::InvisibleButton("##tog", ImVec2(availW, rowH));
    if (clicked) *v = !(*v);
    bool hovered = ImGui::IsItemHovered();

    if (hovered) {
        dl->AddRectFilled(ImVec2(p.x - 4.0f, p.y), ImVec2(p.x + availW + 4.0f, p.y + rowH), IM_COL32(255, 255, 255, 14), 8.0f);
    }

    ImU32 txtCol = hovered ? IM_COL32(255, 255, 255, 255) : IM_COL32(236, 242, 250, 245);
    DrawTextCrisp(dl, ImVec2(p.x + 2.0f, p.y + (rowH - ImGui::GetFontSize()) * 0.5f), txtCol, label);

    float swW = 40.0f, swH = 21.0f;
    ImVec2 swMin(p.x + availW - swW, p.y + (rowH - swH) * 0.5f);
    ImVec2 swMax(swMin.x + swW, swMin.y + swH);
    if (*v) {
        // Subtle glow under active switch
        dl->AddRectFilled(ImVec2(swMin.x - 2, swMin.y - 2), ImVec2(swMax.x + 2, swMax.y + 2), IM_COL32(56, 189, 248, 42), swH * 0.5f + 2);
    }
    ImU32 trackCol = *v ? IM_COL32(38, 178, 242, 250) : IM_COL32(24, 34, 56, hovered ? 235 : 210);
    dl->AddRectFilled(swMin, swMax, trackCol, swH * 0.5f);
    dl->AddRect(swMin, swMax, *v ? IM_COL32(125, 211, 252, 160) : IM_COL32(255, 255, 255, 52), swH * 0.5f, 0, 1.0f);

    float knobR = 7.8f;
    float knobX = *v ? (swMax.x - swH * 0.5f) : (swMin.x + swH * 0.5f);
    dl->AddCircleFilled(ImVec2(knobX, swMin.y + swH * 0.5f + 0.8f), knobR, IM_COL32(0, 0, 0, 90), 20);
    dl->AddCircleFilled(ImVec2(knobX, swMin.y + swH * 0.5f), knobR, IM_COL32(255, 255, 255, 255), 20);

    ImGui::PopID();
    return clicked;
}

bool OverlayUI::GlassSlider(const char* id, const char* label, float* v, float vmin, float vmax, const char* fmt) {
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float availW = ImGui::GetContentRegionAvail().x;
    ImVec2 p = ImGui::GetCursorScreenPos();

    char valBuf[32];
    std::snprintf(valBuf, sizeof(valBuf), fmt, *v);
    ImVec2 valSz = ImGui::CalcTextSize(valBuf);
    DrawTextCrisp(dl, p, IM_COL32(232, 240, 248, 245), label);
    DrawTextCrisp(dl, ImVec2(p.x + availW - valSz.x, p.y), IM_COL32(103, 212, 255, 255), valBuf);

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
    dl->AddRectFilled(ImVec2(barPos.x, cy - 3.0f), ImVec2(barPos.x + availW, cy + 3.0f), IM_COL32(15, 23, 42, 210), 3.0f);
    dl->AddRect(ImVec2(barPos.x, cy - 3.0f), ImVec2(barPos.x + availW, cy + 3.0f), IM_COL32(255, 255, 255, 36), 3.0f, 0, 1.0f);
    if (t > 0.001f) {
        dl->AddRectFilled(ImVec2(barPos.x, cy - 4.5f), ImVec2(barPos.x + availW * t, cy + 4.5f), IM_COL32(56, 189, 248, 45), 4.0f);
        dl->AddRectFilled(ImVec2(barPos.x, cy - 3.0f), ImVec2(barPos.x + availW * t, cy + 3.0f), IM_COL32(56, 189, 248, 250), 3.0f);
    }
    dl->AddCircleFilled(ImVec2(barPos.x + availW * t, cy), 9.5f, IM_COL32(56, 189, 248, 48), 20);
    dl->AddCircleFilled(ImVec2(barPos.x + availW * t, cy), 7.0f, IM_COL32(255, 255, 255, 255), 20);
    dl->AddCircle(ImVec2(barPos.x + availW * t, cy), 7.0f, IM_COL32(56, 189, 248, 220), 20, 1.6f);

    ImGui::PopID();
    return changed;
}

bool OverlayUI::GlassSegmented(const char* id, const char* const* labels, int count, int* current, float totalW) {
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = 34.0f;

    // Deep elevated recessed track
    dl->AddRectFilled(p, ImVec2(p.x + totalW, p.y + h), IM_COL32(9, 14, 26, 205), 11.0f);
    dl->AddRect(p, ImVec2(p.x + totalW, p.y + h), IM_COL32(255, 255, 255, 34), 11.0f, 0, 1.0f);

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
            // Subtle luminous cyan-tinted active pill with top specular line
            dl->AddRectFilled(ImVec2(ip.x, ip.y + 1), ImVec2(ipMax.x, ipMax.y + 2), IM_COL32(56, 189, 248, 28), 9.0f);
            dl->AddRectFilled(ip, ipMax, IM_COL32(34, 58, 92, 238), 8.5f);
            dl->AddRect(ip, ipMax, IM_COL32(103, 212, 255, 150), 8.5f, 0, 1.1f);
            dl->AddLine(ImVec2(ip.x + 8, ip.y + 1), ImVec2(ipMax.x - 8, ip.y + 1), IM_COL32(255, 255, 255, 72), 1.0f);
        } else if (hov) {
            dl->AddRectFilled(ip, ipMax, IM_COL32(255, 255, 255, 22), 8.5f);
        }
        ImVec2 ts = ImGui::CalcTextSize(labels[i]);
        ImU32 tc = active ? IM_COL32(255, 255, 255, 255) : IM_COL32(203, 213, 225, hov ? 250 : 215);
        DrawTextCrisp(dl, ImVec2(ip.x + (itemW - ts.x) * 0.5f, ip.y + ((h - pad * 2.0f) - ts.y) * 0.5f), tc, labels[i]);
    }

    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h + 4.0f));
    ImGui::Dummy(ImVec2(0, 0));
    ImGui::PopID();
    return changed;
}

bool OverlayUI::GlassButton(
    const char* label,
    float w,
    float h,
    bool primary,
    bool activeTint,
    VecIcon iconLeft,
    VecIcon iconRight) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    if (w <= 0.0f) w = ImGui::GetContentRegionAvail().x;
    bool clicked = ImGui::InvisibleButton(label, ImVec2(w, h));
    bool hov = ImGui::IsItemHovered();
    bool down = ImGui::IsItemActive();

    ImVec2 pMax(p.x + w, p.y + h);
    float rnd = 10.0f;

    if (primary) {
        // Multi-layer soft luminous cyan bottom/ambient glow halo (matches prototype!)
        dl->AddRectFilled(ImVec2(p.x - 3, p.y + 1), ImVec2(pMax.x + 3, pMax.y + 6), IM_COL32(56, 189, 248, hov ? 44 : 28), rnd + 4.0f);
        dl->AddRectFilled(ImVec2(p.x - 1, p.y), ImVec2(pMax.x + 1, pMax.y + 3), IM_COL32(14, 165, 233, hov ? 64 : 44), rnd + 2.0f);

        ImU32 bodyCol = down ? IM_COL32(14, 148, 212, 255) : (hov ? IM_COL32(74, 206, 255, 255) : IM_COL32(46, 184, 246, 255));
        dl->AddRectFilled(p, pMax, bodyCol, rnd);
        // Glossy top specular sheen
        dl->AddRectFilled(p, ImVec2(pMax.x, p.y + h * 0.48f), IM_COL32(255, 255, 255, 42), rnd, ImDrawFlags_RoundCornersTop);
        dl->AddRect(p, pMax, IM_COL32(186, 230, 253, 210), rnd, 0, 1.2f);
    } else if (activeTint) {
        dl->AddRectFilled(ImVec2(p.x - 2, p.y), ImVec2(pMax.x + 2, pMax.y + 4), IM_COL32(56, 189, 248, 36), rnd + 2.0f);
        dl->AddRectFilled(p, pMax, IM_COL32(16, 98, 146, hov ? 240 : 220), rnd);
        dl->AddRectFilled(p, ImVec2(pMax.x, p.y + h * 0.45f), IM_COL32(255, 255, 255, 22), rnd, ImDrawFlags_RoundCornersTop);
        dl->AddRect(p, pMax, IM_COL32(96, 210, 255, 215), rnd, 0, 1.2f);
    } else {
        if (hov) {
            dl->AddRectFilled(ImVec2(p.x - 1, p.y), ImVec2(pMax.x + 1, pMax.y + 3), IM_COL32(56, 189, 248, 28), rnd + 2.0f);
        }
        ImU32 bg = down ? IM_COL32(36, 52, 82, 240) : (hov ? IM_COL32(32, 46, 74, 232) : IM_COL32(20, 30, 50, 215));
        dl->AddRectFilled(p, pMax, bg, rnd);
        dl->AddRectFilled(p, ImVec2(pMax.x, p.y + h * 0.44f), IM_COL32(255, 255, 255, hov ? 18 : 11), rnd, ImDrawFlags_RoundCornersTop);
        dl->AddRect(p, pMax, hov ? IM_COL32(103, 212, 255, 145) : IM_COL32(255, 255, 255, 48), rnd, 0, 1.05f);
    }

    const char* end = std::strstr(label, "##");
    bool hasText = (end ? (end > label) : (label[0] != '\0'));
    ImVec2 ts = hasText ? (end ? ImGui::CalcTextSize(label, end) : ImGui::CalcTextSize(label)) : ImVec2(0, 0);

    float iconR = 5.2f;
    float gap = 5.5f;
    float totalW = ts.x;
    if (iconLeft != VecIcon::None) totalW += iconR * 2.0f + (hasText ? gap : 0.0f);
    if (iconRight != VecIcon::None) totalW += iconR * 2.0f + (hasText ? gap : 0.0f);

    float curX = p.x + (w - totalW) * 0.5f;
    float cy = p.y + h * 0.5f;
    ImU32 fg = primary ? IM_COL32(8, 16, 32, 255) : IM_COL32(248, 250, 252, 255);
    ImU32 iconCol = primary ? IM_COL32(8, 16, 32, 255) : (activeTint ? IM_COL32(125, 211, 252, 255) : IM_COL32(148, 216, 255, 245));

    if (iconLeft != VecIcon::None) {
        DrawVectorIcon(dl, iconLeft, ImVec2(curX + iconR, cy), iconR, iconCol);
        curX += iconR * 2.0f + (hasText ? gap : 0.0f);
    }
    if (hasText) {
        ImVec2 tp(curX, cy - ts.y * 0.5f);
        if (primary) {
            dl->AddText(tp, fg, label, end);
        } else {
            DrawTextCrisp(dl, tp, fg, label, end);
        }
        curX += ts.x + gap;
    }
    if (iconRight != VecIcon::None) {
        DrawVectorIcon(dl, iconRight, ImVec2(curX + iconR, cy), iconR, iconCol);
    }

    return clicked;
}

void OverlayUI::RenderMiniHud(const ShaderTracker& tracker) {
    if (!tracker.showMiniFpsHud) return;
    auto st = tracker.GetStats();
    ImGui::SetNextWindowPos(ImVec2(18.0f, 18.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.76f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 12.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 6.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.05f, 0.08f, 0.14f, 0.82f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.22f, 0.74f, 0.97f, 0.45f));
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav;
    if (ImGui::Begin("##MigotoMiniHud", nullptr, flags)) {
        ImGui::TextColored(ImVec4(0.32f, 0.80f, 0.99f, 1.0f), "%.0f FPS", st.fps);
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.86f, 0.90f, 0.95f, 0.95f), "%.1fms · Draw %u (跳过 %u)", st.frameMs, st.drawCalls, st.skippedDraws);
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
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
    style.WindowRounding = 18.0f;
    style.WindowBorderSize = 0.0f;
    style.WindowPadding = ImVec2(16.0f, 14.0f);
    style.ItemSpacing = ImVec2(8.0f, 10.0f);

    float alpha = std::clamp(store.profile.glass_opacity, 0.48f, 0.94f);
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.055f, 0.078f, 0.132f, alpha);
    style.Colors[ImGuiCol_Text] = ImVec4(0.97f, 0.98f, 1.0f, 1.0f);

    const float panelW = 360.0f;
    float targetX = (dockSide == 1) ? (screenW - panelW - 24.0f) : 24.0f;
    ImGui::SetNextWindowPos(ImVec2(targetX, 24.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(panelW, 0.0f), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;
    if (ImGui::Begin("##MigotoGlassRoot", &isOpen, flags)) {
        ImVec2 wMin = ImGui::GetWindowPos();
        ImVec2 wSz = ImGui::GetWindowSize();
        ImVec2 wMax(wMin.x + wSz.x, wMin.y + wSz.y);

        // 1. Soft outer drop shadow + dimmed real-time blurred backdrop so bright scenes never wash out text
        ImDrawList* bgDl = ImGui::GetBackgroundDrawList();
        bgDl->AddRectFilled(ImVec2(wMin.x - 4, wMin.y + 4), ImVec2(wMax.x + 4, wMax.y + 12), IM_COL32(0, 0, 0, 105), 22.0f);
        if (blurSrv && screenW > 1.0f && screenH > 1.0f) {
            ImVec2 uvMin(std::clamp(wMin.x / screenW, 0.0f, 1.0f), std::clamp(wMin.y / screenH, 0.0f, 1.0f));
            ImVec2 uvMax(std::clamp(wMax.x / screenW, 0.0f, 1.0f), std::clamp(wMax.y / screenH, 0.0f, 1.0f));
            bgDl->AddImageRounded(
                (ImTextureID)blurSrv, wMin, wMax, uvMin, uvMax, IM_COL32(128, 144, 174, 255), 18.0f);
        }

        // 2. Ambient top-left cyan glass glow + crisp luminous glass rim
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddCircleFilled(ImVec2(wMin.x + 60.0f, wMin.y + 22.0f), 110.0f, IM_COL32(56, 189, 248, 22), 32);
        dl->AddCircleFilled(ImVec2(wMax.x - 45.0f, wMax.y - 30.0f), 90.0f, IM_COL32(99, 102, 241, 18), 32);
        dl->AddRect(wMin, wMax, IM_COL32(255, 255, 255, 58), 18.0f, 0, 1.25f);
        dl->AddLine(ImVec2(wMin.x + 22.0f, wMin.y + 1.2f), ImVec2(wMax.x - 22.0f, wMin.y + 1.2f), IM_COL32(186, 230, 253, 120), 1.2f);

        float contentW = panelW - 32.0f;

        // ==================== 极简顶栏（棱镜矢量徽标 + 标题 + 后端标识 + 关闭） ====================
        {
            ImVec2 hp = ImGui::GetCursorScreenPos();
            // Prism icon badge (30x30) with soft cyan glow
            dl->AddRectFilled(ImVec2(hp.x - 2, hp.y - 2), ImVec2(hp.x + 32, hp.y + 32), IM_COL32(56, 189, 248, 34), 10.0f);
            dl->AddRectFilled(hp, ImVec2(hp.x + 30, hp.y + 30), IM_COL32(18, 46, 76, 235), 9.0f);
            dl->AddRect(hp, ImVec2(hp.x + 30, hp.y + 30), IM_COL32(103, 212, 255, 185), 9.0f, 0, 1.15f);
            dl->AddTriangle(
                ImVec2(hp.x + 15, hp.y + 6),
                ImVec2(hp.x + 23.5f, hp.y + 22),
                ImVec2(hp.x + 6.5f, hp.y + 22),
                IM_COL32(125, 211, 252, 255), 1.9f);

            DrawTextCrisp(dl, ImVec2(hp.x + 40, hp.y + 0), IM_COL32(255, 255, 255, 255), "MigotoStudio");
            const char* subLabel = tracker.isDx12Backend
                ? (store.IsUnrealGame() ? "DX12 · 虚幻原生毛玻璃控制台" : "DX12 · 原生无绿字控制台")
                : (store.IsUnrealGame() ? "DX11 · 虚幻 3Dmigoto 控制台" : "DX11 · 原生无绿字毛玻璃");
            DrawTextCrisp(dl, ImVec2(hp.x + 40, hp.y + 16), IM_COL32(165, 198, 228, 235), subLabel);

            ImGui::SetCursorScreenPos(ImVec2(hp.x + contentW - 28.0f, hp.y + 1.0f));
            if (GlassButton("##close", 28.0f, 28.0f, false, false, VecIcon::Close)) isOpen = false;
            ImGui::SetCursorScreenPos(ImVec2(hp.x, hp.y + 36.0f));
        }

        // ==================== 4 分段毛玻璃主标签 ====================
        char ruleTabBuf[32];
        std::snprintf(ruleTabBuf, sizeof(ruleTabBuf), "规则(%zu)", store.profile.hidden_rules.size());
        const char* mainTabs[4] = { "排查", ruleTabBuf, "画面", "设置" };
        if (GlassSegmented("main_tabs", mainTabs, 4, &m_activeTab, contentW)) {
            if (m_activeTab == 1) store.RefreshMods();
        }

        // ==================== Tab 0: 实时排查（原生 DX11/DX12 即时隐藏预览） ====================
        if (m_activeTab == 0) {
            int kind = tracker.GetHuntKind();
            const char* kinds[3] = { "像素 PS", "顶点 VS", "网格 IB" };
            if (GlassSegmented("hunt_kind", kinds, 3, &kind, contentW)) {
                tracker.SetHuntKind(kind);
            }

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

            // Elevated obsidian readout card
            ImVec2 cp = ImGui::GetCursorScreenPos();
            float cardH = 64.0f;
            dl->AddRectFilled(cp, ImVec2(cp.x + contentW, cp.y + cardH), IM_COL32(8, 13, 25, 208), 12.0f);
            dl->AddRect(cp, ImVec2(cp.x + contentW, cp.y + cardH), IM_COL32(255, 255, 255, 36), 12.0f, 0, 1.0f);

            char idxBuf[64];
            if (total == 0) std::snprintf(idxBuf, sizeof(idxBuf), "等待画面渲染 (0 / 0)");
            else if (!hunting) std::snprintf(idxBuf, sizeof(idxBuf), "已捕获 %zu 项（点下个开始）", total);
            else std::snprintf(idxBuf, sizeof(idxBuf), "当前 #%d / %zu", curIdx + 1, total);

            DrawTextCrisp(dl, ImVec2(cp.x + 12, cp.y + 11), IM_COL32(255, 255, 255, 255), idxBuf);
            std::string hashDisplay = curHash.empty() ? "点击下方「上个 / 下个」实时隐藏预览" : ("Hash: " + curHash);
            DrawTextCrisp(
                dl,
                ImVec2(cp.x + 12, cp.y + 36),
                curHash.empty() ? IM_COL32(180, 196, 218, 225) : IM_COL32(103, 212, 255, 255),
                hashDisplay.c_str());

            const char* pillTxt = comparing ? "原画对比" : (alreadySaved ? "已保存" : (hunting ? "预览隐藏" : "待机"));
            ImU32 pillBg = comparing ? IM_COL32(14, 116, 168, 190) : (alreadySaved ? IM_COL32(6, 95, 70, 205) : (hunting ? IM_COL32(146, 64, 14, 205) : IM_COL32(30, 41, 59, 195)));
            ImU32 pillBd = comparing ? IM_COL32(103, 212, 255, 190) : (alreadySaved ? IM_COL32(52, 211, 153, 190) : (hunting ? IM_COL32(251, 191, 36, 190) : IM_COL32(255, 255, 255, 48)));
            ImU32 pillFg = comparing ? IM_COL32(224, 242, 254, 255) : (alreadySaved ? IM_COL32(167, 243, 208, 255) : (hunting ? IM_COL32(254, 243, 199, 255) : IM_COL32(226, 232, 240, 230)));
            ImVec2 pts = ImGui::CalcTextSize(pillTxt);
            float pw = pts.x + 16.0f;
            dl->AddRectFilled(ImVec2(cp.x + contentW - pw - 10, cp.y + 9), ImVec2(cp.x + contentW - 10, cp.y + 31), pillBg, 11.0f);
            dl->AddRect(ImVec2(cp.x + contentW - pw - 10, cp.y + 9), ImVec2(cp.x + contentW - 10, cp.y + 31), pillBd, 11.0f, 0, 1.0f);
            DrawTextCrisp(dl, ImVec2(cp.x + contentW - pw - 2, cp.y + 12), pillFg, pillTxt);

            ImGui::SetCursorScreenPos(ImVec2(cp.x, cp.y + cardH + 10.0f));

            // 4-button transport bar with CRISP VECTOR ICONS (zero '?' ever!)
            float bw = (contentW - 18.0f) / 4.0f;
            if (GlassButton("上个##prev", bw, 36.0f, false, false, VecIcon::Prev)) { tracker.StepPrev(); }
            ImGui::SameLine(0.0f, 6.0f);
            if (GlassButton(comparing ? "恢复##cmp" : "对比##cmp", bw, 36.0f, false, comparing, VecIcon::Compare)) { tracker.ToggleCompareOriginal(); }
            ImGui::SameLine(0.0f, 6.0f);
            if (GlassButton("下个##next", bw, 36.0f, false, false, VecIcon::None, VecIcon::Next)) { tracker.StepNext(); }
            ImGui::SameLine(0.0f, 6.0f);
            if (GlassButton("重置##rst", bw, 36.0f, false, false, VecIcon::Reset)) { tracker.ResetHunt(); SetToast("已退出当前排查预览"); }

            // Luminous primary CTA with vector check icon
            const char* cta = alreadySaved ? "已在永久隐藏清单中##save" : "永久隐藏并保存（下次启动自动生效）##save";
            if (GlassButton(cta, contentW, 40.0f, !alreadySaved, alreadySaved, VecIcon::Check)) {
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
                ImVec2 ep = ImGui::GetCursorScreenPos();
                dl->AddRectFilled(ep, ImVec2(ep.x + contentW, ep.y + 42.0f), IM_COL32(8, 13, 25, 170), 10.0f);
                DrawTextCrisp(dl, ImVec2(ep.x + 12, ep.y + 13), IM_COL32(190, 206, 224, 235), "暂无隐藏规则，切到「排查」找到目标保存即可");
                ImGui::SetCursorScreenPos(ImVec2(ep.x, ep.y + 48.0f));
            } else {
                for (size_t i = 0; i < store.profile.hidden_rules.size(); ++i) {
                    auto& r = store.profile.hidden_rules[i];
                    ImGui::PushID((int)i);
                    ImVec2 rp = ImGui::GetCursorScreenPos();
                    float rh = 44.0f;
                    dl->AddRectFilled(rp, ImVec2(rp.x + contentW, rp.y + rh), IM_COL32(8, 13, 25, 195), 11.0f);
                    dl->AddRect(rp, ImVec2(rp.x + contentW, rp.y + rh), IM_COL32(255, 255, 255, 32), 11.0f, 0, 1.0f);

                    ImU32 kBg = (r.kind == "VS") ? IM_COL32(91, 33, 182, 185) : (r.kind == "IB" ? IM_COL32(146, 64, 14, 185) : IM_COL32(14, 116, 168, 185));
                    ImU32 kFg = (r.kind == "VS") ? IM_COL32(233, 213, 255, 255) : (r.kind == "IB" ? IM_COL32(254, 243, 199, 255) : IM_COL32(224, 242, 254, 255));
                    dl->AddRectFilled(ImVec2(rp.x + 10, rp.y + 11), ImVec2(rp.x + 40, rp.y + 33), kBg, 7.0f);
                    DrawTextCrisp(dl, ImVec2(rp.x + 16, rp.y + 14), kFg, r.kind.c_str());

                    DrawTextCrisp(dl, ImVec2(rp.x + 48, rp.y + 6), IM_COL32(255, 255, 255, 255), r.name.c_str());
                    std::string shortHash = r.hash.size() > 14 ? r.hash.substr(0, 14) : r.hash;
                    DrawTextCrisp(dl, ImVec2(rp.x + 48, rp.y + 24), IM_COL32(165, 198, 228, 225), shortHash.c_str());

                    ImGui::SetCursorScreenPos(ImVec2(rp.x + contentW - 76.0f, rp.y + 9.0f));
                    if (GlassButton(r.enabled ? "开##t" : "关##t", 36.0f, 26.0f, false, r.enabled)) {
                        r.enabled = !r.enabled;
                        store.SaveAndApply();
                        tracker.SyncSavedRules(store.profile);
                    }
                    ImGui::SameLine(0.0f, 6.0f);
                    if (GlassButton("##d", 26.0f, 26.0f, false, false, VecIcon::Close)) {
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
                ImGui::TextColored(ImVec4(0.75f, 0.68f, 1.0f, 1.0f), "Mods 目录扩展");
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
        // ==================== Tab 2: 画面诊断与虚幻画质优化 ====================
        else if (m_activeTab == 2) {
            auto st = tracker.GetStats();
            ImVec2 sp = ImGui::GetCursorScreenPos();
            float sh = 58.0f;
            dl->AddRectFilled(sp, ImVec2(sp.x + contentW, sp.y + sh), IM_COL32(8, 13, 25, 208), 12.0f);
            dl->AddRect(sp, ImVec2(sp.x + contentW, sp.y + sh), IM_COL32(255, 255, 255, 36), 12.0f, 0, 1.0f);
            char line1[96], line2[96];
            std::snprintf(line1, sizeof(line1), "实时帧率: %.0f FPS (%.1f ms)   DrawCalls: %u", st.fps, st.frameMs, st.drawCalls);
            std::snprintf(line2, sizeof(line2), "活跃 PS: %zu · VS: %zu · IB: %zu   已跳过: %u", st.psCount, st.vsCount, st.ibCount, st.skippedDraws);
            DrawTextCrisp(dl, ImVec2(sp.x + 12, sp.y + 9), IM_COL32(103, 212, 255, 255), line1);
            DrawTextCrisp(dl, ImVec2(sp.x + 12, sp.y + 33), IM_COL32(226, 232, 240, 240), line2);
            ImGui::SetCursorScreenPos(ImVec2(sp.x, sp.y + sh + 10.0f));

            if (!tracker.isDx12Backend) {
                GlassToggle("wire", "线框透视模式（Wireframe · 排查模型结构）", &tracker.wireframeMode);
            }
            GlassToggle("hud", "角落迷你性能 HUD（收起面板时常驻显示）", &tracker.showMiniFpsHud);

            // Unreal Engine Post-Processing Quick Tweaks (Engine.ini)
            if (store.IsUnrealGame()) {
                ImGui::Spacing();
                ImVec2 up = ImGui::GetCursorScreenPos();
                DrawTextCrisp(dl, up, IM_COL32(125, 211, 252, 255), "虚幻引擎画质去糊优化（写入 Engine.ini）");
                ImGui::SetCursorScreenPos(ImVec2(up.x, up.y + 22.0f));
                GlassToggle("ue_dof", "关闭景深模糊 (Depth of Field)", &store.profile.ue_tweaks.disable_dof);
                GlassToggle("ue_mb", "关闭动态模糊 (Motion Blur)", &store.profile.ue_tweaks.disable_motion_blur);
                GlassToggle("ue_ca", "关闭暗角与色差 (Vignette / CA)", &store.profile.ue_tweaks.disable_vignette_ca);
                GlassToggle("ue_fg", "关闭胶片颗粒 (Film Grain)", &store.profile.ue_tweaks.disable_film_grain);
                GlassToggle("ue_bl", "关闭过曝泛光 (Bloom)", &store.profile.ue_tweaks.disable_bloom);
                GlassToggle("ue_fog", "关闭体积雾效 (Fog)", &store.profile.ue_tweaks.disable_fog);
                if (GlassButton("应用虚幻画质优化（重启生效）##ueapply", contentW, 34.0f, true, false, VecIcon::Check)) {
                    std::string msg;
                    store.ApplyUeEngineIniTweaks(msg);
                    SetToast(msg);
                }
            }

            if (!tracker.isDx12Backend) {
                ImGui::Spacing();
                if (GlassToggle("stereo", "启用立体 3D 输出（3Dmigoto Stereo）", &store.profile.stereo_enabled)) {
                    store.SaveAndApply();
                }
                if (store.profile.stereo_enabled) {
                    GlassSlider("sep", "分离度 (Separation)", &store.profile.separation, 0.0f, 100.0f, "%.0f%%");
                    GlassSlider("conv", "汇聚度 (Convergence)", &store.profile.convergence, 0.0f, 10.0f, "%.2f");
                    if (GlassButton("保存 3D 参数并生效##s3d", contentW, 34.0f, true, false, VecIcon::Check)) {
                        store.SaveAndApply();
                        SetToast("立体 3D 参数已保存！");
                    }
                }
            }
        }
        // ==================== Tab 3: 毛玻璃外观与偏好 ====================
        else if (m_activeTab == 3) {
            float opPct = store.profile.glass_opacity * 100.0f;
            if (GlassSlider("op", "毛玻璃背景不透明度", &opPct, 48.0f, 94.0f, "%.0f%%")) {
                store.profile.glass_opacity = opPct / 100.0f;
            }
            if (!tracker.isDx12Backend) {
                GlassSlider("bl", "高斯模糊强度", &store.profile.glass_blur, 0.0f, 40.0f, "%.0f px");
            }

            const char* sides[2] = { "停靠左侧", "停靠右侧" };
            GlassSegmented("dock", sides, 2, &dockSide, contentW);

            GlassToggle("green", "静默屏蔽原版亮绿调试字", &store.profile.hide_green_text);
            GlassToggle("autoload", "下次启动自动载入全部规则", &store.profile.auto_load_on_start);

            if (GlassButton("保存外观与偏好设置##savepref", contentW, 36.0f, true, false, VecIcon::Check)) {
                store.SaveAndApply();
                SetToast("面板外观与偏好已保存");
            }
        }

        // Sleek toast pill banner
        if (!m_toast.empty() && ImGui::GetTime() < m_toastUntil) {
            ImVec2 tp = ImGui::GetCursorScreenPos();
            float th = 28.0f;
            dl->AddRectFilled(tp, ImVec2(tp.x + contentW, tp.y + th), IM_COL32(6, 78, 59, 215), 9.0f);
            dl->AddRect(tp, ImVec2(tp.x + contentW, tp.y + th), IM_COL32(52, 211, 153, 190), 9.0f, 0, 1.0f);
            DrawTextCrisp(dl, ImVec2(tp.x + 12, tp.y + 6), IM_COL32(209, 250, 229, 255), m_toast.c_str());
            ImGui::SetCursorScreenPos(ImVec2(tp.x, tp.y + th + 6.0f));
        }

        // Minimal frosted footer
        ImVec2 fp = ImGui::GetCursorScreenPos();
        dl->AddLine(ImVec2(fp.x, fp.y + 2), ImVec2(fp.x + contentW, fp.y + 2), IM_COL32(255, 255, 255, 34), 1.0f);
        ImGui::SetCursorScreenPos(ImVec2(fp.x, fp.y + 10.0f));
        dl->AddCircleFilled(ImVec2(fp.x + 5, fp.y + 19), 3.8f, IM_COL32(52, 211, 153, 255));
        DrawTextCrisp(dl, ImVec2(fp.x + 15, fp.y + 12), IM_COL32(203, 213, 225, 235), "Insert 呼出/隐藏 · 启动自动载入");
        ImGui::SetCursorScreenPos(ImVec2(fp.x + contentW - 88.0f, fp.y + 8.0f));
        if (GlassButton("重载 F10##f10", 88.0f, 26.0f, false, false, VecIcon::Reload)) {
            store.TriggerF10Reload();
            SetToast("已触发 F10 热重载");
        }
    }
    ImGui::End();
}
