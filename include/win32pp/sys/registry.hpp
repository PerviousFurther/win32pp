#pragma once

#include "win32pp/sys/error.hpp"
#include "win32pp/sys/handle.hpp"
#include "win32pp/sys/sync.hpp"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace win32pp {

// ============================================================
// Composable registry operations descriptor (sizeof == sizeof(HKEY))
// ============================================================
struct reg_ops {
    template<typename Base>
    struct apply : Base {
        static_assert(handle_with_closer<Base, reg_key_closer>,
                      "win32pp::reg_ops requires close_reg_key in an upper layer");

        using Base::Base;

        [[nodiscard]] result<::DWORD> read_dword(std::wstring_view name) const {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            const std::wstring name_buf(name);
            ::DWORD val  = 0;
            ::DWORD size = sizeof(val);
            const ::LSTATUS st = ::RegGetValueW(
                this->native_handle(),
                nullptr,
                name_buf.c_str(),
                RRF_RT_REG_DWORD,
                nullptr,
                &val,
                &size
            );
            if (st != ERROR_SUCCESS) {
                return fail_win32(static_cast<::DWORD>(st));
            }
            return val;
        }

        [[nodiscard]] result<std::uint64_t> read_qword(std::wstring_view name) const {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            const std::wstring name_buf(name);
            std::uint64_t val = 0;
            ::DWORD size      = sizeof(val);
            const ::LSTATUS st = ::RegGetValueW(
                this->native_handle(),
                nullptr,
                name_buf.c_str(),
                RRF_RT_REG_QWORD,
                nullptr,
                &val,
                &size
            );
            if (st != ERROR_SUCCESS) {
                return fail_win32(static_cast<::DWORD>(st));
            }
            return val;
        }

        [[nodiscard]] result<std::wstring> read_string(std::wstring_view name) const {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            const std::wstring name_buf(name);
            ::DWORD bytes = 0;
            ::LSTATUS st = ::RegGetValueW(
                this->native_handle(),
                nullptr,
                name_buf.c_str(),
                RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ,
                nullptr,
                nullptr,
                &bytes
            );
            if (st != ERROR_SUCCESS) {
                return fail_win32(static_cast<::DWORD>(st));
            }
            if (bytes < sizeof(wchar_t)) {
                return std::wstring{};
            }
            std::wstring out(bytes / sizeof(wchar_t), L'\0');
            st = ::RegGetValueW(
                this->native_handle(),
                nullptr,
                name_buf.c_str(),
                RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ,
                nullptr,
                out.data(),
                &bytes
            );
            if (st != ERROR_SUCCESS) {
                return fail_win32(static_cast<::DWORD>(st));
            }
            std::size_t chars = bytes / sizeof(wchar_t);
            while (chars > 0 && out[chars - 1] == L'\0') {
                --chars;
            }
            out.resize(chars);
            return out;
        }

        [[nodiscard]] result<std::vector<std::byte>> read_binary(std::wstring_view name) const {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            const std::wstring name_buf(name);
            ::DWORD bytes = 0;
            ::LSTATUS st = ::RegGetValueW(
                this->native_handle(),
                nullptr,
                name_buf.c_str(),
                RRF_RT_REG_BINARY,
                nullptr,
                nullptr,
                &bytes
            );
            if (st != ERROR_SUCCESS) {
                return fail_win32(static_cast<::DWORD>(st));
            }
            std::vector<std::byte> out(bytes);
            if (bytes > 0) {
                st = ::RegGetValueW(
                    this->native_handle(),
                    nullptr,
                    name_buf.c_str(),
                    RRF_RT_REG_BINARY,
                    nullptr,
                    out.data(),
                    &bytes
                );
                if (st != ERROR_SUCCESS) {
                    return fail_win32(static_cast<::DWORD>(st));
                }
                out.resize(bytes);
            }
            return out;
        }

        [[nodiscard]] result<void> write_dword(std::wstring_view name, ::DWORD value) const {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            const std::wstring name_buf(name);
            const ::LSTATUS st = ::RegSetValueExW(
                this->native_handle(),
                name_buf.c_str(),
                0,
                REG_DWORD,
                reinterpret_cast<const ::BYTE*>(&value),
                sizeof(value)
            );
            if (st != ERROR_SUCCESS) {
                return fail_win32(static_cast<::DWORD>(st));
            }
            return {};
        }

