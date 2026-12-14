#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include "backend_types.h"
#include "profile_store.h"
#include "shader_tracker.h"

enum class VecIcon {
    None = 0,
    Prev,
    Next,
    Compare,
    Reset,
    Close,
    Check,
    Reload
};

// Pure Visual Layer: 100% decoupled from DX11 / DX12 APIs.
// Renders the unified frosted-glass console using opaque blurTexId (ImTextureID) + BackendCaps.
class OverlayUI {
public:
    void Render(
        ProfileStore& store,
        ShaderTracker& tracker,
        const BackendCaps& caps,
        uint64_t blurTexId,
        float screenW,
        float screenH,
        bool& isOpen);

    void RenderMiniHud(const ShaderTracker& tracker);

    int dockSide = 1; // 1 = Right (default), 0 = Left
    int toggleVk = VK_INSERT;

private:
    int m_activeTab = 0; // 0=排查, 1=规则, 2=画面, 3=设置
    std::string m_toast;
    double m_toastUntil = 0.0;

    void SetToast(const std::string& msg);
    static void DrawTextCrisp(struct ImDrawList* dl, struct ImVec2 pos, unsigned int col, const char* text, const char* textEnd = nullptr);
    static void DrawVectorIcon(struct ImDrawList* dl, VecIcon icon, struct ImVec2 center, float radius, unsigned int col);
    static bool GlassToggle(const char* id, const char* label, bool* v);
    static bool GlassSlider(const char* id, const char* label, float* v, float vmin, float vmax, const char* fmt);
    static bool GlassSegmented(const char* id, const char* const* labels, int count, int* current, float totalW);
    static bool GlassButton(
        const char* label,
        float w,
        float h,
        bool primary = false,
        bool activeTint = false,
        VecIcon iconLeft = VecIcon::None,
        VecIcon iconRight = VecIcon::None);
};
