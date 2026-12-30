#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "proxy_config.h"
#include "loader_core.h"

extern "C" {
#pragma function(memcpy, memset)
#pragma optimize("", off)
void* __cdecl memcpy(void* dst, const void* src, size_t n) {
    auto* d = static_cast<unsigned char*>(dst);
    const auto* s = static_cast<const unsigned char*>(src);
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
    return dst;
}
void* __cdecl memset(void* dst, int v, size_t n) {
    auto* d = static_cast<unsigned char*>(dst);
    const auto b = static_cast<unsigned char>(v);
    for (size_t i = 0; i < n; ++i) d[i] = b;
    return dst;
}
#pragma optimize("", on)

FARPROC g_orig_GetFileVersionInfoA        = nullptr;
FARPROC g_orig_GetFileVersionInfoByHandle = nullptr;
FARPROC g_orig_GetFileVersionInfoExA      = nullptr;
FARPROC g_orig_GetFileVersionInfoExW      = nullptr;
FARPROC g_orig_GetFileVersionInfoSizeA    = nullptr;
FARPROC g_orig_GetFileVersionInfoSizeExA  = nullptr;
FARPROC g_orig_GetFileVersionInfoSizeExW  = nullptr;
FARPROC g_orig_GetFileVersionInfoSizeW    = nullptr;
FARPROC g_orig_GetFileVersionInfoW        = nullptr;
FARPROC g_orig_VerFindFileA               = nullptr;
FARPROC g_orig_VerFindFileW               = nullptr;
FARPROC g_orig_VerInstallFileA            = nullptr;
FARPROC g_orig_VerInstallFileW            = nullptr;
FARPROC g_orig_VerLanguageNameA           = nullptr;
FARPROC g_orig_VerLanguageNameW           = nullptr;
FARPROC g_orig_VerQueryValueA             = nullptr;
FARPROC g_orig_VerQueryValueW             = nullptr;
}

namespace {

HMODULE g_sys_version = nullptr;
bool g_plugins_loaded = false;

bool InitSystemVersion(HMODULE self_mod) {
    if (g_sys_version) return true;
    g_sys_version = eng::loader::LoadChainedOrSystemDll(self_mod, L"version_orig.dll", L"version.dll");
    if (!g_sys_version) return false;

    using eng::loader::ResolveOrStub;
    g_orig_GetFileVersionInfoA        = ResolveOrStub(g_sys_version, "GetFileVersionInfoA");
    g_orig_GetFileVersionInfoByHandle = ResolveOrStub(g_sys_version, "GetFileVersionInfoByHandle");
    g_orig_GetFileVersionInfoExA      = ResolveOrStub(g_sys_version, "GetFileVersionInfoExA");
    g_orig_GetFileVersionInfoExW      = ResolveOrStub(g_sys_version, "GetFileVersionInfoExW");
    g_orig_GetFileVersionInfoSizeA    = ResolveOrStub(g_sys_version, "GetFileVersionInfoSizeA");
    g_orig_GetFileVersionInfoSizeExA  = ResolveOrStub(g_sys_version, "GetFileVersionInfoSizeExA");
    g_orig_GetFileVersionInfoSizeExW  = ResolveOrStub(g_sys_version, "GetFileVersionInfoSizeExW");
    g_orig_GetFileVersionInfoSizeW    = ResolveOrStub(g_sys_version, "GetFileVersionInfoSizeW");
    g_orig_GetFileVersionInfoW        = ResolveOrStub(g_sys_version, "GetFileVersionInfoW");
    g_orig_VerFindFileA               = ResolveOrStub(g_sys_version, "VerFindFileA");
    g_orig_VerFindFileW               = ResolveOrStub(g_sys_version, "VerFindFileW");
    g_orig_VerInstallFileA            = ResolveOrStub(g_sys_version, "VerInstallFileA");
    g_orig_VerInstallFileW            = ResolveOrStub(g_sys_version, "VerInstallFileW");
    g_orig_VerLanguageNameA           = ResolveOrStub(g_sys_version, "VerLanguageNameA");
    g_orig_VerLanguageNameW           = ResolveOrStub(g_sys_version, "VerLanguageNameW");
    g_orig_VerQueryValueA             = ResolveOrStub(g_sys_version, "VerQueryValueA");
    g_orig_VerQueryValueW             = ResolveOrStub(g_sys_version, "VerQueryValueW");
    return true;
}

}

extern "C" BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    (void)lpvReserved;
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        HMODULE hPinnedSelf = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(&DllMain), &hPinnedSelf);
        if (!InitSystemVersion(hinstDLL)) return FALSE;

        eng::loader::HeapBuf<wchar_t> exe_dir(eng::loader::kPathBufLen);
        if (!g_plugins_loaded && exe_dir &&
            eng::loader::MatchTargetProcess(ENG_PROXY_TARGET_EXE, exe_dir.get(), eng::loader::kPathBufLen)) {
            g_plugins_loaded = true;
            eng::loader::LoadPluginsFromSubdir(exe_dir.get(), ENG_PROXY_PLUGIN_SUBDIR, L"version.dll");
        }
    }
    return TRUE;
}
