#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <emmintrin.h>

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

__forceinline uint8_t AsciiLower(uint8_t c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<uint8_t>(c + 32u) : c;
}

__forceinline size_t QuoteSaveText(const char* str, size_t len, char* buf) noexcept {
    size_t out = 0u;
    buf[out++] = '"';
    if (len >= 16) {
        const auto quote = _mm_set1_epi8('"');
        const auto slash = _mm_set1_epi8('\\');
        do {
            const auto bytes = _mm_loadu_si128(reinterpret_cast<const __m128i*>(str));
            const auto escapes = _mm_or_si128(_mm_cmpeq_epi8(bytes, quote), _mm_cmpeq_epi8(bytes, slash));
            if (_mm_movemask_epi8(escapes)) break;
            _mm_storeu_si128(reinterpret_cast<__m128i*>(buf + out), bytes);
            str += 16;
            len -= 16;
            out += 16;
        } while (len >= 16);
    }
    for (size_t i = 0u; i < len; ++i) {
        const char c = str[i];
        if (c == '\\' || c == '"') buf[out++] = '\\';
        buf[out++] = c;
    }
    buf[out++] = '"';
    return out;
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

inline char* AppendFixed1e3Fast(char* p, int32_t val) noexcept {
    uint32_t uval;
    if (val < 0) {
        *p++ = '-';
        uval = static_cast<uint32_t>(-static_cast<int64_t>(val));
    } else {
        uval = static_cast<uint32_t>(val);
    }
    uint32_t uwhole = static_cast<uint32_t>((static_cast<uint64_t>(uval) * 0x10624DD3ULL) >> 38);
    uint32_t ufrac  = uval - uwhole * 1000u;

    char tmp[12];
    char* t = tmp + 12;
    while (uwhole >= 100u) {
        uint32_t q = static_cast<uint32_t>((static_cast<uint64_t>(uwhole) * 0x51EB851FULL) >> 37);
        uint32_t r = uwhole - q * 100u;
        uwhole = q;
        t -= 2;
        t[0] = kDigitPairs[r * 2];
        t[1] = kDigitPairs[r * 2 + 1];
    }
    if (uwhole >= 10u) {
        t -= 2;
        t[0] = kDigitPairs[uwhole * 2];
        t[1] = kDigitPairs[uwhole * 2 + 1];
    } else {
        *--t = static_cast<char>('0' + uwhole);
    }
    size_t wlen = static_cast<size_t>((tmp + 12) - t);
    std::memcpy(p, t, wlen);
    p += wlen;

    *p++ = '.';
    uint32_t f_hi = (ufrac * 0x51EB851FULL) >> 37;
    uint32_t f_lo = ufrac - f_hi * 100u;
    p[0] = static_cast<char>('0' + f_hi);
    p[1] = kDigitPairs[f_lo * 2];
    p[2] = kDigitPairs[f_lo * 2 + 1];
    return p + 3;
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

inline int ParseFixed1e5Fast(const char* s, int64_t* out_val) noexcept {
    if (!s || !s[0]) return 0;
    const char* p = s;
    bool neg = false;
    if (*p == '-') {
        neg = true;
        ++p;
    } else if (*p == '+' || *p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        return -1;
    }
    if (*p < '0' || *p > '9') {
        return 0;
    }
    if (*p == '0' && p[1] >= '0' && p[1] <= '9') {
        return -1;
    }
    uint64_t ip = 0ULL;
    int digits = 0;
    while (*p >= '0' && *p <= '9') {
        if (++digits > 13) return -1;
        ip = ip * 10ULL + static_cast<uint64_t>(*p - '0');
        ++p;
    }
    int64_t signed_ip = neg ? -static_cast<int64_t>(ip) : static_cast<int64_t>(ip);

    if (*p == '\0') {
        *out_val = signed_ip * 100000LL;
        return 1;
    }
    if (*p != '.') {
        return -1;
    }
    ++p;
    int64_t frac = 0;
    static constexpr int64_t kPow10[5] = {10000LL, 1000LL, 100LL, 10LL, 1LL};
    for (int i = 0; i < 5 && *p != '\0'; ++i, ++p) {
        if (*p < '0' || *p > '9') return -1;
        frac += static_cast<int64_t>(*p - '0') * kPow10[i];
    }
    if (signed_ip < 0) frac = -frac;
    int64_t val = signed_ip * 100000LL + frac;
    if (neg && signed_ip == 0) val = -val;
    *out_val = val;
    return 1;
}

inline int ParseInt32Fast(const char* s, int32_t* out_val) noexcept {
    if (!s) return 0;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(s);
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == '\v' || *p == '\f') ++p;
    bool neg = false;
    if (*p == '-') { neg = true; ++p; }
    else if (*p == '+') { ++p; }
    if (*p < '0' || *p > '9') return 0;
    if (*p == '0') {
        const unsigned char n = p[1];
        if (n == 'x' || n == 'X' || (n >= '0' && n <= '7')) return -1;
        *out_val = 0;
        return 1;
    }
    int32_t acc = 0;
    int digits = 0;
    while (*p >= '0' && *p <= '9') {
        if (++digits > 9) return -1;
        acc = acc * 10 + static_cast<int32_t>(*p - '0');
        ++p;
    }
    *out_val = neg ? -acc : acc;
    return 1;
}

inline int ParseUInt32Fast(const char* s, uint32_t* out_val) noexcept {
    if (!s) return 0;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(s);
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == '\v' || *p == '\f') ++p;
    if (*p == '-') return -1;
    if (*p == '+') ++p;
    if (*p < '0' || *p > '9') return 0;
    uint32_t acc = 0u;
    int digits = 0;
    while (*p == '0') ++p;
    while (*p >= '0' && *p <= '9') {
        if (++digits > 9) return -1;
        acc = acc * 10u + static_cast<uint32_t>(*p - '0');
        ++p;
    }
    *out_val = acc;
    return 1;
}

