// FO76 Neural Render - shared declarations
#pragma once

#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <string>

#define NR_VERSION "0.1.1"

namespace nr {

struct Config {
    bool        enabled              = true;
    std::wstring chainLoad;                 // optional DLL to use instead of system d3d11.dll
    bool        streamline           = true;
    bool        probeNeuralRendering = true; // ask Streamline whether DLSS 5 (NR) is available
    int         captureKey           = VK_F9;
    unsigned    autoCaptureFrame     = 0;    // 0 = off; otherwise capture this frame number automatically
    bool        verboseLog           = false;
};

// Paths
const std::wstring& GameDir();   // folder containing our d3d11.dll (Fallout76.exe folder)
const std::wstring& AddonDir();  // GameDir()\FO76NeuralRender
const std::wstring& LogDir();    // AddonDir()\logs

const Config& Cfg();
void LoadConfig();

// Logging
void LogInit();
void Log(const char* fmt, ...);

// Hooks (hooks.cpp)
void OnDeviceCreated(ID3D11Device* dev, ID3D11DeviceContext* ctx, IDXGISwapChain* sc);
void VerifyHooks();

// Diagnostics (diag.cpp)
namespace diag {
void OnPresent(IDXGISwapChain* sc);
void OnResize(UINT w, UINT h, DXGI_FORMAT fmt);
void OnSetRenderTargets(ID3D11DeviceContext* ctx, UINT n, ID3D11RenderTargetView* const* rtvs,
                        ID3D11DepthStencilView* dsv);
void OnDraw(ID3D11DeviceContext* ctx, int kind);   // kind: index into kDrawKinds
void OnDispatch(ID3D11DeviceContext* ctx);
void SetImmediateContext(ID3D11DeviceContext* ctx);
}

// Streamline bridge (sl_bridge.cpp, or stubs when built without the SDK)
namespace sl_bridge {
bool PreDeviceInit();                 // must run before the game's D3D11 device exists
void OnDevice(ID3D11Device* dev);
}

} // namespace nr
