#pragma once

#include "win32pp/core/invalid.hpp"

#include <concepts>
#include <cstddef>
#include <type_traits>

namespace win32pp {

namespace detail {

template<typename T, typename Tag>
concept has_level_of = requires {
    { T::template level_of<Tag>() };
};

template<typename T, typename Tag>
concept has_valid_level = has_level_of<T, Tag> &&
    (!std::same_as<std::remove_cvref_t<decltype(T::template level_of<Tag>())>, invalid_t>);

} // namespace detail

template<typename T, typename Tag>
concept has_level = detail::has_valid_level<T, Tag>;

template<typename T, typename Tag>
inline constexpr std::size_t level_count_v = []() constexpr -> std::size_t {
    if constexpr (has_level<T, Tag>) {
        return static_cast<std::size_t>(T::template level_of<Tag>() + 1);
    } else {
        return 0;
    }
}();

template<typename Base, typename Tag>
struct open_level_base : Base {
    using Base::Base;

    template<typename T = Tag>
    static constexpr auto level_of() noexcept {
        if constexpr (std::same_as<T, Tag>) {
            if constexpr (detail::has_valid_level<Base, Tag>) {
                return static_cast<std::size_t>(Base::template level_of<Tag>() + 1);
            } else {
                return std::size_t{ 0 };
            }
        } else {
            if constexpr (detail::has_level_of<Base, T>) {
                return Base::template level_of<T>();
            } else {
                return invalid;
            }
        }
    }
};

template<typename Tag>
struct open_level {
    template<typename Base>
    using apply = open_level_base<Base, Tag>;
};

} // namespace win32pp
