#pragma once

#include "win32pp/sys/error.hpp"
#include "win32pp/sys/handle.hpp"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace win32pp {

// ============================================================
// File mapping & mapped view (built on unique_handle / unique_view)
// ============================================================
using file_mapping_handle = handle_object<::HANDLE, invalid_null, close_kernel_handle>;

class mapped_view {
public:
    mapped_view() noexcept = default;
    mapped_view(unique_view view, std::size_t size) noexcept
        : view_(std::move(view)), size_(size) {}

    [[nodiscard]] bool is_valid() const noexcept { return view_.is_valid(); }
    [[nodiscard]] explicit operator bool() const noexcept { return is_valid(); }

    [[nodiscard]] void* data() noexcept { return view_.get(); }
    [[nodiscard]] const void* data() const noexcept { return view_.get(); }
    [[nodiscard]] std::size_t size() const noexcept { return size_; }

    [[nodiscard]] std::span<std::byte> as_bytes() noexcept {
        return { static_cast<std::byte*>(view_.get()), size_ };
    }

    [[nodiscard]] std::span<const std::byte> as_const_bytes() const noexcept {
        return { static_cast<const std::byte*>(view_.get()), size_ };
    }

    bool flush(std::size_t bytes = 0) const noexcept {
        return is_valid() && (::FlushViewOfFile(view_.get(), bytes) != FALSE);
    }

    void reset() noexcept {
        view_.reset();
        size_ = 0;
    }

private:
    unique_view view_{};
    std::size_t size_ = 0;
};

[[nodiscard]] inline result<file_mapping_handle> create_file_mapping(
    const unique_file_handle& file,
    std::uint64_t max_size = 0,
    ::DWORD protect        = PAGE_READONLY,
    std::wstring_view name = {}
) {
    const std::wstring name_buf(name);
    const ::DWORD hi = static_cast<::DWORD>((max_size >> 32) & 0xFFFFFFFFu);
    const ::DWORD lo = static_cast<::DWORD>(max_size & 0xFFFFFFFFu);
    ::HANDLE h = ::CreateFileMappingW(
        file.native_handle(),
        nullptr,
        protect,
        hi,
        lo,
        name.empty() ? nullptr : name_buf.c_str()
    );
    if (!h) {
        return fail_last_error();
    }
    return file_mapping_handle(h);
}

[[nodiscard]] inline result<file_mapping_handle> create_shared_memory(
    std::uint64_t size,
    std::wstring_view name = {},
    ::DWORD protect        = PAGE_READWRITE
) {
    const std::wstring name_buf(name);
    const ::DWORD hi = static_cast<::DWORD>((size >> 32) & 0xFFFFFFFFu);
    const ::DWORD lo = static_cast<::DWORD>(size & 0xFFFFFFFFu);
    ::HANDLE h = ::CreateFileMappingW(
        INVALID_HANDLE_VALUE,
        nullptr,
        protect,
        hi,
        lo,
        name.empty() ? nullptr : name_buf.c_str()
    );
    if (!h) {
        return fail_last_error();
    }
    return file_mapping_handle(h);
}

[[nodiscard]] inline result<mapped_view> map_view(
    const file_mapping_handle& mapping,
    std::size_t bytes     = 0,
    std::uint64_t offset  = 0,
    ::DWORD access        = FILE_MAP_READ
) noexcept {
    if (!mapping.is_valid()) {
        return fail_win32(ERROR_INVALID_HANDLE);
    }
    const ::DWORD hi = static_cast<::DWORD>((offset >> 32) & 0xFFFFFFFFu);
    const ::DWORD lo = static_cast<::DWORD>(offset & 0xFFFFFFFFu);
    void* p = ::MapViewOfFile(mapping.native_handle(), access, hi, lo, bytes);
    if (!p) {
        return fail_last_error();
    }
    std::size_t actual_size = bytes;
    if (actual_size == 0) {
        ::MEMORY_BASIC_INFORMATION mbi{};
        if (::VirtualQuery(p, &mbi, sizeof(mbi)) != 0) {
            actual_size = mbi.RegionSize;
        }
    }
    return mapped_view(unique_view(p), actual_size);
}

} // namespace win32pp
