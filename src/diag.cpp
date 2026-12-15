// Frame capture: records every render-target change and draw count for one frame
// and writes a report. This is how we find Fallout 76's depth buffer, motion
// vectors and the point where the HUD starts drawing -- the inputs DLSS needs.
// Costs nothing outside a capture (one atomic load per call).
#include "common.h"
#include <atomic>
#include <mutex>
#include <vector>
#include <map>
#include <cstdio>

namespace {

struct Tex {
    void* ptr = nullptr;
    UINT w = 0, h = 0;
    DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN;
    UINT mips = 0, samples = 0;
};
struct Pass {
    std::vector<Tex> rts;
    Tex ds;
    unsigned draws = 0;
    unsigned dispatches = 0;
};

enum State { Idle = 0, Armed = 1, Capturing = 2 };
std::atomic<int> g_state{Idle};
std::mutex g_mx;
std::vector<Pass> g_passes;
ID3D11DeviceContext* g_imm = nullptr; // compared only, not owned
Tex g_bb;
unsigned long long g_frame = 0;
int g_captureNo = 0;
bool g_keyWasDown = false;
const char* const kDrawKinds[] = { "DrawIndexed", "Draw", "DrawIndexedInstanced", "DrawInstanced",
                                   "DrawAuto", "DrawIndexedInstancedIndirect", "DrawInstancedIndirect" };
unsigned g_capDraws[7] = {};
unsigned g_capDispatch = 0;
unsigned g_capOtherCtx = 0;    // draws issued on some other context during the capture
unsigned g_capNoPass = 0;      // draws before the first render-target change

Tex Describe(ID3D11View* view) {
    Tex t;
    if (!view) return t;
    ID3D11Resource* r = nullptr;
    view->GetResource(&r);
    if (!r) return t;
    t.ptr = r;
    D3D11_RESOURCE_DIMENSION dim;
    r->GetType(&dim);
    if (dim == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        D3D11_TEXTURE2D_DESC d;
        static_cast<ID3D11Texture2D*>(r)->GetDesc(&d);
        t.w = d.Width; t.h = d.Height; t.fmt = d.Format; t.mips = d.MipLevels; t.samples = d.SampleDesc.Count;
    }
    r->Release();
    return t;
}

const char* FmtName(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_R32G32B32A32_FLOAT:   return "R32G32B32A32_FLOAT";
    case DXGI_FORMAT_R16G16B16A16_FLOAT:   return "R16G16B16A16_FLOAT";
    case DXGI_FORMAT_R16G16B16A16_UNORM:   return "R16G16B16A16_UNORM";
    case DXGI_FORMAT_R32G32_FLOAT:         return "R32G32_FLOAT";
    case DXGI_FORMAT_R10G10B10A2_UNORM:    return "R10G10B10A2_UNORM";
    case DXGI_FORMAT_R11G11B10_FLOAT:      return "R11G11B10_FLOAT";
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:    return "R8G8B8A8_TYPELESS";
    case DXGI_FORMAT_R8G8B8A8_UNORM:       return "R8G8B8A8_UNORM";
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:  return "R8G8B8A8_UNORM_SRGB";
    case DXGI_FORMAT_B8G8R8A8_UNORM:       return "B8G8R8A8_UNORM";
    case DXGI_FORMAT_R16G16_FLOAT:         return "R16G16_FLOAT";
    case DXGI_FORMAT_R16G16_SNORM:         return "R16G16_SNORM";
    case DXGI_FORMAT_R16G16_UNORM:         return "R16G16_UNORM";
    case DXGI_FORMAT_R32_FLOAT:            return "R32_FLOAT";
    case DXGI_FORMAT_R16_FLOAT:            return "R16_FLOAT";
    case DXGI_FORMAT_R8_UNORM:             return "R8_UNORM";
    case DXGI_FORMAT_R8G8_UNORM:           return "R8G8_UNORM";
    case DXGI_FORMAT_D32_FLOAT:            return "D32_FLOAT";
    case DXGI_FORMAT_D24_UNORM_S8_UINT:    return "D24_UNORM_S8_UINT";
    case DXGI_FORMAT_R24G8_TYPELESS:       return "R24G8_TYPELESS";
    case DXGI_FORMAT_R32_TYPELESS:         return "R32_TYPELESS";
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: return "D32_FLOAT_S8X24_UINT";
    case DXGI_FORMAT_R32G8X24_TYPELESS:    return "R32G8X24_TYPELESS";
    case DXGI_FORMAT_D16_UNORM:            return "D16_UNORM";
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: return "R16G16B16A16_TYPELESS";
    case DXGI_FORMAT_R32G32_TYPELESS:      return "R32G32_TYPELESS";
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: return "R10G10B10A2_TYPELESS";
    case DXGI_FORMAT_R16G16_TYPELESS:      return "R16G16_TYPELESS";
    case DXGI_FORMAT_R8G8_TYPELESS:        return "R8G8_TYPELESS";
    case DXGI_FORMAT_R16_TYPELESS:         return "R16_TYPELESS";
    case DXGI_FORMAT_R8_TYPELESS:          return "R8_TYPELESS";
    default: {
        static char buf[16];
        snprintf(buf, sizeof(buf), "fmt#%d", static_cast<int>(f));
        return buf;
    }
    }
}

