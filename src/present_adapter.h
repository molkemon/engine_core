#pragma once
#include <cstdint>

namespace eng::gfx {

enum class GraphicsBackend : uint8_t {
    Unknown = 0,
    Dxgi11  = 1,
    Dxgi12  = 2,
    Vulkan  = 3
};

struct PresentPolicy {
    bool     allow_tearing   = false;
    bool     force_vsync_off = false;
    bool     is_flip_model   = false;
    bool     is_windowed     = true;
    uint32_t min_interval    = 0u;
    uint32_t max_interval    = 1u;
};

struct PresentCallParams {
    uint32_t sync_interval = 0u;
    uint32_t flags         = 0u;
    bool     skip_present  = false;
};

struct PresentAdapterStats {
    uint64_t dxgi_present_calls     = 0;
    uint64_t dxgi_tearing_applied   = 0;
    uint64_t dxgi_present_skipped   = 0;
    uint64_t vk_present_calls       = 0;
    uint64_t vk_present_skipped     = 0;
    bool     dxgi_tearing_supported = false;
    bool     dxgi_hook_installed    = false;
    bool     vk_hook_installed      = false;
};

// Optional pre-present callback for frame governors; may adjust sync_interval/flags or set skip_present.
using DxgiPresentObserverFn   = void(__fastcall*)(void* swap_chain, PresentCallParams* params, void* user_ctx) noexcept;
using VulkanPresentObserverFn = bool(__fastcall*)(void* vk_queue, const void* present_info, void* user_ctx) noexcept;

// Dynamically probes DXGI 1.5 IDXGIFactory5::CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING).
// Zero static dxgi.dll IAT; safe on Win7/Wine (returns false).
bool ProbeDxgiAllowTearingSupport() noexcept;

// Pure DXGI Flip-Model Present parameter normalizer (enforces DXGI_PRESENT_ALLOW_TEARING invariants).
PresentCallParams NormalizeDxgiPresentParams(uint32_t sync_interval,
                                             uint32_t flags,
                                             const PresentPolicy& policy,
                                             bool tearing_supported) noexcept;

// Installs an atomic VTable hook on IDXGISwapChain::Present (slot 8) for DX11 or DX12 swap chains.
bool InstallDxgiSwapChainPresentHook(void* swap_chain,
                                     const PresentPolicy& policy,
                                     DxgiPresentObserverFn observer = nullptr,
                                     void* user_ctx = nullptr) noexcept;

void UpdateDxgiPresentPolicy(const PresentPolicy& policy) noexcept;

// Vulkan dynamic dispatch chain helper: wraps a vkGetDeviceProcAddr pointer so callers querying
// "vkQueuePresentKHR" receive an instrumented trampoline without any static vulkan-1.dll IAT.
using FnVkGetDeviceProcAddr = void*(__stdcall*)(void* device, const char* pName);
using FnVkQueuePresentKHR   = int32_t(__stdcall*)(void* queue, const void* pPresentInfo);

bool InstallVulkanPresentDispatchHook(FnVkGetDeviceProcAddr orig_get_device_proc_addr,
                                      VulkanPresentObserverFn observer,
                                      void* user_ctx,
                                      FnVkGetDeviceProcAddr* out_wrapped_proc_addr) noexcept;

// Directly wraps an already-resolved vkQueuePresentKHR pointer (e.g. from a game's dispatch table slot).
FnVkQueuePresentKHR WrapVulkanQueuePresent(FnVkQueuePresentKHR orig_queue_present,
                                           VulkanPresentObserverFn observer,
                                           void* user_ctx) noexcept;

PresentAdapterStats GetPresentAdapterStats() noexcept;
void ResetPresentAdapterForTest() noexcept;

}
