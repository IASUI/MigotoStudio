#include "dx12_backend.h"
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx12.h>

bool Dx12OverlayBackend::Init(IDXGISwapChain* sc, ID3D12CommandQueue* queue, HWND hwnd) {
    if (m_inited) return true;
    if (!sc || !queue || !hwnd) return false;

    Microsoft::WRL::ComPtr<IDXGISwapChain3> sc3;
    if (FAILED(sc->QueryInterface(IID_PPV_ARGS(&sc3))) || !sc3) return false;

    if (FAILED(queue->GetDevice(IID_PPV_ARGS(&m_device))) || !m_device) return false;
    m_queue = queue;

    DXGI_SWAP_CHAIN_DESC sd = {};
    if (FAILED(sc->GetDesc(&sd))) return false;
    m_bufferCount = (sd.BufferCount > 0 && sd.BufferCount <= 8) ? sd.BufferCount : 2;
    m_rtvFormat = sd.BufferDesc.Format;

    // RTV descriptor heap
    D3D12_DESCRIPTOR_HEAP_DESC rtvDesc = {};
    rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvDesc.NumDescriptors = m_bufferCount;
    rtvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    if (FAILED(m_device->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(&m_rtvHeap)))) return false;

    // SRV descriptor heap (shader-visible, for ImGui font texture)
    D3D12_DESCRIPTOR_HEAP_DESC srvDesc = {};
    srvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    srvDesc.NumDescriptors = 1;
    srvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(m_device->CreateDescriptorHeap(&srvDesc, IID_PPV_ARGS(&m_srvHeap)))) return false;

    m_frames.resize(m_bufferCount);
    for (UINT i = 0; i < m_bufferCount; ++i) {
        if (FAILED(m_device->CreateCommandAllocator(
                D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_frames[i].allocator)))) {
            return false;
        }
    }

    if (FAILED(m_device->CreateCommandList(
            0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_frames[0].allocator.Get(), nullptr, IID_PPV_ARGS(&m_cmdList)))) {
        return false;
    }
    m_cmdList->Close();

    if (FAILED(m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence)))) return false;
    m_fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    if (!CreateBackBufferTargets(sc3.Get())) return false;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    io.IniFilename = nullptr;

    const char* yahei = "C:\\Windows\\Fonts\\msyh.ttc";
    if (GetFileAttributesA(yahei) != INVALID_FILE_ATTRIBUTES) {
        io.Fonts->AddFontFromFileTTF(yahei, 15.5f, nullptr, io.Fonts->GetGlyphRangesChineseFull());
    }

    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX12_Init(
        m_device.Get(),
        static_cast<int>(m_bufferCount),
        m_rtvFormat,
        m_srvHeap.Get(),
        m_srvHeap->GetCPUDescriptorHandleForHeapStart(),
        m_srvHeap->GetGPUDescriptorHandleForHeapStart());

    m_inited = true;
    return true;
}

bool Dx12OverlayBackend::CreateBackBufferTargets(IDXGISwapChain3* sc3) {
    if (!m_device || !m_rtvHeap || !sc3) return false;
    DXGI_SWAP_CHAIN_DESC sd = {};
    if (FAILED(sc3->GetDesc(&sd))) return false;

    UINT count = (sd.BufferCount > 0 && sd.BufferCount <= m_frames.size()) ? sd.BufferCount : static_cast<UINT>(m_frames.size());
    UINT rtvStep = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    D3D12_CPU_DESCRIPTOR_HANDLE handle = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();

    for (UINT i = 0; i < count; ++i) {
        m_frames[i].backBuffer.Reset();
        if (FAILED(sc3->GetBuffer(i, IID_PPV_ARGS(&m_frames[i].backBuffer)))) return false;
        m_device->CreateRenderTargetView(m_frames[i].backBuffer.Get(), nullptr, handle);
        m_frames[i].rtvHandle = handle;
        handle.ptr += rtvStep;
    }
    m_targetsReady = true;
    return true;
}

void Dx12OverlayBackend::ReleaseBackBufferTargets() {
    for (auto& f : m_frames) {
        f.backBuffer.Reset();
    }
    m_targetsReady = false;
}

void Dx12OverlayBackend::WaitForGpu() {
    if (!m_queue || !m_fence || !m_fenceEvent) return;
    m_fenceValue++;
    if (SUCCEEDED(m_queue->Signal(m_fence.Get(), m_fenceValue))) {
        if (m_fence->GetCompletedValue() < m_fenceValue) {
            m_fence->SetEventOnCompletion(m_fenceValue, m_fenceEvent);
            WaitForSingleObject(m_fenceEvent, 2000);
        }
    }
}

void Dx12OverlayBackend::OnBeforeResizeBuffers() {
    if (!m_inited) return;
    WaitForGpu();
    ReleaseBackBufferTargets();
}

void Dx12OverlayBackend::RenderFrame(
    IDXGISwapChain* sc,
    ProfileStore& store,
    ShaderTracker& tracker,
    OverlayUI& ui,
    bool& panelOpen) {
    if (!m_inited || !sc || !m_queue) return;

    Microsoft::WRL::ComPtr<IDXGISwapChain3> sc3;
    if (FAILED(sc->QueryInterface(IID_PPV_ARGS(&sc3))) || !sc3) return;

    if (!m_targetsReady) {
        if (!CreateBackBufferTargets(sc3.Get())) return;
    }

    UINT idx = sc3->GetCurrentBackBufferIndex();
    if (idx >= m_frames.size() || !m_frames[idx].backBuffer) return;

    auto& frame = m_frames[idx];
    D3D12_RESOURCE_DESC desc = frame.backBuffer->GetDesc();
    float sw = static_cast<float>(desc.Width);
    float sh = static_cast<float>(desc.Height);

    ImGui_ImplDX12_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    ui.RenderMiniHud(tracker);
    if (panelOpen) {
        ui.Render(store, tracker, nullptr, sw, sh, panelOpen);
    }
    ImGui::Render();

    // Wait for our previous overlay command list before resetting allocator
    WaitForGpu();
    if (FAILED(frame.allocator->Reset())) return;
    if (FAILED(m_cmdList->Reset(frame.allocator.Get(), nullptr))) return;

    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource = frame.backBuffer.Get();
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    m_cmdList->ResourceBarrier(1, &barrier);

    m_cmdList->OMSetRenderTargets(1, &frame.rtvHandle, FALSE, nullptr);
    ID3D12DescriptorHeap* heaps[1] = { m_srvHeap.Get() };
    m_cmdList->SetDescriptorHeaps(1, heaps);

    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), m_cmdList.Get());

    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    m_cmdList->ResourceBarrier(1, &barrier);

    if (SUCCEEDED(m_cmdList->Close())) {
        ID3D12CommandList* lists[1] = { m_cmdList.Get() };
        m_queue->ExecuteCommandLists(1, lists);
    }
}

void Dx12OverlayBackend::Shutdown() {
    if (!m_inited) return;
    WaitForGpu();
    ImGui_ImplDX12_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    ReleaseBackBufferTargets();
    m_frames.clear();
    m_cmdList.Reset();
    m_srvHeap.Reset();
    m_rtvHeap.Reset();
    m_fence.Reset();
    if (m_fenceEvent) {
        CloseHandle(m_fenceEvent);
        m_fenceEvent = nullptr;
    }
    m_queue.Reset();
    m_device.Reset();
    m_inited = false;
}