bool IsMotionVectorFormat(DXGI_FORMAT f) {
    return f == DXGI_FORMAT_R16G16_TYPELESS || f == DXGI_FORMAT_R16G16_FLOAT ||
           f == DXGI_FORMAT_R16G16_SNORM || f == DXGI_FORMAT_R16G16_UNORM ||
           f == DXGI_FORMAT_R32G32_TYPELESS || f == DXGI_FORMAT_R32G32_FLOAT;
}

void WriteReport() {
    std::lock_guard<std::mutex> lk(g_mx);
    ++g_captureNo;
    wchar_t name[64];
    swprintf(name, 64, L"\\frame_capture_%02d.txt", g_captureNo);
    const std::wstring path = nr::LogDir() + name;
    FILE* f = _wfopen(path.c_str(), L"w");
    if (!f) { nr::Log("Could not write %ls", path.c_str()); return; }

    fprintf(f, "FO76 Neural Render %s - frame capture %d (frame %llu)\n", NR_VERSION, g_captureNo, g_frame);
    fprintf(f, "Backbuffer: %ux%u %s  ptr=%p\n\n", g_bb.w, g_bb.h, FmtName(g_bb.fmt), g_bb.ptr);
    fprintf(f, "Passes (each line = one OMSetRenderTargets; draws = draw calls until the next change)\n");

    int firstBackbufferPass = -1;
    std::map<std::pair<UINT, UINT>, unsigned> drawsBySize;
    for (size_t i = 0; i < g_passes.size(); ++i) {
        const Pass& p = g_passes[i];
        bool writesBB = false;
        fprintf(f, "#%04zu draws=%-5u cs=%-3u", i, p.draws, p.dispatches);
        for (size_t k = 0; k < p.rts.size(); ++k) {
            const Tex& t = p.rts[k];
            if (!t.ptr) continue;
            bool bb = (t.ptr == g_bb.ptr);
            writesBB |= bb;
            fprintf(f, "  RT%zu=%ux%u %s%s", k, t.w, t.h, FmtName(t.fmt), bb ? " [BACKBUFFER]" : "");
            if (p.draws) drawsBySize[{t.w, t.h}] += p.draws;
        }
        if (p.ds.ptr) fprintf(f, "  DS=%ux%u %s (%p)", p.ds.w, p.ds.h, FmtName(p.ds.fmt), p.ds.ptr);
        fprintf(f, "\n");
        if (writesBB && firstBackbufferPass < 0) firstBackbufferPass = static_cast<int>(i);
    }

    // Summary
    fprintf(f, "\n==== Summary ====\n");
    fprintf(f, "Draw calls seen this frame:");
    for (int k = 0; k < 7; ++k) if (g_capDraws[k]) fprintf(f, " %s=%u", kDrawKinds[k], g_capDraws[k]);
    fprintf(f, "\n  compute dispatches=%u, draws on other contexts=%u, draws before first pass=%u\n",
            g_capDispatch, g_capOtherCtx, g_capNoPass);
    if (drawsBySize.empty())   // no draws counted: fall back to how often each size is bound
        for (const Pass& p : g_passes)
            for (const Tex& t : p.rts) if (t.ptr && t.ptr != g_bb.ptr) drawsBySize[{t.w, t.h}] += 1;
    std::pair<UINT, UINT> renderSize{0, 0}; unsigned best = 0;
    for (auto& kv : drawsBySize) if (kv.second > best) { best = kv.second; renderSize = kv.first; }
    fprintf(f, "Likely 3D render size: %ux%u (score %u)\n", renderSize.first, renderSize.second, best);
    fprintf(f, "First pass that writes the backbuffer: #%04d (HUD/UI usually draws from here on)\n", firstBackbufferPass);

    std::map<void*, Tex> mv, depth;
    std::map<void*, unsigned> depthDraws;
    for (const Pass& p : g_passes) {
        for (const Tex& t : p.rts)
            if (t.ptr && IsMotionVectorFormat(t.fmt) && t.w * 2 >= renderSize.first) mv[t.ptr] = t;
        if (p.ds.ptr) { depth[p.ds.ptr] = p.ds; depthDraws[p.ds.ptr] += p.draws; }
    }
    fprintf(f, "Motion-vector candidates (2-channel RT at render size):\n");
    if (mv.empty()) fprintf(f, "  none found\n");
    for (auto& kv : mv) fprintf(f, "  %p %ux%u %s\n", kv.first, kv.second.w, kv.second.h, FmtName(kv.second.fmt));
    fprintf(f, "Depth buffers (by draw count):\n");
    for (auto& kv : depth)
        fprintf(f, "  %p %ux%u %s draws=%u\n", kv.first, kv.second.w, kv.second.h, FmtName(kv.second.fmt), depthDraws[kv.first]);
    // Last full-size colour pass before the backbuffer: where the game's TAA most likely resolves.
    for (int i = firstBackbufferPass - 1; i >= 0; --i) {
        const Pass& p = g_passes[static_cast<size_t>(i)];
        if (!p.rts.empty() && p.rts[0].ptr && p.rts[0].w == renderSize.first && p.rts[0].h == renderSize.second &&
            (p.rts[0].fmt == DXGI_FORMAT_R8G8B8A8_TYPELESS || p.rts.size() > 1)) {
            fprintf(f, "Likely TAA resolve (DLSS hook point): pass #%04d\n", i);
            break;
        }
    }
    fclose(f);
    nr::Log("Frame capture %d written: %zu passes -> %ls", g_captureNo, g_passes.size(), path.c_str());
}

} // namespace

