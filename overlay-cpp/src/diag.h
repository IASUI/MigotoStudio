#pragma once
#include <windows.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <string>

// Lightweight diagnostic log written next to the injected DLL: migotostudio_overlay.log
// (ASCII only, capped at 400 lines, so a bug report can be debugged without a debugger.)
inline std::wstring& DiagPath() {
    static std::wstring p;
    return p;
}

inline void DiagInit(const std::wstring& dir) {
    if (dir.empty() || !DiagPath().empty()) return;
    DiagPath() = dir + L"\\migotostudio_overlay.log";
    FILE* f = _wfopen(DiagPath().c_str(), L"wb");
    if (f) {
        std::fputs("MigotoStudio overlay diagnostic log\r\n", f);
        std::fclose(f);
    }
}

inline void Diag(const char* fmt, ...) {
    if (DiagPath().empty()) return;
    static std::atomic<int> lines{0};
    if (lines.fetch_add(1) > 400) return;
    char buf[512];
    int n = std::snprintf(buf, sizeof(buf), "[%8llu] ", static_cast<unsigned long long>(GetTickCount64()));
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf + n, sizeof(buf) - n - 2, fmt, ap);
    va_end(ap);
    FILE* f = _wfopen(DiagPath().c_str(), L"ab");
    if (f) {
        std::fputs(buf, f);
        std::fputs("\r\n", f);
        std::fclose(f);
    }
}