inline int ParseInt64Fast(const char* s, int64_t* out_val) noexcept {
    if (!s) return 0;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(s);
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == '\v' || *p == '\f') ++p;
    bool neg = false;
    if (*p == '-') { neg = true; ++p; }
    else if (*p == '+') { ++p; }
    if (*p < '0' || *p > '9') return 0;
    uint64_t acc = 0ULL;
    int digits = 0;
    while (*p == '0') ++p;
    while (*p >= '0' && *p <= '9') {
        if (++digits > 18) return -1;
        acc = acc * 10ULL + static_cast<uint64_t>(*p - '0');
        ++p;
    }
    *out_val = neg ? -static_cast<int64_t>(acc) : static_cast<int64_t>(acc);
    return 1;
}

inline int ParseFloatFast(const char* s, float* out_val) noexcept {
    if (!s) return 0;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(s);
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == '\v' || *p == '\f') ++p;
    bool neg = false;
    if (*p == '-') { neg = true; ++p; }
    else if (*p == '+') { ++p; }
    if (*p == '0' && (p[1] == 'x' || p[1] == 'X')) return -1;
    if ((*p < '0' || *p > '9') && *p != '.') {
        if (*p == 'i' || *p == 'I' || *p == 'n' || *p == 'N') return -1;
        return 0;
    }

    uint64_t mant = 0ULL;
    int sig_digits = 0;
    int frac_digits = 0;
    bool any_digit = false;

    while (*p == '0') { any_digit = true; ++p; }
    while (*p >= '0' && *p <= '9') {
        any_digit = true;
        if (++sig_digits > 7) return -1;
        mant = mant * 10ULL + static_cast<uint64_t>(*p - '0');
        ++p;
    }
    if (*p == '.') {
        ++p;
        if (mant == 0ULL) {
            while (*p == '0') { any_digit = true; ++frac_digits; ++p; }
        }
        while (*p >= '0' && *p <= '9') {
            any_digit = true;
            if (++sig_digits > 7) return -1;
            mant = mant * 10ULL + static_cast<uint64_t>(*p - '0');
            ++frac_digits;
            ++p;
        }
    }
    if (!any_digit) return 0;
    if (*p == 'e' || *p == 'E') return -1;
    if (frac_digits > 10) return -1;

    static constexpr double kPow10D[11] = {
        1.0, 10.0, 100.0, 1000.0, 10000.0, 100000.0,
        1000000.0, 10000000.0, 100000000.0, 1000000000.0, 10000000000.0
    };
    double d = (frac_digits == 0)
        ? static_cast<double>(mant)
        : (static_cast<double>(mant) / kPow10D[frac_digits]);
    if (neg) d = -d;
    *out_val = static_cast<float>(d);
    return 1;
}

