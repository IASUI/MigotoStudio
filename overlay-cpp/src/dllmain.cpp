#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <string>
#include <mutex>

#include <MinHook.h>
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>

#include "profile_store.h"
#include "glass_blur.h"
#include "overlay_ui.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

using PFN_D3D11CreateDevice = HRESULT(WINAPI*)(
    IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT,
    ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);

using PFN_D3D11CreateDeviceAndSwapChain = HRESULT(WINAPI*)(
    IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT,
    const DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**, ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);

using PFN_CreateSwapChain = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**);
using PFN_CreateSwapChainForHwnd = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**);
using PFN_Present = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using PFN_ResizeBuffers = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);

static HMODULE g_selfMod = nullptr;
static HMODULE g_realD3D11 = nullptr;
static PFN_D3D11CreateDevice g_origCreateDevice = nullptr;
static PFN_D3D11CreateDeviceAndSwapChain g_origCreateDeviceAndSwapChain = nullptr;
static PFN_CreateSwapChain g_origCreateSwapChain = nullptr;
static PFN_CreateSwapChainForHwnd g_origCreateSwapChainForHwnd = nullptr;
static PFN_Present g_origPresent = nullptr;
static PFN_ResizeBuffers g_origResizeBuffers = nullptr;

static std::mutex g_hookMutex;
static bool g_mhInited = false;
static bool g_factoryHooked = false;
static bool g_swapChainHooked = false;
static bool g_storeInited = false;

static HWND g_gameHwnd = nullptr;
static WNDPROC g_origWndProc = nullptr;
static Microsoft::WRL::ComPtr<ID3D11Device> g_device;
static Microsoft::WRL::ComPtr<ID3D11DeviceContext> g_ctx;
static Microsoft::WRL::ComPtr<ID3D11RenderTargetView> g_rtv;

static bool g_imguiInited = false;
static bool g_panelOpen = false;
static ProfileStore g_store;
static GlassBlurRenderer g_blur;
static OverlayUI g_ui;

static void EnsureStoreLoaded() {
    if (g_storeInited || !g_selfMod) return;
    g_storeInited = true;
    wchar_t modPath[MAX_PATH] = {};
    if (GetModuleFileNameW(g_selfMod, modPath, MAX_PATH) > 0) {
        std::wstring p(modPath);
        auto pos = p.find_last_of(L"\\/");
        if (pos != std::wstring::npos) {
            g_store.InitFromModuleDir(p.substr(0, pos));
        }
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

static void EnsureMinHook() {
    if (!g_mhInited) {
        if (MH_Initialize() == MH_OK) {
            g_mhInited = true;
        }
    }
}

static LRESULT CALLBACK HookedWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KEYDOWN && wParam == VK_INSERT) {
        g_panelOpen = !g_panelOpen;
        return 0;
    }
    if (g_panelOpen && g_imguiInited) {
        if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) {
            return 1;
        }
        ImGuiIO& io = ImGui::GetIO();
        if (io.WantCaptureMouse || io.WantCaptureKeyboard) {
            return 1;
        }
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
    g_rtv.Reset();
    g_blur.ReleaseTargets();
    return g_origResizeBuffers(sc, BufferCount, Width, Height, NewFormat, SwapChainFlags);
}

static HRESULT STDMETHODCALLTYPE HookedPresent(IDXGISwapChain* sc, UINT SyncInterval, UINT Flags) {
    EnsureStoreLoaded();

    if (!g_imguiInited && sc) {
        if (SUCCEEDED(sc->GetDevice(IID_PPV_ARGS(&g_device))) && g_device) {
            g_device->GetImmediateContext(&g_ctx);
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
                    io.Fonts->AddFontFromFileTTF(yahei, 16.0f, nullptr, io.Fonts->GetGlyphRangesChineseFull());
                }

                ImGui_ImplWin32_Init(g_gameHwnd);
                ImGui_ImplDX11_Init(g_device.Get(), g_ctx.Get());
                g_origWndProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_gameHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(HookedWndProc)));
                g_imguiInited = true;
            }
        }
    }

    if (g_imguiInited && g_panelOpen && g_device && g_ctx) {
        if (!g_rtv) CreateRenderTarget(sc);
        Microsoft::WRL::ComPtr<ID3D11Texture2D> bb;
        ID3D11ShaderResourceView* blurSrv = nullptr;
        float sw = 1280.0f, sh = 720.0f;

        if (SUCCEEDED(sc->GetBuffer(0, IID_PPV_ARGS(&bb))) && bb) {
            D3D11_TEXTURE2D_DESC d = {};
            bb->GetDesc(&d);
            sw = (float)d.Width;
            sh = (float)d.Height;
            blurSrv = g_blur.RenderBlur(g_device.Get(), g_ctx.Get(), bb.Get(), g_store.profile.glass_blur);
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        g_ui.Render(g_store, blurSrv, sw, sh, g_panelOpen);

        ImGui::Render();
        if (g_rtv) {
            ID3D11RenderTargetView* rtvs[1] = { g_rtv.Get() };
            g_ctx->OMSetRenderTargets(1, rtvs, nullptr);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        }
    }

    return g_origPresent(sc, SyncInterval, Flags);
}

