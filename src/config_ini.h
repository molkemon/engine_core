#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace eng::ini {

namespace detail {

inline char AsciiLower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
}

inline std::string AsciiLowerStr(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = AsciiLower(c);
    return out;
}

inline std::string TrimAscii(const std::string& s) {
    size_t b = 0;
    size_t e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return s.substr(b, e - b);
}

inline std::string StripInlineComment(const std::string& s) {
    bool in_quotes = false;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '"') {
            in_quotes = !in_quotes;
        } else if (!in_quotes && (c == ';' || c == '#')) {
            return s.substr(0, i);
        }
    }
    return s;
}

inline std::string Unquote(const std::string& s) {
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

inline std::wstring PathToWide(const char* path) {
    if (!path || !path[0]) return {};
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);
    UINT cp = CP_UTF8;
    if (n <= 0) {
        cp = CP_ACP;
        n = MultiByteToWideChar(cp, 0, path, -1, nullptr, 0);
    }
    if (n <= 1) return {};
    std::wstring out(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(cp, 0, path, -1, out.data(), n);
    return out;
}

} // namespace detail

class IniDoc {
public:
    struct Entry {
        std::string section_lc;
        std::string key_lc;
        std::string section_raw;
        std::string key_raw;
        std::string value;
        mutable bool queried = false;
    };

    bool LoadFromFileW(const wchar_t* path) {
        entries_.clear();
        loaded_ = false;
        had_bom_ = false;
        if (!path || !path[0]) return false;

        HANDLE hf = CreateFileW(path, GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf == INVALID_HANDLE_VALUE) return false;

        LARGE_INTEGER fsz{};
        if (!GetFileSizeEx(hf, &fsz) || fsz.QuadPart < 0 || fsz.QuadPart > (4LL * 1024LL * 1024LL)) {
            CloseHandle(hf);
            return false;
        }

        std::string raw(static_cast<size_t>(fsz.QuadPart), '\0');
        size_t total_read = 0;
        while (total_read < raw.size()) {
            DWORD chunk = static_cast<DWORD>(raw.size() - total_read);
            DWORD got = 0;
            if (!ReadFile(hf, raw.data() + total_read, chunk, &got, nullptr) || got == 0) break;
            total_read += got;
        }
        CloseHandle(hf);
        raw.resize(total_read);

        ParseBuffer(raw);
        loaded_ = true;
        return true;
    }

    bool LoadFromFile(const char* path) {
        std::wstring wpath = detail::PathToWide(path);
        if (wpath.empty()) return false;
        return LoadFromFileW(wpath.c_str());
    }

    bool LoadFromMemory(const char* data, size_t len) {
        entries_.clear();
        loaded_ = false;
        had_bom_ = false;
        if (!data) return false;
        ParseBuffer(std::string(data, len));
        loaded_ = true;
        return true;
    }

    [[nodiscard]] bool IsLoaded() const noexcept { return loaded_; }
    [[nodiscard]] bool HadBom() const noexcept { return had_bom_; }
    [[nodiscard]] size_t EntryCount() const noexcept { return entries_.size(); }

    [[nodiscard]] bool HasKey(const char* section, const char* key) const {
        return FindEntry(section, key, false) != nullptr;
    }

    int GetInt(const char* section, const char* key, int default_val) const {
        const Entry* e = FindEntry(section, key, true);
        if (!e || e->value.empty()) return default_val;
        const std::string lc = detail::AsciiLowerStr(e->value);
        if (lc == "true" || lc == "yes" || lc == "on") return 1;
        if (lc == "false" || lc == "no" || lc == "off") return 0;
        char* endp = nullptr;
        long v = std::strtol(e->value.c_str(), &endp, 0);
        if (endp == e->value.c_str()) return default_val;
        return static_cast<int>(v);
    }

    int GetIntClamped(const char* section, const char* key, int default_val, int min_val, int max_val) const {
        int v = GetInt(section, key, default_val);
        if (v < min_val) v = min_val;
        if (v > max_val) v = max_val;
        return v;
    }

    bool GetBool(const char* section, const char* key, bool default_val) const {
        return GetInt(section, key, default_val ? 1 : 0) != 0;
    }

    void GetString(const char* section, const char* key, const char* default_val,
                   char* out_buf, size_t out_cap) const {
        if (!out_buf || out_cap == 0) return;
        const Entry* e = FindEntry(section, key, true);
        const char* src = (e != nullptr) ? e->value.c_str() : (default_val ? default_val : "");
        strncpy_s(out_buf, out_cap, src, _TRUNCATE);
    }

