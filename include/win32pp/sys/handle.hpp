#pragma once

#include "win32pp/core/invalid.hpp"
#include "win32pp/core/layered.hpp"

#include <windows.h>
#include <combaseapi.h>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>
#include <utility>

namespace win32pp {

// ============================================================
// Raw handle storage root for layered handle composition
// ============================================================
template<typename H = ::HANDLE>
class raw_handle {
public:
    using handle_type = H;

    raw_handle() noexcept : handle_(default_invalid()) {}
    explicit raw_handle(H h) noexcept : handle_(h) {}

    raw_handle(const raw_handle&)            = delete;
    raw_handle& operator=(const raw_handle&) = delete;

    // Raw move copies the value; ownership layers (close_with) clear the source
    // using their own invalid_value() so sentinel policies stay exact.
    raw_handle(raw_handle&& other) noexcept : handle_(other.handle_) {}
    raw_handle& operator=(raw_handle&& other) noexcept {
        handle_ = other.handle_;
        return *this;
    }

    [[nodiscard]] H native_handle() const noexcept { return handle_; }
    [[nodiscard]] H get() const noexcept { return handle_; }

    [[nodiscard]] static H invalid_value() noexcept { return default_invalid(); }

    [[nodiscard]] bool is_valid() const noexcept {
        if constexpr (has_invalid_traits<H>) {
            return invalid_traits<H>::is_valid(handle_);
        } else {
            return handle_ != H{};
        }
    }

    void set_raw(H h) noexcept { handle_ = h; }

    [[nodiscard]] H exchange_raw(H h) noexcept {
        return std::exchange(handle_, h);
    }

    [[nodiscard]] H* raw_slot() noexcept { return &handle_; }

private:
    static H default_invalid() noexcept {
        if constexpr (has_invalid_traits<H>) {
            return invalid_traits<H>::value();
        } else {
            return H{};
        }
    }

    H handle_;
};

// ============================================================
// Externally controllable invalid-value descriptors
// ============================================================
struct invalid_null {
    template<typename Base>
    struct apply : Base {
        using handle_type = typename Base::handle_type;
        using Base::Base;

        [[nodiscard]] static constexpr handle_type invalid_value() noexcept { return nullptr; }
        [[nodiscard]] bool is_valid() const noexcept { return this->get() != nullptr; }
    };
};

struct invalid_minus_one {
    template<typename Base>
    struct apply : Base {
        using handle_type = typename Base::handle_type;

        apply() noexcept : Base() {
            this->set_raw(invalid_value());
        }

        explicit apply(auto&& base) noexcept : Base(std::forward<decltype(base)>(base)) {
            this->set_raw(invalid_value());
        }

        apply(apply&&) noexcept            = default;
        apply& operator=(apply&&) noexcept = default;

        [[nodiscard]] static handle_type invalid_value() noexcept { return INVALID_HANDLE_VALUE; }
        [[nodiscard]] bool is_valid() const noexcept { return this->get() != INVALID_HANDLE_VALUE; }
    };
};

struct invalid_null_or_minus_one {
    template<typename Base>
    struct apply : Base {
        using handle_type = typename Base::handle_type;
        using Base::Base;

        [[nodiscard]] static constexpr handle_type invalid_value() noexcept { return nullptr; }
        [[nodiscard]] bool is_valid() const noexcept {
            const auto h = this->get();
            return h != nullptr && h != INVALID_HANDLE_VALUE;
        }
    };
};

// ============================================================
// Stateless Win32 closer functors (DLL/IAT-safe; Closer itself acts as tag)
// ============================================================
struct kernel_closer {
    void operator()(::HANDLE h) const noexcept { ::CloseHandle(h); }
};

struct find_closer {
    void operator()(::HANDLE h) const noexcept { ::FindClose(h); }
};

struct reg_key_closer {
    void operator()(::HKEY h) const noexcept { ::RegCloseKey(h); }
};

struct module_closer {
    void operator()(::HMODULE h) const noexcept { ::FreeLibrary(h); }
};

struct view_closer {
    void operator()(void* p) const noexcept { ::UnmapViewOfFile(p); }
};

struct local_mem_closer {
    void operator()(::HLOCAL h) const noexcept { (void)::LocalFree(h); }
};

struct global_mem_closer {
    void operator()(::HGLOBAL h) const noexcept { (void)::GlobalFree(h); }
};

struct co_task_mem_closer {
    void operator()(void* p) const noexcept { ::CoTaskMemFree(p); }
};

struct heap_closer {
    void operator()(::HANDLE h) const noexcept { (void)::HeapDestroy(h); }
};

struct virtual_mem_closer {
    void operator()(void* p) const noexcept { (void)::VirtualFree(p, 0, MEM_RELEASE); }
};

template<typename T, typename Closer>
concept handle_with_closer = requires { typename T::closer_type; } &&
                             std::same_as<typename T::closer_type, Closer>;

template<typename T>
concept kernel_handle = handle_with_closer<T, kernel_closer>;

template<typename T>
concept waitable_handle = kernel_handle<T> && requires(const T& h) {
    { h.native_handle() } -> std::same_as<::HANDLE>;
    { h.wait() } -> std::same_as<::DWORD>;
};

// ============================================================
// RAII ownership descriptor: close_with<Closer>
// ============================================================
template<typename Closer>
struct close_with {
    template<typename Base>
    struct apply : Base {
        using closer_type = Closer;
        using handle_type = typename Base::handle_type;

