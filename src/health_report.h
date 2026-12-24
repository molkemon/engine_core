#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "crash_dump.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace eng::diag {

struct HealthReport {
    const char* game                       = "";
    const char* plugin_version             = "";
    const char* init_mode                  = "deferred_mt";
    const char* host_pe_summary            = "";
    uint32_t    pe_timestamp               = 0u;
    uint32_t    pe_size_of_image           = 0u;
    bool        parallel_sig_solve         = false;
    bool        sig_from_cache             = false;
    double      sig_solve_ms               = 0.0;
    uint32_t    body_contracts_checked     = 0u;
    uint32_t    body_contracts_slept       = 0u;
    const char* body_contracts_slept_names = "";
    size_t      hooks_near5                = 0u;
    size_t      hooks_abs14                = 0u;
    size_t      hooks_patches              = 0u;
    bool        hooks_wx_sealed            = false;
    size_t      hook_conflicts             = 0u;
    const char* foreign_modules            = "";
    bool        ini_had_bom                = false;
    size_t      ini_unknown_key_count      = 0u;
    const char* ini_unknown_keys           = "";
    bool        crash_dump_armed           = false;
    bool        slab_active                = false;
    const char* degraded_reason            = "";
};

namespace detail {

inline void AppendJsonRaw(char* dst, size_t cap, size_t& pos, const char* s) noexcept {
    if (!s || pos + 1u >= cap) return;
    while (*s && pos + 1u < cap) {
        dst[pos++] = *s++;
    }
    dst[pos] = '\0';
}

inline void AppendJsonEscaped(char* dst, size_t cap, size_t& pos, const char* raw) noexcept {
    AppendJsonRaw(dst, cap, pos, "\"");
    if (raw && raw[0]) {
        char scrubbed[1024]{};
        strncpy_s(scrubbed, sizeof(scrubbed), raw, _TRUNCATE);
        RedactUserPathUtf8(scrubbed);
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(scrubbed); *p && pos + 8u < cap; ++p) {
            const unsigned char c = *p;
            if (c == '"')       AppendJsonRaw(dst, cap, pos, "\\\"");
            else if (c == '\\') AppendJsonRaw(dst, cap, pos, "\\\\");
            else if (c == '\n') AppendJsonRaw(dst, cap, pos, "\\n");
            else if (c == '\r') AppendJsonRaw(dst, cap, pos, "\\r");
            else if (c == '\t') AppendJsonRaw(dst, cap, pos, "\\t");
            else if (c < 0x20u) {
                char esc[8]{};
                _snprintf_s(esc, sizeof(esc), _TRUNCATE, "\\u%04X", static_cast<unsigned>(c));
                AppendJsonRaw(dst, cap, pos, esc);
            } else {
                dst[pos++] = static_cast<char>(c);
                dst[pos] = '\0';
            }
        }
    }
    AppendJsonRaw(dst, cap, pos, "\"");
}

}

