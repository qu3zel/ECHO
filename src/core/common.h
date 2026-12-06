// ECHO — shared core utilities (UTF conversion, RAII handles, path & file helpers).
#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cwctype>
#include <string>
#include <vector>

namespace echo {

inline std::string ToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

inline std::wstring FromUtf8(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

inline std::wstring ToLowerW(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towlower(c);
    return s;
}

class FileHandle {
public:
    FileHandle() = default;
    explicit FileHandle(HANDLE h) : h_(h) {}
    ~FileHandle() { Close(); }
    FileHandle(const FileHandle&) = delete;
    FileHandle& operator=(const FileHandle&) = delete;
    void Close() {
        if (h_ != INVALID_HANDLE_VALUE && h_ != nullptr) CloseHandle(h_);
        h_ = INVALID_HANDLE_VALUE;
    }
    bool Valid() const { return h_ != INVALID_HANDLE_VALUE && h_ != nullptr; }
    bool Write(const void* data, size_t size) {
        const uint8_t* p = static_cast<const uint8_t*>(data);
        while (size > 0) {
            DWORD chunk = (DWORD)(size > 0x40000000 ? 0x40000000 : size), written = 0;
            if (!WriteFile(h_, p, chunk, &written, nullptr) || written != chunk) return false;
            p += written; size -= written;
        }
        return true;
    }
    bool Read(void* data, size_t size) {
        uint8_t* p = static_cast<uint8_t*>(data);
        while (size > 0) {
            DWORD chunk = (DWORD)(size > 0x40000000 ? 0x40000000 : size), got = 0;
            if (!ReadFile(h_, p, chunk, &got, nullptr) || got == 0) return false;
            p += got; size -= got;
        }
        return true;
    }
    uint64_t Size() const {
        LARGE_INTEGER li{};
        return GetFileSizeEx(h_, &li) ? (uint64_t)li.QuadPart : 0ULL;
    }
private:
    HANDLE h_ = INVALID_HANDLE_VALUE;
};

inline bool ReadWholeFile(const std::wstring& path, std::vector<uint8_t>& out) {
    FileHandle f(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!f.Valid()) return false;
    uint64_t sz = f.Size();
    if (sz > (16ull << 20)) return false;
    out.resize((size_t)sz);
    return sz == 0 || f.Read(out.data(), (size_t)sz);
}

inline bool WriteWholeFile(const std::wstring& path, const void* data, size_t size) {
    FileHandle f(CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    return f.Valid() && (size == 0 || f.Write(data, size));
}

inline bool DirExists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

inline bool CreateDirectoryTree(const std::wstring& path) {
    if (path.empty()) return false;
    std::wstring cur;
    for (wchar_t c : path) {
        if (c == L'/') c = L'\\';
        cur.push_back(c);
        bool isDriveRoot = (cur.size() == 3 && cur[1] == L':' && cur[2] == L'\\');
        if (c == L'\\' && cur.size() > 1 && !isDriveRoot) CreateDirectoryW(cur.c_str(), nullptr);
    }
    CreateDirectoryW(cur.c_str(), nullptr);
    return DirExists(cur);
}

inline std::wstring PathJoin(std::wstring a, const std::wstring& b) {
    if (a.empty()) return b;
    if (a.back() != L'\\' && a.back() != L'/') a.push_back(L'\\');
    return a + b;
}

inline std::wstring PathFileName(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? p : p.substr(s + 1);
}

inline std::wstring PathParent(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? std::wstring() : p.substr(0, s);
}

inline std::wstring GetTempDir() {
    wchar_t buf[MAX_PATH + 1];
    DWORD n = GetTempPathW(MAX_PATH + 1, buf);
    if (n == 0 || n > MAX_PATH) return L".";
    std::wstring s(buf, n);
    while (s.size() > 3 && s.back() == L'\\') s.pop_back();
    return s;
}

inline std::wstring StripExeExtension(const std::wstring& name) {
    if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0) {
        return name.substr(0, name.size() - 4);
    }
    return name;
}

} // namespace echo
