// NVIDIA Streamline bridge (built only when SL_SDK_DIR is set).
// Stage 1: start Streamline in manual-hooking mode (it hooks nothing on its own,
// so it can't step on xScal), hand it the game's device, and report whether
// DLSS Super Resolution and DLSS 5 neural rendering are available on this PC.
#include "common.h"
#include <sl.h>
#include <sl_consts.h>
#include <sl_dlss.h>
#include <string>

namespace {

bool g_ok = false;
std::wstring g_logDir;

// Feature id Streamline 2.14 declares for DLSS 5 neural rendering (kFeatureDLSS_NR).
// Kept as a literal so the code builds against SDKs that don't ship the header yet.
constexpr sl::Feature kFeatureDLSS_NR = static_cast<sl::Feature>(1004);

void SlLog(sl::LogType type, const char* msg) {
    // Streamline/NGX info messages run to hundreds of lines; keep warnings and errors
    // unless VerboseLog=1.
    if (type == sl::LogType::eInfo && !nr::Cfg().verboseLog) return;
    nr::Log("[Streamline:%d] %s", static_cast<int>(type), msg);
}

const char* ResultText(sl::Result r) {
    switch (r) {
    case sl::Result::eOk:                       return "supported";
    case sl::Result::eErrorFeatureNotSupported: return "not supported";
    case sl::Result::eErrorFeatureMissing:      return "plugin not installed";
    case sl::Result::eErrorAdapterNotSupported: return "GPU not supported";
    case sl::Result::eErrorDriverOutOfDate:     return "driver too old";
    case sl::Result::eErrorOSOutOfDate:         return "Windows too old";
    default:                                    return "unavailable";
    }
}

} // namespace

namespace nr::sl_bridge {

bool PreDeviceInit() {
    const std::wstring dir = AddonDir();
    // Report which runtime files are actually present (Game Pass folders can block copies).
    const wchar_t* files[] = { L"sl.interposer.dll", L"sl.common.dll", L"sl.dlss.dll", L"nvngx_dlss.dll" };
    for (const wchar_t* f : files) {
        const DWORD attr = GetFileAttributesW((dir + L"\\" + f).c_str());
        Log("  %ls: %s", f, attr == INVALID_FILE_ATTRIBUTES ? "MISSING" : "present");
    }
    // Resolve the interposer's own dependencies from its folder, not just the game folder.
    const std::wstring interposer = dir + L"\\sl.interposer.dll";
    HMODULE m = LoadLibraryExW(interposer.c_str(), nullptr,
                               LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!m) m = LoadLibraryExW(interposer.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m) {
        const DWORD err = GetLastError();
        Log("Streamline: could not load %ls (Windows error %lu%s) - DLSS disabled", interposer.c_str(), err,
            err == ERROR_MOD_NOT_FOUND ? ": file or one of its dependencies missing" :
            err == ERROR_ACCESS_DENIED ? ": access denied" :
            err == ERROR_INVALID_IMAGE_HASH ? ": blocked by Windows code-integrity policy" : "");
        return false;
    }
    g_logDir = LogDir();
    const wchar_t* paths[] = { dir.c_str() };
    sl::Feature features[] = { sl::kFeatureDLSS, kFeatureDLSS_NR };

    sl::Preferences pref{};
    pref.showConsole = false;
    pref.logLevel = Cfg().verboseLog ? sl::LogLevel::eVerbose : sl::LogLevel::eDefault;
    pref.logMessageCallback = &SlLog;
    pref.pathToLogsAndData = g_logDir.c_str();
    pref.pathsToPlugins = paths;
    pref.numPathsToPlugins = 1;
    pref.flags |= sl::PreferenceFlags::eUseManualHooking;
    pref.featuresToLoad = features;
    pref.numFeaturesToLoad = Cfg().probeNeuralRendering ? 2u : 1u;
    pref.engine = sl::EngineType::eCustom;
    pref.engineVersion = "FO76";
    pref.projectId = "6d3b1f2a-76a0-4b5e-9c1d-f076d1550001";
    pref.renderAPI = sl::RenderAPI::eD3D11;

    sl::Result r = slInit(pref, sl::kSDKVersion);
    g_ok = (r == sl::Result::eOk);
    Log("Streamline init: %s (code %d)", g_ok ? "ok" : "FAILED", static_cast<int>(r));
    return g_ok;
}

void OnDevice(ID3D11Device* dev) {
    if (!g_ok) return;
    sl::Result r = slSetD3DDevice(dev);
    Log("Streamline device set: code %d", static_cast<int>(r));

    LUID luid{};
    IDXGIDevice* dxgiDev = nullptr;
    if (SUCCEEDED(dev->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&dxgiDev)))) {
        IDXGIAdapter* ad = nullptr;
        if (SUCCEEDED(dxgiDev->GetAdapter(&ad))) {
            DXGI_ADAPTER_DESC d; ad->GetDesc(&d);
            luid = d.AdapterLuid;
            Log("GPU: %ls", d.Description);
            ad->Release();
        }
        dxgiDev->Release();
    }
    sl::AdapterInfo info{};
    info.deviceLUID = reinterpret_cast<uint8_t*>(&luid);
    info.deviceLUIDSizeInBytes = sizeof(LUID);

    Log("DLSS Super Resolution / DLAA: %s", ResultText(slIsFeatureSupported(sl::kFeatureDLSS, info)));
    if (Cfg().probeNeuralRendering)
        Log("DLSS 5 neural rendering: %s", ResultText(slIsFeatureSupported(kFeatureDLSS_NR, info)));
}

} // namespace nr::sl_bridge
