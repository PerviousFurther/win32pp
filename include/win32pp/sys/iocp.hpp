#pragma once

#include "win32pp/sys/error.hpp"
#include "win32pp/sys/handle.hpp"

#include <windows.h>

#include <cstdint>

namespace win32pp {

// ============================================================
// I/O Completion Port (IOCP) descriptor & handle
// ============================================================
struct iocp_packet {
    ::DWORD        bytes_transferred = 0;
    std::uintptr_t completion_key    = 0;
    ::LPOVERLAPPED overlapped        = nullptr;
};

struct iocp_ops {
    template<typename Base>
    struct apply : Base {
        static_assert(kernel_handle<Base>,
                      "win32pp::iocp_ops requires a kernel handle in an upper layer");

        using Base::Base;

        [[nodiscard]] result<void> associate(::HANDLE file_or_socket, std::uintptr_t completion_key = 0) const noexcept {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            ::HANDLE res = ::CreateIoCompletionPort(
                file_or_socket,
                this->native_handle(),
                static_cast<::ULONG_PTR>(completion_key),
                0
            );
            if (!res) {
                return fail_last_error();
            }
            return {};
        }

        [[nodiscard]] result<void> post(
            ::DWORD bytes_transferred     = 0,
            std::uintptr_t completion_key = 0,
            ::LPOVERLAPPED overlapped     = nullptr
        ) const noexcept {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            if (::PostQueuedCompletionStatus(
                    this->native_handle(),
                    bytes_transferred,
                    static_cast<::ULONG_PTR>(completion_key),
                    overlapped) == FALSE) {
                return fail_last_error();
            }
            return {};
        }

        [[nodiscard]] result<iocp_packet> dequeue(::DWORD timeout_ms = INFINITE) const noexcept {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            iocp_packet pkt{};
            ::ULONG_PTR key = 0;
            const ::BOOL ok = ::GetQueuedCompletionStatus(
                this->native_handle(),
                &pkt.bytes_transferred,
                &key,
                &pkt.overlapped,
                timeout_ms
            );
            pkt.completion_key = static_cast<std::uintptr_t>(key);
            if (ok == FALSE) {
                return fail_last_error();
            }
            return pkt;
        }
    };
};

using iocp_handle = handle_object<::HANDLE, invalid_null, close_kernel_handle, iocp_ops>;

[[nodiscard]] inline result<iocp_handle> make_iocp(::DWORD concurrency = 0) noexcept {
    ::HANDLE h = ::CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, concurrency);
    if (!h) {
        return fail_last_error();
    }
    return iocp_handle(h);
}

} // namespace win32pp
