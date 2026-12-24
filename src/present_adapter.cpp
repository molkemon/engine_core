#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "present_adapter.h"
#include "hook_util.h"
#include "virtual_arena.h"
#include <atomic>
#include <cstring>

namespace eng::gfx {

namespace {

constexpr uint32_t kDxgiPresentTest         = 0x00000001u;
constexpr uint32_t kDxgiPresentAllowTearing = 0x00000200u;
constexpr uint32_t kDxgiFeatureAllowTearing = 0u;
constexpr size_t   kSwapChainPresentSlot    = 8u;

struct LocalGuid {
    uint32_t data1;
    uint16_t data2;
    uint16_t data3;
    uint8_t  data4[8];
};

// IID_IDXGIFactory1 = {770aae78-f26f-4dba-a829-253c83d1b387}
constexpr LocalGuid kIidDxgiFactory1 = {
    0x770AAE78u, 0xF26Fu, 0x4DBAu,
    { 0xA8u, 0x29u, 0x25u, 0x3Cu, 0x83u, 0xD1u, 0xB3u, 0x87u }
};

// IID_IDXGIFactory5 = {7632e1f5-ee65-4dca-87fd-84cd75f8838d}
constexpr LocalGuid kIidDxgiFactory5 = {
    0x7632E1F5u, 0xEE65u, 0x4DCAu,
    { 0x87u, 0xFDu, 0x84u, 0xCDu, 0x75u, 0xF8u, 0x83u, 0x8Du }
};

using FnCreateDxgiFactory1 = long(__stdcall*)(const LocalGuid* riid, void** ppFactory);
using FnIUnknownQueryInterface = long(__stdcall*)(void* self, const LocalGuid* riid, void** ppv);
using FnIUnknownRelease        = unsigned long(__stdcall*)(void* self);
using FnFactory5CheckFeature   = long(__stdcall*)(void* self, uint32_t feature, void* data, uint32_t data_size);
using FnSwapChainPresent       = long(__stdcall*)(void* swap_chain, uint32_t sync_interval, uint32_t flags);

std::atomic<int>                  g_tearing_probe_state{0};
std::atomic<bool>                 g_tearing_supported{false};

std::atomic<FnSwapChainPresent>   g_orig_dxgi_present{nullptr};
std::atomic<DxgiPresentObserverFn> g_dxgi_observer{nullptr};
std::atomic<void*>                g_dxgi_user_ctx{nullptr};
std::atomic<uint32_t>             g_dxgi_policy_bits{0u};
std::atomic<uint64_t>             g_dxgi_present_calls{0u};
std::atomic<uint64_t>             g_dxgi_tearing_applied{0u};
std::atomic<uint64_t>             g_dxgi_present_skipped{0u};

std::atomic<FnVkGetDeviceProcAddr>   g_orig_vk_gdpa{nullptr};
std::atomic<FnVkQueuePresentKHR>     g_orig_vk_present{nullptr};
std::atomic<VulkanPresentObserverFn> g_vk_observer{nullptr};
std::atomic<void*>                   g_vk_user_ctx{nullptr};
std::atomic<uint64_t>                g_vk_present_calls{0u};
std::atomic<uint64_t>                g_vk_present_skipped{0u};

uint32_t PackPolicy(const PresentPolicy& p) noexcept {
    uint32_t bits = 0u;
    if (p.allow_tearing)   bits |= (1u << 0);
    if (p.force_vsync_off) bits |= (1u << 1);
    if (p.is_flip_model)   bits |= (1u << 2);
    if (p.is_windowed)     bits |= (1u << 3);
    bits |= ((p.min_interval & 0xFu) << 8);
    bits |= ((p.max_interval & 0xFu) << 12);
    return bits;
}

PresentPolicy UnpackPolicy(uint32_t bits) noexcept {
    PresentPolicy p{};
    p.allow_tearing   = (bits & (1u << 0)) != 0u;
    p.force_vsync_off = (bits & (1u << 1)) != 0u;
    p.is_flip_model   = (bits & (1u << 2)) != 0u;
    p.is_windowed     = (bits & (1u << 3)) != 0u;
    p.min_interval    = (bits >> 8) & 0xFu;
    p.max_interval    = (bits >> 12) & 0xFu;
    return p;
}

long __stdcall DetourDxgiSwapChainPresent(void* swap_chain, uint32_t sync_interval, uint32_t flags) noexcept {
    g_dxgi_present_calls.fetch_add(1u, std::memory_order_relaxed);
    const PresentPolicy pol = UnpackPolicy(g_dxgi_policy_bits.load(std::memory_order_acquire));
    PresentCallParams params = NormalizeDxgiPresentParams(
        sync_interval, flags, pol, g_tearing_supported.load(std::memory_order_relaxed));

    if (const auto obs = g_dxgi_observer.load(std::memory_order_acquire)) {
        obs(swap_chain, &params, g_dxgi_user_ctx.load(std::memory_order_acquire));
    }
    if (params.skip_present) {
        g_dxgi_present_skipped.fetch_add(1u, std::memory_order_relaxed);
        return 0L; // S_OK
    }
    if ((params.flags & kDxgiPresentAllowTearing) != 0u && (flags & kDxgiPresentAllowTearing) == 0u) {
        g_dxgi_tearing_applied.fetch_add(1u, std::memory_order_relaxed);
    }
    const auto orig = g_orig_dxgi_present.load(std::memory_order_acquire);
    return orig ? orig(swap_chain, params.sync_interval, params.flags) : 0L;
}

int32_t __stdcall DetourVkQueuePresentKHR(void* queue, const void* present_info) noexcept {
    g_vk_present_calls.fetch_add(1u, std::memory_order_relaxed);
    if (const auto obs = g_vk_observer.load(std::memory_order_acquire)) {
        if (!obs(queue, present_info, g_vk_user_ctx.load(std::memory_order_acquire))) {
            g_vk_present_skipped.fetch_add(1u, std::memory_order_relaxed);
            return 0; // VK_SUCCESS
        }
    }
    const auto orig = g_orig_vk_present.load(std::memory_order_acquire);
    return orig ? orig(queue, present_info) : 0;
}

void* __stdcall DetourVkGetDeviceProcAddr(void* device, const char* name) noexcept {
    const auto orig = g_orig_vk_gdpa.load(std::memory_order_acquire);
    if (!orig) return nullptr;
    void* fn = orig(device, name);
    if (fn && name && std::strcmp(name, "vkQueuePresentKHR") == 0) {
        g_orig_vk_present.store(reinterpret_cast<FnVkQueuePresentKHR>(fn), std::memory_order_release);
        (void)eng::mem::RegisterCfgValidCallTarget(reinterpret_cast<void*>(&DetourVkQueuePresentKHR));
        return reinterpret_cast<void*>(&DetourVkQueuePresentKHR);
    }
    return fn;
}

} // namespace

bool ProbeDxgiAllowTearingSupport() noexcept {
    if (g_tearing_probe_state.load(std::memory_order_acquire) == 2) {
        return g_tearing_supported.load(std::memory_order_relaxed);
    }
    int exp = 0;
    if (!g_tearing_probe_state.compare_exchange_strong(exp, 1, std::memory_order_acq_rel)) {
        while (g_tearing_probe_state.load(std::memory_order_acquire) != 2) {
            YieldProcessor();
        }
        return g_tearing_supported.load(std::memory_order_relaxed);
    }

    bool supported = false;
    HMODULE dxgi = GetModuleHandleW(L"dxgi.dll");
    bool loaded_here = false;
    if (!dxgi) {
        dxgi = LoadLibraryW(L"dxgi.dll");
        loaded_here = (dxgi != nullptr);
    }
    if (dxgi) {
        const auto pCreateFactory1 = reinterpret_cast<FnCreateDxgiFactory1>(
            GetProcAddress(dxgi, "CreateDXGIFactory1"));
        if (pCreateFactory1) {
            void* factory1 = nullptr;
            if (pCreateFactory1(&kIidDxgiFactory1, &factory1) >= 0 && factory1) {
                auto** vtbl1 = *reinterpret_cast<void***>(factory1);
                const auto qi  = reinterpret_cast<FnIUnknownQueryInterface>(vtbl1[0]);
                const auto rel = reinterpret_cast<FnIUnknownRelease>(vtbl1[2]);
                void* factory5 = nullptr;
                if (qi && qi(factory1, &kIidDxgiFactory5, &factory5) >= 0 && factory5) {
                    auto** vtbl5 = *reinterpret_cast<void***>(factory5);
                    // IDXGIFactory5::CheckFeatureSupport is slot 29 (IUnknown:3 + IDXGIObject:4 + IDXGIFactory:5
                    // + IDXGIFactory1:2 + IDXGIFactory2:11 + IDXGIFactory3:1 + IDXGIFactory4:3 -> index 29).
                    const auto check_feat = reinterpret_cast<FnFactory5CheckFeature>(vtbl5[29]);
                    const auto rel5       = reinterpret_cast<FnIUnknownRelease>(vtbl5[2]);
                    BOOL allow = FALSE;
                    if (check_feat &&
                        check_feat(factory5, kDxgiFeatureAllowTearing, &allow, sizeof(allow)) >= 0) {
                        supported = (allow != FALSE);
                    }
                    if (rel5) rel5(factory5);
                }
                if (rel) rel(factory1);
            }
        }
        if (loaded_here) {
            FreeLibrary(dxgi);
        }
    }

    g_tearing_supported.store(supported, std::memory_order_release);
    g_tearing_probe_state.store(2, std::memory_order_release);
    return supported;
}

PresentCallParams NormalizeDxgiPresentParams(uint32_t sync_interval,
                                             uint32_t flags,
                                             const PresentPolicy& policy,
                                             bool tearing_supported) noexcept {
    PresentCallParams out{};
    out.sync_interval = sync_interval;
    out.flags         = flags;

    if ((flags & kDxgiPresentTest) != 0u) {
        return out;
    }
    if (policy.force_vsync_off) {
        out.sync_interval = 0u;
    } else {
        if (out.sync_interval < policy.min_interval) out.sync_interval = policy.min_interval;
        if (policy.max_interval >= policy.min_interval && out.sync_interval > policy.max_interval) {
            out.sync_interval = policy.max_interval;
        }
    }

    if (out.sync_interval == 0u &&
        policy.allow_tearing &&
        tearing_supported &&
        policy.is_flip_model &&
        policy.is_windowed) {
        out.flags |= kDxgiPresentAllowTearing;
    } else if (out.sync_interval != 0u) {
        out.flags &= ~kDxgiPresentAllowTearing;
    }
    return out;
}

bool InstallDxgiSwapChainPresentHook(void* swap_chain,
                                     const PresentPolicy& policy,
                                     DxgiPresentObserverFn observer,
                                     void* user_ctx) noexcept {
    if (!swap_chain) return false;
    void** vtbl = *reinterpret_cast<void***>(swap_chain);
    if (!vtbl || !vtbl[kSwapChainPresentSlot]) return false;

    (void)ProbeDxgiAllowTearingSupport();
    g_dxgi_policy_bits.store(PackPolicy(policy), std::memory_order_release);
    g_dxgi_observer.store(observer, std::memory_order_release);
    g_dxgi_user_ctx.store(user_ctx, std::memory_order_release);

    void* orig = nullptr;
    const uintptr_t slot_addr   = reinterpret_cast<uintptr_t>(vtbl + kSwapChainPresentSlot);
    const uintptr_t expected_fn = reinterpret_cast<uintptr_t>(vtbl[kSwapChainPresentSlot]);
    if (!perf_hook::InstallVTableHook("DXGI_SwapChain_Present",
                                      slot_addr,
                                      expected_fn,
                                      reinterpret_cast<void*>(&DetourDxgiSwapChainPresent),
                                      &orig)) {
        return false;
    }
    g_orig_dxgi_present.store(reinterpret_cast<FnSwapChainPresent>(orig), std::memory_order_release);
    (void)eng::mem::RegisterCfgValidCallTarget(reinterpret_cast<void*>(&DetourDxgiSwapChainPresent));
    return true;
}

void UpdateDxgiPresentPolicy(const PresentPolicy& policy) noexcept {
    g_dxgi_policy_bits.store(PackPolicy(policy), std::memory_order_release);
}

bool InstallVulkanPresentDispatchHook(FnVkGetDeviceProcAddr orig_get_device_proc_addr,
                                      VulkanPresentObserverFn observer,
                                      void* user_ctx,
                                      FnVkGetDeviceProcAddr* out_wrapped_proc_addr) noexcept {
    if (!orig_get_device_proc_addr || !out_wrapped_proc_addr) return false;
    g_orig_vk_gdpa.store(orig_get_device_proc_addr, std::memory_order_release);
    g_vk_observer.store(observer, std::memory_order_release);
    g_vk_user_ctx.store(user_ctx, std::memory_order_release);
    (void)eng::mem::RegisterCfgValidCallTarget(reinterpret_cast<void*>(&DetourVkGetDeviceProcAddr));
    *out_wrapped_proc_addr = &DetourVkGetDeviceProcAddr;
    return true;
}

FnVkQueuePresentKHR WrapVulkanQueuePresent(FnVkQueuePresentKHR orig_queue_present,
                                           VulkanPresentObserverFn observer,
                                           void* user_ctx) noexcept {
    if (!orig_queue_present) return nullptr;
    g_orig_vk_present.store(orig_queue_present, std::memory_order_release);
    g_vk_observer.store(observer, std::memory_order_release);
    g_vk_user_ctx.store(user_ctx, std::memory_order_release);
    (void)eng::mem::RegisterCfgValidCallTarget(reinterpret_cast<void*>(&DetourVkQueuePresentKHR));
    return &DetourVkQueuePresentKHR;
}

PresentAdapterStats GetPresentAdapterStats() noexcept {
    PresentAdapterStats s{};
    s.dxgi_present_calls     = g_dxgi_present_calls.load(std::memory_order_relaxed);
    s.dxgi_tearing_applied   = g_dxgi_tearing_applied.load(std::memory_order_relaxed);
    s.dxgi_present_skipped   = g_dxgi_present_skipped.load(std::memory_order_relaxed);
    s.vk_present_calls       = g_vk_present_calls.load(std::memory_order_relaxed);
    s.vk_present_skipped     = g_vk_present_skipped.load(std::memory_order_relaxed);
    s.dxgi_tearing_supported = g_tearing_supported.load(std::memory_order_relaxed);
    s.dxgi_hook_installed    = (g_orig_dxgi_present.load(std::memory_order_acquire) != nullptr);
    s.vk_hook_installed      = (g_orig_vk_gdpa.load(std::memory_order_acquire) != nullptr ||
                                g_orig_vk_present.load(std::memory_order_acquire) != nullptr);
    return s;
}

void ResetPresentAdapterForTest() noexcept {
    g_orig_dxgi_present.store(nullptr, std::memory_order_release);
    g_dxgi_observer.store(nullptr, std::memory_order_release);
    g_dxgi_user_ctx.store(nullptr, std::memory_order_release);
    g_dxgi_policy_bits.store(0u, std::memory_order_release);
    g_dxgi_present_calls.store(0u, std::memory_order_relaxed);
    g_dxgi_tearing_applied.store(0u, std::memory_order_relaxed);
    g_dxgi_present_skipped.store(0u, std::memory_order_relaxed);
    g_orig_vk_gdpa.store(nullptr, std::memory_order_release);
    g_orig_vk_present.store(nullptr, std::memory_order_release);
    g_vk_observer.store(nullptr, std::memory_order_release);
    g_vk_user_ctx.store(nullptr, std::memory_order_release);
    g_vk_present_calls.store(0u, std::memory_order_relaxed);
    g_vk_present_skipped.store(0u, std::memory_order_relaxed);
}

} // namespace eng::gfx
