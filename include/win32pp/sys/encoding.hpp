#pragma once

#include <windows.h>

#include <string>
#include <string_view>

namespace win32pp {

// ============================================================
// UTF-8 <-> UTF-16 (Win32 wide string) conversion helpers
// ============================================================
[[nodiscard]] inline std::wstring to_wide(std::string_view input, ::UINT code_page = CP_UTF8) {
    if (input.empty()) {
        return {};
    }

    constexpr int kStackCap = 256;
    if (input.size() <= static_cast<std::size_t>(kStackCap)) {
        wchar_t stack_buf[kStackCap];
        const int written = ::MultiByteToWideChar(
            code_page,
            0,
            input.data(),
            static_cast<int>(input.size()),
            stack_buf,
            kStackCap
        );
        if (written > 0) {
            return std::wstring(stack_buf, static_cast<std::size_t>(written));
        }
    }

    const int needed = ::MultiByteToWideChar(
        code_page,
        0,
        input.data(),
        static_cast<int>(input.size()),
        nullptr,
        0
    );
    if (needed <= 0) {
        return {};
    }

    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    const int written = ::MultiByteToWideChar(
        code_page,
        0,
        input.data(),
        static_cast<int>(input.size()),
        out.data(),
        needed
    );
    if (written <= 0) {
        return {};
    }
    out.resize(static_cast<std::size_t>(written));
    return out;
}

[[nodiscard]] inline std::string to_utf8(std::wstring_view input, ::UINT code_page = CP_UTF8) {
    if (input.empty()) {
        return {};
    }

    constexpr int kStackCap = 256;
    if (input.size() <= static_cast<std::size_t>(kStackCap / 4)) {
        char stack_buf[kStackCap];
        const int written = ::WideCharToMultiByte(
            code_page,
            0,
            input.data(),
            static_cast<int>(input.size()),
            stack_buf,
            kStackCap,
            nullptr,
            nullptr
        );
        if (written > 0) {
            return std::string(stack_buf, static_cast<std::size_t>(written));
        }
    }

    const int needed = ::WideCharToMultiByte(
        code_page,
        0,
        input.data(),
        static_cast<int>(input.size()),
        nullptr,
        0,
        nullptr,
        nullptr
    );
    if (needed <= 0) {
        return {};
    }

    std::string out(static_cast<std::size_t>(needed), '\0');
    const int written = ::WideCharToMultiByte(
        code_page,
        0,
        input.data(),
        static_cast<int>(input.size()),
        out.data(),
        needed,
        nullptr,
        nullptr
    );
    if (written <= 0) {
        return {};
    }
    out.resize(static_cast<std::size_t>(written));
    return out;
}

} // namespace win32pp
