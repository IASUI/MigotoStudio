#include <windows.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <string>
#include <mutex>
#include <array>

#include <MinHook.h>
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>

#include "backend_types.h"
#include "profile_store.h"
#include "shader_tracker.h"
#include "glass_blur.h"
#include "dx12_backend.h"
#include "overlay_ui.h"
#include "diag.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// ==================== D3D11 / DXGI / D3D12 Function Types ====================
using PFN_D3D11CreateDevice = HRESULT(WINAPI*)(
    IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT,
    ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);
using PFN_D3D11CreateDeviceAndSwapChain = HRESULT(WINAPI*)(
    IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT,
    const DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**, ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);

using PFN_CreateDXGIFactory = HRESULT(WINAPI*)(REFIID, void**);
using PFN_CreateDXGIFactory2 = HRESULT(WINAPI*)(UINT, REFIID, void**);
using PFN_DXGIGetDebugInterface1 = HRESULT(WINAPI*)(UINT, REFIID, void**);
using PFN_DXGIDeclareAdapterRemovalSupport = HRESULT(WINAPI*)();
using PFN_D3D12CreateDevice = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);

using PFN_CreateSwapChain = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**);
using PFN_CreateSwapChainForHwnd = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**);
using PFN_Present = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using PFN_ResizeBuffers = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);

// DX11 hooks
using PFN_CreateVertexShader = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11VertexShader**);
using PFN_CreatePixelShader = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11PixelShader**);
using PFN_PSSetShader = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11PixelShader*, ID3D11ClassInstance* const*, UINT);
using PFN_VSSetShader = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11VertexShader*, ID3D11ClassInstance* const*, UINT);
using PFN_IASetIndexBuffer = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Buffer*, DXGI_FORMAT, UINT);
using PFN_DrawIndexed = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, INT);
using PFN_Draw = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT);

// DX12 hooks (including ID3D12Device2::CreatePipelineState & ID3D12Device4::CreateCommandList1 used by UE4/UE5!)
using PFN_CreateGraphicsPSO = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, const D3D12_GRAPHICS_PIPELINE_STATE_DESC*, REFIID, void**);
using PFN_CreatePipelineStateStream = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device2*, const D3D12_PIPELINE_STATE_STREAM_DESC*, REFIID, void**);
using PFN_CreateCommandList = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, UINT, D3D12_COMMAND_LIST_TYPE, ID3D12CommandAllocator*, ID3D12PipelineState*, REFIID, void**);
using PFN_CreateCommandList1 = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device4*, UINT, D3D12_COMMAND_LIST_TYPE, D3D12_COMMAND_LIST_FLAGS, REFIID, void**);
using PFN_Dx12Reset = HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12CommandAllocator*, ID3D12PipelineState*);
using PFN_Dx12DrawInstanced = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, UINT);
using PFN_Dx12DrawIndexedInstanced = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, INT, UINT);
using PFN_Dx12SetPSO = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12PipelineState*);
using PFN_Dx12IASetIB = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, const D3D12_INDEX_BUFFER_VIEW*);

// ==================== Globals ====================
static HMODULE g_selfMod = nullptr;
static HMODULE g_realD3D11 = nullptr;
static HMODULE g_realDXGI = nullptr;

static PFN_D3D11CreateDevice g_origCreateDevice = nullptr;
static PFN_D3D11CreateDeviceAndSwapChain g_origCreateDeviceAndSwapChain = nullptr;
static PFN_CreateDXGIFactory g_origCreateDXGIFactory = nullptr;
static PFN_CreateDXGIFactory g_origCreateDXGIFactory1 = nullptr;
static PFN_CreateDXGIFactory2 g_origCreateDXGIFactory2 = nullptr;
static PFN_DXGIGetDebugInterface1 g_origDXGIGetDebugInterface1 = nullptr;
static PFN_DXGIDeclareAdapterRemovalSupport g_origDXGIDeclareAdapterRemovalSupport = nullptr;
static PFN_D3D12CreateDevice g_origD3D12CreateDevice = nullptr;

static PFN_CreateSwapChain g_origCreateSwapChain = nullptr;
static PFN_CreateSwapChainForHwnd g_origCreateSwapChainForHwnd = nullptr;
static PFN_Present g_origPresent = nullptr;
static PFN_ResizeBuffers g_origResizeBuffers = nullptr;

static PFN_CreateVertexShader g_origCreateVS = nullptr;
static PFN_CreatePixelShader g_origCreatePS = nullptr;
static PFN_PSSetShader g_origPSSetShader = nullptr;
static PFN_VSSetShader g_origVSSetShader = nullptr;
static PFN_IASetIndexBuffer g_origIASetIB = nullptr;
static PFN_DrawIndexed g_origDrawIndexed = nullptr;
static PFN_Draw g_origDraw = nullptr;

static PFN_CreateGraphicsPSO g_origCreateGraphicsPSO = nullptr;
static PFN_CreatePipelineStateStream g_origCreatePipelineStateStream = nullptr;
static PFN_CreateCommandList g_origCreateCommandList = nullptr;
static PFN_CreateCommandList1 g_origCreateCommandList1 = nullptr;

static std::mutex g_hookMutex;
static bool g_mhInited = false;
static bool g_deviceHooked = false;
static bool g_ctxHooked = false;
static bool g_dx12CreateHooked = false;
static bool g_dx12DeviceHooked = false;
static bool g_factoryHooked = false;
static bool g_swapChainHooked = false;
static bool g_storeInited = false;

static HWND g_gameHwnd = nullptr;
static WNDPROC g_origWndProc = nullptr;
static Microsoft::WRL::ComPtr<ID3D11Device> g_device;
static Microsoft::WRL::ComPtr<ID3D11DeviceContext> g_ctx;
static Microsoft::WRL::ComPtr<ID3D11RenderTargetView> g_rtv;
static Microsoft::WRL::ComPtr<ID3D11RasterizerState> g_wireframeRs;

static Microsoft::WRL::ComPtr<ID3D12CommandQueue> g_dx12Queue;
static bool g_isDx12 = false;

static bool g_imguiInited = false;
static bool g_panelOpen = false;
static thread_local bool g_inOverlayRender = false;
static ULONGLONG g_lastFrameTick = 0;