static void HookSwapChainInstance(IDXGISwapChain* sc) {
    if (!sc) return;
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
        HookSwapChainInstance(*ppSwapChain);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE HookedCreateSwapChainForHwnd(
    IDXGIFactory2* factory, IUnknown* pDevice, HWND hWnd,
    const DXGI_SWAP_CHAIN_DESC1* pDesc, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* pFsDesc,
    IDXGIOutput* pRestrict, IDXGISwapChain1** ppSwapChain) {
    HRESULT hr = g_origCreateSwapChainForHwnd(factory, pDevice, hWnd, pDesc, pFsDesc, pRestrict, ppSwapChain);
    if (SUCCEEDED(hr) && ppSwapChain && *ppSwapChain) {
        HookSwapChainInstance(*ppSwapChain);
    }
    return hr;
}

/// Safely hook the real IDXGIFactory obtained from the game's real ID3D11Device (ZERO dummy devices!).
static void HookFactoryFromDevice(ID3D11Device* dev) {
    if (!dev) return;
    std::lock_guard<std::mutex> lk(g_hookMutex);
    if (g_factoryHooked) return;
    EnsureMinHook();
    if (!g_mhInited) return;

    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDev;
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    Microsoft::WRL::ComPtr<IDXGIFactory> factory;
    if (FAILED(dev->QueryInterface(IID_PPV_ARGS(&dxgiDev))) || !dxgiDev) return;
    if (FAILED(dxgiDev->GetAdapter(&adapter)) || !adapter) return;
    if (FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))) || !factory) return;

    void** fVtable = *reinterpret_cast<void***>(factory.Get());
    if (fVtable && MH_CreateHook(fVtable[10], reinterpret_cast<void*>(&HookedCreateSwapChain), reinterpret_cast<void**>(&g_origCreateSwapChain)) == MH_OK) {
        MH_EnableHook(fVtable[10]);
        g_factoryHooked = true;
    }

    Microsoft::WRL::ComPtr<IDXGIFactory2> factory2;
    if (SUCCEEDED(factory.As(&factory2)) && factory2) {
        void** f2Vtable = *reinterpret_cast<void***>(factory2.Get());
        if (f2Vtable && MH_CreateHook(f2Vtable[15], reinterpret_cast<void*>(&HookedCreateSwapChainForHwnd), reinterpret_cast<void**>(&g_origCreateSwapChainForHwnd)) == MH_OK) {
            MH_EnableHook(f2Vtable[15]);
        }
    }
}

extern "C" HRESULT WINAPI Proxy_D3D11CreateDevice(
    IDXGIAdapter* pAdapter, D3D_DRIVER_TYPE DriverType, HMODULE Software, UINT Flags,
    const D3D_FEATURE_LEVEL* pFeatureLevels, UINT FeatureLevels, UINT SDKVersion,
    ID3D11Device** ppDevice, D3D_FEATURE_LEVEL* pFeatureLevel, ID3D11DeviceContext** ppImmediateContext) {
    EnsureRealD3D11();
    if (!g_origCreateDevice) return E_FAIL;
    HRESULT hr = g_origCreateDevice(pAdapter, DriverType, Software, Flags, pFeatureLevels, FeatureLevels, SDKVersion, ppDevice, pFeatureLevel, ppImmediateContext);
    if (SUCCEEDED(hr) && ppDevice && *ppDevice) {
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
        if (ppSwapChain && *ppSwapChain) {
            HookSwapChainInstance(*ppSwapChain);
        } else if (ppDevice && *ppDevice) {
            HookFactoryFromDevice(*ppDevice);
        }
    }
    return hr;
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
        g_blur.Shutdown();
    }
    return TRUE;
}
