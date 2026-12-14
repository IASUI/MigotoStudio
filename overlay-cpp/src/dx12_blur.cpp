#include "dx12_blur.h"
#include <d3dcompiler.h>
#include <algorithm>
#include <climits>
#include <cstring>

static const char* kDx12BlurVs = R"(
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

static const char* kDx12BlurPs = R"(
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

static DXGI_FORMAT MakeDx12SrvSafeFormat(DXGI_FORMAT fmt) {
    switch (fmt) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    default: return fmt;
    }
}

static D3D12_RESOURCE_BARRIER MakeTransition(ID3D12Resource* res, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER b = {};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    b.Transition.pResource = res;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    return b;
}

bool Dx12GlassBlur::Init(ID3D12Device* device, ID3D12DescriptorHeap* sharedSrvHeap) {
    if (!device || !sharedSrvHeap) return false;

    // 1. Local RTV heap for m_texA (0) and m_texB (1)
    D3D12_DESCRIPTOR_HEAP_DESC rtvDesc = {};
    rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvDesc.NumDescriptors = 2;
    rtvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    if (FAILED(device->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(&m_rtvHeap)))) return false;

    // 2. Root Signature: [0] 4 root constants b0, [1] 1 SRV table t0, Static sampler s0
    D3D12_DESCRIPTOR_RANGE srvRange = {};
    srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srvRange.NumDescriptors = 1;
    srvRange.BaseShaderRegister = 0;
    srvRange.RegisterSpace = 0;
    srvRange.OffsetInDescriptorsFromTableStart = 0;

    D3D12_ROOT_PARAMETER params[2] = {};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0;
    params[0].Constants.RegisterSpace = 0;
    params[0].Constants.Num32BitValues = 4;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges = &srvRange;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_STATIC_SAMPLER_DESC samp = {};
    samp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    samp.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    samp.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    samp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    samp.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    samp.MaxLOD = D3D12_FLOAT32_MAX;
    samp.ShaderRegister = 0;
    samp.RegisterSpace = 0;
    samp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rsDesc = {};
    rsDesc.NumParameters = 2;
    rsDesc.pParameters = params;
    rsDesc.NumStaticSamplers = 1;
    rsDesc.pStaticSamplers = &samp;
    rsDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

    Microsoft::WRL::ComPtr<ID3DBlob> sigBlob, errBlob;
    if (FAILED(D3D12SerializeRootSignature(&rsDesc, D3D_ROOT_SIGNATURE_VERSION_1, &sigBlob, &errBlob))) return false;
    if (FAILED(device->CreateRootSignature(0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(), IID_PPV_ARGS(&m_rootSig)))) return false;

    // 3. Compile VS & PS + Create PSO
    Microsoft::WRL::ComPtr<ID3DBlob> vsBlob, psBlob;
    if (FAILED(D3DCompile(kDx12BlurVs, std::strlen(kDx12BlurVs), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vsBlob, nullptr))) return false;
    if (FAILED(D3DCompile(kDx12BlurPs, std::strlen(kDx12BlurPs), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &psBlob, nullptr))) return false;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = {};
    psoDesc.pRootSignature = m_rootSig.Get();
    psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
    psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };
    psoDesc.BlendState.AlphaToCoverageEnable = FALSE;
    psoDesc.BlendState.IndependentBlendEnable = FALSE;
    psoDesc.BlendState.RenderTarget[0].BlendEnable = FALSE;
    psoDesc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    psoDesc.SampleMask = UINT_MAX;
    psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    psoDesc.RasterizerState.DepthClipEnable = FALSE;
    psoDesc.DepthStencilState.DepthEnable = FALSE;
    psoDesc.DepthStencilState.StencilEnable = FALSE;
    psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    psoDesc.NumRenderTargets = 1;
    psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    psoDesc.SampleDesc.Count = 1;

    if (FAILED(device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&m_pso)))) return false;
    return true;
}

