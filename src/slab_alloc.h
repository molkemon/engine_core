#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>

namespace eng::slab {

struct SlabStats {
    uint64_t alloc_hits;
    uint64_t free_hits;
    uint64_t realloc_hits;
    uint64_t size_hits;
    uint64_t passthrough_allocs;
    std::optional<uint64_t> rtl_mi_frees;
    uint64_t shielded_dlls;
    uint64_t current_commit_mb;
    uint64_t peak_commit_mb;
    bool     active;
};

struct SlabBinding {
    uintptr_t   host_base            = 0;
    const char* host_name            = "host.exe";
    const char* log_tag              = "engine";
    uintptr_t   rva_crt_heap_ptr     = 0;
    uintptr_t   rva_iat_heap_alloc   = 0;
    uintptr_t   rva_iat_heap_free    = 0;
    uintptr_t   rva_iat_heap_realloc = 0;
    uintptr_t   rva_iat_heap_size    = 0;
    size_t      max_alloc_bytes      = 0;
    bool        allow_under_wine     = false;
    bool        diagnostics          = false;
};

bool InitSlabAllocator(const SlabBinding& binding, const char* log_path);

bool InitSlabAllocatorAutoIat(uintptr_t host_base,
                              const char* host_name,
                              const char* log_tag,
                              const char* log_path,
                              size_t max_alloc_bytes = 0,
                              bool allow_under_wine = false,
                              bool diagnostics = false);

void ShutdownSlabAllocator();

SlabStats GetSlabStats();
const char* FormatFreeDiagnostics(const SlabStats& stats, char (&buf)[64]);

bool InitSlabArenaForTest();
void* TestSlabAlloc(size_t bytes, bool zero_mem);
void  TestSlabFree(void* ptr);
void* TestSlabReAlloc(void* ptr, size_t new_bytes, bool zero_mem, bool in_place_only);
size_t TestSlabSize(void* ptr);
bool  TestIsInSlabArena(const void* ptr);
bool  TestVerifyNtdllPrologues();

}