        using Base::Base;

        apply(const apply&)            = delete;
        apply& operator=(const apply&) = delete;

        apply(apply&& other) noexcept : Base(std::move(other)) {
            other.set_raw(other.invalid_value());
        }

        apply& operator=(apply&& other) noexcept {
            if (this != &other) {
                reset(other.release());
            }
            return *this;
        }

        ~apply() noexcept { reset(); }

        [[nodiscard]] explicit operator bool() const noexcept { return this->is_valid(); }

        void reset() noexcept {
            reset(this->invalid_value());
        }

        void reset(invalid_t) noexcept {
            reset(this->invalid_value());
        }

        void reset(handle_type h) noexcept {
            if (this->is_valid()) {
                Closer{}(this->get());
            }
            this->set_raw(h);
        }

        void attach(handle_type h) noexcept { reset(h); }
        void close() noexcept { reset(); }

        [[nodiscard]] handle_type release() noexcept {
            return this->exchange_raw(this->invalid_value());
        }

        [[nodiscard]] handle_type* put() noexcept {
            reset();
            return this->raw_slot();
        }

        friend bool operator==(const apply& a, invalid_t) noexcept {
            return !a.is_valid();
        }
    };
};

using close_kernel_handle = close_with<kernel_closer>;
using close_find_handle   = close_with<find_closer>;
using close_reg_key       = close_with<reg_key_closer>;
using close_module        = close_with<module_closer>;
using close_view          = close_with<view_closer>;
using close_local_mem     = close_with<local_mem_closer>;
using close_global_mem    = close_with<global_mem_closer>;
using close_co_task_mem   = close_with<co_task_mem_closer>;
using close_heap          = close_with<heap_closer>;
using close_virtual_mem   = close_with<virtual_mem_closer>;

// ============================================================
// Composable IO & synchronization descriptors (kernel handles)
// ============================================================
struct waitable {
    template<typename Base>
    struct apply : Base {
        static_assert(kernel_handle<Base>,
                      "win32pp::waitable requires a kernel handle (close_kernel_handle) in an upper layer");

        using Base::Base;

        [[nodiscard]] ::DWORD wait(::DWORD timeout_ms = INFINITE, bool alertable = false) const noexcept {
            if (!this->is_valid()) {
                return WAIT_FAILED;
            }
            return ::WaitForSingleObjectEx(this->native_handle(), timeout_ms, alertable ? TRUE : FALSE);
        }

        [[nodiscard]] bool is_signaled() const noexcept {
            return wait(0, false) == WAIT_OBJECT_0;
        }
    };
};

struct duplicable {
    template<typename Base>
    struct apply : Base {
        static_assert(kernel_handle<Base>,
                      "win32pp::duplicable requires a kernel handle (close_kernel_handle) in an upper layer");

        using Base::Base;

        [[nodiscard]] ::HANDLE duplicate_raw(
            ::HANDLE target_process = ::GetCurrentProcess(),
            ::DWORD desired_access  = 0,
            bool inherit            = false,
            ::DWORD options         = DUPLICATE_SAME_ACCESS
        ) const noexcept {
            if (!this->is_valid()) {
                return nullptr;
            }
            ::HANDLE dup = nullptr;
            if (::DuplicateHandle(
                    ::GetCurrentProcess(),
                    this->native_handle(),
                    target_process,
                    &dup,
                    desired_access,
                    inherit ? TRUE : FALSE,
                    options) == FALSE) {
                return nullptr;
            }
            return dup;
        }
    };
};

struct io_readable {
    template<typename Base>
    struct apply : Base {
        static_assert(kernel_handle<Base>,
                      "win32pp::io_readable requires a kernel handle (close_kernel_handle) in an upper layer");

        using Base::Base;

        bool read(
            void* buffer,
            ::DWORD bytes_to_read,
            ::DWORD* bytes_read       = nullptr,
            ::LPOVERLAPPED overlapped = nullptr
        ) const noexcept {
            if (!this->is_valid()) {
                return false;
            }
            ::DWORD local_read = 0;
            ::BOOL ok = ::ReadFile(
                this->native_handle(),
                buffer,
                bytes_to_read,
                overlapped ? bytes_read : (bytes_read ? bytes_read : &local_read),
                overlapped
            );
            return ok != FALSE;
        }

