#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cwchar>

namespace eng {
namespace loader {

constexpr size_t kPathBufLen = 4096;
constexpr size_t kMaxPlugins = 64;

inline DWORD WINAPI MissingExportStub() {
    SetLastError(ERROR_PROC_NOT_FOUND);
    return 0;
}

inline FARPROC ResolveOrStub(HMODULE mod, const char* name) {
    FARPROC p = GetProcAddress(mod, name);
    return p ? p : reinterpret_cast<FARPROC>(&MissingExportStub);
}

inline bool GetModuleDirW(HMODULE mod, wchar_t* out_dir, size_t out_cap) {
    if (!out_dir || out_cap == 0) return false;
    wchar_t mod_path[kPathBufLen] = {};
    DWORD n = GetModuleFileNameW(mod, mod_path, static_cast<DWORD>(kPathBufLen));
    if (n == 0 || n >= kPathBufLen) return false;
    const wchar_t* slash = wcsrchr(mod_path, L'\\');
    if (!slash) {
        out_dir[0] = L'\0';
        return true;
    }
    size_t dir_len = static_cast<size_t>(slash - mod_path + 1);
    if (dir_len >= out_cap) return false;
    wmemcpy(out_dir, mod_path, dir_len);
    out_dir[dir_len] = L'\0';
    return true;
}

inline HMODULE LoadSystemDll(const wchar_t* dll_filename) {
    wchar_t sys_dir[kPathBufLen] = {};
    UINT len = GetSystemDirectoryW(sys_dir, static_cast<UINT>(kPathBufLen));
    if (len == 0 || len + 32 >= kPathBufLen) return nullptr;

    wchar_t full_path[kPathBufLen] = {};
    if (_snwprintf_s(full_path, kPathBufLen, _TRUNCATE, L"%s\\%s", sys_dir, dll_filename) <= 0) {
        return nullptr;
    }
    return LoadLibraryW(full_path);
}

inline HMODULE LoadChainedOrSystemDll(HMODULE self_mod,
                                      const wchar_t* chained_filename,
                                      const wchar_t* system_filename) {
    if (chained_filename && chained_filename[0]) {
        wchar_t self_dir[kPathBufLen] = {};
        if (GetModuleDirW(self_mod, self_dir, kPathBufLen) && self_dir[0]) {
            wchar_t chained_path[kPathBufLen] = {};
            if (_snwprintf_s(chained_path, kPathBufLen, _TRUNCATE, L"%s%s", self_dir, chained_filename) > 0) {
                DWORD attrs = GetFileAttributesW(chained_path);
                if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
                    HMODULE hm = LoadLibraryW(chained_path);
                    if (hm && hm != self_mod) return hm;
                }
            }
        }
    }
    return LoadSystemDll(system_filename);
}

inline void AppendLoaderLogUtf8(HANDLE hLog, const char* text) {
    if (hLog == INVALID_HANDLE_VALUE || !text) return;
    DWORD len = 0;
    while (text[len]) ++len;
    if (len > 0) {
        DWORD written = 0;
        WriteFile(hLog, text, len, &written, nullptr);
    }
}

inline void AppendLoaderLogLineW(HANDLE hLog, const char* prefix, const wchar_t* wname, DWORD err_code) {
    if (hLog == INVALID_HANDLE_VALUE) return;
    char utf8_name[512] = {};
    if (wname && wname[0]) {
        WideCharToMultiByte(CP_UTF8, 0, wname, -1, utf8_name, static_cast<int>(sizeof(utf8_name)), nullptr, nullptr);
    }
    char line[768] = {};
    if (err_code != 0) {
        _snprintf_s(line, sizeof(line), _TRUNCATE, "%s %s (err=%lu)\r\n", prefix, utf8_name, static_cast<unsigned long>(err_code));
    } else {
        _snprintf_s(line, sizeof(line), _TRUNCATE, "%s %s\r\n", prefix, utf8_name);
    }
    AppendLoaderLogUtf8(hLog, line);
}

inline bool MatchTargetProcess(const wchar_t* target_exe_name, wchar_t* out_exe_dir, size_t out_cap) {
    if (!target_exe_name || !out_exe_dir || out_cap == 0) return false;
    wchar_t exe_path[kPathBufLen] = {};
    DWORD n = GetModuleFileNameW(nullptr, exe_path, static_cast<DWORD>(kPathBufLen));
    if (n == 0 || n >= kPathBufLen) return false;

    const wchar_t* slash = wcsrchr(exe_path, L'\\');
    const wchar_t* base = slash ? (slash + 1) : exe_path;
    if (_wcsicmp(base, target_exe_name) != 0) return false;

    if (slash) {
        size_t dir_len = static_cast<size_t>(slash - exe_path + 1);
        if (dir_len >= out_cap) return false;
        wmemcpy(out_exe_dir, exe_path, dir_len);
        out_exe_dir[dir_len] = L'\0';
    } else {
        out_exe_dir[0] = L'\0';
    }
    return true;
}

inline void LoadPluginsFromSubdir(const wchar_t* exe_dir,
                                  const wchar_t* plugin_subdir,
                                  const wchar_t* self_dll_name) {
    wchar_t pattern[kPathBufLen] = {};
    if (_snwprintf_s(pattern, kPathBufLen, _TRUNCATE, L"%s%s\\*.dll", exe_dir, plugin_subdir) <= 0) {
        return;
    }

    wchar_t names[kMaxPlugins][MAX_PATH]{};
    size_t count = 0;

    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW(pattern, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;

    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
        if (self_dll_name && _wcsicmp(fd.cFileName, self_dll_name) == 0) continue;
        if (count < kMaxPlugins) {
            wcsncpy_s(names[count], MAX_PATH, fd.cFileName, _TRUNCATE);
            ++count;
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);

    // Deterministic case-insensitive lexicographical sort so plugin init order is filesystem-independent.
    for (size_t i = 1; i < count; ++i) {
        wchar_t key[MAX_PATH]{};
        wcsncpy_s(key, MAX_PATH, names[i], _TRUNCATE);
        size_t j = i;
        while (j > 0 && _wcsicmp(names[j - 1], key) > 0) {
            wcsncpy_s(names[j], MAX_PATH, names[j - 1], _TRUNCATE);
            --j;
        }
        wcsncpy_s(names[j], MAX_PATH, key, _TRUNCATE);
    }

    wchar_t log_path[kPathBufLen] = {};
    HANDLE hLog = INVALID_HANDLE_VALUE;
    if (_snwprintf_s(log_path, kPathBufLen, _TRUNCATE, L"%s%s\\loader.log", exe_dir, plugin_subdir) > 0) {
        hLog = CreateFileW(log_path, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    }

    size_t loaded_ok = 0;
    size_t failed_cnt = 0;
    for (size_t i = 0; i < count; ++i) {
        if (GetModuleHandleW(names[i]) != nullptr) {
            AppendLoaderLogLineW(hLog, "[loader] already loaded:", names[i], 0);
            continue;
        }
        wchar_t dll_path[kPathBufLen] = {};
        if (_snwprintf_s(dll_path, kPathBufLen, _TRUNCATE, L"%s%s\\%s", exe_dir, plugin_subdir, names[i]) > 0) {
            HMODULE hm = LoadLibraryExW(dll_path, nullptr,
                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
            if (!hm) {
                // Fallback for Win7 without KB2533623.
                hm = LoadLibraryW(dll_path);
            }
            if (hm) {
                ++loaded_ok;
                AppendLoaderLogLineW(hLog, "[loader] OK:", names[i], 0);
            } else {
                DWORD err = GetLastError();
                ++failed_cnt;
                AppendLoaderLogLineW(hLog, "[loader] FAIL:", names[i], err);
            }
        }
    }

    if (hLog != INVALID_HANDLE_VALUE) {
        char summary[128] = {};
        _snprintf_s(summary, sizeof(summary), _TRUNCATE,
                    "[loader] summary: found=%zu loaded=%zu failed=%zu\r\n",
                    count, loaded_ok, failed_cnt);
        AppendLoaderLogUtf8(hLog, summary);
        CloseHandle(hLog);
    }
}

}
}
