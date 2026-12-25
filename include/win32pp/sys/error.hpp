#pragma once

#include "win32pp/sys/handle.hpp"

#include <windows.h>

#include <cassert>
#include <concepts>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

namespace win32pp {

// ============================================================
// Win32 DWORD error wrapper
// ============================================================
struct win32_error {
    ::DWORD code = ERROR_SUCCESS;

    constexpr win32_error() noexcept = default;
    constexpr explicit win32_error(::DWORD c) noexcept : code(c) {}

    [[nodiscard]] static win32_error last() noexcept {
        return win32_error{ ::GetLastError() };
    }

    [[nodiscard]] constexpr bool ok() const noexcept { return code == ERROR_SUCCESS; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return code != ERROR_SUCCESS; }

    [[nodiscard]] constexpr ::HRESULT to_hresult() const noexcept {
        return HRESULT_FROM_WIN32(code);
    }

    [[nodiscard]] std::wstring message() const {
        ::LPWSTR raw_buf = nullptr;
        const ::DWORD len = ::FormatMessageW(
            FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
            nullptr,
            code,
            MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
            reinterpret_cast<::LPWSTR>(&raw_buf),
            0,
            nullptr
        );
        unique_local_mem guard(static_cast<::HLOCAL>(raw_buf));
        if (len == 0 || !raw_buf) {
            return {};
        }
        std::wstring msg(raw_buf, len);
        while (!msg.empty() && (msg.back() == L'\r' || msg.back() == L'\n' || msg.back() == L' ')) {
            msg.pop_back();
        }
        return msg;
    }

    friend constexpr bool operator==(win32_error a, win32_error b) noexcept = default;
};

// ============================================================
// COM / Win32 HRESULT wrapper
// ============================================================
struct hresult_error {
    ::HRESULT hr = S_OK;

    constexpr hresult_error() noexcept = default;
    constexpr explicit hresult_error(::HRESULT h) noexcept : hr(h) {}

    [[nodiscard]] constexpr bool ok() const noexcept { return SUCCEEDED(hr); }
    [[nodiscard]] constexpr bool failed() const noexcept { return FAILED(hr); }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return FAILED(hr); }

    [[nodiscard]] std::wstring message() const {
        return win32_error{ static_cast<::DWORD>(hr) }.message();
    }

    friend constexpr bool operator==(hresult_error a, hresult_error b) noexcept = default;
};

[[nodiscard]] inline win32_error last_error() noexcept {
    return win32_error::last();
}

// ============================================================
// Lightweight C++20 result<T, E> (zero-exception error channel)
// ============================================================
template<typename E = win32_error>
struct unexpected {
    E error;

    constexpr explicit unexpected(E e) noexcept(std::is_nothrow_move_constructible_v<E>)
        : error(std::move(e)) {}
};

template<typename E>
unexpected(E) -> unexpected<E>;

template<typename T, typename E = win32_error>
class [[nodiscard]] result {
public:
    using value_type = T;
    using error_type = E;

    constexpr result(const T& v) noexcept(std::is_nothrow_copy_constructible_v<T>)
        requires std::copy_constructible<T>
        : storage_(std::in_place_index<0>, v) {}

    constexpr result(T&& v) noexcept(std::is_nothrow_move_constructible_v<T>)
        : storage_(std::in_place_index<0>, std::move(v)) {}

    constexpr result(unexpected<E> err) noexcept(std::is_nothrow_move_constructible_v<E>)
        : storage_(std::in_place_index<1>, std::move(err.error)) {}

    [[nodiscard]] constexpr bool has_value() const noexcept { return storage_.index() == 0; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return has_value(); }

    [[nodiscard]] constexpr T& value() & noexcept {
        assert(has_value());
        return std::get<0>(storage_);
    }

    [[nodiscard]] constexpr const T& value() const& noexcept {
        assert(has_value());
        return std::get<0>(storage_);
    }

    [[nodiscard]] constexpr T&& value() && noexcept {
        assert(has_value());
        return std::get<0>(std::move(storage_));
    }

    [[nodiscard]] constexpr T& operator*() & noexcept { return value(); }
    [[nodiscard]] constexpr const T& operator*() const& noexcept { return value(); }
    [[nodiscard]] constexpr T&& operator*() && noexcept { return std::move(*this).value(); }

    [[nodiscard]] constexpr T* operator->() noexcept { return &value(); }
    [[nodiscard]] constexpr const T* operator->() const noexcept { return &value(); }

    [[nodiscard]] constexpr E& error() & noexcept {
        assert(!has_value());
        return std::get<1>(storage_);
    }

    [[nodiscard]] constexpr const E& error() const& noexcept {
        assert(!has_value());
        return std::get<1>(storage_);
    }

    template<typename U>
    [[nodiscard]] constexpr T value_or(U&& fallback) const& {
        return has_value() ? std::get<0>(storage_) : static_cast<T>(std::forward<U>(fallback));
    }

    template<typename U>
    [[nodiscard]] constexpr T value_or(U&& fallback) && {
        return has_value() ? std::get<0>(std::move(storage_)) : static_cast<T>(std::forward<U>(fallback));
    }

private:
    std::variant<T, E> storage_;
};

template<typename E>
class [[nodiscard]] result<void, E> {
public:
    using value_type = void;
    using error_type = E;

    constexpr result() noexcept : has_value_(true) {}

    constexpr result(unexpected<E> err) noexcept(std::is_nothrow_move_constructible_v<E>)
        : error_(std::move(err.error)), has_value_(false) {}

    [[nodiscard]] constexpr bool has_value() const noexcept { return has_value_; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return has_value_; }

    [[nodiscard]] constexpr const E& error() const& noexcept {
        assert(!has_value_);
        return error_;
    }

    [[nodiscard]] constexpr E& error() & noexcept {
        assert(!has_value_);
        return error_;
    }

private:
    E    error_{};
    bool has_value_ = true;
};

[[nodiscard]] inline unexpected<win32_error> fail_last_error() noexcept {
    return unexpected<win32_error>{ win32_error::last() };
}

[[nodiscard]] constexpr unexpected<win32_error> fail_win32(::DWORD code) noexcept {
    return unexpected<win32_error>{ win32_error{ code } };
}

[[nodiscard]] constexpr unexpected<hresult_error> fail_hr(::HRESULT hr) noexcept {
    return unexpected<hresult_error>{ hresult_error{ hr } };
}

} // namespace win32pp