inline size_t FormatFloat6Fast(float v, char* dst) noexcept {
    uint32_t bits = 0u;
    std::memcpy(&bits, &v, 4u);
    const uint32_t exp = (bits >> 23) & 0xFFu;
    if (exp == 0xFFu) return 0u;
    const bool neg = (bits >> 31) != 0u;
    const double ad = std::fabs(static_cast<double>(v));
    if (ad >= 1.0e9) return 0u;

    const double scaled = ad * 1000000.0;
    const int64_t q = _mm_cvtsd_si64(_mm_set_sd(scaled));
    const uint64_t uq = static_cast<uint64_t>(q);
    const uint64_t ip = uq / 1000000ULL;
    const uint32_t fp = static_cast<uint32_t>(uq % 1000000ULL);

    char* p = dst;
    if (neg) *p++ = '-';
    p += FormatU64Core(ip, p);
    *p++ = '.';
    const uint32_t hi2 = fp / 10000u;
    const uint32_t rem = fp % 10000u;
    const uint32_t md2 = rem / 100u;
    const uint32_t lo2 = rem % 100u;
    p[0] = kDigitPairs[hi2 * 2u]; p[1] = kDigitPairs[hi2 * 2u + 1u];
    p[2] = kDigitPairs[md2 * 2u]; p[3] = kDigitPairs[md2 * 2u + 1u];
    p[4] = kDigitPairs[lo2 * 2u]; p[5] = kDigitPairs[lo2 * 2u + 1u];
    p += 6;
    *p = '\0';
    return static_cast<size_t>(p - dst);
}

inline bool FromStringFixed1e5Fast(const char* s, int64_t* out_val) noexcept {
    if (!s || !s[0]) return false;
    const char* p = s;
    bool neg = false;
    if (*p == '-') { neg = true; ++p; }
    else if (*p == '+') { ++p; }
    else if (*p < '0' || *p > '9') { return false; }

    uint64_t ip = 0ULL;
    int idigits = 0;
    while (*p >= '0' && *p <= '9') {
        if (++idigits > 13) return false;
        ip = ip * 10ULL + static_cast<uint64_t>(*p - '0');
        ++p;
    }
    int64_t sip = neg ? -static_cast<int64_t>(ip) : static_cast<int64_t>(ip);
    if (*p == '\0') {
        *out_val = sip * 100000LL;
        return true;
    }
    if (*p != '.') return false;
    ++p;
    int64_t frac = 0LL;
    int fdigits = 0;
    while (*p != '\0') {
        if (*p < '0' || *p > '9') return false;
        if (++fdigits > 5) return false;
        frac = frac * 10LL + static_cast<int64_t>(*p - '0');
        ++p;
    }
    static constexpr int64_t kScale[6] = {100000LL, 10000LL, 1000LL, 100LL, 10LL, 1LL};
    frac *= kScale[fdigits];
    if ((s[0] == '-' && sip == 0) || sip < 0) frac = -frac;
    *out_val = sip * 100000LL + frac;
    return true;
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

inline size_t CountNewlinesFast(const char* buf, size_t len) noexcept {
    if (!buf || len == 0u) return 0u;
    size_t count = 0u;
    const char* cur = buf;
    const char* const end = buf + len;
    while (cur < end) {
        const void* hit = std::memchr(cur, '\n', static_cast<size_t>(end - cur));
        if (!hit) break;
        ++count;
        cur = static_cast<const char*>(hit) + 1;
    }
    return count;
}

inline void ExpandNewlinesBackward(char* buf, size_t orig_len, size_t nl_count) noexcept {
    if (!buf || nl_count == 0u) return;
    size_t rd = orig_len;
    size_t wr = orig_len + nl_count;
    buf[wr] = '\0';
    while (rd > 0u) {
        const char c = buf[--rd];
        buf[--wr] = c;
        if (c == '\n') {
            buf[--wr] = '\r';
        }
    }
}

} // namespace eng::text
