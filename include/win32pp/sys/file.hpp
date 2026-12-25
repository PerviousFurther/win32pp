#pragma once

#include "win32pp/sys/error.hpp"
#include "win32pp/sys/handle.hpp"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace win32pp {

// ============================================================
// File open options & factory
// ============================================================
struct file_open_options {
    ::DWORD access      = GENERIC_READ;
    ::DWORD share       = FILE_SHARE_READ;
    ::DWORD disposition = OPEN_EXISTING;
    ::DWORD flags       = FILE_ATTRIBUTE_NORMAL;
};

[[nodiscard]] inline result<unique_file_handle> open_file(
    std::wstring_view path,
    const file_open_options& opts = {}
) {
    const std::wstring path_buf(path);
    ::HANDLE h = ::CreateFileW(
        path_buf.c_str(),
        opts.access,
        opts.share,
        nullptr,
        opts.disposition,
        opts.flags,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) {
        return fail_last_error();
    }
    return unique_file_handle(h);
}

[[nodiscard]] inline result<unique_file_handle> open_file_read(std::wstring_view path) {
    return open_file(path, file_open_options{
        .access      = GENERIC_READ,
        .share       = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        .disposition = OPEN_EXISTING,
        .flags       = FILE_ATTRIBUTE_NORMAL
    });
}

[[nodiscard]] inline result<unique_file_handle> create_file_write(
    std::wstring_view path,
    bool truncate = true
) {
    return open_file(path, file_open_options{
        .access      = GENERIC_WRITE | GENERIC_READ,
        .share       = FILE_SHARE_READ,
        .disposition = static_cast<::DWORD>(truncate ? CREATE_ALWAYS : OPEN_ALWAYS),
        .flags       = FILE_ATTRIBUTE_NORMAL
    });
}

// ============================================================
// Whole-file convenience helpers
// ============================================================
[[nodiscard]] inline result<std::vector<std::byte>> read_all_bytes(std::wstring_view path) {
    auto f = open_file_read(path);
    if (!f) {
        return unexpected{ f.error() };
    }

    const std::int64_t sz = f->file_size();
    if (sz < 0) {
        return fail_last_error();
    }

    std::vector<std::byte> out(static_cast<std::size_t>(sz));
    std::size_t offset = 0;
    while (offset < out.size()) {
        const std::size_t remaining = out.size() - offset;
        const ::DWORD chunk = remaining > 0x40000000u
            ? 0x40000000u
            : static_cast<::DWORD>(remaining);
        ::DWORD got = 0;
        if (!f->read(out.data() + offset, chunk, &got)) {
            return fail_last_error();
        }
        if (got == 0) {
            break;
        }
        offset += got;
    }
    out.resize(offset);
    return out;
}

[[nodiscard]] inline result<void> write_all_bytes(
    std::wstring_view path,
    std::span<const std::byte> data
) {
    auto f = create_file_write(path, true);
    if (!f) {
        return unexpected{ f.error() };
    }

    std::size_t offset = 0;
    while (offset < data.size()) {
        const std::size_t remaining = data.size() - offset;
        const ::DWORD chunk = remaining > 0x40000000u
            ? 0x40000000u
            : static_cast<::DWORD>(remaining);
        ::DWORD written = 0;
        if (!f->write(data.data() + offset, chunk, &written)) {
            return fail_last_error();
        }
        offset += written;
    }
    return {};
}

// ============================================================
// Directory enumeration reusing unique_find_handle
// ============================================================
class file_finder {
public:
    file_finder() noexcept = default;

    [[nodiscard]] static result<file_finder> open(std::wstring_view pattern) {
        const std::wstring pat_buf(pattern);
        file_finder finder;
        ::HANDLE h = ::FindFirstFileW(pat_buf.c_str(), &finder.data_);
        if (h == INVALID_HANDLE_VALUE) {
            return fail_last_error();
        }
        finder.handle_.attach(h);
        finder.has_entry_ = true;
        return finder;
    }

    [[nodiscard]] bool has_entry() const noexcept { return has_entry_; }
    [[nodiscard]] const ::WIN32_FIND_DATAW& entry() const noexcept { return data_; }
    [[nodiscard]] std::wstring_view name() const noexcept { return data_.cFileName; }
    [[nodiscard]] bool is_directory() const noexcept {
        return (data_.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }

    bool next() noexcept {
        if (!handle_.is_valid()) {
            has_entry_ = false;
            return false;
        }
        has_entry_ = (::FindNextFileW(handle_.native_handle(), &data_) != FALSE);
        return has_entry_;
    }

private:
    unique_find_handle handle_{};
    ::WIN32_FIND_DATAW data_{};
    bool               has_entry_ = false;
};

} // namespace win32pp
