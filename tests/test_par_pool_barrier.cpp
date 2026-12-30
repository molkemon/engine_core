#include "par_pool.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>

// The caller of DeterministicPool waits only for workers that signed on to its job. So a worker may arrive when the job is
// closed, the caller has left Dispatch and the data of the job is gone. Here everybody is stopped at arbitrary points.
namespace {

constexpr uint32_t kStallMs  = 10000u;
constexpr int32_t  kMaxItems = 512;

std::atomic<uint64_t> g_jobs{0};
std::atomic<bool>     g_stop{false};
std::atomic<uint32_t> g_thread_ids[64]{};
std::atomic<uint64_t> g_twice{0}, g_missed{0}, g_late{0}, g_worker_items{0};

// Never freed, so that an item that runs too late is counted instead of crashing.
struct JobData {
    std::atomic<uint32_t> alive{0};
    std::atomic<uint8_t>  seen[kMaxItems]{};
    eng::par::DeterministicPool* inner = nullptr;
    int32_t               throw_at = -1;
    std::atomic<uint32_t> inner_sum{0};
};
JobData g_data[8];

uint32_t Next(uint32_t& rng) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

void PauseUs(uint32_t us) {
    LARGE_INTEGER freq{}, now{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    const int64_t resume = now.QuadPart + static_cast<int64_t>(us) * freq.QuadPart / 1000000;
    do { YieldProcessor(); QueryPerformanceCounter(&now); } while (now.QuadPart < resume);
}

void RememberThread() {
    const uint32_t id = GetCurrentThreadId();
    for (auto& slot : g_thread_ids) {
        uint32_t have = slot.load(std::memory_order_relaxed);
        if (have == id) return;
        if (have == 0u && slot.compare_exchange_strong(have, id)) return;
        if (have == id) return;
    }
}

void Watchdog() {
    uint64_t last  = 0u;
    uint32_t still = 0u;
    while (!g_stop.load(std::memory_order_acquire)) {
        Sleep(100);
        const uint64_t now = g_jobs.load(std::memory_order_acquire);
        still = (now == last) ? still + 100u : 0u;
        last  = now;
        if (still >= kStallMs) {
            std::printf("[FAIL] job %llu never completed\n", static_cast<unsigned long long>(now + 1u));
            std::fflush(stdout);
            ExitProcess(1);
        }
    }
}

// Stops the caller or a worker for 20-300 us, as the scheduler does on a loaded machine.
void Interrupt(uint32_t seed) {
    uint32_t rng = seed;
    while (!g_stop.load(std::memory_order_acquire)) {
        PauseUs(Next(rng) % 150u);
        const uint32_t id = g_thread_ids[(rng >> 9) % 14u].load(std::memory_order_relaxed);
        HANDLE h = id ? OpenThread(THREAD_SUSPEND_RESUME, FALSE, id) : nullptr;
        if (!h) continue;
        if (SuspendThread(h) != static_cast<DWORD>(-1)) {
            PauseUs(20u + (rng >> 16) % 280u);
            ResumeThread(h);
        }
        CloseHandle(h);
    }
}

void Item(void* ctx, int32_t idx, std::atomic<int32_t>*) {
    auto& d = *reinterpret_cast<JobData*>(ctx);
    if (d.alive.load(std::memory_order_acquire) != 1u) { g_late.fetch_add(1u); return; }
    if (d.seen[idx].fetch_add(1u, std::memory_order_relaxed) != 0u) g_twice.fetch_add(1u);
    if (eng::par::DeterministicPool::CurrentWorkerIndex() != 0u) g_worker_items.fetch_add(1u, std::memory_order_relaxed);
    RememberThread();
    if (idx == d.throw_at && eng::par::DeterministicPool::CurrentWorkerIndex() == 0u) throw 1;
    if (d.inner && idx % 16 == 0) {
        d.inner->DispatchOrInline(0, 20, &d.inner_sum, [](void* c, int32_t i, std::atomic<int32_t>*) {
            reinterpret_cast<std::atomic<uint32_t>*>(c)->fetch_add(static_cast<uint32_t>(i) + 1u, std::memory_order_relaxed);
        });
    }
    for (int k = 0; k < (idx & 15) * 8; ++k) YieldProcessor();
}

bool Run(uint32_t run_ms, bool shutdowns) {
    eng::par::DeterministicPool pool;
    eng::par::PoolConfig cfg{};
    cfg.max_threads      = 12;
    cfg.spin_window_us   = 5u;
    cfg.inline_threshold = 1u;
    pool.Configure(cfg);
    RememberThread();

    std::atomic<bool> end_shutdowns{false};
    std::thread closer;
    std::atomic<uint32_t> closed{0};
    if (shutdowns) {
        closer = std::thread([&] {
            while (!end_shutdowns.load()) { Sleep(3); pool.Shutdown(false, true); closed.fetch_add(1u); }
        });
    }
    uint32_t rng = 0x9E3779B9u, wrong = 0u, thrown = 0u;
    const ULONGLONG end = GetTickCount64() + run_ms;
    for (uint32_t n = 0u; GetTickCount64() < end; ++n) {
        Next(rng);
        JobData& d = g_data[n % 8u];
        const int32_t count = 2 + static_cast<int32_t>(rng % static_cast<uint32_t>(kMaxItems - 2));
        for (auto& s : d.seen) s.store(0u, std::memory_order_relaxed);
        d.inner     = (rng & 0x30000u) == 0u ? &pool : nullptr;
        d.throw_at  = (rng & 0x1C0000u) == 0u ? static_cast<int32_t>((rng >> 8) % static_cast<uint32_t>(count)) : -1;
        d.inner_sum.store(0u);
        d.alive.store(1u, std::memory_order_release);
        bool left_early = false;
        try {
            if (pool.Dispatch(0, count, &d, &Item) == eng::par::DispatchResult::Busy) {  // Shutdown has the pool
                for (int32_t i = 0; i < count; ++i) Item(&d, i, nullptr);
            }
        } catch (int) {
            left_early = true;
            ++thrown;
        }
        d.alive.store(0u, std::memory_order_release);
        if (!left_early) {
            for (int32_t i = 0; i < count; ++i) if (d.seen[i].load() != 1u) g_missed.fetch_add(1u);
            if (d.inner && d.inner_sum.load() != 210u * static_cast<uint32_t>((count + 15) / 16)) ++wrong;
        }
        g_jobs.fetch_add(1u, std::memory_order_release);
        PauseUs((rng >> 8) % 16u);
    }
    if (shutdowns) { end_shutdowns.store(true); closer.join(); }
    pool.Shutdown(false, true);
    std::printf("  %s: %llu jobs, %llu items by workers, caller left early %u times, pool closed %u times; twice %llu, missed %llu, too late %llu, inner sums wrong %u\n",
                shutdowns ? "with shutdowns" : "plain", static_cast<unsigned long long>(g_jobs.load()),
                static_cast<unsigned long long>(g_worker_items.load()), thrown, closed.load(),
                static_cast<unsigned long long>(g_twice.load()), static_cast<unsigned long long>(g_missed.load()),
                static_cast<unsigned long long>(g_late.load()), wrong);
    std::fflush(stdout);
    return g_twice.load() == 0u && g_missed.load() == 0u && g_late.load() == 0u && wrong == 0u && g_worker_items.load() > 0u;
}

}

int main(int argc, char** argv) {
    const uint32_t run_ms = (argc > 1) ? static_cast<uint32_t>(std::atoi(argv[1])) * 1000u : 20000u;
    std::thread watchdog(Watchdog), one(Interrupt, 0x2545F491u), two(Interrupt, 0x6C078965u);
    bool ok = Run(run_ms / 2u, false);
    for (auto& t : g_thread_ids) t.store(0u);
    ok = Run(run_ms / 2u, true) && ok;
    g_stop.store(true, std::memory_order_release);
    watchdog.join(); one.join(); two.join();
    std::printf("%s\n", ok ? "[PASS] DeterministicPool barrier" : "[FAIL] DeterministicPool barrier");
    return ok ? 0 : 1;
}