static ProfileStore g_store;
static ShaderTracker g_tracker;
static GlassBlurRenderer g_blur;
static Dx12OverlayBackend g_dx12Backend;
static OverlayUI g_ui;

static std::wstring GetSelfDir() {
    if (!g_selfMod) return L"";
    wchar_t modPath[MAX_PATH] = {};
    if (GetModuleFileNameW(g_selfMod, modPath, MAX_PATH) > 0) {
        std::wstring p(modPath);
        auto pos = p.find_last_of(L"\\/");
        if (pos != std::wstring::npos) return p.substr(0, pos);
    }
    return L"";
}

static void EnsureStoreLoaded() {
    if (g_storeInited || !g_selfMod) return;
    g_storeInited = true;
    auto dir = GetSelfDir();
    if (!dir.empty()) {
        DiagInit(dir);
        g_store.InitFromModuleDir(dir);
        g_tracker.SyncSavedRules(g_store.profile);
    }
}

static void EnsureRealD3D11() {
    if (g_realD3D11) return;
    wchar_t sysDir[MAX_PATH] = {};
    GetSystemDirectoryW(sysDir, MAX_PATH);
    std::wstring path = std::wstring(sysDir) + L"\\d3d11.dll";
    g_realD3D11 = LoadLibraryW(path.c_str());
    if (g_realD3D11) {
        g_origCreateDevice = reinterpret_cast<PFN_D3D11CreateDevice>(GetProcAddress(g_realD3D11, "D3D11CreateDevice"));
        g_origCreateDeviceAndSwapChain = reinterpret_cast<PFN_D3D11CreateDeviceAndSwapChain>(GetProcAddress(g_realD3D11, "D3D11CreateDeviceAndSwapChain"));
    }
}

static void EnsureRealDXGI() {
    if (g_realDXGI) return;
    auto dir = GetSelfDir();
    if (!dir.empty()) {
        std::wstring origProxy = dir + L"\\dxgi_orig_proxy.dll";
        if (GetFileAttributesW(origProxy.c_str()) != INVALID_FILE_ATTRIBUTES) {
            g_realDXGI = LoadLibraryW(origProxy.c_str());
        }
    }
    if (!g_realDXGI) {
        wchar_t sysDir[MAX_PATH] = {};
        GetSystemDirectoryW(sysDir, MAX_PATH);
        std::wstring path = std::wstring(sysDir) + L"\\dxgi.dll";
        g_realDXGI = LoadLibraryW(path.c_str());
    }
    if (g_realDXGI) {
        g_origCreateDXGIFactory = reinterpret_cast<PFN_CreateDXGIFactory>(GetProcAddress(g_realDXGI, "CreateDXGIFactory"));
        g_origCreateDXGIFactory1 = reinterpret_cast<PFN_CreateDXGIFactory>(GetProcAddress(g_realDXGI, "CreateDXGIFactory1"));
        g_origCreateDXGIFactory2 = reinterpret_cast<PFN_CreateDXGIFactory2>(GetProcAddress(g_realDXGI, "CreateDXGIFactory2"));
        g_origDXGIGetDebugInterface1 = reinterpret_cast<PFN_DXGIGetDebugInterface1>(GetProcAddress(g_realDXGI, "DXGIGetDebugInterface1"));
        g_origDXGIDeclareAdapterRemovalSupport = reinterpret_cast<PFN_DXGIDeclareAdapterRemovalSupport>(GetProcAddress(g_realDXGI, "DXGIDeclareAdapterRemovalSupport"));
    }
}

static void EnsureMinHook() {
    if (!g_mhInited && MH_Initialize() == MH_OK) {
        g_mhInited = true;
    }
}

// ==================== Native DX11 Shader & Draw Hooks ====================
static HRESULT STDMETHODCALLTYPE HookedCreateVS(
    ID3D11Device* dev, const void* bytecode, SIZE_T len, ID3D11ClassLinkage* linkage, ID3D11VertexShader** ppVS) {
    HRESULT hr = g_origCreateVS(dev, bytecode, len, linkage, ppVS);
    if (SUCCEEDED(hr) && ppVS && *ppVS) g_tracker.RegisterVertexShader(*ppVS, bytecode, len);
    return hr;
}

static HRESULT STDMETHODCALLTYPE HookedCreatePS(
    ID3D11Device* dev, const void* bytecode, SIZE_T len, ID3D11ClassLinkage* linkage, ID3D11PixelShader** ppPS) {
    HRESULT hr = g_origCreatePS(dev, bytecode, len, linkage, ppPS);
    if (SUCCEEDED(hr) && ppPS && *ppPS) g_tracker.RegisterPixelShader(*ppPS, bytecode, len);
    return hr;
}

static void STDMETHODCALLTYPE HookedPSSetShader(
    ID3D11DeviceContext* ctx, ID3D11PixelShader* ps, ID3D11ClassInstance* const* ci, UINT num) {
    if (!g_inOverlayRender) g_tracker.OnPSSetShader(ps);
    g_origPSSetShader(ctx, ps, ci, num);
}

static void STDMETHODCALLTYPE HookedVSSetShader(
    ID3D11DeviceContext* ctx, ID3D11VertexShader* vs, ID3D11ClassInstance* const* ci, UINT num) {
    if (!g_inOverlayRender) g_tracker.OnVSSetShader(vs);
    g_origVSSetShader(ctx, vs, ci, num);
}

static void STDMETHODCALLTYPE HookedIASetIB(
    ID3D11DeviceContext* ctx, ID3D11Buffer* ib, DXGI_FORMAT fmt, UINT offset) {
    if (!g_inOverlayRender) g_tracker.OnIASetIndexBuffer(ib, fmt);
    g_origIASetIB(ctx, ib, fmt, offset);
}

static void STDMETHODCALLTYPE HookedDrawIndexed(
    ID3D11DeviceContext* ctx, UINT idxCount, UINT startIdx, INT baseVtx) {
    if (g_inOverlayRender) { g_origDrawIndexed(ctx, idxCount, startIdx, baseVtx); return; }
    if (g_tracker.ShouldSkipCurrentDraw()) return;

    if (g_tracker.wireframeMode && g_wireframeRs) {
        Microsoft::WRL::ComPtr<ID3D11RasterizerState> prevRs;
        ctx->RSGetState(&prevRs);
        ctx->RSSetState(g_wireframeRs.Get());
        g_origDrawIndexed(ctx, idxCount, startIdx, baseVtx);
        ctx->RSSetState(prevRs.Get());
        return;
    }
    g_origDrawIndexed(ctx, idxCount, startIdx, baseVtx);
}

