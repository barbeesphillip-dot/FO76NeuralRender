// Paths, config and logging
#include "common.h"
#include <cstdio>
#include <cstdarg>
#include <mutex>

namespace nr {

static std::wstring g_gameDir, g_addonDir, g_logDir;
static Config g_cfg;
static FILE* g_log = nullptr;
static std::mutex g_logMx;

static void InitPaths() {
    if (!g_gameDir.empty()) return;
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&InitPaths), &self);
    wchar_t buf[MAX_PATH * 2] = {};
    GetModuleFileNameW(self, buf, MAX_PATH * 2);
    std::wstring p(buf);
    g_gameDir  = p.substr(0, p.find_last_of(L"\\/"));
    g_addonDir = g_gameDir + L"\\FO76NeuralRender";
    g_logDir   = g_addonDir + L"\\logs";
    CreateDirectoryW(g_addonDir.c_str(), nullptr);
    CreateDirectoryW(g_logDir.c_str(), nullptr);
}

const std::wstring& GameDir()  { InitPaths(); return g_gameDir; }
const std::wstring& AddonDir() { InitPaths(); return g_addonDir; }
const std::wstring& LogDir()   { InitPaths(); return g_logDir; }
const Config& Cfg() { return g_cfg; }

void LoadConfig() {
    const std::wstring ini = AddonDir() + L"\\FO76NeuralRender.ini";
    auto getInt = [&](const wchar_t* sec, const wchar_t* key, int def) {
        return static_cast<int>(GetPrivateProfileIntW(sec, key, def, ini.c_str()));
    };
    wchar_t s[MAX_PATH] = {};
    g_cfg.enabled              = getInt(L"General", L"Enabled", 1) != 0;
    g_cfg.verboseLog           = getInt(L"General", L"VerboseLog", 0) != 0;
    GetPrivateProfileStringW(L"General", L"ChainLoad", L"", s, MAX_PATH, ini.c_str());
    g_cfg.chainLoad            = s;
    g_cfg.streamline           = getInt(L"Streamline", L"Enabled", 1) != 0;
    g_cfg.probeNeuralRendering = getInt(L"Streamline", L"ProbeDLSS5", 1) != 0;
    g_cfg.captureKey           = getInt(L"Diagnostics", L"CaptureKey", VK_F9);
    g_cfg.autoCaptureFrame     = static_cast<unsigned>(getInt(L"Diagnostics", L"AutoCaptureFrame", 0));
}

void LogInit() {
    std::lock_guard<std::mutex> lk(g_logMx);
    if (g_log) return;
    const std::wstring path = LogDir() + L"\\FO76NeuralRender.log";
    g_log = _wfopen(path.c_str(), L"w");
}

void Log(const char* fmt, ...) {
    std::lock_guard<std::mutex> lk(g_logMx);
    if (!g_log) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(g_log, "[%02u:%02u:%02u.%03u] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list ap; va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

} // namespace nr
