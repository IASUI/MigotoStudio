#pragma once
#include <d3d11.h>
#include <wrl/client.h>

/// Real-time DX11 two-pass Gaussian blur for authentic Acrylic Frosted Glass behind the overlay panel.
class GlassBlurRenderer {
public:
    bool Init(ID3D11Device* device);
    void ReleaseTargets();
    void Shutdown();
    /// Capture current backbuffer and produce a blurred SRV suitable for ImGui::GetBackgroundDrawList()->AddImageRounded.
    ID3D11ShaderResourceView* RenderBlur(ID3D11Device* device, ID3D11DeviceContext* ctx, ID3D11Texture2D* backBuffer, float blurStrength);

private:
    bool EnsureTargets(ID3D11Device* device, UINT width, UINT height, DXGI_FORMAT fmt);

    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> m_ps;
    Microsoft::WRL::ComPtr<ID3D11Buffer> m_cb;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> m_sampler;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> m_srcCopy;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_srcSrv;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> m_texA;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_rtvA;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_srvA;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> m_texB;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_rtvB;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_srvB;

    UINT m_width = 0;
    UINT m_height = 0;
    DXGI_FORMAT m_fmt = DXGI_FORMAT_UNKNOWN;
};
