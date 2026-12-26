#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace eng::text {

alignas(64) inline constexpr char kDigitPairs[201] =
    "0001020304050607080910111213141516171819"
    "2021222324252627282930313233343536373839"
    "4041424344454647484950515253545556575859"
    "6061626364656667686970717273747576777879"
    "8081828384858687888990919293949596979899";

__forceinline size_t FormatU64Core(uint64_t v, char* dst) noexcept {
    // Small counters and fixed-point integer parts need no temporary buffer.
    if (v < 10000u) {
        const uint32_t x = static_cast<uint32_t>(v);
        if (x < 10u) {
            dst[0] = static_cast<char>('0' + x);
            dst[1] = '\0';
            return 1;
        }
        char* out = dst;
        if (x >= 100u) {
            const uint32_t hi = x / 100u;
            if (hi < 10u) *out++ = static_cast<char>('0' + hi);
            else {
                std::memcpy(out, kDigitPairs + hi * 2u, 2u);
                out += 2;
            }
        }
        std::memcpy(out, kDigitPairs + (x % 100u) * 2u, 2u);
        out[2] = '\0';
        return static_cast<size_t>(out + 2 - dst);
    }
    char tmp[24];
    char* p = tmp + sizeof(tmp);
    do {
        const uint32_t rem = static_cast<uint32_t>(v % 10000ULL);
        v /= 10000ULL;
        p -= 4;
        std::memcpy(p, kDigitPairs + (rem / 100u) * 2u, 2u);
        std::memcpy(p + 2, kDigitPairs + (rem % 100u) * 2u, 2u);
    } while (v >= 10000ULL);
    if (v >= 100ULL) {
        const uint32_t rem = static_cast<uint32_t>(v) % 100u;
        v = static_cast<uint32_t>(v) / 100u;
        p -= 2;
        p[0] = kDigitPairs[rem * 2u];
        p[1] = kDigitPairs[rem * 2u + 1u];
    }
    if (v >= 10ULL) {
        const uint32_t rem = static_cast<uint32_t>(v);
        p -= 2;
        p[0] = kDigitPairs[rem * 2u];
        p[1] = kDigitPairs[rem * 2u + 1u];
    } else {
        *--p = static_cast<char>('0' + v);
    }
    const size_t len = static_cast<size_t>((tmp + sizeof(tmp)) - p);
    std::memcpy(dst, p, len);
    dst[len] = '\0';
    return len;
}

inline size_t FormatInt32Fast(int32_t v, char* dst) noexcept {
    if (v < 0) {
        *dst++ = '-';
        const uint64_t uv = static_cast<uint64_t>(-static_cast<int64_t>(v));
        return 1u + FormatU64Core(uv, dst);
    }
    return FormatU64Core(static_cast<uint64_t>(v), dst);
}

inline size_t FormatUInt32Fast(uint32_t v, char* dst) noexcept {
    return FormatU64Core(static_cast<uint64_t>(v), dst);
}

inline size_t FormatInt64Fast(int64_t v, char* dst) noexcept {
    if (v < 0) {
        *dst++ = '-';
        const uint64_t uv = 0ULL - static_cast<uint64_t>(v);
        return 1u + FormatU64Core(uv, dst);
    }
    return FormatU64Core(static_cast<uint64_t>(v), dst);
}

inline size_t FormatUInt64Fast(uint64_t v, char* dst) noexcept {
    return FormatU64Core(v, dst);
}

