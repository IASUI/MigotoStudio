#pragma once
#include <d3d12.h>
#include <wrl/client.h>
#include <cstdint>

class Dx12GlassBlur {
public:
    bool Init(ID3D12Device* device, ID3D12DescriptorHeap* sharedSrvHeap);
    bool EnsureTargets(ID3D12Device* device, ID3D12DescriptorHeap* sharedSrvHeap, UINT width, UINT height, DXGI_FORMAT bbFormat);
    // Records copy + 2-iteration H/V Gaussian blur into cmdList.
    // Expects backBuffer to be in D3D12_RESOURCE_STATE_PRESENT on entry, and leaves backBuffer in D3D12_RESOURCE_STATE_RENDER_TARGET on exit!
    // Returns GPU descriptor handle ptr (ImTextureID) for the final blurred texture, or 0 if blur disabled/unavailable.
    uint64_t RecordBlurPasses(
        ID3D12Device* device,
        ID3D12DescriptorHeap* sharedSrvHeap,
        ID3D12GraphicsCommandList* cmdList,
        ID3D12Resource* backBuffer,
        float blurStrength);
    uint64_t GetOutputTexId() const { return m_srvBGpu.ptr; }
    void ReleaseTargets();
    void Shutdown();

private:
    Microsoft::WRL::ComPtr<ID3D12RootSignature> m_rootSig;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pso;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_rtvHeap;

    Microsoft::WRL::ComPtr<ID3D12Resource> m_srcCopy;
    Microsoft::WRL::ComPtr<ID3D12Resource> m_texA;
    Microsoft::WRL::ComPtr<ID3D12Resource> m_texB;

    D3D12_CPU_DESCRIPTOR_HANDLE m_rtvA = {};
    D3D12_CPU_DESCRIPTOR_HANDLE m_rtvB = {};
    D3D12_GPU_DESCRIPTOR_HANDLE m_srvSrcGpu = {};
    D3D12_GPU_DESCRIPTOR_HANDLE m_srvAGpu = {};
    D3D12_GPU_DESCRIPTOR_HANDLE m_srvBGpu = {};

    UINT m_width = 0;
    UINT m_height = 0;
    DXGI_FORMAT m_fmt = DXGI_FORMAT_UNKNOWN;
};