static void STDMETHODCALLTYPE HookedDraw(
    ID3D11DeviceContext* ctx, UINT vtxCount, UINT startVtx) {
    if (g_inOverlayRender) { g_origDraw(ctx, vtxCount, startVtx); return; }
    if (g_tracker.ShouldSkipCurrentDraw()) return;
    g_origDraw(ctx, vtxCount, startVtx);
}

static void HookDeviceAndContext(ID3D11Device* dev, ID3D11DeviceContext* ctx) {
    std::lock_guard<std::mutex> lk(g_hookMutex);
    EnsureMinHook();
    if (!g_mhInited) return;

    if (dev && !g_deviceHooked) {
        void** v = *reinterpret_cast<void***>(dev);
        if (v) {
            if (MH_CreateHook(v[12], reinterpret_cast<void*>(&HookedCreateVS), reinterpret_cast<void**>(&g_origCreateVS)) == MH_OK) MH_EnableHook(v[12]);
            if (MH_CreateHook(v[15], reinterpret_cast<void*>(&HookedCreatePS), reinterpret_cast<void**>(&g_origCreatePS)) == MH_OK) MH_EnableHook(v[15]);
            g_deviceHooked = true;
        }
    }

    if (ctx && !g_ctxHooked) {
        void** c = *reinterpret_cast<void***>(ctx);
        if (c) {
            if (MH_CreateHook(c[9], reinterpret_cast<void*>(&HookedPSSetShader), reinterpret_cast<void**>(&g_origPSSetShader)) == MH_OK) MH_EnableHook(c[9]);
            if (MH_CreateHook(c[11], reinterpret_cast<void*>(&HookedVSSetShader), reinterpret_cast<void**>(&g_origVSSetShader)) == MH_OK) MH_EnableHook(c[11]);
            if (MH_CreateHook(c[12], reinterpret_cast<void*>(&HookedDrawIndexed), reinterpret_cast<void**>(&g_origDrawIndexed)) == MH_OK) MH_EnableHook(c[12]);
            if (MH_CreateHook(c[13], reinterpret_cast<void*>(&HookedDraw), reinterpret_cast<void**>(&g_origDraw)) == MH_OK) MH_EnableHook(c[13]);
            if (MH_CreateHook(c[19], reinterpret_cast<void*>(&HookedIASetIB), reinterpret_cast<void**>(&g_origIASetIB)) == MH_OK) MH_EnableHook(c[19]);
            g_ctxHooked = true;
        }
    }
}

// ==================== Native DX12 PSO & CommandList Hooks ====================
// A game can submit command lists from different implementations in one frame.
// Track each unique method address, not the first command list or its vtable address.
static thread_local bool inCommand = false;
struct CommandScope {
    bool nested = inCommand || g_inOverlayRender;
    bool previous = inCommand;
    CommandScope() { inCommand = true; }
    ~CommandScope() { inCommand = previous; }
};

template<int Slot> struct Commands {
    inline static PFN_Dx12Reset reset = nullptr;
    inline static PFN_Dx12SetPSO set = nullptr;
    inline static PFN_Dx12IASetIB bind = nullptr;
    inline static PFN_Dx12DrawInstanced draw = nullptr;
    inline static PFN_Dx12DrawIndexedInstanced indexed = nullptr;

    static HRESULT STDMETHODCALLTYPE Reset(ID3D12GraphicsCommandList* c, ID3D12CommandAllocator* a, ID3D12PipelineState* state) {
        CommandScope scope;
        HRESULT hr = reset(c, a, state);
        if (!scope.nested && SUCCEEDED(hr)) {
            g_tracker.OnDx12CommandListReset(c);
            if (state) g_tracker.OnDx12SetPipelineState(c, state);
        }
        return hr;
    }
    static void STDMETHODCALLTYPE Set(ID3D12GraphicsCommandList* c, ID3D12PipelineState* state) {
        CommandScope scope;
        if (!scope.nested) g_tracker.OnDx12SetPipelineState(c, state);
        set(c, state);
    }
    static void STDMETHODCALLTYPE Bind(ID3D12GraphicsCommandList* c, const D3D12_INDEX_BUFFER_VIEW* view) {
        CommandScope scope;
        if (!scope.nested) g_tracker.OnDx12IASetIndexBuffer(c, view);
        bind(c, view);
    }
    static void STDMETHODCALLTYPE Draw(ID3D12GraphicsCommandList* c, UINT n, UINT k, UINT start, UINT first) {
        CommandScope scope;
        if (!scope.nested && g_tracker.ShouldSkipDx12Draw(c)) return;
        draw(c, n, k, start, first);
    }
    static void STDMETHODCALLTYPE Indexed(ID3D12GraphicsCommandList* c, UINT n, UINT k, UINT start, INT base, UINT first) {
        CommandScope scope;
        if (!scope.nested && g_tracker.ShouldSkipDx12Draw(c)) return;
        indexed(c, n, k, start, base, first);
    }
};

static std::unordered_set<void*> commandTargets;
template<class T> static bool RegisterMethod(void* address, T replacement, T& original) {
    if (commandTargets.count(address)) return true;
    if (original) return false;
    auto result = MH_CreateHook(address, reinterpret_cast<void*>(replacement), reinterpret_cast<void**>(&original));
    if (result == MH_OK && MH_QueueEnableHook(address) == MH_OK) {
        commandTargets.insert(address);
        return true;
    }
    Diag("Command method unavailable (%d)", int(result));
    return false;
}

template<int Slot> static void RegisterCommands(void** v) {
    using C = Commands<Slot>;
    bool ok = RegisterMethod(v[10], &C::Reset, C::reset);
    ok &= RegisterMethod(v[12], &C::Draw, C::draw);
    ok &= RegisterMethod(v[13], &C::Indexed, C::indexed);
    ok &= RegisterMethod(v[25], &C::Set, C::set);
    ok &= RegisterMethod(v[43], &C::Bind, C::bind);
    if constexpr (Slot < 3) {
        if (!ok) RegisterCommands<Slot + 1>(v);
    }
}