inline size_t FormatFixed1e5Fast(int64_t raw, char* dst) noexcept {
    char* p = dst;
    const bool neg = (raw < 0);
    const uint64_t abs_raw = neg ? (0ULL - static_cast<uint64_t>(raw)) : static_cast<uint64_t>(raw);
    const uint64_t ip = abs_raw / 100000ULL;
    const uint32_t fr = static_cast<uint32_t>(abs_raw - ip * 100000ULL);
    if (neg) *p++ = '-';
    p += FormatU64Core(ip, p);
    if (fr != 0u) {
        *p++ = '.';
        uint32_t f = fr;
        char fbuf[5];
        fbuf[4] = static_cast<char>('0' + (f % 10u)); f /= 10u;
        fbuf[3] = static_cast<char>('0' + (f % 10u)); f /= 10u;
        fbuf[2] = static_cast<char>('0' + (f % 10u)); f /= 10u;
        fbuf[1] = static_cast<char>('0' + (f % 10u)); f /= 10u;
        fbuf[0] = static_cast<char>('0' + f);
        int flen = 5;
        while (flen > 1 && fbuf[flen - 1] == '0') --flen;
        std::memcpy(p, fbuf, static_cast<size_t>(flen));
        p += flen;
    }
    *p = '\0';
    return static_cast<size_t>(p - dst);
}

inline size_t FormatFixedQ15Fast(int64_t raw, char* dst) noexcept {
    char* p = dst;
    const bool neg = (raw < 0);
    const uint64_t a = neg ? 0ULL - static_cast<uint64_t>(raw) : static_cast<uint64_t>(raw);
    const uint64_t ip = a >> 15;
    const uint32_t frac5 = static_cast<uint32_t>(((a & 32767u) * 100000ULL) >> 15);
    if (neg) *p++ = '-';
    p += FormatU64Core(ip, p);
    *p++ = '.';
    p[0] = static_cast<char>('0' + frac5 / 10000u);
    std::memcpy(p + 1, kDigitPairs + ((frac5 / 100u) % 100u) * 2u, 2);
    std::memcpy(p + 3, kDigitPairs + (frac5 % 100u) * 2u, 2);
    p += 5;
    *p = '\0';
    return static_cast<size_t>(p - dst);
}

struct SaveBlockText {
    static constexpr int32_t max_depth = 120;
    char open[max_depth + 1][max_depth + 3]{};
    char close[max_depth + 2]{};

    constexpr SaveBlockText() {
        for (int32_t d = 0; d <= max_depth; ++d) {
            open[d][0] = '\n';
            for (int32_t t = 1; t <= d; ++t) open[d][t] = '\t';
            open[d][d + 1] = '{';
            open[d][d + 2] = '\n';
        }
        for (int32_t t = 0; t < max_depth; ++t) close[t] = '\t';
        close[max_depth] = '}';
        close[max_depth + 1] = '\n';
    }
};
inline constexpr SaveBlockText kBlockText{};

__forceinline int32_t ClampSaveIndent(int32_t depth, int32_t cap) noexcept {
    if (depth <= 0) return 0;
    return (cap >= 0 && depth > cap) ? cap : depth;
}

template <class Write>
__forceinline void WriteIndent(int32_t depth, const char* tab_s, int32_t tab_len, Write&& write) {
    if (depth <= 0) return;
    if (tab_len == 1 && depth <= 64) {
        if (tab_s[0] == '\t') {
            write(kBlockText.close, depth);
            return;
        }
        char buf[64];
        std::memset(buf, tab_s[0], static_cast<size_t>(depth));
        write(buf, depth);
        return;
    }
    for (int32_t i = 0; i < depth; ++i) write(tab_s, tab_len);
}

template <bool Open, class Write>
__forceinline bool WriteBlock(int32_t depth, int32_t cap, Write&& write) {
    const int32_t emit = ClampSaveIndent(depth, cap);
    if (emit > SaveBlockText::max_depth) return false;
    if constexpr (Open) write(kBlockText.open[emit], emit + 3);
    else write(kBlockText.close + (SaveBlockText::max_depth - emit), emit + 2);
    return true;
}

__forceinline int32_t FormatIndentedKey(char* buf, int32_t indent, const char* key, uint32_t len) noexcept {
    if (indent > 0) std::memset(buf, '\t', static_cast<size_t>(indent));
    if (len > 0u) std::memcpy(buf + indent, key, len);
    const int32_t pos = indent + static_cast<int32_t>(len);
    buf[pos] = '=';
    return pos + 1;
}

} // namespace eng::text