        [[nodiscard]] result<void> write_qword(std::wstring_view name, std::uint64_t value) const {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            const std::wstring name_buf(name);
            const ::LSTATUS st = ::RegSetValueExW(
                this->native_handle(),
                name_buf.c_str(),
                0,
                REG_QWORD,
                reinterpret_cast<const ::BYTE*>(&value),
                sizeof(value)
            );
            if (st != ERROR_SUCCESS) {
                return fail_win32(static_cast<::DWORD>(st));
            }
            return {};
        }

        [[nodiscard]] result<void> write_string(std::wstring_view name, std::wstring_view value) const {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            const std::wstring name_buf(name);
            const std::wstring val_buf(value);
            const ::DWORD bytes = static_cast<::DWORD>((val_buf.size() + 1) * sizeof(wchar_t));
            const ::LSTATUS st = ::RegSetValueExW(
                this->native_handle(),
                name_buf.c_str(),
                0,
                REG_SZ,
                reinterpret_cast<const ::BYTE*>(val_buf.c_str()),
                bytes
            );
            if (st != ERROR_SUCCESS) {
                return fail_win32(static_cast<::DWORD>(st));
            }
            return {};
        }

        [[nodiscard]] result<void> write_binary(std::wstring_view name, std::span<const std::byte> data) const {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            const std::wstring name_buf(name);
            const ::LSTATUS st = ::RegSetValueExW(
                this->native_handle(),
                name_buf.c_str(),
                0,
                REG_BINARY,
                reinterpret_cast<const ::BYTE*>(data.data()),
                static_cast<::DWORD>(data.size())
            );
            if (st != ERROR_SUCCESS) {
                return fail_win32(static_cast<::DWORD>(st));
            }
            return {};
        }

        [[nodiscard]] result<void> delete_value(std::wstring_view name) const {
            if (!this->is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            const std::wstring name_buf(name);
            const ::LSTATUS st = ::RegDeleteValueW(this->native_handle(), name_buf.c_str());
            if (st != ERROR_SUCCESS) {
                return fail_win32(static_cast<::DWORD>(st));
            }
            return {};
        }

        [[nodiscard]] result<void> notify_change(
            const event_handle& ev,
            bool watch_subtree = false,
            ::DWORD filter     = REG_NOTIFY_CHANGE_LAST_SET,
            bool async         = true
        ) const noexcept {
            if (!this->is_valid() || !ev.is_valid()) {
                return fail_win32(ERROR_INVALID_HANDLE);
            }
            const ::LSTATUS st = ::RegNotifyChangeKeyValue(
                this->native_handle(),
                watch_subtree ? TRUE : FALSE,
                filter,
                ev.native_handle(),
                async ? TRUE : FALSE
            );
            if (st != ERROR_SUCCESS) {
                return fail_win32(static_cast<::DWORD>(st));
            }
            return {};
        }
    };
};

using reg_key = handle_object<::HKEY, invalid_null, close_reg_key, reg_ops>;

[[nodiscard]] inline result<reg_key> open_reg_key(
    ::HKEY root,
    std::wstring_view subkey,
    ::REGSAM access = KEY_READ
) {
    const std::wstring sub_buf(subkey);
    reg_key key;
    const ::LSTATUS st = ::RegOpenKeyExW(root, sub_buf.c_str(), 0, access, key.put());
    if (st != ERROR_SUCCESS) {
        return fail_win32(static_cast<::DWORD>(st));
    }
    return key;
}

[[nodiscard]] inline result<reg_key> create_reg_key(
    ::HKEY root,
    std::wstring_view subkey,
    ::REGSAM access = KEY_ALL_ACCESS,
    ::DWORD options = REG_OPTION_NON_VOLATILE
) {
    const std::wstring sub_buf(subkey);
    reg_key key;
    const ::LSTATUS st = ::RegCreateKeyExW(
        root,
        sub_buf.c_str(),
        0,
        nullptr,
        options,
        access,
        nullptr,
        key.put(),
        nullptr
    );
    if (st != ERROR_SUCCESS) {
        return fail_win32(static_cast<::DWORD>(st));
    }
    return key;
}

[[nodiscard]] inline result<void> delete_reg_tree(::HKEY root, std::wstring_view subkey) {
    const std::wstring sub_buf(subkey);
    const ::LSTATUS st = ::RegDeleteTreeW(root, sub_buf.c_str());
    if (st != ERROR_SUCCESS) {
        return fail_win32(static_cast<::DWORD>(st));
    }
    return {};
}

} // namespace win32pp