bool Dx12GlassBlur::EnsureTargets(
    ID3D12Device* device,
    ID3D12DescriptorHeap* sharedSrvHeap,
    UINT width,
    UINT height,
    DXGI_FORMAT bbFormat) {
    if (!device || !sharedSrvHeap || !m_rtvHeap) return false;
    if (m_width == width && m_height == height && m_fmt == bbFormat && m_texB) return true;

    ReleaseTargets();

    UINT bw = std::max(1u, width / 4);
    UINT bh = std::max(1u, height / 4);

    D3D12_HEAP_PROPERTIES heapProps = {};
    heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

    // 1. Full-res copy texture matching backbuffer format exactly
    D3D12_RESOURCE_DESC srcDesc = {};
    srcDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    srcDesc.Width = width;
    srcDesc.Height = height;
    srcDesc.DepthOrArraySize = 1;
    srcDesc.MipLevels = 1;
    srcDesc.Format = bbFormat;
    srcDesc.SampleDesc.Count = 1;
    srcDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
    if (FAILED(device->CreateCommittedResource(
            &heapProps, D3D12_HEAP_FLAG_NONE, &srcDesc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&m_srcCopy)))) {
        return false;
    }

    // 2. Quarter-res ping-pong blur textures (R8G8B8A8_UNORM)
    D3D12_RESOURCE_DESC blurDesc = {};
    blurDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    blurDesc.Width = bw;
    blurDesc.Height = bh;
    blurDesc.DepthOrArraySize = 1;
    blurDesc.MipLevels = 1;
    blurDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    blurDesc.SampleDesc.Count = 1;
    blurDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    if (FAILED(device->CreateCommittedResource(
            &heapProps, D3D12_HEAP_FLAG_NONE, &blurDesc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&m_texA)))) {
        return false;
    }
    if (FAILED(device->CreateCommittedResource(
            &heapProps, D3D12_HEAP_FLAG_NONE, &blurDesc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&m_texB)))) {
        return false;
    }

    // Create RTVs in private RTV heap
    UINT rtvStep = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    m_rtvA = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
    m_rtvB = m_rtvA;
    m_rtvB.ptr += rtvStep;
    device->CreateRenderTargetView(m_texA.Get(), nullptr, m_rtvA);
    device->CreateRenderTargetView(m_texB.Get(), nullptr, m_rtvB);

    // Create SRVs in shared shader-visible SRV heap at slots 1, 2, 3 (slot 0 is ImGui Font)
    UINT srvStep = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE cpuBase = sharedSrvHeap->GetCPUDescriptorHandleForHeapStart();
    D3D12_GPU_DESCRIPTOR_HANDLE gpuBase = sharedSrvHeap->GetGPUDescriptorHandleForHeapStart();

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;

    // Slot 1: m_srcCopy
    srvDesc.Format = MakeDx12SrvSafeFormat(bbFormat);
    D3D12_CPU_DESCRIPTOR_HANDLE cpu1 = { cpuBase.ptr + srvStep * 1 };
    device->CreateShaderResourceView(m_srcCopy.Get(), &srvDesc, cpu1);
    m_srvSrcGpu = { gpuBase.ptr + srvStep * 1 };

    // Slot 2: m_texA
    srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu2 = { cpuBase.ptr + srvStep * 2 };
    device->CreateShaderResourceView(m_texA.Get(), &srvDesc, cpu2);
    m_srvAGpu = { gpuBase.ptr + srvStep * 2 };

    // Slot 3: m_texB (final output for ImGui!)
    D3D12_CPU_DESCRIPTOR_HANDLE cpu3 = { cpuBase.ptr + srvStep * 3 };
    device->CreateShaderResourceView(m_texB.Get(), &srvDesc, cpu3);
    m_srvBGpu = { gpuBase.ptr + srvStep * 3 };

    m_width = width;
    m_height = height;
    m_fmt = bbFormat;
    return true;
}

