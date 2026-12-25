#pragma once

#include "win32pp/sys/error.hpp"
#include "win32pp/sys/handle.hpp"

#include <windows.h>

#include <string>
#include <string_view>

namespace win32pp {

// ============================================================
// Composable process & thread handle descriptors
// ============================================================
struct process_ops {
    template<typename Base>
    struct apply : Base {
        static_assert(kernel_handle<Base>,
                      "win32pp::process_ops requires a kernel handle in an upper layer");

        using Base::Base;

        [[nodiscard]] ::DWORD pid() const noexcept {
            return this->is_valid() ? ::GetProcessId(this->native_handle()) : 0;
        }

        [[nodiscard]] result<::DWORD> exit_code() const noexcept {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            ::DWORD code = 0;
            if (::GetExitCodeProcess(this->native_handle(), &code) == FALSE) {
                return fail_last_error();
            }
            return code;
        }

        [[nodiscard]] result<void> terminate(::UINT code = 1) const noexcept {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            if (::TerminateProcess(this->native_handle(), code) == FALSE) {
                return fail_last_error();
            }
            return {};
        }
    };
};

struct thread_ops {
    template<typename Base>
    struct apply : Base {
        static_assert(kernel_handle<Base>,
                      "win32pp::thread_ops requires a kernel handle in an upper layer");

        using Base::Base;

        [[nodiscard]] ::DWORD tid() const noexcept {
            return this->is_valid() ? ::GetThreadId(this->native_handle()) : 0;
        }

        [[nodiscard]] result<::DWORD> exit_code() const noexcept {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            ::DWORD code = 0;
            if (::GetExitCodeThread(this->native_handle(), &code) == FALSE) {
                return fail_last_error();
            }
            return code;
        }

        [[nodiscard]] ::DWORD resume() const noexcept {
            return this->is_valid() ? ::ResumeThread(this->native_handle()) : static_cast<::DWORD>(-1);
        }

        [[nodiscard]] ::DWORD suspend() const noexcept {
            return this->is_valid() ? ::SuspendThread(this->native_handle()) : static_cast<::DWORD>(-1);
        }
    };
};

using process_handle = handle_object<::HANDLE, invalid_null, close_kernel_handle, waitable, process_ops>;
using thread_handle  = handle_object<::HANDLE, invalid_null, close_kernel_handle, waitable, thread_ops>;

struct spawn_options {
    std::wstring_view working_dir{};
    ::DWORD           creation_flags  = 0;
    bool              inherit_handles = false;
    ::HANDLE          std_input       = nullptr;
    ::HANDLE          std_output      = nullptr;
    ::HANDLE          std_error       = nullptr;
};

struct spawned_process {
    process_handle process{};
    thread_handle  thread{};
    ::DWORD        pid = 0;
    ::DWORD        tid = 0;
};

[[nodiscard]] inline result<spawned_process> spawn_process(
    std::wstring_view command_line,
    const spawn_options& opts = {}
) {
    std::wstring cmd_buf(command_line);
    std::wstring cwd_buf(opts.working_dir);

    ::STARTUPINFOW si{};
    si.cb = sizeof(si);
    bool inherit = opts.inherit_handles;
    if (opts.std_input || opts.std_output || opts.std_error) {
        si.dwFlags |= STARTF_USESTDHANDLES;
        si.hStdInput  = opts.std_input  ? opts.std_input  : ::GetStdHandle(STD_INPUT_HANDLE);
        si.hStdOutput = opts.std_output ? opts.std_output : ::GetStdHandle(STD_OUTPUT_HANDLE);
        si.hStdError  = opts.std_error  ? opts.std_error  : ::GetStdHandle(STD_ERROR_HANDLE);
        inherit = true;
    }

    ::PROCESS_INFORMATION pi{};
    const ::BOOL ok = ::CreateProcessW(
        nullptr,
        cmd_buf.data(),
        nullptr,
        nullptr,
        inherit ? TRUE : FALSE,
        opts.creation_flags,
        nullptr,
        opts.working_dir.empty() ? nullptr : cwd_buf.c_str(),
        &si,
        &pi
    );
    if (ok == FALSE) {
        return fail_last_error();
    }

    spawned_process out{};
    out.process.attach(pi.hProcess);
    out.thread.attach(pi.hThread);
    out.pid = pi.dwProcessId;
    out.tid = pi.dwThreadId;
    return out;
}

} // namespace win32pp
