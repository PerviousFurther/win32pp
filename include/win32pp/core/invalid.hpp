#pragma once

#include <concepts>
#include <limits>
#include <type_traits>

namespace win32pp {

// ============================================================
// Customization point for per-type invalid sentinel values
// ============================================================
template<typename T, typename Enable = void>
struct invalid_traits;

template<std::integral T>
struct invalid_traits<T> {
    static constexpr T value() noexcept {
        return (std::numeric_limits<T>::max)();
    }

    static constexpr bool is_valid(T v) noexcept {
        return v != value();
    }
};

template<typename T>
    requires std::is_pointer_v<T>
struct invalid_traits<T> {
    static constexpr T value() noexcept {
        return nullptr;
    }

    static constexpr bool is_valid(T v) noexcept {
        return v != nullptr;
    }
};

template<typename T>
concept has_invalid_traits = requires(const T& v) {
    { invalid_traits<std::remove_cvref_t<T>>::value() } -> std::convertible_to<std::remove_cvref_t<T>>;
    { invalid_traits<std::remove_cvref_t<T>>::is_valid(v) } -> std::convertible_to<bool>;
};

struct invalid_t {
    template<typename T>
        requires has_invalid_traits<T>
    constexpr operator T() const noexcept {
        return invalid_traits<T>::value();
    }

    constexpr explicit operator bool() const noexcept {
        return false;
    }

    friend constexpr bool operator==(invalid_t, invalid_t) noexcept {
        return true;
    }

    template<typename T>
        requires (!std::same_as<std::remove_cvref_t<T>, invalid_t> && has_invalid_traits<T>)
    friend constexpr bool operator==(invalid_t, const T& v) noexcept {
        return !invalid_traits<std::remove_cvref_t<T>>::is_valid(v);
    }
};

inline constexpr invalid_t invalid{};

} // namespace win32pp