inline bool WriteHealthReportJson(const wchar_t* path_w, const HealthReport& r) noexcept {
    if (!path_w || !path_w[0]) return false;

    char json[8192]{};
    size_t pos = 0u;
    char num[128]{};

    detail::AppendJsonRaw(json, sizeof(json), pos, "{\n  \"schema_version\": 1,\n  \"game\": ");
    detail::AppendJsonEscaped(json, sizeof(json), pos, r.game);
    detail::AppendJsonRaw(json, sizeof(json), pos, ",\n  \"plugin_version\": ");
    detail::AppendJsonEscaped(json, sizeof(json), pos, r.plugin_version);
    detail::AppendJsonRaw(json, sizeof(json), pos, ",\n  \"init_mode\": ");
    detail::AppendJsonEscaped(json, sizeof(json), pos, r.init_mode);

    _snprintf_s(num, sizeof(num), _TRUNCATE,
                ",\n  \"host_pe\": {\n    \"timestamp\": \"0x%08X\",\n    \"size_of_image\": \"0x%X\",\n    \"summary\": ",
                r.pe_timestamp, r.pe_size_of_image);
    detail::AppendJsonRaw(json, sizeof(json), pos, num);
    detail::AppendJsonEscaped(json, sizeof(json), pos, r.host_pe_summary);
    detail::AppendJsonRaw(json, sizeof(json), pos, "\n  }");

    _snprintf_s(num, sizeof(num), _TRUNCATE,
                ",\n  \"sig_engine\": {\n    \"parallel_solve\": %s,\n    \"from_cache\": %s,\n    \"solve_ms\": %.2f\n  }",
                r.parallel_sig_solve ? "true" : "false",
                r.sig_from_cache ? "true" : "false",
                r.sig_solve_ms);
    detail::AppendJsonRaw(json, sizeof(json), pos, num);

    const uint32_t verified = (r.body_contracts_checked >= r.body_contracts_slept)
                                  ? (r.body_contracts_checked - r.body_contracts_slept)
                                  : 0u;
    _snprintf_s(num, sizeof(num), _TRUNCATE,
                ",\n  \"body_contracts\": {\n    \"checked\": %u,\n    \"verified\": %u,\n    \"slept\": %u,\n    \"slept_names\": ",
                r.body_contracts_checked, verified, r.body_contracts_slept);
    detail::AppendJsonRaw(json, sizeof(json), pos, num);
    detail::AppendJsonEscaped(json, sizeof(json), pos, r.body_contracts_slept_names);
    detail::AppendJsonRaw(json, sizeof(json), pos, "\n  }");

    _snprintf_s(num, sizeof(num), _TRUNCATE,
                ",\n  \"hooks\": {\n    \"near5\": %zu,\n    \"abs14\": %zu,\n    \"patches\": %zu,\n    \"wx_sealed\": %s,\n    \"conflicts\": %zu\n  }",
                r.hooks_near5, r.hooks_abs14, r.hooks_patches,
                r.hooks_wx_sealed ? "true" : "false",
                r.hook_conflicts);
    detail::AppendJsonRaw(json, sizeof(json), pos, num);

    detail::AppendJsonRaw(json, sizeof(json), pos, ",\n  \"foreign_modules\": ");
    detail::AppendJsonEscaped(json, sizeof(json), pos, r.foreign_modules);

    _snprintf_s(num, sizeof(num), _TRUNCATE,
                ",\n  \"ini\": {\n    \"had_bom\": %s,\n    \"unknown_key_count\": %zu,\n    \"unknown_keys\": ",
                r.ini_had_bom ? "true" : "false",
                r.ini_unknown_key_count);
    detail::AppendJsonRaw(json, sizeof(json), pos, num);
    detail::AppendJsonEscaped(json, sizeof(json), pos, r.ini_unknown_keys);
    detail::AppendJsonRaw(json, sizeof(json), pos, "\n  }");

    _snprintf_s(num, sizeof(num), _TRUNCATE,
                ",\n  \"crash_dump_armed\": %s,\n  \"slab_active\": %s,\n  \"degraded_reason\": ",
                r.crash_dump_armed ? "true" : "false",
                r.slab_active ? "true" : "false");
    detail::AppendJsonRaw(json, sizeof(json), pos, num);
    detail::AppendJsonEscaped(json, sizeof(json), pos, r.degraded_reason);
    detail::AppendJsonRaw(json, sizeof(json), pos, "\n}\n");

    wchar_t tmp_path[4160]{};
    const int tn = _snwprintf_s(tmp_path, _countof(tmp_path), _TRUNCATE, L"%s.%lu.tmp",
                                path_w, static_cast<unsigned long>(GetCurrentProcessId()));
    const wchar_t* target = (tn > 0 && static_cast<size_t>(tn) < _countof(tmp_path)) ? tmp_path : path_w;

    HANDLE h = CreateFileW(target, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0u;
    const BOOL ok = WriteFile(h, json, static_cast<DWORD>(pos), &written, nullptr);
    CloseHandle(h);
    if (!ok || written != static_cast<DWORD>(pos)) {
        if (target == tmp_path) DeleteFileW(tmp_path);
        return false;
    }
    if (target == tmp_path) {
        if (!MoveFileExW(tmp_path, path_w, MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(tmp_path);
            return false;
        }
    }
    return true;
}

}
