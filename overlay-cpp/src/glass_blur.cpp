#include "glass_blur.h"
#include <d3dcompiler.h>
#include <algorithm>

static const char* kBlurVsSrc = R"(
struct VSOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};
VSOut main(uint id : SV_VertexID) {
    VSOut o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(o.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
)";

static const char* kBlurPsSrc = R"(
Texture2D tex0 : register(t0);
SamplerState samp0 : register(s0);
cbuffer BlurCB : register(b0) {
    float2 texelDir;
    float radius;
    float pad;
};
float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
    static const float weights[5] = { 0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216 };
    float4 col = tex0.Sample(samp0, uv) * weights[0];
    [unroll]
    for (int i = 1; i < 5; ++i) {
        float2 off = texelDir * (i * radius);
        col += tex0.Sample(samp0, uv + off) * weights[i];
        col += tex0.Sample(samp0, uv - off) * weights[i];
    }
    return float4(col.rgb, 1.0);
}
)";

struct BlurCBData {
    float dirX;
    float dirY;
    float radius;
    float pad;
};

static DXGI_FORMAT MakeSrvSafeFormat(DXGI_FORMAT fmt) {
    switch (fmt) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    default: return fmt;
    }
}

bool GlassBlurRenderer::Init(ID3D11Device* device) {
    if (!device) return false;
    Microsoft::WRL::ComPtr<ID3DBlob> vsBlob, psBlob;
    if (FAILED(D3DCompile(kBlurVsSrc, strlen(kBlurVsSrc), nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, &vsBlob, nullptr)))
        return false;
    if (FAILED(D3DCompile(kBlurPsSrc, strlen(kBlurPsSrc), nullptr, nullptr, nullptr, "main", "ps_4_0", 0, 0, &psBlob, nullptr)))
        return false;
    if (FAILED(device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &m_vs)))
        return false;
    if (FAILED(device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &m_ps)))
        return false;

    D3D11_BUFFER_DESC bd = {};
    bd.ByteWidth = sizeof(BlurCBData);
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device->CreateBuffer(&bd, nullptr, &m_cb)))
        return false;

    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    if (FAILED(device->CreateSamplerState(&sd, &m_sampler)))
        return false;

    return true;
}

bool GlassBlurRenderer::EnsureTargets(ID3D11Device* device, UINT width, UINT height, DXGI_FORMAT fmt) {
    if (m_width == width && m_height == height && m_fmt == fmt && m_srvB) return true;
    ReleaseTargets();

    UINT bw = std::max(1u, width / 4);
    UINT bh = std::max(1u, height / 4);

    // Source copy texture must match backbuffer format exactly for CopyResource
    D3D11_TEXTURE2D_DESC srcDesc = {};
    srcDesc.Width = width;
    srcDesc.Height = height;
    srcDesc.MipLevels = 1;
    srcDesc.ArraySize = 1;
    srcDesc.Format = fmt;
    srcDesc.SampleDesc.Count = 1;
    srcDesc.Usage = D3D11_USAGE_DEFAULT;
    srcDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device->CreateTexture2D(&srcDesc, nullptr, &m_srcCopy))) return false;

    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
    srvDesc.Format = MakeSrvSafeFormat(fmt);
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;
    if (FAILED(device->CreateShaderResourceView(m_srcCopy.Get(), &srvDesc, &m_srcSrv))) return false;

    // Intermediate blur targets always use standard R8G8B8A8_UNORM
    D3D11_TEXTURE2D_DESC blurDesc = {};
    blurDesc.Width = bw;
    blurDesc.Height = bh;
    blurDesc.MipLevels = 1;
    blurDesc.ArraySize = 1;
    blurDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    blurDesc.SampleDesc.Count = 1;
    blurDesc.Usage = D3D11_USAGE_DEFAULT;
    blurDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    if (FAILED(device->CreateTexture2D(&blurDesc, nullptr, &m_texA))) return false;
    if (FAILED(device->CreateRenderTargetView(m_texA.Get(), nullptr, &m_rtvA))) return false;
    if (FAILED(device->CreateShaderResourceView(m_texA.Get(), nullptr, &m_srvA))) return false;

    if (FAILED(device->CreateTexture2D(&blurDesc, nullptr, &m_texB))) return false;
    if (FAILED(device->CreateRenderTargetView(m_texB.Get(), nullptr, &m_rtvB))) return false;
    if (FAILED(device->CreateShaderResourceView(m_texB.Get(), nullptr, &m_srvB))) return false;

    m_width = width;
    m_height = height;
    m_fmt = fmt;
    return true;
}

