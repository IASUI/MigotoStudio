#pragma once
#include <windows.h>
#include <d3d11.h>
#include "profile_store.h"

class OverlayUI {
public:
    void ApplyFrostedTheme(float opacity);
    void Render(ProfileStore& store, ID3D11ShaderResourceView* blurSrv, float screenW, float screenH, bool& isOpen);

private:
    int m_activeTab = 0; // 0=排查, 1=规则与Mod, 2=渲染与3D, 3=设置
    int m_huntKind = 0;  // 0=PS, 1=VS, 2=IB
    char m_hashBuf[64] = {};
    char m_noteBuf[128] = {};
    std::string m_toast;
    double m_toastUntil = 0.0;

    void SendVKey(WORD vk);
    void CaptureHashFromClipboard();
    void SetToast(const std::string& msg);
};
