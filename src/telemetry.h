#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <vector>

namespace eng::telemetry {

template <typename T>
struct alignas(64) PaddedAtomic {
    std::atomic<T> val;
    constexpr explicit PaddedAtomic(T init = T{}) noexcept : val(init) {}
    T load(std::memory_order mo = std::memory_order_seq_cst) const noexcept { return val.load(mo); }
    void store(T x, std::memory_order mo = std::memory_order_seq_cst) noexcept { val.store(x, mo); }
    T fetch_add(T x, std::memory_order mo = std::memory_order_seq_cst) noexcept { return val.fetch_add(x, mo); }
};
static_assert(sizeof(PaddedAtomic<uint64_t>) == 64 && sizeof(PaddedAtomic<uint32_t>) == 64);
using ColdStatCounter = PaddedAtomic<uint64_t>;

__forceinline void IncStat(std::atomic<uint64_t>& counter) noexcept {
    counter.store(counter.load(std::memory_order_relaxed) + 1u, std::memory_order_relaxed);
}

template<uint32_t Batch, class Counter>
__forceinline void BumpBatched(Counter& dst, uint32_t& local) noexcept {
    static_assert(Batch != 0u);
    const uint32_t n = ++local;
    if (n == 1u) {
        dst.fetch_add(1u, std::memory_order_relaxed);
    } else if (n > Batch) {
        dst.fetch_add(Batch, std::memory_order_relaxed);
        local = 1u;
    }
}

__forceinline void BumpStatCold4096(ColdStatCounter& dst, uint32_t& local) noexcept {
    BumpBatched<4096u>(dst.val, local);
}

inline double Percentile(std::vector<double> vals, double p) {
    if (vals.empty()) return 0.0;
    std::sort(vals.begin(), vals.end());
    const size_t idx = static_cast<size_t>(p * static_cast<double>(vals.size() - 1));
    return vals[(std::min)(idx, vals.size() - 1)];
}

}
