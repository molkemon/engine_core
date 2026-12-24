#pragma once
// DX12 dxcompiler.dll (IDxcCompiler3::Compile) disk-cache scaffold.
// Zero static dxcompiler.dll IAT, zero .tls; reuses eng::gfx::LoadCachedShaderBlob / SaveCachedShaderBlob
// (including the single-file append-only MMAP shader_pack.bin cache).
#include "d3d_shader_cache.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace eng::gfx {

struct DxcBufferView {
    const void* ptr      = nullptr;
    size_t      size     = 0;
    uint32_t    encoding = 0;
};

struct DxcCacheStats {
    uint64_t hits   = 0;
    uint64_t misses = 0;
    uint64_t saved  = 0;
};

inline ShaderCacheKey ComputeDxcCompileCacheKey(const DxcBufferView& source,
                                                const wchar_t* const* args,
                                                uint32_t arg_count) noexcept {
    // Domain-separate DXIL/DXC entries from FXC/DXBC entries using distinct prefix & flags.
    constexpr uint32_t kDxcDomainTag1 = 0x4458494Cu; // 'DXIL'
    constexpr uint32_t kDxcDomainTag2 = 0x00030001u; // IDxcCompiler3 v1

    ShaderCacheKey key = ComputeShaderCacheKey(
        source.ptr, source.size,
        "dxc_compile_v3", "dxil",
        kDxcDomainTag1 ^ source.encoding,
        kDxcDomainTag2 ^ arg_count,
        nullptr);

    auto mix64 = [](uint64_t h, uint64_t v) noexcept -> uint64_t {
        h ^= v;
        h *= 0x100000001B3ULL;
        h ^= (h >> 33);
        return h;
    };

    if (args && arg_count > 0u) {
        for (uint32_t i = 0u; i < arg_count; ++i) {
            key.h1 = mix64(key.h1, 0xFF00ULL + i);
            key.h2 = mix64(key.h2, 0xAA00ULL + i);
            const wchar_t* w = args[i];
            if (!w) continue;
            while (*w) {
                const uint64_t ch = static_cast<uint16_t>(*w++);
                key.h1 = mix64(key.h1, ch);
                key.h2 = mix64(key.h2, (ch << 16) ^ 0x9E3779B97F4A7C15ULL);
            }
        }
    }
    return key;
}

// Lookup/store adapter for DX12 Jomini thin layers hooking IDxcCompiler3::Compile (vtable slot 3).
class DxcDiskCacheBridge {
public:
    void Configure(const wchar_t* cache_dir) noexcept {
        cache_dir_.clear();
        if (cache_dir && cache_dir[0]) {
            const size_t n = wcslen(cache_dir);
            cache_dir_.assign(cache_dir, cache_dir + n + 1u);
        }
    }

    bool TryLoadDxil(const DxcBufferView& source,
                     const wchar_t* const* args,
                     uint32_t arg_count,
                     std::vector<uint8_t>& out_dxil,
                     ShaderCacheKey* out_key = nullptr) noexcept {
        if (cache_dir_.empty() || !source.ptr || source.size == 0u) return false;
        const ShaderCacheKey key = ComputeDxcCompileCacheKey(source, args, arg_count);
        if (out_key) *out_key = key;
        if (LoadCachedShaderBlob(cache_dir_.data(), key, out_dxil)) {
            hits_.fetch_add(1u, std::memory_order_relaxed);
            return true;
        }
        misses_.fetch_add(1u, std::memory_order_relaxed);
        return false;
    }

    bool SaveDxil(const ShaderCacheKey& key, const void* dxil_bytes, size_t dxil_size) noexcept {
        if (cache_dir_.empty() || !dxil_bytes || dxil_size == 0u) return false;
        if (SaveCachedShaderBlob(cache_dir_.data(), key, dxil_bytes, dxil_size)) {
            saved_.fetch_add(1u, std::memory_order_relaxed);
            return true;
        }
        return false;
    }

    DxcCacheStats Stats() const noexcept {
        return DxcCacheStats{
            hits_.load(std::memory_order_relaxed),
            misses_.load(std::memory_order_relaxed),
            saved_.load(std::memory_order_relaxed)
        };
    }

private:
    std::vector<wchar_t>  cache_dir_;
    std::atomic<uint64_t> hits_{0u};
    std::atomic<uint64_t> misses_{0u};
    std::atomic<uint64_t> saved_{0u};
};

} // namespace eng::gfx