static void HookDx12CommandListVtable(ID3D12GraphicsCommandList* cmdList) {
    if (!cmdList) return;
    void** v = *reinterpret_cast<void***>(cmdList);
    if (!v) return;
    // Driver fast paths can switch the method table after Reset. The tables may
    // be per-object, but the actual entry points are shared between instances.
    static thread_local std::array<std::array<void*,5>,4> seen{};
    static thread_local size_t cursor = 0;
    std::array<void*,5> key{v[10], v[12], v[13], v[25], v[43]};
    for (const auto& entry : seen) if (entry == key) return;
    std::lock_guard<std::mutex> lk(g_hookMutex);
    EnsureMinHook();
    if (!g_mhInited) return;
    auto before = commandTargets.size();
    RegisterCommands<0>(v);
    if (commandTargets.size() != before) {
        auto status = MH_ApplyQueued();
        Diag("DX12 command targets=%zu status=%d", commandTargets.size(), int(status));
    }
    seen[cursor++ % seen.size()] = key;
}

using ExecuteFn = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
static ExecuteFn executeOriginal = nullptr;
static void STDMETHODCALLTYPE OnSubmit(ID3D12CommandQueue* queue, UINT count, ID3D12CommandList* const* lists) {
    if (!g_inOverlayRender && lists) {
        for (UINT i = 0; i < count; ++i) {
            if (lists[i] && lists[i]->GetType() == D3D12_COMMAND_LIST_TYPE_DIRECT)
                HookDx12CommandListVtable(static_cast<ID3D12GraphicsCommandList*>(lists[i]));
        }
    }
    executeOriginal(queue, count, lists);
}

static HRESULT STDMETHODCALLTYPE HookedCreateGraphicsPSO(
    ID3D12Device* dev, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* pDesc, REFIID riid, void** ppPSO) {
    HRESULT hr = g_origCreateGraphicsPSO(dev, pDesc, riid, ppPSO);
    if (SUCCEEDED(hr) && !g_inOverlayRender && pDesc && ppPSO && *ppPSO) {
        auto* pso = reinterpret_cast<ID3D12PipelineState*>(*ppPSO);
        g_tracker.RegisterDx12Pso(
            pso,
            pDesc->PS.pShaderBytecode, pDesc->PS.BytecodeLength,
            pDesc->VS.pShaderBytecode, pDesc->VS.BytecodeLength);
    }
    return hr;
}

template <typename T>
struct alignas(void*) PsoStreamSubobject {
    D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type;
    T value;
};