        bool read(
            std::span<std::byte> buffer,
            ::DWORD* bytes_read       = nullptr,
            ::LPOVERLAPPED overlapped = nullptr
        ) const noexcept {
            return read(buffer.data(), static_cast<::DWORD>(buffer.size()), bytes_read, overlapped);
        }
    };
};

struct io_writable {
    template<typename Base>
    struct apply : Base {
        static_assert(kernel_handle<Base>,
                      "win32pp::io_writable requires a kernel handle (close_kernel_handle) in an upper layer");

        using Base::Base;

        bool write(
            const void* buffer,
            ::DWORD bytes_to_write,
            ::DWORD* bytes_written    = nullptr,
            ::LPOVERLAPPED overlapped = nullptr
        ) const noexcept {
            if (!this->is_valid()) {
                return false;
            }
            ::DWORD local_written = 0;
            ::BOOL ok = ::WriteFile(
                this->native_handle(),
                buffer,
                bytes_to_write,
                overlapped ? bytes_written : (bytes_written ? bytes_written : &local_written),
                overlapped
            );
            return ok != FALSE;
        }

        bool write(
            std::span<const std::byte> buffer,
            ::DWORD* bytes_written    = nullptr,
            ::LPOVERLAPPED overlapped = nullptr
        ) const noexcept {
            return write(buffer.data(), static_cast<::DWORD>(buffer.size()), bytes_written, overlapped);
        }

        bool flush() const noexcept {
            return this->is_valid() && (::FlushFileBuffers(this->native_handle()) != FALSE);
        }
    };
};

struct io_seekable {
    template<typename Base>
    struct apply : Base {
        static_assert(kernel_handle<Base>,
                      "win32pp::io_seekable requires a kernel handle (close_kernel_handle) in an upper layer");

        using Base::Base;

        bool seek(std::int64_t offset, ::DWORD move_method = FILE_BEGIN, std::int64_t* new_pos = nullptr) const noexcept {
            if (!this->is_valid()) {
                return false;
            }
            ::LARGE_INTEGER li{};
            li.QuadPart = offset;
            ::LARGE_INTEGER out{};
            if (::SetFilePointerEx(this->native_handle(), li, &out, move_method) == FALSE) {
                return false;
            }
            if (new_pos) {
                *new_pos = out.QuadPart;
            }
            return true;
        }

        [[nodiscard]] std::int64_t tell() const noexcept {
            std::int64_t pos = -1;
            (void)seek(0, FILE_CURRENT, &pos);
            return pos;
        }

        [[nodiscard]] std::int64_t file_size() const noexcept {
            if (!this->is_valid()) {
                return -1;
            }
            ::LARGE_INTEGER sz{};
            if (::GetFileSizeEx(this->native_handle(), &sz) == FALSE) {
                return -1;
            }
            return sz.QuadPart;
        }
    };
};

// ============================================================
// Thin layered subclass with convenient forwarding constructors
// ============================================================
template<typename H, typename... Ds>
struct handle_object : layered<raw_handle<H>, Ds...> {
    using base_t      = layered<raw_handle<H>, Ds...>;
    using handle_type = H;

    using base_t::base_t;

    handle_object() noexcept : base_t(Ds{}...) {}
    handle_object(invalid_t) noexcept : base_t(Ds{}...) {}
    handle_object(std::nullptr_t) noexcept
        requires std::is_pointer_v<H>
        : base_t(Ds{}...) {}

    explicit handle_object(H h) noexcept : base_t(Ds{}...) {
        this->set_raw(h);
    }

    handle_object(handle_object&&) noexcept            = default;
    handle_object& operator=(handle_object&&) noexcept = default;

    handle_object& operator=(invalid_t) noexcept {
        this->reset();
        return *this;
    }
};

// ============================================================
// Predefined strong Win32 handle types
// ============================================================
using unique_handle      = handle_object<::HANDLE,  invalid_null_or_minus_one, close_kernel_handle>;
using unique_event       = handle_object<::HANDLE,  invalid_null,              close_kernel_handle, waitable>;
using unique_file_handle = handle_object<::HANDLE,  invalid_minus_one,         close_kernel_handle, io_readable, io_writable, io_seekable>;
using unique_find_handle = handle_object<::HANDLE,  invalid_minus_one,         close_find_handle>;
using unique_hkey        = handle_object<::HKEY,    invalid_null,              close_reg_key>;
using unique_module      = handle_object<::HMODULE, invalid_null,              close_module>;
using unique_view        = handle_object<void*,     invalid_null,              close_view>;
using unique_local_mem   = handle_object<::HLOCAL,  invalid_null,              close_local_mem>;
using unique_global_mem  = handle_object<::HGLOBAL, invalid_null,              close_global_mem>;
using unique_heap        = handle_object<::HANDLE,  invalid_null,              close_heap>;
using unique_virtual_mem = handle_object<void*,     invalid_null,              close_virtual_mem>;

template<typename T = void>
using unique_co_task_mem = handle_object<T*, invalid_null, close_co_task_mem>;

using handle_base = unique_handle;

} // namespace win32pp
