#pragma once

#include "win32pp/sys/error.hpp"
#include "win32pp/sys/handle.hpp"

#include <windows.h>

#include <cstddef>
#include <span>
#include <utility>

namespace win32pp {

// ============================================================
// Composable private heap descriptor (built on close_heap)
// ============================================================
struct heap_ops {
    template<typename Base>
    struct apply : Base {
        static_assert(handle_with_closer<Base, heap_closer>,
                      "win32pp::heap_ops requires close_heap in an upper layer");

        using Base::Base;

        [[nodiscard]] void* alloc(std::size_t bytes, ::DWORD flags = 0) const noexcept {
            if (!this->is_valid()) {
                return nullptr;
            }
            return ::HeapAlloc(this->native_handle(), flags, bytes);
        }

        [[nodiscard]] void* realloc(void* ptr, std::size_t bytes, ::DWORD flags = 0) const noexcept {
            if (!this->is_valid()) {
                return nullptr;
            }
            return ::HeapReAlloc(this->native_handle(), flags, ptr, bytes);
        }

        bool free(void* ptr, ::DWORD flags = 0) const noexcept {
            if (!this->is_valid() || !ptr) {
                return false;
            }
            return ::HeapFree(this->native_handle(), flags, ptr) != FALSE;
        }

        [[nodiscard]] std::size_t size_of(const void* ptr, ::DWORD flags = 0) const noexcept {
            if (!this->is_valid() || !ptr) {
                return static_cast<std::size_t>(-1);
            }
            return static_cast<std::size_t>(::HeapSize(this->native_handle(), flags, ptr));
        }

        bool enable_lfh() const noexcept {
            if (!this->is_valid()) {
                return false;
            }
            ::ULONG heap_info = 2; // Low-Fragmentation Heap
            return ::HeapSetInformation(
                this->native_handle(),
                HeapCompatibilityInformation,
                &heap_info,
                sizeof(heap_info)
            ) != FALSE;
        }
    };
};

using private_heap = handle_object<::HANDLE, invalid_null, close_heap, heap_ops>;

[[nodiscard]] inline result<private_heap> make_private_heap(
    std::size_t initial_size = 0,
    std::size_t max_size     = 0,
    ::DWORD options          = 0
) noexcept {
    ::HANDLE h = ::HeapCreate(options, initial_size, max_size);
    if (!h) {
        return fail_last_error();
    }
    return private_heap(h);
}

// ============================================================
// Virtual memory region (built on unique_virtual_mem)
// ============================================================
class virtual_region {
public:
    virtual_region() noexcept = default;
    virtual_region(unique_virtual_mem mem, std::size_t size) noexcept
        : mem_(std::move(mem)), size_(size) {}

    [[nodiscard]] static result<virtual_region> reserve_and_commit(
        std::size_t bytes,
        ::DWORD protect = PAGE_READWRITE
    ) noexcept {
        void* p = ::VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, protect);
        if (!p) {
            return fail_last_error();
        }
        return virtual_region(unique_virtual_mem(p), bytes);
    }

    [[nodiscard]] bool is_valid() const noexcept { return mem_.is_valid(); }
    [[nodiscard]] explicit operator bool() const noexcept { return is_valid(); }

    [[nodiscard]] void* data() noexcept { return mem_.get(); }
    [[nodiscard]] const void* data() const noexcept { return mem_.get(); }
    [[nodiscard]] std::size_t size() const noexcept { return size_; }

    [[nodiscard]] std::span<std::byte> as_bytes() noexcept {
        return { static_cast<std::byte*>(mem_.get()), size_ };
    }

    [[nodiscard]] std::span<const std::byte> as_const_bytes() const noexcept {
        return { static_cast<const std::byte*>(mem_.get()), size_ };
    }

    [[nodiscard]] result<::DWORD> protect(::DWORD new_protect) noexcept {
        if (!is_valid()) {
            return fail_win32(ERROR_INVALID_HANDLE);
        }
        ::DWORD old_protect = 0;
        if (::VirtualProtect(mem_.get(), size_, new_protect, &old_protect) == FALSE) {
            return fail_last_error();
        }
        return old_protect;
    }

    void reset() noexcept {
        mem_.reset();
        size_ = 0;
    }

private:
    unique_virtual_mem mem_{};
    std::size_t        size_ = 0;
};

} // namespace win32pp