    size_t FormatUnknownKeys(char* out_buf, size_t out_cap) const {
        if (!out_buf || out_cap == 0) return 0;
        out_buf[0] = '\0';
        size_t unknown_count = 0;
        size_t pos = 0;
        for (const auto& e : entries_) {
            if (e.queried) continue;
            ++unknown_count;
            char item[160] = {};
            int n = _snprintf_s(item, sizeof(item), _TRUNCATE, "%s%s.%s",
                                (pos > 0) ? ", " : "",
                                e.section_raw.empty() ? "<root>" : e.section_raw.c_str(),
                                e.key_raw.c_str());
            if (n > 0 && pos + static_cast<size_t>(n) + 1 < out_cap) {
                memcpy(out_buf + pos, item, static_cast<size_t>(n));
                pos += static_cast<size_t>(n);
                out_buf[pos] = '\0';
            }
        }
        return unknown_count;
    }

private:
    void ParseBuffer(std::string buf) {
        if (buf.size() >= 3 &&
            static_cast<unsigned char>(buf[0]) == 0xEFu &&
            static_cast<unsigned char>(buf[1]) == 0xBBu &&
            static_cast<unsigned char>(buf[2]) == 0xBFu) {
            had_bom_ = true;
            buf.erase(0, 3);
        } else if (buf.size() >= 2 &&
                   static_cast<unsigned char>(buf[0]) == 0xFFu &&
                   static_cast<unsigned char>(buf[1]) == 0xFEu) {
            had_bom_ = true;
            const wchar_t* wptr = reinterpret_cast<const wchar_t*>(buf.data() + 2);
            int wlen = static_cast<int>((buf.size() - 2) / 2);
            int ulen = WideCharToMultiByte(CP_UTF8, 0, wptr, wlen, nullptr, 0, nullptr, nullptr);
            if (ulen > 0) {
                std::string converted(static_cast<size_t>(ulen), '\0');
                WideCharToMultiByte(CP_UTF8, 0, wptr, wlen, converted.data(), ulen, nullptr, nullptr);
                buf.swap(converted);
            } else {
                buf.clear();
            }
        }

        std::string cur_sec_raw;
        std::string cur_sec_lc;
        size_t pos = 0;
        while (pos < buf.size()) {
            size_t eol = buf.find('\n', pos);
            std::string line = (eol == std::string::npos) ? buf.substr(pos) : buf.substr(pos, eol - pos);
            pos = (eol == std::string::npos) ? buf.size() : (eol + 1);

            line = detail::TrimAscii(line);
            if (line.empty() || line[0] == ';' || line[0] == '#') continue;

            if (line.front() == '[') {
                size_t close = line.find(']');
                if (close != std::string::npos) {
                    cur_sec_raw = detail::TrimAscii(line.substr(1, close - 1));
                    cur_sec_lc  = detail::AsciiLowerStr(cur_sec_raw);
                }
                continue;
            }

            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;

            std::string key_raw = detail::TrimAscii(line.substr(0, eq));
            if (key_raw.empty()) continue;
            std::string key_lc = detail::AsciiLowerStr(key_raw);
            std::string val = detail::Unquote(detail::TrimAscii(detail::StripInlineComment(line.substr(eq + 1))));

            bool updated = false;
            for (auto& existing : entries_) {
                if (existing.section_lc == cur_sec_lc && existing.key_lc == key_lc) {
                    existing.value = val;
                    updated = true;
                    break;
                }
            }
            if (!updated) {
                Entry e{};
                e.section_lc  = cur_sec_lc;
                e.key_lc      = key_lc;
                e.section_raw = cur_sec_raw;
                e.key_raw     = key_raw;
                e.value       = val;
                entries_.push_back(std::move(e));
            }
        }
    }

    const Entry* FindEntry(const char* section, const char* key, bool mark_queried) const {
        if (!key) return nullptr;
        std::string sec_lc = section ? detail::AsciiLowerStr(section) : std::string();
        std::string key_lc = detail::AsciiLowerStr(key);
        for (const auto& e : entries_) {
            if (e.section_lc == sec_lc && e.key_lc == key_lc) {
                if (mark_queried) e.queried = true;
                return &e;
            }
        }
        return nullptr;
    }

    std::vector<Entry> entries_;
    bool loaded_  = false;
    bool had_bom_ = false;
};

} // namespace eng::ini
