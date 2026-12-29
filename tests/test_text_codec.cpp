#include "text_codec.h"

#include <bit>
#include <charconv>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>

using namespace eng::text;

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #expr); \
    return 1; \
} } while (false)

static bool formatted(auto format, auto value, std::string_view expected) {
    char buf[64];
    std::memset(buf, '#', sizeof(buf));
    const size_t n = format(value, buf + 1);
    return n == expected.size() && std::string_view(buf + 1, n) == expected &&
           buf[0] == '#' && buf[n + 1] == '\0' && buf[n + 2] == '#';
}

static bool integer(auto format, auto value) {
    char expected[32];
    const auto result = std::to_chars(expected, expected + sizeof(expected), value);
    return result.ec == std::errc{} && formatted(format, value, {expected, result.ptr});
}

int main() {
    for (int32_t v : {INT32_MIN, -1001, -1000, -1, 0, 1, 10, 100, 1000, INT32_MAX}) {
        const uint32_t mag = v < 0 ? 0u - static_cast<uint32_t>(v) : static_cast<uint32_t>(v);
        char expected[32], output[32];
        const int len = std::snprintf(expected, sizeof(expected), "%s%u.%03u", v < 0 ? "-" : "", mag/1000, mag%1000);
        std::memset(output, '#', sizeof(output));
        char* end = AppendFixed1e3Fast(output + 1, v);
        CHECK(end == output + 1 + len && output[0] == '#' && *end == '#');
        CHECK(!std::memcmp(output + 1, expected, static_cast<size_t>(len)));
    }
    for (uint32_t i = 0; i <= 10001; ++i) {
        CHECK(integer(FormatUInt32Fast, i));
        CHECK(integer(FormatInt32Fast, -static_cast<int32_t>(i)));
    }
    CHECK(integer(FormatInt32Fast, INT32_MIN));
    CHECK(integer(FormatInt32Fast, INT32_MAX));
    CHECK(integer(FormatUInt32Fast, UINT32_MAX));
    CHECK(integer(FormatInt64Fast, INT64_MIN));
    CHECK(integer(FormatInt64Fast, INT64_MAX));
    CHECK(integer(FormatUInt64Fast, UINT64_MAX));
    for (uint64_t power = 1; ; power *= 10) {
        CHECK(integer(FormatUInt64Fast, power - 1));
        CHECK(integer(FormatUInt64Fast, power));
        CHECK(integer(FormatUInt64Fast, power + 1));
        if (power > UINT64_MAX / 10) break;
    }

    CHECK(formatted(FormatFixed1e5Fast, INT64_MIN, "-92233720368547.75808"));
    CHECK(formatted(FormatFixed1e5Fast, INT64_MAX, "92233720368547.75807"));
    CHECK(formatted(FormatFixed1e5Fast, -1, "-0.00001"));
    CHECK(formatted(FormatFixed1e5Fast, 1200100, "12.001"));
    CHECK(formatted(FormatFixed1e5Fast, 100000, "1"));
    CHECK(formatted(FormatFixedQ15Fast, 0, "0.00000"));
    CHECK(formatted(FormatFixedQ15Fast, -1, "-0.00003"));
    CHECK(formatted(FormatFixedQ15Fast, 32767, "0.99996"));
    CHECK(formatted(FormatFixedQ15Fast, INT64_MIN, "-281474976710656.00000"));
    CHECK(formatted(FormatFloat6Fast, -0.0f, "-0.000000"));
    CHECK(formatted(FormatFloat6Fast, 1.0f / 128, "0.007812"));
    CHECK(formatted(FormatFloat6Fast, 3.0f / 128, "0.023438"));
    char buf[128]{};
    CHECK(FormatFloat6Fast(1.0e9f, buf) == 0);
    CHECK(FormatFloat6Fast(std::numeric_limits<float>::infinity(), buf) == 0);
    CHECK(FormatFloat6Fast(std::numeric_limits<float>::quiet_NaN(), buf) == 0);

    int32_t i32 = 0;
    uint32_t u32 = 0;
    int64_t i64 = 0;
    float f = 0;
    CHECK(ParseInt32Fast("\t-999999999x", &i32) == 1 && i32 == -999999999);
    CHECK(ParseInt32Fast("0x10", &i32) == -1 && i32 == -999999999);
    CHECK(ParseInt32Fast("012", &i32) == -1);
    CHECK(ParseInt32Fast("1000000000", &i32) == -1);
    CHECK(ParseInt32Fast(nullptr, &i32) == 0);
    CHECK(ParseUInt32Fast(" +0000123", &u32) == 1 && u32 == 123);
    CHECK(ParseUInt32Fast("-1", &u32) == -1 && u32 == 123);
    CHECK(ParseUInt32Fast("", &u32) == 0);
    CHECK(ParseInt64Fast("-999999999999999999", &i64) == 1 && i64 == -999999999999999999LL);
    CHECK(ParseInt64Fast("1000000000000000000", &i64) == -1);
    CHECK(ParseFloatFast("-0.0", &f) == 1 && std::bit_cast<uint32_t>(f) == 0x80000000u);
    CHECK(ParseFloatFast(".0000000001", &f) == 1 && f == 1.0e-10f);
    CHECK(ParseFloatFast("1e3", &f) == -1 && f == 1.0e-10f);
    CHECK(ParseFloatFast(".", &f) == 0);
    CHECK(ParseFixed1e5Fast("-0.00001", &i64) == 1 && i64 == -1);
    CHECK(ParseFixed1e5Fast("12.123456", &i64) == 1 && i64 == 1212345);
    CHECK(ParseFixed1e5Fast("+012.3", &i64) == -1 && i64 == 1212345);
    CHECK(ParseFixed1e5Fast("", &i64) == 0);
    CHECK(FromStringFixed1e5Fast("+012.3", &i64) && i64 == 1230000);
    CHECK(!FromStringFixed1e5Fast("12.123456", &i64) && i64 == 1230000);

    CHECK(AsciiLower('A') == 'a' && AsciiLower('Z') == 'z' && AsciiLower(0xff) == 0xff);
    for (size_t len = 0; len <= 49; ++len) {
        for (size_t pos = 0; pos <= len; ++pos) {
            std::string s(len, 'x');
            if (pos < len) s[pos] = '"';
            if (pos + 1 < len) s[pos + 1] = '\\';
            if (pos + 2 < len) s[pos + 2] = '\0';
            std::string expected = "\"";
            for (char c : s) {
                if (c == '"' || c == '\\') expected += '\\';
                expected += c;
            }
            expected += '"';
            std::memset(buf, '#', sizeof(buf));
            const size_t n = QuoteSaveText(s.data(), len, buf + 1);
            CHECK(n == expected.size() && std::string_view(buf + 1, n) == expected);
            CHECK(buf[0] == '#' && buf[n + 1] == '#');
        }
    }

    std::string bytes;
    int calls = 0;
    auto write = [&](const char* data, int32_t n) {
        ++calls;
        bytes.append(data, static_cast<size_t>(n));
    };
    for (int depth = 0; depth <= 120; ++depth) {
        const std::string tabs(static_cast<size_t>(depth), '\t');
        bytes.clear();
        calls = 0;
        CHECK(WriteBlock<true>(depth, -1, write));
        CHECK(WriteBlock<false>(depth, -1, write));
        CHECK(bytes == "\n" + tabs + "{\n" + tabs + "}\n" && calls == 2);
    }
    bytes.clear();
    calls = 0;
    CHECK(!WriteBlock<true>(121, -1, write) && !WriteBlock<false>(121, -1, write));
    CHECK(WriteBlock<true>(121, 2, write) && bytes == "\n\t\t{\n" && calls == 1);
    bytes.clear();
    calls = 0;
    WriteIndent(64, "\t", 1, write);
    WriteIndent(3, " ", 1, write);
    WriteIndent(2, "..", 2, write);
    CHECK(bytes == std::string(64, '\t') + "   ...." && calls == 4);
    CHECK(FormatIndentedKey(buf, 2, "key", 3) == 6 && std::string_view(buf, 6) == "\t\tkey=");

    constexpr char input[] = "\nA\0B\n\nC\n";
    constexpr char expanded[] = "\r\nA\0B\r\n\r\nC\r\n";
    std::memset(buf, '#', sizeof(buf));
    std::memcpy(buf, input, sizeof(input));
    const size_t lines = CountNewlinesFast(buf, sizeof(input) - 1);
    CHECK(lines == 4 && CountNewlinesFast(nullptr, 0) == 0);
    ExpandNewlinesBackward(buf, sizeof(input) - 1, lines);
    CHECK(std::memcmp(buf, expanded, sizeof(expanded)) == 0 && buf[sizeof(expanded)] == '#');
    return 0;
}