// Safely extract PS & VS shader bytecodes from UE4/UE5 D3D12_PIPELINE_STATE_STREAM_DESC!
static void ParsePsoStreamAndRegister(ID3D12PipelineState* pso, const D3D12_PIPELINE_STATE_STREAM_DESC* pDesc) {
    if (!pso || !pDesc || !pDesc->pPipelineStateSubobjectStream || pDesc->SizeInBytes < sizeof(void*)) return;

    const uint8_t* base = reinterpret_cast<const uint8_t*>(pDesc->pPipelineStateSubobjectStream);
    const size_t total = pDesc->SizeInBytes;

    const void* psData = nullptr; size_t psLen = 0;
    const void* vsData = nullptr; size_t vsLen = 0;

    size_t off = 0;
    while (off + sizeof(D3D12_PIPELINE_STATE_SUBOBJECT_TYPE) <= total) {
        auto subType = *reinterpret_cast<const D3D12_PIPELINE_STATE_SUBOBJECT_TYPE*>(base + off);
        size_t step = 0;

        switch (subType) {
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE: step = sizeof(PsoStreamSubobject<ID3D12RootSignature*>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS: {
            step = sizeof(PsoStreamSubobject<D3D12_SHADER_BYTECODE>);
            if (off + step <= total) {
                const auto* item = reinterpret_cast<const PsoStreamSubobject<D3D12_SHADER_BYTECODE>*>(base + off);
                vsData = item->value.pShaderBytecode;
                vsLen = item->value.BytecodeLength;
            }
            break;
        }
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS: {
            step = sizeof(PsoStreamSubobject<D3D12_SHADER_BYTECODE>);
            if (off + step <= total) {
                const auto* item = reinterpret_cast<const PsoStreamSubobject<D3D12_SHADER_BYTECODE>*>(base + off);
                psData = item->value.pShaderBytecode;
                psLen = item->value.BytecodeLength;
            }
            break;
        }
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DS:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_HS:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS:
            step = sizeof(PsoStreamSubobject<D3D12_SHADER_BYTECODE>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_STREAM_OUTPUT: step = sizeof(PsoStreamSubobject<D3D12_STREAM_OUTPUT_DESC>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND: step = sizeof(PsoStreamSubobject<D3D12_BLEND_DESC>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK: step = sizeof(PsoStreamSubobject<UINT>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER: step = sizeof(PsoStreamSubobject<D3D12_RASTERIZER_DESC>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL: step = sizeof(PsoStreamSubobject<D3D12_DEPTH_STENCIL_DESC>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_INPUT_LAYOUT: step = sizeof(PsoStreamSubobject<D3D12_INPUT_LAYOUT_DESC>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_IB_STRIP_CUT_VALUE: step = sizeof(PsoStreamSubobject<D3D12_INDEX_BUFFER_STRIP_CUT_VALUE>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY: step = sizeof(PsoStreamSubobject<D3D12_PRIMITIVE_TOPOLOGY_TYPE>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS: step = sizeof(PsoStreamSubobject<D3D12_RT_FORMAT_ARRAY>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT: step = sizeof(PsoStreamSubobject<DXGI_FORMAT>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC: step = sizeof(PsoStreamSubobject<DXGI_SAMPLE_DESC>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_NODE_MASK: step = sizeof(PsoStreamSubobject<UINT>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CACHED_PSO: step = sizeof(PsoStreamSubobject<D3D12_CACHED_PIPELINE_STATE>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_FLAGS: step = sizeof(PsoStreamSubobject<D3D12_PIPELINE_STATE_FLAGS>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1: step = sizeof(PsoStreamSubobject<D3D12_DEPTH_STENCIL_DESC1>); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VIEW_INSTANCING: step = sizeof(PsoStreamSubobject<D3D12_VIEW_INSTANCING_DESC>); break;
        default:
            step = 0; break;
        }

        if (step == 0 || off + step > total) break;
        off += step;
    }

    if (psData || vsData) {
        g_tracker.RegisterDx12Pso(pso, psData, psLen, vsData, vsLen);
    }
}

static HRESULT STDMETHODCALLTYPE HookedCreatePipelineStateStream(
    ID3D12Device2* dev, const D3D12_PIPELINE_STATE_STREAM_DESC* pDesc, REFIID riid, void** ppPSO) {
    HRESULT hr = g_origCreatePipelineStateStream(dev, pDesc, riid, ppPSO);
    if (SUCCEEDED(hr) && !g_inOverlayRender && pDesc && ppPSO && *ppPSO) {
        ParsePsoStreamAndRegister(reinterpret_cast<ID3D12PipelineState*>(*ppPSO), pDesc);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE HookedCreateCommandList(
    ID3D12Device* dev, UINT nodeMask, D3D12_COMMAND_LIST_TYPE type,
    ID3D12CommandAllocator* alloc, ID3D12PipelineState* initState, REFIID riid, void** ppCmdList) {
    HRESULT hr = g_origCreateCommandList(dev, nodeMask, type, alloc, initState, riid, ppCmdList);
    if (SUCCEEDED(hr) && !g_inOverlayRender && type == D3D12_COMMAND_LIST_TYPE_DIRECT && ppCmdList && *ppCmdList) {
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> gcl;
        if (SUCCEEDED(reinterpret_cast<IUnknown*>(*ppCmdList)->QueryInterface(IID_PPV_ARGS(&gcl))) && gcl) {
            HookDx12CommandListVtable(gcl.Get());
        }
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE HookedCreateCommandList1(
    ID3D12Device4* dev, UINT nodeMask, D3D12_COMMAND_LIST_TYPE type,
    D3D12_COMMAND_LIST_FLAGS flags, REFIID riid, void** ppCmdList) {
    HRESULT hr = g_origCreateCommandList1(dev, nodeMask, type, flags, riid, ppCmdList);
    if (SUCCEEDED(hr) && !g_inOverlayRender && type == D3D12_COMMAND_LIST_TYPE_DIRECT && ppCmdList && *ppCmdList) {
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> gcl;
        if (SUCCEEDED(reinterpret_cast<IUnknown*>(*ppCmdList)->QueryInterface(IID_PPV_ARGS(&gcl))) && gcl) {
            HookDx12CommandListVtable(gcl.Get());
        }
    }
    return hr;
}

static void HookDx12Device(ID3D12Device* dev) {
    if (!dev) return;
    std::lock_guard<std::mutex> lk(g_hookMutex);
    if (g_dx12DeviceHooked) return;
    EnsureMinHook();
    if (!g_mhInited) return;

    void** v = *reinterpret_cast<void***>(dev);
    if (!v) return;
    if (MH_CreateHook(v[10], reinterpret_cast<void*>(&HookedCreateGraphicsPSO), reinterpret_cast<void**>(&g_origCreateGraphicsPSO)) == MH_OK) MH_EnableHook(v[10]);
    if (MH_CreateHook(v[12], reinterpret_cast<void*>(&HookedCreateCommandList), reinterpret_cast<void**>(&g_origCreateCommandList)) == MH_OK) MH_EnableHook(v[12]);

    Microsoft::WRL::ComPtr<ID3D12Device2> dev2;
    if (SUCCEEDED(dev->QueryInterface(IID_PPV_ARGS(&dev2))) && dev2) {
        void** v2 = *reinterpret_cast<void***>(dev2.Get());
        if (v2 && MH_CreateHook(v2[47], reinterpret_cast<void*>(&HookedCreatePipelineStateStream), reinterpret_cast<void**>(&g_origCreatePipelineStateStream)) == MH_OK) {
            MH_EnableHook(v2[47]);
        }
    }

    Microsoft::WRL::ComPtr<ID3D12Device4> dev4;
    if (SUCCEEDED(dev->QueryInterface(IID_PPV_ARGS(&dev4))) && dev4) {
        void** v4 = *reinterpret_cast<void***>(dev4.Get());
        if (v4 && MH_CreateHook(v4[51], reinterpret_cast<void*>(&HookedCreateCommandList1), reinterpret_cast<void**>(&g_origCreateCommandList1)) == MH_OK) {
            MH_EnableHook(v4[51]);
        }
    }

    Diag("device graphics=%d stream=%d list=%d list1=%d", !!g_origCreateGraphicsPSO, !!g_origCreatePipelineStateStream,
        !!g_origCreateCommandList, !!g_origCreateCommandList1);
    g_dx12DeviceHooked = true;
}

static HRESULT WINAPI HookedD3D12CreateDevice(IUnknown* pAdapter, D3D_FEATURE_LEVEL minLvl, REFIID riid, void** ppDevice) {
    HRESULT hr = g_origD3D12CreateDevice(pAdapter, minLvl, riid, ppDevice);
    if (SUCCEEDED(hr) && ppDevice && *ppDevice) {
        Microsoft::WRL::ComPtr<ID3D12Device> dev;
        if (SUCCEEDED(reinterpret_cast<IUnknown*>(*ppDevice)->QueryInterface(IID_PPV_ARGS(&dev))) && dev) {
            HookDx12Device(dev.Get());
        }
    }
    return hr;
}

static void TryHookD3D12CreateDevice() {
    std::lock_guard<std::mutex> lk(g_hookMutex);
    if (g_dx12CreateHooked) return;
    HMODULE hD3D12 = GetModuleHandleW(L"d3d12.dll");
    if (!hD3D12) return;
    void* fn = reinterpret_cast<void*>(GetProcAddress(hD3D12, "D3D12CreateDevice"));
    if (!fn) return;
    EnsureMinHook();
    if (!g_mhInited) return;
    if (MH_CreateHook(fn, reinterpret_cast<void*>(&HookedD3D12CreateDevice), reinterpret_cast<void**>(&g_origD3D12CreateDevice)) == MH_OK) {
        MH_EnableHook(fn);
        g_dx12CreateHooked = true;
    }
}

// ==================== Window Input Hook ====================
static LRESULT CALLBACK HookedWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KEYDOWN) {
        if (wParam == (WPARAM)g_ui.toggleVk) {
            g_panelOpen = !g_panelOpen;
            return 0;
        }
        if (wParam == VK_NUMPAD1) { g_tracker.StepPrev(); return 0; }
        if (wParam == VK_NUMPAD2) { g_tracker.StepNext(); return 0; }
        if (wParam == VK_NUMPAD0) { g_tracker.ToggleCompareOriginal(); return 0; }
    }
    if (g_panelOpen && g_imguiInited) {
        if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) return 1;
        ImGuiIO& io = ImGui::GetIO();
        if (io.WantCaptureMouse || io.WantCaptureKeyboard) return 1;
    }
    return CallWindowProcW(g_origWndProc, hWnd, msg, wParam, lParam);
}

static void CreateRenderTarget(IDXGISwapChain* sc) {
    Microsoft::WRL::ComPtr<ID3D11Texture2D> bb;
    if (SUCCEEDED(sc->GetBuffer(0, IID_PPV_ARGS(&bb))) && bb && g_device) {
        g_device->CreateRenderTargetView(bb.Get(), nullptr, &g_rtv);
    }
}

static HRESULT STDMETHODCALLTYPE HookedResizeBuffers(
    IDXGISwapChain* sc, UINT BufferCount, UINT Width, UINT Height, DXGI_FORMAT NewFormat, UINT SwapChainFlags) {
    if (g_isDx12) {
        g_dx12Backend.OnBeforeResizeBuffers();
    } else {
        g_rtv.Reset();
        g_blur.ReleaseTargets();
    }
    return g_origResizeBuffers(sc, BufferCount, Width, Height, NewFormat, SwapChainFlags);
}

static HRESULT STDMETHODCALLTYPE HookedPresent(IDXGISwapChain* sc, UINT SyncInterval, UINT Flags) {
    EnsureStoreLoaded();

    ULONGLONG now = GetTickCount64();
    float dt = (g_lastFrameTick > 0 && now > g_lastFrameTick) ? ((now - g_lastFrameTick) / 1000.0f) : 0.016f;
    g_lastFrameTick = now;
    g_tracker.OnEndFrame(dt);
    static ULONGLONG sampleTick = 0;
    if (now - sampleTick > 1500) {
        sampleTick = now;
        auto stats = g_tracker.GetStats();
        Diag("api=%s registered=%u set=%u draws=%u frame=%u skipped=%u PS=%zu VS=%zu IB=%zu hunt=%s saved=%zu panel=%d",
            g_isDx12 ? "DX12" : "DX11", g_tracker.dx12PsoRegistered.load(), g_tracker.dx12SetPsoCalls.load(),
            g_tracker.dx12DrawCalls.load(), stats.drawCalls, stats.skippedDraws, stats.psCount, stats.vsCount, stats.ibCount,
            g_tracker.GetCurrentHash().c_str(), g_store.profile.hidden_rules.size(), int(g_panelOpen));
    }

    if (g_isDx12) {
        if (!g_imguiInited && sc && g_dx12Queue) {
            DXGI_SWAP_CHAIN_DESC sd = {};
            if (SUCCEEDED(sc->GetDesc(&sd)) && sd.OutputWindow && IsWindow(sd.OutputWindow)) {
                g_gameHwnd = sd.OutputWindow;
                g_inOverlayRender = true;
                bool ok = g_dx12Backend.Init(sc, g_dx12Queue.Get(), g_gameHwnd);
                g_inOverlayRender = false;
                if (ok) {
                    HookDx12CommandListVtable(g_dx12Backend.GetCommandList());
                    g_origWndProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_gameHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(HookedWndProc)));
                    g_imguiInited = true;
                }
            }
        }
        if (g_imguiInited && (g_panelOpen || g_tracker.showMiniFpsHud)) {
            BackendCaps caps;
            caps.apiTag = "DX12";
            caps.isUnreal = g_store.IsUnrealGame();
            caps.supportsWireframe = false;
            caps.supportsStereo3d = false;

            g_inOverlayRender = true;
            g_dx12Backend.RenderFrame(sc, g_store, g_tracker, caps, g_ui, g_panelOpen);
            g_inOverlayRender = false;
        }
        return g_origPresent(sc, SyncInterval, Flags);
    }

    // DX11 Present path
    if (!g_imguiInited && sc) {
        if (SUCCEEDED(sc->GetDevice(IID_PPV_ARGS(&g_device))) && g_device) {
            g_device->GetImmediateContext(&g_ctx);
            HookDeviceAndContext(g_device.Get(), g_ctx.Get());

            D3D11_RASTERIZER_DESC rsd = {};
            rsd.FillMode = D3D11_FILL_WIREFRAME;
            rsd.CullMode = D3D11_CULL_NONE;
            rsd.DepthClipEnable = TRUE;
            g_device->CreateRasterizerState(&rsd, &g_wireframeRs);

            DXGI_SWAP_CHAIN_DESC sd = {};
            if (SUCCEEDED(sc->GetDesc(&sd)) && sd.OutputWindow && IsWindow(sd.OutputWindow)) {
                g_gameHwnd = sd.OutputWindow;
                CreateRenderTarget(sc);
                g_blur.Init(g_device.Get());

                IMGUI_CHECKVERSION();
                ImGui::CreateContext();
                ImGuiIO& io = ImGui::GetIO();
                io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
                io.IniFilename = nullptr;

                const char* yahei = "C:\\Windows\\Fonts\\msyh.ttc";
                if (GetFileAttributesA(yahei) != INVALID_FILE_ATTRIBUTES) {
                    io.Fonts->AddFontFromFileTTF(yahei, 15.5f, nullptr, io.Fonts->GetGlyphRangesChineseFull());
                }

                ImGui_ImplWin32_Init(g_gameHwnd);
                ImGui_ImplDX11_Init(g_device.Get(), g_ctx.Get());
                g_origWndProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_gameHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(HookedWndProc)));
                g_imguiInited = true;
            }
        }
    }

    if (g_imguiInited && (g_panelOpen || g_tracker.showMiniFpsHud) && g_device && g_ctx) {
        g_inOverlayRender = true;
        if (!g_rtv) CreateRenderTarget(sc);
        Microsoft::WRL::ComPtr<ID3D11Texture2D> bb;
        uint64_t blurTexId = 0;
        float sw = 1280.0f, sh = 720.0f;

        if (SUCCEEDED(sc->GetBuffer(0, IID_PPV_ARGS(&bb))) && bb) {
            D3D11_TEXTURE2D_DESC d = {};
            bb->GetDesc(&d);
            sw = (float)d.Width;
            sh = (float)d.Height;
            if (g_panelOpen) {
                ID3D11ShaderResourceView* blurSrv = g_blur.RenderBlur(g_device.Get(), g_ctx.Get(), bb.Get(), g_store.profile.glass_blur);
                blurTexId = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(blurSrv));
            }
        }

        BackendCaps caps;
        caps.apiTag = "DX11";
        caps.isUnreal = g_store.IsUnrealGame();
        caps.supportsWireframe = true;
        caps.supportsStereo3d = true;

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        g_ui.RenderMiniHud(g_tracker);
        if (g_panelOpen) {
            g_ui.Render(g_store, g_tracker, caps, blurTexId, sw, sh, g_panelOpen);
        }

        ImGui::Render();
        if (g_rtv) {
            ID3D11RenderTargetView* rtvs[1] = { g_rtv.Get() };
            g_ctx->OMSetRenderTargets(1, rtvs, nullptr);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        }
        g_inOverlayRender = false;
    }

    return g_origPresent(sc, SyncInterval, Flags);
}

static void HookSwapChainInstance(IDXGISwapChain* sc, IUnknown* pDevice) {
    if (!sc) return;

    if (pDevice) {
        Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue;
        if (SUCCEEDED(pDevice->QueryInterface(IID_PPV_ARGS(&queue))) && queue) {
            if (!executeOriginal) {
                void* fn = (*reinterpret_cast<void***>(queue.Get()))[10];
                if (MH_CreateHook(fn, reinterpret_cast<void*>(&OnSubmit), reinterpret_cast<void**>(&executeOriginal)) == MH_OK) MH_EnableHook(fn);
            }
            g_dx12Queue = queue;
            g_isDx12 = true;
            g_tracker.isDx12Backend = true;
            Microsoft::WRL::ComPtr<ID3D12Device> d12;
            if (SUCCEEDED(queue->GetDevice(IID_PPV_ARGS(&d12))) && d12) {
                HookDx12Device(d12.Get());
            }
        } else {
            Microsoft::WRL::ComPtr<ID3D11Device> d11;
            if (SUCCEEDED(pDevice->QueryInterface(IID_PPV_ARGS(&d11))) && d11) {
                Microsoft::WRL::ComPtr<ID3D11DeviceContext> ctx11;
                d11->GetImmediateContext(&ctx11);
                HookDeviceAndContext(d11.Get(), ctx11.Get());
            }
        }
    }

    std::lock_guard<std::mutex> lk(g_hookMutex);
    if (g_swapChainHooked) return;
    EnsureMinHook();
    if (!g_mhInited) return;

    void** vtable = *reinterpret_cast<void***>(sc);
    if (!vtable) return;
    void* presentAddr = vtable[8];
    void* resizeAddr = vtable[13];

    if (MH_CreateHook(presentAddr, reinterpret_cast<void*>(&HookedPresent), reinterpret_cast<void**>(&g_origPresent)) == MH_OK) {
        MH_CreateHook(resizeAddr, reinterpret_cast<void*>(&HookedResizeBuffers), reinterpret_cast<void**>(&g_origResizeBuffers));
        MH_EnableHook(presentAddr);
        MH_EnableHook(resizeAddr);
        g_swapChainHooked = true;
    }
}

static HRESULT STDMETHODCALLTYPE HookedCreateSwapChain(
    IDXGIFactory* factory, IUnknown* pDevice, DXGI_SWAP_CHAIN_DESC* pDesc, IDXGISwapChain** ppSwapChain) {
    HRESULT hr = g_origCreateSwapChain(factory, pDevice, pDesc, ppSwapChain);
    if (SUCCEEDED(hr) && ppSwapChain && *ppSwapChain) {
        HookSwapChainInstance(*ppSwapChain, pDevice);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE HookedCreateSwapChainForHwnd(
    IDXGIFactory2* factory, IUnknown* pDevice, HWND hWnd,
    const DXGI_SWAP_CHAIN_DESC1* pDesc, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* pFsDesc,
    IDXGIOutput* pRestrict, IDXGISwapChain1** ppSwapChain) {
    HRESULT hr = g_origCreateSwapChainForHwnd(factory, pDevice, hWnd, pDesc, pFsDesc, pRestrict, ppSwapChain);
    if (SUCCEEDED(hr) && ppSwapChain && *ppSwapChain) {
        HookSwapChainInstance(*ppSwapChain, pDevice);
    }
    return hr;
}

static void HookFactoryInstance(IUnknown* factoryUnk) {
    if (!factoryUnk) return;
    DiagInit(GetSelfDir());
    TryHookD3D12CreateDevice();

    std::lock_guard<std::mutex> lk(g_hookMutex);
    if (g_factoryHooked) return;
    EnsureMinHook();
    if (!g_mhInited) return;

    Microsoft::WRL::ComPtr<IDXGIFactory> factory;
    if (SUCCEEDED(factoryUnk->QueryInterface(IID_PPV_ARGS(&factory))) && factory) {
        void** fVtable = *reinterpret_cast<void***>(factory.Get());
        if (fVtable && MH_CreateHook(fVtable[10], reinterpret_cast<void*>(&HookedCreateSwapChain), reinterpret_cast<void**>(&g_origCreateSwapChain)) == MH_OK) {
            MH_EnableHook(fVtable[10]);
            g_factoryHooked = true;
        }
    }

    Microsoft::WRL::ComPtr<IDXGIFactory2> factory2;
    if (SUCCEEDED(factoryUnk->QueryInterface(IID_PPV_ARGS(&factory2))) && factory2) {
        void** f2Vtable = *reinterpret_cast<void***>(factory2.Get());
        if (f2Vtable && MH_CreateHook(f2Vtable[15], reinterpret_cast<void*>(&HookedCreateSwapChainForHwnd), reinterpret_cast<void**>(&g_origCreateSwapChainForHwnd)) == MH_OK) {
            MH_EnableHook(f2Vtable[15]);
        }
    }
}

static void HookFactoryFromDevice(ID3D11Device* dev) {
    if (!dev) return;
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDev;
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    Microsoft::WRL::ComPtr<IDXGIFactory> factory;
    if (FAILED(dev->QueryInterface(IID_PPV_ARGS(&dxgiDev))) || !dxgiDev) return;
    if (FAILED(dxgiDev->GetAdapter(&adapter)) || !adapter) return;
    if (FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))) || !factory) return;
    HookFactoryInstance(factory.Get());
}

// ==================== Exported D3D11 Proxy Functions ====================
extern "C" HRESULT WINAPI Proxy_D3D11CreateDevice(
    IDXGIAdapter* pAdapter, D3D_DRIVER_TYPE DriverType, HMODULE Software, UINT Flags,
    const D3D_FEATURE_LEVEL* pFeatureLevels, UINT FeatureLevels, UINT SDKVersion,
    ID3D11Device** ppDevice, D3D_FEATURE_LEVEL* pFeatureLevel, ID3D11DeviceContext** ppImmediateContext) {
    EnsureRealD3D11();
    if (!g_origCreateDevice) return E_FAIL;
    HRESULT hr = g_origCreateDevice(pAdapter, DriverType, Software, Flags, pFeatureLevels, FeatureLevels, SDKVersion, ppDevice, pFeatureLevel, ppImmediateContext);
    if (SUCCEEDED(hr) && ppDevice && *ppDevice) {
        HookDeviceAndContext(*ppDevice, ppImmediateContext ? *ppImmediateContext : nullptr);
        HookFactoryFromDevice(*ppDevice);
    }
    return hr;
}

extern "C" HRESULT WINAPI Proxy_D3D11CreateDeviceAndSwapChain(
    IDXGIAdapter* pAdapter, D3D_DRIVER_TYPE DriverType, HMODULE Software, UINT Flags,
    const D3D_FEATURE_LEVEL* pFeatureLevels, UINT FeatureLevels, UINT SDKVersion,
    const DXGI_SWAP_CHAIN_DESC* pSwapChainDesc, IDXGISwapChain** ppSwapChain,
    ID3D11Device** ppDevice, D3D_FEATURE_LEVEL* pFeatureLevel, ID3D11DeviceContext** ppImmediateContext) {
    EnsureRealD3D11();
    if (!g_origCreateDeviceAndSwapChain) return E_FAIL;
    HRESULT hr = g_origCreateDeviceAndSwapChain(pAdapter, DriverType, Software, Flags, pFeatureLevels, FeatureLevels, SDKVersion, pSwapChainDesc, ppSwapChain, ppDevice, pFeatureLevel, ppImmediateContext);
    if (SUCCEEDED(hr)) {
        if (ppDevice && *ppDevice) HookDeviceAndContext(*ppDevice, ppImmediateContext ? *ppImmediateContext : nullptr);
        if (ppSwapChain && *ppSwapChain) HookSwapChainInstance(*ppSwapChain, ppDevice ? *ppDevice : nullptr);
        else if (ppDevice && *ppDevice) HookFactoryFromDevice(*ppDevice);
    }
    return hr;
}

// ==================== Exported DXGI Proxy Functions ====================
extern "C" HRESULT WINAPI Proxy_CreateDXGIFactory(REFIID riid, void** ppFactory) {
    EnsureRealDXGI();
    if (!g_origCreateDXGIFactory) return E_FAIL;
    HRESULT hr = g_origCreateDXGIFactory(riid, ppFactory);
    if (SUCCEEDED(hr) && ppFactory && *ppFactory) HookFactoryInstance(reinterpret_cast<IUnknown*>(*ppFactory));
    return hr;
}

extern "C" HRESULT WINAPI Proxy_CreateDXGIFactory1(REFIID riid, void** ppFactory) {
    EnsureRealDXGI();
    if (!g_origCreateDXGIFactory1) return E_FAIL;
    HRESULT hr = g_origCreateDXGIFactory1(riid, ppFactory);
    if (SUCCEEDED(hr) && ppFactory && *ppFactory) HookFactoryInstance(reinterpret_cast<IUnknown*>(*ppFactory));
    return hr;
}

extern "C" HRESULT WINAPI Proxy_CreateDXGIFactory2(UINT Flags, REFIID riid, void** ppFactory) {
    EnsureRealDXGI();
    if (!g_origCreateDXGIFactory2) return E_FAIL;
    HRESULT hr = g_origCreateDXGIFactory2(Flags, riid, ppFactory);
    if (SUCCEEDED(hr) && ppFactory && *ppFactory) HookFactoryInstance(reinterpret_cast<IUnknown*>(*ppFactory));
    return hr;
}

extern "C" HRESULT WINAPI Proxy_DXGIGetDebugInterface1(UINT Flags, REFIID riid, void** pDebug) {
    EnsureRealDXGI();
    if (!g_origDXGIGetDebugInterface1) return E_FAIL;
    return g_origDXGIGetDebugInterface1(Flags, riid, pDebug);
}

extern "C" HRESULT WINAPI Proxy_DXGIDeclareAdapterRemovalSupport() {
    EnsureRealDXGI();
    if (!g_origDXGIDeclareAdapterRemovalSupport) return S_OK;
    return g_origDXGIDeclareAdapterRemovalSupport();
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_selfMod = hModule;
        DisableThreadLibraryCalls(hModule);
    } else if (reason == DLL_PROCESS_DETACH) {
        if (g_mhInited) {
            MH_DisableHook(MH_ALL_HOOKS);
            MH_Uninitialize();
        }
        g_dx12Backend.Shutdown();
        g_wireframeRs.Reset();
        g_blur.Shutdown();
    }
    return TRUE;
}
