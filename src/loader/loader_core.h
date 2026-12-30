#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace eng {
namespace loader {

constexpr size_t kPathBufLen = 4096;
constexpr size_t kMaxPlugins = 64;

template <typename T>
struct HeapBuf {
    T* ptr = nullptr;

    explicit HeapBuf(size_t count) {
        if (count > 0) {
            ptr = static_cast<T*>(HeapAlloc(GetProcessHeap(), 0, count * sizeof(T)));
            if (ptr) ptr[0] = T{};
        }
    }
    ~HeapBuf() {
        if (ptr) HeapFree(GetProcessHeap(), 0, ptr);
    }
    HeapBuf(const HeapBuf&) = delete;
    HeapBuf& operator=(const HeapBuf&) = delete;
    explicit operator bool() const { return ptr != nullptr; }
    T* get() const { return ptr; }
};

inline size_t WStrLen(const wchar_t* s) {
    if (!s) return 0;
    size_t n = 0;
    while (s[n]) ++n;
    return n;
}

inline const wchar_t* FindLastBackslashW(const wchar_t* s) {
    if (!s) return nullptr;
    const wchar_t* last = nullptr;
    for (const wchar_t* p = s; *p; ++p) {
        if (*p == L'\\') last = p;
    }
    return last;
}

inline wchar_t ToLowerAsciiW(wchar_t c) {
    return (c >= L'A' && c <= L'Z') ? static_cast<wchar_t>(c + (L'a' - L'A')) : c;
}

inline int CompareIgnoreCaseW(const wchar_t* a, const wchar_t* b) {
    if (!a) return b ? -1 : 0;
    if (!b) return 1;
    while (*a && *b) {
        wchar_t ca = ToLowerAsciiW(*a);
        wchar_t cb = ToLowerAsciiW(*b);
        if (ca != cb) return (ca < cb) ? -1 : 1;
        ++a;
        ++b;
    }
    if (*a == *b) return 0;
    return *a ? 1 : -1;
}

inline bool CopyWChars(wchar_t* dst, size_t dst_cap, const wchar_t* src, size_t len) {
    if (!dst || dst_cap == 0 || len >= dst_cap) return false;
    for (size_t i = 0; i < len; ++i) dst[i] = src[i];
    dst[len] = L'\0';
    return true;
}

inline bool CopyWStrBounded(wchar_t* dst, size_t dst_cap, const wchar_t* src) {
    if (!dst || dst_cap == 0) return false;
    if (!src) {
        dst[0] = L'\0';
        return true;
    }
    size_t i = 0;
    while (src[i] && i + 1 < dst_cap) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = L'\0';
    return src[i] == L'\0';
}

inline bool JoinW(wchar_t* dst, size_t dst_cap,
                  const wchar_t* p1,
                  const wchar_t* p2,
                  const wchar_t* p3 = nullptr,
                  const wchar_t* p4 = nullptr) {
    if (!dst || dst_cap == 0) return false;
    const wchar_t* parts[4] = { p1, p2, p3, p4 };
    size_t pos = 0;
    for (int k = 0; k < 4; ++k) {
        const wchar_t* s = parts[k];
        if (!s) continue;
        while (*s) {
            if (pos + 1 >= dst_cap) {
                dst[0] = L'\0';
                return false;
            }
            dst[pos++] = *s++;
        }
    }
    dst[pos] = L'\0';
    return true;
}

inline void AppendAscii(char* dst, size_t cap, size_t& pos, const char* src) {
    if (!dst || !src || cap == 0) return;
    while (*src && pos + 1 < cap) {
        dst[pos++] = *src++;
    }
    dst[pos] = '\0';
}

inline void AppendU32Dec(char* dst, size_t cap, size_t& pos, unsigned long v) {
    char tmp[16];
    size_t n = 0;
    do {
        tmp[n++] = static_cast<char>('0' + (v % 10UL));
        v /= 10UL;
    } while (v != 0UL && n < sizeof(tmp));
    while (n > 0 && pos + 1 < cap) {
        dst[pos++] = tmp[--n];
    }
    if (cap > 0) dst[pos] = '\0';
}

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
    HeapBuf<wchar_t> mod_path(kPathBufLen);
    if (!mod_path) return false;
    DWORD n = GetModuleFileNameW(mod, mod_path.get(), static_cast<DWORD>(kPathBufLen));
    if (n == 0 || n >= kPathBufLen) return false;
    const wchar_t* slash = FindLastBackslashW(mod_path.get());
    if (!slash) {
        out_dir[0] = L'\0';
        return true;
    }
    size_t dir_len = static_cast<size_t>(slash - mod_path.get() + 1);
    return CopyWChars(out_dir, out_cap, mod_path.get(), dir_len);
}