ID3D11ShaderResourceView* GlassBlurRenderer::RenderBlur(
    ID3D11Device* device,
    ID3D11DeviceContext* ctx,
    ID3D11Texture2D* backBuffer,
    float blurStrength) {
    if (!m_vs || !m_ps || !backBuffer || blurStrength < 1.0f) return nullptr;

    D3D11_TEXTURE2D_DESC bbDesc = {};
    backBuffer->GetDesc(&bbDesc);
    if (bbDesc.SampleDesc.Count > 1) return nullptr;
    if (!EnsureTargets(device, bbDesc.Width, bbDesc.Height, bbDesc.Format)) return nullptr;

    ctx->CopyResource(m_srcCopy.Get(), backBuffer);

    // Save COMPLETE DX11 pipeline state so game rendering is never disturbed AND our draw is never clipped/culled/blended away
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> prevRtv;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilView> prevDsv;
    ctx->OMGetRenderTargets(1, &prevRtv, &prevDsv);
    Microsoft::WRL::ComPtr<ID3D11BlendState> prevBlend;
    FLOAT prevBlendFactor[4] = {};
    UINT prevSampleMask = 0xFFFFFFFFu;
    ctx->OMGetBlendState(&prevBlend, prevBlendFactor, &prevSampleMask);
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> prevDs;
    UINT prevStencilRef = 0;
    ctx->OMGetDepthStencilState(&prevDs, &prevStencilRef);
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> prevRs;
    ctx->RSGetState(&prevRs);
    D3D11_VIEWPORT prevVp = {};
    UINT numVp = 1;
    ctx->RSGetViewports(&numVp, &prevVp);
    Microsoft::WRL::ComPtr<ID3D11VertexShader> prevVs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> prevPs;
    Microsoft::WRL::ComPtr<ID3D11GeometryShader> prevGs;
    Microsoft::WRL::ComPtr<ID3D11HullShader> prevHs;
    Microsoft::WRL::ComPtr<ID3D11DomainShader> prevDsShader;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> prevIl;
    D3D11_PRIMITIVE_TOPOLOGY prevTopo = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    ctx->VSGetShader(&prevVs, nullptr, nullptr);
    ctx->PSGetShader(&prevPs, nullptr, nullptr);
    ctx->GSGetShader(&prevGs, nullptr, nullptr);
    ctx->HSGetShader(&prevHs, nullptr, nullptr);
    ctx->DSGetShader(&prevDsShader, nullptr, nullptr);
    ctx->IAGetInputLayout(&prevIl);
    ctx->IAGetPrimitiveTopology(&prevTopo);

    // Reset to clean full-screen quad state
    UINT bw = std::max(1u, m_width / 4);
    UINT bh = std::max(1u, m_height / 4);
    D3D11_VIEWPORT vp = { 0.0f, 0.0f, (float)bw, (float)bh, 0.0f, 1.0f };
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetState(nullptr);
    ctx->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
    ctx->OMSetDepthStencilState(nullptr, 0);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(m_vs.Get(), nullptr, 0);
    ctx->PSSetShader(m_ps.Get(), nullptr, 0);
    ctx->GSSetShader(nullptr, nullptr, 0);
    ctx->HSSetShader(nullptr, nullptr, 0);
    ctx->DSSetShader(nullptr, nullptr, 0);
    ID3D11SamplerState* samps[1] = { m_sampler.Get() };
    ctx->PSSetSamplers(0, 1, samps);
    ID3D11Buffer* cbs[1] = { m_cb.Get() };
    ctx->PSSetConstantBuffers(0, 1, cbs);

    float rad = std::clamp(blurStrength / 10.0f, 0.6f, 4.2f);
    ID3D11ShaderResourceView* nullSrv[1] = { nullptr };

    auto runPass = [&](ID3D11ShaderResourceView* src, ID3D11RenderTargetView* dst, float dx, float dy, float r) {
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (SUCCEEDED(ctx->Map(m_cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            auto* d = reinterpret_cast<BlurCBData*>(mapped.pData);
            d->dirX = dx;
            d->dirY = dy;
            d->radius = r;
            d->pad = 0.0f;
            ctx->Unmap(m_cb.Get(), 0);
        }
        ctx->PSSetShaderResources(0, 1, nullSrv);
        ID3D11RenderTargetView* rtvs[1] = { dst };
        ID3D11ShaderResourceView* srvs[1] = { src };
        ctx->OMSetRenderTargets(1, rtvs, nullptr);
        ctx->PSSetShaderResources(0, 1, srvs);
        ctx->Draw(3, 0);
        ctx->PSSetShaderResources(0, 1, nullSrv);
    };

    // 2 smooth iterations (H -> V -> H -> V) for creamy Apple-grade frosted glass
    runPass(m_srcSrv.Get(), m_rtvA.Get(), 1.0f / (float)bw, 0.0f, rad * 0.85f);
    runPass(m_srvA.Get(), m_rtvB.Get(), 0.0f, 1.0f / (float)bh, rad * 0.85f);
    runPass(m_srvB.Get(), m_rtvA.Get(), 1.0f / (float)bw, 0.0f, rad * 1.15f);
    runPass(m_srvA.Get(), m_rtvB.Get(), 0.0f, 1.0f / (float)bh, rad * 1.15f);

    // Restore complete DX11 state
    ID3D11RenderTargetView* restoreRtv[1] = { prevRtv.Get() };
    ctx->OMSetRenderTargets(1, restoreRtv, prevDsv.Get());
    ctx->OMSetBlendState(prevBlend.Get(), prevBlendFactor, prevSampleMask);
    ctx->OMSetDepthStencilState(prevDs.Get(), prevStencilRef);
    ctx->RSSetState(prevRs.Get());
    if (numVp > 0) ctx->RSSetViewports(1, &prevVp);
    ctx->VSSetShader(prevVs.Get(), nullptr, 0);
    ctx->PSSetShader(prevPs.Get(), nullptr, 0);
    ctx->GSSetShader(prevGs.Get(), nullptr, 0);
    ctx->HSSetShader(prevHs.Get(), nullptr, 0);
    ctx->DSSetShader(prevDsShader.Get(), nullptr, 0);
    ctx->IASetInputLayout(prevIl.Get());
    ctx->IASetPrimitiveTopology(prevTopo);

    return m_srvB.Get();
}

void GlassBlurRenderer::ReleaseTargets() {
    m_srcSrv.Reset(); m_srcCopy.Reset();
    m_srvA.Reset(); m_rtvA.Reset(); m_texA.Reset();
    m_srvB.Reset(); m_rtvB.Reset(); m_texB.Reset();
    m_width = m_height = 0;
}

void GlassBlurRenderer::Shutdown() {
    ReleaseTargets();
    m_sampler.Reset();
    m_cb.Reset();
    m_ps.Reset();
    m_vs.Reset();
}
