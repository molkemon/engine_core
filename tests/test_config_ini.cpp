#include "telemetry.h"
#include "threadpool_tamer.h"
#include "config_ini.h"
#include "slab_alloc.h"

#include <cstdio>
#include <cstring>

static bool CheckSlabDiagnostics() {
    eng::slab::SlabStats stats{};
    char buf[64];
    auto matches = [&](const char* expected) {
        return std::strcmp(eng::slab::FormatFreeDiagnostics(stats, buf), expected) == 0;
    };
    if (eng::slab::SlabBinding{}.diagnostics || !matches("cross_dll=N/A rtl_mi_frees=N/A")) return false;
    stats.rtl_mi_frees = 0;
    if (!matches("cross_dll=N/A rtl_mi_frees=0")) return false;
    stats.rtl_mi_frees = UINT64_MAX;
    return matches("cross_dll=N/A rtl_mi_frees=18446744073709551615");
}

static bool CheckRuntimeCounters() {
    eng::telemetry::ColdStatCounter total;
    uint32_t local = 0;
    for (int i = 1; i <= 4096; ++i) eng::telemetry::BumpStatCold4096(total, local);
    if (total.val.load() != 1 || local != 4096) return false;
    eng::telemetry::BumpStatCold4096(total, local);
    if (total.val.load() != 4097 || local != 1) return false;
    eng::telemetry::PaddedAtomic<uint64_t> padded{0};
    local = 0;
    for (int i = 0; i < 256; ++i) eng::telemetry::BumpBatched<256u>(padded, local);
    if (padded.load() != 1 || local != 256) return false;
    eng::telemetry::BumpBatched<256u>(padded, local);
    if (padded.load() != 257 || local != 1) return false;
    std::atomic<uint64_t> shared{10};
    uint64_t last = 0;
    eng::tamer::RecordPoolWorkTimestamp(13, last, shared, 4);
    if (last != 13 || shared.load() != 10) return false;
    eng::tamer::RecordPoolWorkTimestamp(14, last, shared, 4);
    int32_t head = INT32_MIN, tail = INT32_MAX;
    uint8_t slots[] = {0, 0, 0, 1};
    return last == 14 && shared.load() == 14 && eng::tamer::HasQueuedItems(&head, &tail) &&
           !eng::tamer::HasQueuedItems(&tail, &head) && !eng::tamer::AnySleepingSlot<2, 1>(slots, 1) &&
           eng::tamer::AnySleepingSlot<2, 1>(slots, 2) &&
           eng::telemetry::Percentile({3.0, 1.0, 2.0}, 0.5) == 2.0;
}

int main() {
    if (!CheckSlabDiagnostics()) return 1;
    if (!CheckRuntimeCounters()) return 1;
    constexpr char input[] = "\xef\xbb\xbf[general]\nfeature=true\n";
    eng::ini::IniDoc ini;
    auto cleared = [&] {
        return !ini.IsLoaded() && !ini.HadBom() && ini.EntryCount() == 0 &&
               !ini.GetBool("general", "feature", false);
    };
    const char* paths[] = {nullptr, ""};
    for (const auto* path : paths) {
        if (!ini.LoadFromMemory(input, sizeof(input) - 1) || !ini.GetBool("general", "feature", false)) return 1;
        if (ini.LoadFromFile(path) || !cleared()) return 1;
    }

    wchar_t dir[MAX_PATH + 1]{}, path[MAX_PATH + 1]{};
    const DWORD n = GetTempPathW(MAX_PATH, dir);
    if (!n || n >= MAX_PATH || !GetTempFileNameW(dir, L"ini", 0, path)) return 1;
    HANDLE file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE | DELETE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        DeleteFileW(path);
        return 1;
    }
    DWORD written = 0;
    bool ok = WriteFile(file, input, sizeof(input) - 1, &written, nullptr) && written == sizeof(input) - 1;
    ok = ok && ini.LoadFromFileW(path) && ini.HadBom() && ini.GetBool("general", "feature", false);
    OVERLAPPED lock{};
    ok = ok && LockFileEx(file, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &lock);
    ok = ok && !ini.LoadFromFileW(path) && cleared();
    ok = ok && UnlockFileEx(file, 0, 1, 0, &lock);
    ok = ok && ini.LoadFromFileW(path) && ini.GetBool("general", "feature", false);
    CloseHandle(file);
    std::printf("%s empty paths, failed read, clean reload\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
