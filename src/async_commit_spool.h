#pragma once
#include "parallel_save_arena.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <list>
#include <functional>
#include <string>
#include <vector>

namespace eng::save {

enum class SaveCommitMode : uint8_t {
    AsyncBackground = 0,
    SyncDirect      = 1
};

struct SaveCommitTelemetry {
    uint64_t jobs_submitted      = 0u;
    uint64_t jobs_completed      = 0u;
    uint64_t jobs_failed         = 0u;
    uint64_t last_handoff_us     = 0u;
    uint64_t last_compress_us    = 0u;
    uint64_t last_disk_commit_us = 0u;
    uint64_t last_raw_bytes      = 0u;
    uint64_t last_written_bytes  = 0u;
    uint32_t pending_jobs        = 0u;
    uint64_t last_failure_id     = 0u;
    uint32_t last_error          = 0u;
};

struct SaveCommitResult {
    uint64_t sequence;
    uint32_t error;
    bool synchronous;
    const std::wstring& target_path;
    const std::wstring& recovery_path;
};

struct SaveCommitRequest {
    std::wstring target_path;
    ShardedSavePayload payload;
    std::function<bool(const ShardedSavePayload&, std::vector<uint8_t>& out_bytes)> transform_fn;
    SaveCommitMode mode = SaveCommitMode::AsyncBackground;
    std::function<void(bool ok, uint64_t bytes_written)> on_complete;
    void (*on_result)(void*, const SaveCommitResult&) noexcept = nullptr;
    void* result_context = nullptr;
    bool keep_recovery_file = false;
    bool sync_if_worker_unavailable = false;
};

class AsyncCommitSpool {
public:
    explicit AsyncCommitSpool(size_t max_queue_depth = 8u) noexcept;
    ~AsyncCommitSpool();

    AsyncCommitSpool(const AsyncCommitSpool&) = delete;
    AsyncCommitSpool& operator=(const AsyncCommitSpool&) = delete;

    bool submit(SaveCommitRequest req, ShardedSavePayload* retry_payload = nullptr);
    static std::wstring NormalizeTargetPath(const std::wstring& path);

    void barrier_flush();
    bool barrier_flush_timeout(uint32_t timeout_ms) noexcept;

    bool RegisterForProcessExitFlush() noexcept;
    void UnregisterFromProcessExitFlush() noexcept;

    // Pass process_terminating=true ONLY in DllMain(DLL_PROCESS_DETACH, lpvReserved != nullptr) to avoid Loader Lock deadlock.
    void shutdown(bool process_terminating = false);

    SaveCommitTelemetry telemetry() const noexcept;
    bool is_worker_running() const noexcept;

private:
    struct CommitOutcome {
        uint32_t error          = 0u;
        uint64_t raw_bytes      = 0u;
        uint64_t written_bytes  = 0u;
        uint64_t compress_us    = 0u;
        uint64_t disk_commit_us = 0u;
        std::wstring recovery_path;
    };

    struct PendingCommit {
        uint64_t sequence;
        SaveCommitRequest request;
        uint32_t executing_tid = 0u;
        bool path_released = false;
    };
    using CommitList = std::list<PendingCommit>;

    static unsigned long __stdcall WorkerThreadEntry(void* param);
    void WorkerLoop();
    bool EnsureWorkerStartedLocked();
    CommitOutcome ExecuteCommit(const SaveCommitRequest& req) noexcept;
    bool IsCommitThreadLocked() const noexcept;
    bool HasEarlierCommit(CommitList::iterator until, const std::wstring& path) const noexcept;
    bool RunCommit(CommitList::iterator job, ShardedSavePayload* retry_payload = nullptr) noexcept;

    size_t                        max_queue_depth_ = 8u;
    mutable void*                 srw_storage_     = nullptr;
    void*                         cv_work_storage_ = nullptr;
    void*                         cv_space_storage_= nullptr;
    void*                         cv_idle_storage_ = nullptr;
    void*                         worker_handle_   = nullptr;

    CommitList                    commits_;
    uint64_t                      sequence_ = 0u;
    size_t                        queued_jobs_ = 0u;
    SaveCommitTelemetry           stats_{};
    uint32_t                      pending_jobs_        = 0u;
    uint32_t                      active_sync_commits_ = 0u;
    bool                          worker_started_  = false;
    bool                          worker_exited_   = true;
    bool                          accepting_       = true;
    bool                          stop_worker_     = false;
    std::atomic<bool>             terminating_{false};
    std::atomic<uint32_t>         worker_tid_{0u};
};

bool InstallProcessExitFlushBarrier(uintptr_t host_module_base) noexcept;

bool FlushAllRegisteredSpools(uint32_t timeout_ms = 15000u) noexcept;

}