namespace nr::diag {

void SetImmediateContext(ID3D11DeviceContext* ctx) { g_imm = ctx; }

void OnResize(UINT w, UINT h, DXGI_FORMAT fmt) {
    nr::Log("ResizeBuffers -> %ux%u %s", w, h, fmt == DXGI_FORMAT_UNKNOWN ? "(keep format)" : FmtName(fmt));
}

void OnPresent(IDXGISwapChain* sc) {
    ++g_frame;
    int st = g_state.load();
    if (st == Capturing) {
        g_state = Idle;
        WriteReport();
        st = Idle;
    } else if (st == Armed) {
        std::lock_guard<std::mutex> lk(g_mx);
        g_passes.clear();
        g_passes.reserve(4096);
        g_bb = Tex{};
        ID3D11Texture2D* bb = nullptr;
        if (SUCCEEDED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&bb))) && bb) {
            D3D11_TEXTURE2D_DESC d; bb->GetDesc(&d);
            g_bb.ptr = bb; g_bb.w = d.Width; g_bb.h = d.Height; g_bb.fmt = d.Format;
            bb->Release();
        }
        for (unsigned& d : g_capDraws) d = 0;
        g_capDispatch = g_capOtherCtx = g_capNoPass = 0;
        nr::VerifyHooks();
        g_state = Capturing;
        return;
    }

    const int key = Cfg().captureKey;
    const bool down = key > 0 && (GetAsyncKeyState(key) & 0x8000) != 0;
    if (st == Idle && ((down && !g_keyWasDown) ||
                       (Cfg().autoCaptureFrame && g_frame == Cfg().autoCaptureFrame))) {
        nr::Log("Capture requested at frame %llu", g_frame);
        g_state = Armed;
    }
    g_keyWasDown = down;
}

void OnSetRenderTargets(ID3D11DeviceContext* ctx, UINT n, ID3D11RenderTargetView* const* rtvs,
                        ID3D11DepthStencilView* dsv) {
    if (g_state.load(std::memory_order_relaxed) != Capturing || ctx != g_imm) return;
    Pass p;
    for (UINT i = 0; i < n && rtvs; ++i) p.rts.push_back(Describe(rtvs[i]));
    p.ds = Describe(dsv);
    std::lock_guard<std::mutex> lk(g_mx);
    g_passes.push_back(std::move(p));
}

void OnDraw(ID3D11DeviceContext* ctx, int kind) {
    if (g_state.load(std::memory_order_relaxed) != Capturing) return;
    std::lock_guard<std::mutex> lk(g_mx);
    if (ctx != g_imm) { ++g_capOtherCtx; return; }
    if (kind >= 0 && kind < 7) ++g_capDraws[kind];
    if (g_passes.empty()) ++g_capNoPass;
    else ++g_passes.back().draws;
}

void OnDispatch(ID3D11DeviceContext* ctx) {
    if (g_state.load(std::memory_order_relaxed) != Capturing || ctx != g_imm) return;
    std::lock_guard<std::mutex> lk(g_mx);
    ++g_capDispatch;
    if (!g_passes.empty()) ++g_passes.back().dispatches;
}

} // namespace nr::diag
