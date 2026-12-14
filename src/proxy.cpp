// d3d11.dll proxy.
// We load as d3d11.dll (never dxgi.dll), so xScal / ZFE / SFE keep their dxgi.dll slot.
// The real d3d11.dll comes from System32, or from [General] ChainLoad if set.
#include "common.h"
#include <d3d11on12.h>
#include <mutex>
#include "forward_table.inc"

extern "C" void* g_forward[NR_FORWARD_COUNT] = {};

namespace {

HMODULE g_real = nullptr;
PFN_D3D11_CREATE_DEVICE                 g_createDevice     = nullptr;
PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN  g_createDeviceSc   = nullptr;
PFN_D3D11ON12_CREATE_DEVICE             g_create11On12     = nullptr;
std::once_flag g_initOnce;

// Called from DllMain: only loads the real DLL and resolves exports.
void LoadReal() {
    nr::LoadConfig();
    if (!nr::Cfg().chainLoad.empty()) {
        std::wstring chain = nr::Cfg().chainLoad;
        if (chain.find(L':') == std::wstring::npos) chain = nr::GameDir() + L"\\" + chain;
        g_real = LoadLibraryW(chain.c_str());
    }
    if (!g_real) {
        wchar_t sys[MAX_PATH] = {};
        GetSystemDirectoryW(sys, MAX_PATH);
        g_real = LoadLibraryW((std::wstring(sys) + L"\\d3d11.dll").c_str());
    }
    if (!g_real) return;
    for (int i = 0; i < NR_FORWARD_COUNT; ++i)
        g_forward[i] = reinterpret_cast<void*>(GetProcAddress(g_real, kForwardNames[i]));
    g_createDevice   = reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(g_real, "D3D11CreateDevice"));
    g_createDeviceSc = reinterpret_cast<PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN>(GetProcAddress(g_real, "D3D11CreateDeviceAndSwapChain"));
    g_create11On12   = reinterpret_cast<PFN_D3D11ON12_CREATE_DEVICE>(GetProcAddress(g_real, "D3D11On12CreateDevice"));
}

// Runs on the first real call, outside the loader lock.
void LateInit() {
    std::call_once(g_initOnce, [] {
        nr::LogInit();
        nr::Log("FO76 Neural Render %s", NR_VERSION);
        nr::Log("Game folder: %ls", nr::GameDir().c_str());
        nr::Log("Real d3d11: %s%ls", g_real ? "" : "FAILED TO LOAD ",
                nr::Cfg().chainLoad.empty() ? L"System32\\d3d11.dll" : nr::Cfg().chainLoad.c_str());
        HMODULE dxgi = GetModuleHandleW(L"dxgi.dll");
        if (dxgi) {
            wchar_t p[MAX_PATH] = {};
            GetModuleFileNameW(dxgi, p, MAX_PATH);
            nr::Log("dxgi.dll in use: %ls (left untouched)", p);
        }
        if (!nr::Cfg().enabled) { nr::Log("Disabled in ini: passing everything through."); return; }
        if (nr::Cfg().streamline) nr::sl_bridge::PreDeviceInit();
    });
}

} // namespace

namespace nr { HMODULE RealD3D11() { return g_real; } }
namespace nr { PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN RealCreateDeviceAndSwapChain() { return g_createDeviceSc; } }

extern "C" HRESULT WINAPI Proxy_D3D11CreateDevice(
    IDXGIAdapter* adapter, D3D_DRIVER_TYPE type, HMODULE software, UINT flags,
    const D3D_FEATURE_LEVEL* levels, UINT numLevels, UINT sdk,
    ID3D11Device** ppDevice, D3D_FEATURE_LEVEL* pLevel, ID3D11DeviceContext** ppCtx)
{
    LateInit();
    if (!g_createDevice) return E_FAIL;
    HRESULT hr = g_createDevice(adapter, type, software, flags, levels, numLevels, sdk, ppDevice, pLevel, ppCtx);
    if (SUCCEEDED(hr) && nr::Cfg().enabled && ppDevice && *ppDevice)
        nr::OnDeviceCreated(*ppDevice, ppCtx ? *ppCtx : nullptr, nullptr);
    return hr;
}

extern "C" HRESULT WINAPI Proxy_D3D11CreateDeviceAndSwapChain(
    IDXGIAdapter* adapter, D3D_DRIVER_TYPE type, HMODULE software, UINT flags,
    const D3D_FEATURE_LEVEL* levels, UINT numLevels, UINT sdk,
    const DXGI_SWAP_CHAIN_DESC* scDesc, IDXGISwapChain** ppSc,
    ID3D11Device** ppDevice, D3D_FEATURE_LEVEL* pLevel, ID3D11DeviceContext** ppCtx)
{
    LateInit();
    if (!g_createDeviceSc) return E_FAIL;
    HRESULT hr = g_createDeviceSc(adapter, type, software, flags, levels, numLevels, sdk,
                                  scDesc, ppSc, ppDevice, pLevel, ppCtx);
    if (SUCCEEDED(hr) && nr::Cfg().enabled && ppDevice && *ppDevice)
        nr::OnDeviceCreated(*ppDevice, ppCtx ? *ppCtx : nullptr, ppSc ? *ppSc : nullptr);
    return hr;
}

extern "C" HRESULT WINAPI Proxy_D3D11On12CreateDevice(
    IUnknown* dev12, UINT flags, const D3D_FEATURE_LEVEL* levels, UINT numLevels,
    IUnknown* const* queues, UINT numQueues, UINT nodeMask,
    ID3D11Device** ppDevice, ID3D11DeviceContext** ppCtx, D3D_FEATURE_LEVEL* pLevel)
{
    LateInit();
    if (!g_create11On12) return E_FAIL;
    return g_create11On12(dev12, flags, levels, numLevels, queues, numQueues, nodeMask, ppDevice, ppCtx, pLevel);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        LoadReal();
    }
    return TRUE;
}
