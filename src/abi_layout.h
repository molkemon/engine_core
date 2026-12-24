#pragma once
// Compile-time & runtime C++ ABI layout traits for MSVC x64 vs Clang/Itanium/libc++ targets.
// Enables thin game layers (Clausewitz MSVC and next-gen Jomini Clang/LLVM) to share container
// and vtable decoding without hardcoding ABI-specific magic offsets.
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace eng::abi {

enum class AbiKind : uint8_t {
    MsvcX64       = 0, // MSVC STL (std::string 32B SSO<=15, std::vector 24B, 1 dtor slot)
    ItaniumLibStd = 1, // Clang/GCC libstdc++ (std::string 32B ptr+len+buf, 2 dtor slots)
    ItaniumLibCxx = 2  // Clang libc++ (std::string 24B LSB-tagged SSO<=22, 2 dtor slots)
};

template <AbiKind Kind>
struct LayoutTraits;

template <>
struct LayoutTraits<AbiKind::MsvcX64> {
    static constexpr AbiKind kKind = AbiKind::MsvcX64;

    // MSVC std::basic_string<char> (x64, /MT Release, _ITERATOR_DEBUG_LEVEL=0)
    static constexpr size_t kStdStringSize         = 32u;
    static constexpr size_t kStdStringBufOff       = 0x00u;
    static constexpr size_t kStdStringSizeOff      = 0x10u;
    static constexpr size_t kStdStringCapOff       = 0x18u;
    static constexpr size_t kStdStringSsoThreshold = 15u;

    // std::vector<T>: { T* first; T* last; T* end; }
    static constexpr size_t kStdVectorSize         = 24u;
    static constexpr size_t kStdVectorBeginOff     = 0x00u;
    static constexpr size_t kStdVectorEndOff       = 0x08u;
    static constexpr size_t kStdVectorCapOff       = 0x10u;

    // VTable: single scalar deleting destructor slot; rtti meta at vtbl[-1] (COL ptr).
    static constexpr size_t kVTableDtorSlots       = 1u;
    static constexpr ptrdiff_t kVTableRttiOff      = -8;
};

template <>
struct LayoutTraits<AbiKind::ItaniumLibStd> {
    static constexpr AbiKind kKind = AbiKind::ItaniumLibStd;

    // libstdc++ ABI=1 std::__cxx11::basic_string<char>: { char* ptr; size_t len; union { char buf[16]; size_t cap; }; }
    static constexpr size_t kStdStringSize         = 32u;
    static constexpr size_t kStdStringPtrOff       = 0x00u;
    static constexpr size_t kStdStringSizeOff      = 0x08u;
    static constexpr size_t kStdStringBufOff       = 0x10u;
    static constexpr size_t kStdStringSsoThreshold = 15u;

    static constexpr size_t kStdVectorSize         = 24u;
    static constexpr size_t kStdVectorBeginOff     = 0x00u;
    static constexpr size_t kStdVectorEndOff       = 0x08u;
    static constexpr size_t kStdVectorCapOff       = 0x10u;

    // Itanium ABI: complete + deleting destructor occupy 2 vtable slots; typeinfo at vtbl[-1].
    static constexpr size_t kVTableDtorSlots       = 2u;
    static constexpr ptrdiff_t kVTableRttiOff      = -8;
};

template <>
struct LayoutTraits<AbiKind::ItaniumLibCxx> {
    static constexpr AbiKind kKind = AbiKind::ItaniumLibCxx;

    // libc++ default little-endian std::string (24B): bit 0 of byte 0 == 1 => long { cap, size, ptr }; else short { len<<1, chars[23] }.
    static constexpr size_t kStdStringSize         = 24u;
    static constexpr size_t kStdStringSsoThreshold = 22u;

    static constexpr size_t kStdVectorSize         = 24u;
    static constexpr size_t kStdVectorBeginOff     = 0x00u;
    static constexpr size_t kStdVectorEndOff       = 0x08u;
    static constexpr size_t kStdVectorCapOff       = 0x10u;

    static constexpr size_t kVTableDtorSlots       = 2u;
    static constexpr ptrdiff_t kVTableRttiOff      = -8;
};

template <AbiKind Kind>
inline std::string_view ReadStdStringView(const void* raw_str) noexcept {
    if (!raw_str) return {};
    const auto* p = reinterpret_cast<const uint8_t*>(raw_str);
    if constexpr (Kind == AbiKind::MsvcX64) {
        using T = LayoutTraits<AbiKind::MsvcX64>;
        const size_t len = *reinterpret_cast<const size_t*>(p + T::kStdStringSizeOff);
        const size_t cap = *reinterpret_cast<const size_t*>(p + T::kStdStringCapOff);
        if (cap <= T::kStdStringSsoThreshold) {
            return std::string_view(reinterpret_cast<const char*>(p + T::kStdStringBufOff),
                                    len <= T::kStdStringSsoThreshold ? len : T::kStdStringSsoThreshold);
        }
        const char* heap_ptr = *reinterpret_cast<const char* const*>(p + T::kStdStringBufOff);
        return heap_ptr ? std::string_view(heap_ptr, len) : std::string_view{};
    } else if constexpr (Kind == AbiKind::ItaniumLibStd) {
        using T = LayoutTraits<AbiKind::ItaniumLibStd>;
        const char*  ptr = *reinterpret_cast<const char* const*>(p + T::kStdStringPtrOff);
        const size_t len = *reinterpret_cast<const size_t*>(p + T::kStdStringSizeOff);
        return ptr ? std::string_view(ptr, len) : std::string_view{};
    } else {
        const uint8_t tag = p[0];
        if ((tag & 1u) == 0u) {
            const size_t len = static_cast<size_t>(tag >> 1u);
            return std::string_view(reinterpret_cast<const char*>(p + 1u), len <= 22u ? len : 22u);
        }
        const size_t len = *reinterpret_cast<const size_t*>(p + 0x08u);
        const char*  ptr = *reinterpret_cast<const char* const*>(p + 0x10u);
        return ptr ? std::string_view(ptr, len) : std::string_view{};
    }
}

template <AbiKind Kind, typename ElemT>
struct StdVectorSpan {
    const ElemT* data  = nullptr;
    size_t       count = 0u;
};

template <AbiKind Kind, typename ElemT>
inline StdVectorSpan<Kind, ElemT> ReadStdVectorSpan(const void* raw_vec) noexcept {
    StdVectorSpan<Kind, ElemT> out{};
    if (!raw_vec) return out;
    using T = LayoutTraits<Kind>;
    const auto* p = reinterpret_cast<const uint8_t*>(raw_vec);
    const auto* beg = *reinterpret_cast<const ElemT* const*>(p + T::kStdVectorBeginOff);
    const auto* end = *reinterpret_cast<const ElemT* const*>(p + T::kStdVectorEndOff);
    if (!beg || !end || end < beg) return out;
    out.data  = beg;
    out.count = static_cast<size_t>(end - beg);
    return out;
}

template <AbiKind Kind>
inline constexpr size_t AdjustVTableSlotAfterDtor(size_t msvc_slot_index,
                                                  size_t dtor_slot_index = 0u) noexcept {
    if constexpr (Kind == AbiKind::MsvcX64) {
        return msvc_slot_index;
    } else {
        return (msvc_slot_index > dtor_slot_index) ? (msvc_slot_index + 1u) : msvc_slot_index;
    }
}

} // namespace eng::abi
