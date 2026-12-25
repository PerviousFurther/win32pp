#pragma once

#include "win32pp/sys/error.hpp"
#include "win32pp/sys/handle.hpp"

#include <windows.h>

#include <string>
#include <string_view>

namespace win32pp {

// ============================================================
// Anonymous & named pipe handles (sizeof == sizeof(HANDLE))
// ============================================================
using pipe_reader       = handle_object<::HANDLE, invalid_null,      close_kernel_handle, io_readable>;
using pipe_writer       = handle_object<::HANDLE, invalid_null,      close_kernel_handle, io_writable>;
using named_pipe_handle = handle_object<::HANDLE, invalid_minus_one, close_kernel_handle, io_readable, io_writable>;

struct anonymous_pipe {
    pipe_reader reader;
    pipe_writer writer;
};

[[nodiscard]] inline result<anonymous_pipe> make_anonymous_pipe(
    ::DWORD buffer_size  = 0,
    bool inherit_handles = false
) noexcept {
    ::SECURITY_ATTRIBUTES sa{};
    sa.nLength        = sizeof(sa);
    sa.bInheritHandle = inherit_handles ? TRUE : FALSE;

    anonymous_pipe pipe{};
    if (::CreatePipe(pipe.reader.put(), pipe.writer.put(), &sa, buffer_size) == FALSE) {
        return fail_last_error();
    }
    return pipe;
}

[[nodiscard]] inline result<named_pipe_handle> create_named_pipe(
    std::wstring_view pipe_name,
    ::DWORD open_mode     = PIPE_ACCESS_DUPLEX,
    ::DWORD pipe_mode     = PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
    ::DWORD max_instances = PIPE_UNLIMITED_INSTANCES,
    ::DWORD out_buffer    = 4096,
    ::DWORD in_buffer     = 4096,
    ::DWORD default_timeout_ms = 0
) {
    const std::wstring name_buf(pipe_name);
    ::HANDLE h = ::CreateNamedPipeW(
        name_buf.c_str(),
        open_mode,
        pipe_mode,
        max_instances,
        out_buffer,
        in_buffer,
        default_timeout_ms,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) {
        return fail_last_error();
    }
    return named_pipe_handle(h);
}

[[nodiscard]] inline result<named_pipe_handle> connect_named_pipe(
    std::wstring_view pipe_name,
    ::DWORD access = GENERIC_READ | GENERIC_WRITE,
    ::DWORD flags  = 0
) {
    const std::wstring name_buf(pipe_name);
    ::HANDLE h = ::CreateFileW(
        name_buf.c_str(),
        access,
        0,
        nullptr,
        OPEN_EXISTING,
        flags,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) {
        return fail_last_error();
    }
    return named_pipe_handle(h);
}

} // namespace win32pp
