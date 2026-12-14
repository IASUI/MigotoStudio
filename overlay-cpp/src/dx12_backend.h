#pragma once
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <vector>

#include "backend_types.h"
#include "profile_store.h"
#include "shader_tracker.h"
#include "dx12_blur.h"
#include "overlay_ui.h"

class Dx12OverlayBackend {
public:
    bool Init(IDXGISwapChain* sc, ID3D12CommandQueue* queue, HWND hwnd);
    void RenderFrame(
        IDXGISwapChain* sc,
        ProfileStore& store,
        ShaderTracker& tracker,
        const BackendCaps& caps,
        OverlayUI& ui,
        bool& panelOpen);
    void OnBeforeResizeBuffers();
    void Shutdown();
    bool IsInitialized() const { return m_inited; }
    ID3D12GraphicsCommandList* GetCommandList() const { return m_cmdList.Get(); }

private:
    struct FrameCtx {
        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
        Microsoft::WRL::ComPtr<ID3D12Resource> backBuffer;
        D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = {};
    };

    bool CreateBackBufferTargets(IDXGISwapChain3* sc3);
    void ReleaseBackBufferTargets();
    void WaitForGpu();

    bool m_inited = false;
    bool m_targetsReady = false;
    UINT m_bufferCount = 0;
    DXGI_FORMAT m_rtvFormat = DXGI_FORMAT_R8G8B8A8_UNORM;

    Microsoft::WRL::ComPtr<ID3D12Device> m_device;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> m_queue;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_rtvHeap;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_srvHeap;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> m_cmdList;
    Microsoft::WRL::ComPtr<ID3D12Fence> m_fence;
    HANDLE m_fenceEvent = nullptr;
    UINT64 m_fenceValue = 0;

    Dx12GlassBlur m_blur;
    std::vector<FrameCtx> m_frames;
};
