#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace eng::startup {

using DeferredStartupCallback = void(*)(void* user_ctx);

struct HostStartupLayout {
    uint16_t subsystem       = 0;
    bool     has_dynamic_crt = false;
    bool     is_early_boot   = false;
};

bool QueryHostStartupLayout(uintptr_t host_base, HostStartupLayout& out_layout) noexcept;

bool ScheduleDeferredStartup(DeferredStartupCallback cb, void* user_ctx = nullptr) noexcept;

void ModuleDirectory(void* module, char* out, size_t capacity);
void ModuleDirectory(void* module, wchar_t* out, size_t capacity);

template<auto Init, class Module>
inline void StartPlugin(Module module) {
    static std::atomic<bool> attaching{false};
    constexpr auto callback = +[](void* ctx) {
        Init(static_cast<Module>(ctx), !attaching.load(std::memory_order_acquire));
    };
    attaching.store(true, std::memory_order_release);
    const bool scheduled = ScheduleDeferredStartup(callback, module);
    attaching.store(false, std::memory_order_release);
    if (!scheduled) Init(module, false);
}

void CancelDeferredStartup() noexcept;

bool HasDeferredStartupFired() noexcept;

}
