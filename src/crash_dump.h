#pragma once

#include <cstdint>

namespace eng::diag {

struct CrashDumpConfig {
    const wchar_t* dump_dir           = nullptr;
    const wchar_t* file_prefix        = L"crash";
    const char*    log_path           = nullptr;
    uint32_t       minidump_type      = 0u;
    bool           chain_previous     = true;
    uintptr_t      host_base          = 0u;
    uintptr_t      self_base          = 0u;
    const char*    plugin_label       = nullptr;
    uint32_t       max_retained_dumps = 5u;
    bool           write_triage_txt   = true;
};

void RedactUserPathUtf8(char* buf) noexcept;

// Do NOT call inside DllMain (spawns a standby helper thread via CreateThread).
bool InstallCrashDumpHandler(const CrashDumpConfig& cfg) noexcept;

void UninstallCrashDumpHandler(bool process_terminating = false) noexcept;

bool IsCrashDumpHandlerInstalled() noexcept;

}
