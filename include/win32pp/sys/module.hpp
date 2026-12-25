#pragma once

#include "win32pp/sys/error.hpp"
#include "win32pp/sys/handle.hpp"

#include <windows.h>

#include <string>
#include <string_view>
#include <type_traits>

namespace win32pp {

// ============================================================
// Composable dynamic module descriptor (sizeof == sizeof(HMODULE))
// ============================================================
struct module_ops {
    template<typename Base>
    struct apply : Base {
        static_assert(handle_with_closer<Base, module_closer>,
                      "win32pp::module_ops requires close_module in an upper layer");

        using Base::Base;

        [[nodiscard]] ::FARPROC get_proc_raw(const char* symbol_name) const noexcept {
            if (!this->is_valid() || !symbol_name) {
                return nullptr;
            }
            return ::GetProcAddress(this->native_handle(), symbol_name);
        }

        // Accepts either a function type `R(Args...)` or function pointer type `R(*)(Args...)`
        template<typename Fn>
        [[nodiscard]] auto get_proc(const char* symbol_name) const noexcept {
            using ptr_t = std::conditional_t<std::is_pointer_v<Fn>, Fn, Fn*>;
            return reinterpret_cast<ptr_t>(get_proc_raw(symbol_name));
        }

        [[nodiscard]] result<std::wstring> path() const {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            std::wstring buf(MAX_PATH, L'\0');
            for (;;) {
                const ::DWORD len = ::GetModuleFileNameW(
                    this->native_handle(),
                    buf.data(),
                    static_cast<::DWORD>(buf.size())
                );
                if (len == 0) {
                    return fail_last_error();
                }
                if (len < buf.size()) {
                    buf.resize(len);
                    return buf;
                }
                buf.resize(buf.size() * 2);
            }
        }
    };
};

using dynamic_library = handle_object<::HMODULE, invalid_null, close_module, module_ops>;

[[nodiscard]] inline result<dynamic_library> load_library(
    std::wstring_view path,
    ::DWORD flags = 0
) {
    const std::wstring path_buf(path);
    ::HMODULE h = (flags == 0)
        ? ::LoadLibraryW(path_buf.c_str())
        : ::LoadLibraryExW(path_buf.c_str(), nullptr, flags);
    if (!h) {
        return fail_last_error();
    }
    return dynamic_library(h);
}

} // namespace win32pp