inline HMODULE LoadSystemDll(const wchar_t* dll_filename) {
    HeapBuf<wchar_t> sys_dir(kPathBufLen);
    HeapBuf<wchar_t> full_path(kPathBufLen);
    if (!sys_dir || !full_path) return nullptr;
    UINT len = GetSystemDirectoryW(sys_dir.get(), static_cast<UINT>(kPathBufLen));
    if (len == 0 || len + 32 >= kPathBufLen) return nullptr;
    if (!JoinW(full_path.get(), kPathBufLen, sys_dir.get(), L"\\", dll_filename)) {
        return nullptr;
    }
    return LoadLibraryW(full_path.get());
}

inline HMODULE LoadChainedOrSystemDll(HMODULE self_mod,
                                      const wchar_t* chained_filename,
                                      const wchar_t* system_filename) {
    if (chained_filename && chained_filename[0]) {
        HeapBuf<wchar_t> self_dir(kPathBufLen);
        HeapBuf<wchar_t> chained_path(kPathBufLen);
        if (self_dir && chained_path &&
            GetModuleDirW(self_mod, self_dir.get(), kPathBufLen) &&
            self_dir.get()[0] &&
            JoinW(chained_path.get(), kPathBufLen, self_dir.get(), chained_filename)) {
            DWORD attrs = GetFileAttributesW(chained_path.get());
            if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
                HMODULE hm = LoadLibraryW(chained_path.get());
                if (hm && hm != self_mod) return hm;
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
    char utf8_name[512];
    utf8_name[0] = '\0';
    if (wname && wname[0]) {
        WideCharToMultiByte(CP_UTF8, 0, wname, -1, utf8_name, static_cast<int>(sizeof(utf8_name)), nullptr, nullptr);
        utf8_name[sizeof(utf8_name) - 1] = '\0';
    }
    char line[768];
    size_t pos = 0;
    line[0] = '\0';
    AppendAscii(line, sizeof(line), pos, prefix);
    AppendAscii(line, sizeof(line), pos, " ");
    AppendAscii(line, sizeof(line), pos, utf8_name);
    if (err_code != 0) {
        AppendAscii(line, sizeof(line), pos, " (err=");
        AppendU32Dec(line, sizeof(line), pos, static_cast<unsigned long>(err_code));
        AppendAscii(line, sizeof(line), pos, ")");
    }
    AppendAscii(line, sizeof(line), pos, "\r\n");
    AppendLoaderLogUtf8(hLog, line);
}

inline bool MatchTargetProcess(const wchar_t* target_exe_name, wchar_t* out_exe_dir, size_t out_cap) {
    if (!target_exe_name || !out_exe_dir || out_cap == 0) return false;
    HeapBuf<wchar_t> exe_path(kPathBufLen);
    if (!exe_path) return false;
    DWORD n = GetModuleFileNameW(nullptr, exe_path.get(), static_cast<DWORD>(kPathBufLen));
    if (n == 0 || n >= kPathBufLen) return false;

    const wchar_t* slash = FindLastBackslashW(exe_path.get());
    const wchar_t* base = slash ? (slash + 1) : exe_path.get();
    if (CompareIgnoreCaseW(base, target_exe_name) != 0) return false;

    if (slash) {
        size_t dir_len = static_cast<size_t>(slash - exe_path.get() + 1);
        return CopyWChars(out_exe_dir, out_cap, exe_path.get(), dir_len);
    }
    out_exe_dir[0] = L'\0';
    return true;
}

inline void LoadPluginsFromSubdir(const wchar_t* exe_dir,
                                  const wchar_t* plugin_subdir,
                                  const wchar_t* self_dll_name) {
    HeapBuf<wchar_t> pattern(kPathBufLen);
    HeapBuf<wchar_t> names_buf(kMaxPlugins * MAX_PATH);
    HeapBuf<wchar_t> path_buf(kPathBufLen);
    if (!pattern || !names_buf || !path_buf) return;

    if (!JoinW(pattern.get(), kPathBufLen, exe_dir, plugin_subdir, L"\\*.dll")) {
        return;
    }

    auto name_at = [&](size_t idx) -> wchar_t* {
        return names_buf.get() + idx * MAX_PATH;
    };

    size_t count = 0;
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(pattern.get(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;

    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
        if (self_dll_name && CompareIgnoreCaseW(fd.cFileName, self_dll_name) == 0) continue;
        if (count < kMaxPlugins) {
            CopyWStrBounded(name_at(count), MAX_PATH, fd.cFileName);
            ++count;
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);

    wchar_t key[MAX_PATH];
    for (size_t i = 1; i < count; ++i) {
        CopyWStrBounded(key, MAX_PATH, name_at(i));
        size_t j = i;
        while (j > 0 && CompareIgnoreCaseW(name_at(j - 1), key) > 0) {
            CopyWStrBounded(name_at(j), MAX_PATH, name_at(j - 1));
            --j;
        }
        CopyWStrBounded(name_at(j), MAX_PATH, key);
    }

    HANDLE hLog = INVALID_HANDLE_VALUE;
    if (JoinW(path_buf.get(), kPathBufLen, exe_dir, plugin_subdir, L"\\loader.log")) {
        hLog = CreateFileW(path_buf.get(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    }

    size_t loaded_ok = 0;
    size_t failed_cnt = 0;
    for (size_t i = 0; i < count; ++i) {
        const wchar_t* fname = name_at(i);
        if (GetModuleHandleW(fname) != nullptr) {
            AppendLoaderLogLineW(hLog, "[loader] already loaded:", fname, 0);
            continue;
        }
        if (JoinW(path_buf.get(), kPathBufLen, exe_dir, plugin_subdir, L"\\", fname)) {
            HMODULE hm = LoadLibraryExW(path_buf.get(), nullptr,
                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
            if (!hm) {
                hm = LoadLibraryW(path_buf.get());
            }
            if (hm) {
                ++loaded_ok;
                AppendLoaderLogLineW(hLog, "[loader] OK:", fname, 0);
            } else {
                DWORD err = GetLastError();
                ++failed_cnt;
                AppendLoaderLogLineW(hLog, "[loader] FAIL:", fname, err);
            }
        }
    }

    if (hLog != INVALID_HANDLE_VALUE) {
        char summary[128];
        size_t pos = 0;
        summary[0] = '\0';
        AppendAscii(summary, sizeof(summary), pos, "[loader] summary: found=");
        AppendU32Dec(summary, sizeof(summary), pos, static_cast<unsigned long>(count));
        AppendAscii(summary, sizeof(summary), pos, " loaded=");
        AppendU32Dec(summary, sizeof(summary), pos, static_cast<unsigned long>(loaded_ok));
        AppendAscii(summary, sizeof(summary), pos, " failed=");
        AppendU32Dec(summary, sizeof(summary), pos, static_cast<unsigned long>(failed_cnt));
        AppendAscii(summary, sizeof(summary), pos, "\r\n");
        AppendLoaderLogUtf8(hLog, summary);
        CloseHandle(hLog);
    }
}

}
}
