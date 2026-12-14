// Vtable hooks on the D3D11 immediate context and the swap chain.
// Each slot is patched once and the previous pointer is kept, so hooks that
// xScal, ZFE or ReShade place on the same slots keep working (they chain).
// Nothing in the game's own code or memory is patched.
#include "common.h"
#include <atomic>

namespace nr {
PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN RealCreateDeviceAndSwapChain();
}

namespace {

// IDXGISwapChain vtable slots
constexpr int kPresent       = 8;
constexpr int kResizeBuffers = 13;
// ID3D11DeviceContext vtable slots
constexpr int kDrawIndexed          = 12;
constexpr int kDraw                 = 13;
constexpr int kDrawIndexedInstanced = 20;
constexpr int kDrawInstanced        = 21;
constexpr int kOMSetRenderTargets   = 33;

using PresentFn      = HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using ResizeFn       = HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using DrawIndexedFn  = void (STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, INT);
using DrawFn         = void (STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT);
using DrawIdxInstFn  = void (STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT, INT, UINT);
using DrawInstFn     = void (STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT, UINT);
using OMSetRTFn      = void (STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, ID3D11RenderTargetView* const*, ID3D11DepthStencilView*);

PresentFn     o_Present = nullptr;
ResizeFn      o_Resize = nullptr;
DrawIndexedFn o_DrawIndexed = nullptr;
DrawFn        o_Draw = nullptr;
DrawIdxInstFn o_DrawIdxInst = nullptr;
DrawInstFn    o_DrawInst = nullptr;
OMSetRTFn     o_OMSetRT = nullptr;

std::atomic<bool> g_ctxHooked{false}, g_scHooked{false}, g_slDone{false};

void* Patch(void* obj, int index, void* hook) {
    void** vt = *reinterpret_cast<void***>(obj);
    void* orig = vt[index];
    if (orig == hook) return nullptr;
    DWORD old;
    VirtualProtect(&vt[index], sizeof(void*), PAGE_EXECUTE_READWRITE, &old);
    vt[index] = hook;
    VirtualProtect(&vt[index], sizeof(void*), old, &old);
    FlushInstructionCache(GetCurrentProcess(), &vt[index], sizeof(void*));
    return orig;
}

HRESULT STDMETHODCALLTYPE H_Present(IDXGISwapChain* sc, UINT sync, UINT flags) {
    if (!(flags & DXGI_PRESENT_TEST)) nr::diag::OnPresent(sc);
    return o_Present(sc, sync, flags);
}
HRESULT STDMETHODCALLTYPE H_Resize(IDXGISwapChain* sc, UINT count, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags) {
    HRESULT hr = o_Resize(sc, count, w, h, fmt, flags);
    if (SUCCEEDED(hr)) nr::diag::OnResize(w, h, fmt);
    return hr;
}
void STDMETHODCALLTYPE H_DrawIndexed(ID3D11DeviceContext* c, UINT n, UINT s, INT b) {
    nr::diag::OnDraw(c); o_DrawIndexed(c, n, s, b);
}
void STDMETHODCALLTYPE H_Draw(ID3D11DeviceContext* c, UINT n, UINT s) {
    nr::diag::OnDraw(c); o_Draw(c, n, s);
}
void STDMETHODCALLTYPE H_DrawIdxInst(ID3D11DeviceContext* c, UINT a, UINT b, UINT d, INT e, UINT f) {
    nr::diag::OnDraw(c); o_DrawIdxInst(c, a, b, d, e, f);
}
void STDMETHODCALLTYPE H_DrawInst(ID3D11DeviceContext* c, UINT a, UINT b, UINT d, UINT e) {
    nr::diag::OnDraw(c); o_DrawInst(c, a, b, d, e);
}
void STDMETHODCALLTYPE H_OMSetRT(ID3D11DeviceContext* c, UINT n, ID3D11RenderTargetView* const* rtv, ID3D11DepthStencilView* dsv) {
    nr::diag::OnSetRenderTargets(c, n, rtv, dsv);
    o_OMSetRT(c, n, rtv, dsv);
}

void HookSwapChain(IDXGISwapChain* sc) {
    if (g_scHooked.exchange(true)) return;
    o_Present = reinterpret_cast<PresentFn>(Patch(sc, kPresent, reinterpret_cast<void*>(&H_Present)));
    o_Resize  = reinterpret_cast<ResizeFn>(Patch(sc, kResizeBuffers, reinterpret_cast<void*>(&H_Resize)));
    nr::Log("Swap chain hooked (vtable %p)", *reinterpret_cast<void**>(sc));
}

// The game may create its swap chain through DXGI (xScal's dxgi.dll) rather than
// D3D11CreateDeviceAndSwapChain. A throwaway swap chain shares the same vtable,
// so hooking it covers the game's one too.
void HookSwapChainViaDummy() {
    auto create = nr::RealCreateDeviceAndSwapChain();
    if (!create) return;
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"FO76NR_Dummy";
    RegisterClassExW(&wc);
    HWND wnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64,
                               nullptr, nullptr, wc.hInstance, nullptr);
    DXGI_SWAP_CHAIN_DESC d{};
    d.BufferCount = 1;
    d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.OutputWindow = wnd;
    d.SampleDesc.Count = 1;
    d.Windowed = TRUE;
    IDXGISwapChain* sc = nullptr; ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr;
    HRESULT hr = create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                        &d, &sc, &dev, nullptr, &ctx);
    if (SUCCEEDED(hr) && sc) HookSwapChain(sc);
    else nr::Log("Dummy swap chain failed (hr=0x%08X); Present not hooked", static_cast<unsigned>(hr));
    if (sc) sc->Release();
    if (ctx) ctx->Release();
    if (dev) dev->Release();
    DestroyWindow(wnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
}

} // namespace

namespace nr {

void OnDeviceCreated(ID3D11Device* dev, ID3D11DeviceContext* ctx, IDXGISwapChain* sc) {
    ID3D11DeviceContext* imm = ctx;
    if (!imm) dev->GetImmediateContext(&imm);
    else imm->AddRef();

    nr::Log("Device created: %p, feature level 0x%X", dev, static_cast<unsigned>(dev->GetFeatureLevel()));
    diag::SetImmediateContext(imm);

    if (!g_ctxHooked.exchange(true)) {
        o_DrawIndexed = reinterpret_cast<DrawIndexedFn>(Patch(imm, kDrawIndexed, reinterpret_cast<void*>(&H_DrawIndexed)));
        o_Draw        = reinterpret_cast<DrawFn>(Patch(imm, kDraw, reinterpret_cast<void*>(&H_Draw)));
        o_DrawIdxInst = reinterpret_cast<DrawIdxInstFn>(Patch(imm, kDrawIndexedInstanced, reinterpret_cast<void*>(&H_DrawIdxInst)));
        o_DrawInst    = reinterpret_cast<DrawInstFn>(Patch(imm, kDrawInstanced, reinterpret_cast<void*>(&H_DrawInst)));
        o_OMSetRT     = reinterpret_cast<OMSetRTFn>(Patch(imm, kOMSetRenderTargets, reinterpret_cast<void*>(&H_OMSetRT)));
        nr::Log("Context hooked (vtable %p)", *reinterpret_cast<void**>(imm));
    }
    imm->Release();

    if (sc) HookSwapChain(sc);
    else if (!g_scHooked.load()) HookSwapChainViaDummy();

    if (!g_slDone.exchange(true) && Cfg().streamline) sl_bridge::OnDevice(dev);
}

} // namespace nr