uint64_t Dx12GlassBlur::RecordBlurPasses(
    ID3D12Device* device,
    ID3D12DescriptorHeap* sharedSrvHeap,
    ID3D12GraphicsCommandList* cmdList,
    ID3D12Resource* backBuffer,
    float blurStrength) {
    if (!m_pso || !m_rootSig || !backBuffer || !cmdList || blurStrength < 1.0f) {
        D3D12_RESOURCE_BARRIER b = MakeTransition(backBuffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        cmdList->ResourceBarrier(1, &b);
        return 0;
    }

    D3D12_RESOURCE_DESC bbDesc = backBuffer->GetDesc();
    if (bbDesc.SampleDesc.Count > 1 ||
        !EnsureTargets(device, sharedSrvHeap, static_cast<UINT>(bbDesc.Width), bbDesc.Height, bbDesc.Format)) {
        D3D12_RESOURCE_BARRIER b = MakeTransition(backBuffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        cmdList->ResourceBarrier(1, &b);
        return 0;
    }

    // 1. Copy backBuffer -> m_srcCopy
    D3D12_RESOURCE_BARRIER preCopy[2] = {
        MakeTransition(backBuffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE),
        MakeTransition(m_srcCopy.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST)
    };
    cmdList->ResourceBarrier(2, preCopy);
    cmdList->CopyResource(m_srcCopy.Get(), backBuffer);

    D3D12_RESOURCE_BARRIER postCopy[2] = {
        MakeTransition(m_srcCopy.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
        MakeTransition(backBuffer, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET)
    };
    cmdList->ResourceBarrier(2, postCopy);

    // 2. Setup blur pipeline
    UINT bw = std::max(1u, m_width / 4);
    UINT bh = std::max(1u, m_height / 4);
    D3D12_VIEWPORT vp = { 0.0f, 0.0f, static_cast<float>(bw), static_cast<float>(bh), 0.0f, 1.0f };
    D3D12_RECT sc = { 0, 0, static_cast<LONG>(bw), static_cast<LONG>(bh) };

    ID3D12DescriptorHeap* heaps[1] = { sharedSrvHeap };
    cmdList->SetDescriptorHeaps(1, heaps);
    cmdList->SetGraphicsRootSignature(m_rootSig.Get());
    cmdList->SetPipelineState(m_pso.Get());
    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmdList->RSSetViewports(1, &vp);
    cmdList->RSSetScissorRects(1, &sc);

    float rad = std::clamp(blurStrength / 10.0f, 0.6f, 4.2f);

    auto runPass = [&](D3D12_GPU_DESCRIPTOR_HANDLE srcSrv, ID3D12Resource* dstRes, D3D12_CPU_DESCRIPTOR_HANDLE dstRtv, float dx, float dy, float r) {
        D3D12_RESOURCE_BARRIER toRt = MakeTransition(dstRes, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        cmdList->ResourceBarrier(1, &toRt);

        float constants[4] = { dx, dy, r, 0.0f };
        cmdList->OMSetRenderTargets(1, &dstRtv, FALSE, nullptr);
        cmdList->SetGraphicsRoot32BitConstants(0, 4, constants, 0);
        cmdList->SetGraphicsRootDescriptorTable(1, srcSrv);
        cmdList->DrawInstanced(3, 1, 0, 0);

        D3D12_RESOURCE_BARRIER toSrv = MakeTransition(dstRes, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        cmdList->ResourceBarrier(1, &toSrv);
    };

    // 2 iterations (H -> V -> H -> V) matching DX11 blur quality identically!
    runPass(m_srvSrcGpu, m_texA.Get(), m_rtvA, 1.0f / static_cast<float>(bw), 0.0f, rad * 0.85f);
    runPass(m_srvAGpu, m_texB.Get(), m_rtvB, 0.0f, 1.0f / static_cast<float>(bh), rad * 0.85f);
    runPass(m_srvBGpu, m_texA.Get(), m_rtvA, 1.0f / static_cast<float>(bw), 0.0f, rad * 1.15f);
    runPass(m_srvAGpu, m_texB.Get(), m_rtvB, 0.0f, 1.0f / static_cast<float>(bh), rad * 1.15f);

    return m_srvBGpu.ptr;
}

void Dx12GlassBlur::ReleaseTargets() {
    m_srcCopy.Reset();
    m_texA.Reset();
    m_texB.Reset();
    m_srvSrcGpu = {};
    m_srvAGpu = {};
    m_srvBGpu = {};
    m_width = m_height = 0;
}

void Dx12GlassBlur::Shutdown() {
    ReleaseTargets();
    m_pso.Reset();
    m_rootSig.Reset();
    m_rtvHeap.Reset();
}
