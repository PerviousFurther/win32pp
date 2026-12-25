#pragma once

#include "win32pp/core/level.hpp"

#include <concepts>
#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>

namespace win32pp {

// ============================================================
// 1. Construction argument cursor
// ============================================================
struct empty_pack {};

template<std::size_t I, typename Tuple>
struct arg_cursor {
    Tuple& args;

    constexpr auto next() const noexcept {
        if constexpr (I == 0) {
            return empty_pack{};
        } else {
            return arg_cursor<I - 1, Tuple>{ args };
        }
    }

    constexpr decltype(auto) current() const noexcept {
        return std::forward<std::tuple_element_t<I, Tuple>>(std::get<I>(args));
    }
};

// ============================================================
// 2. Extension point & core descriptors
// ============================================================
template<typename T>
struct apply_one {
    template<typename Base>
    using apply = typename T::template apply<Base>;
};

template<typename T>
struct redirect_to {
    template<typename Base>
    struct apply : T {
        using T::T;
    };
};

struct default_base {};

// ============================================================
// 3. apply_each: linear mixin chain
//    apply_each<T, Ts...> : apply_one<T>::apply<apply_each<Ts...>>
// ============================================================
namespace detail {

struct from_tuple_tag {};

template<typename Applied, typename Cursor>
concept stateful_layer = std::constructible_from<
    Applied,
    decltype(std::declval<Cursor>().next()),
    decltype(std::declval<Cursor>().current())>;

template<typename Applied, typename Cursor>
concept passthrough_layer = (!stateful_layer<Applied, Cursor>) &&
    std::constructible_from<Applied, decltype(std::declval<Cursor>().next())>;

template<typename Applied, typename Cursor>
concept stateful_head = (!stateful_layer<Applied, Cursor>) &&
    (!passthrough_layer<Applied, Cursor>) &&
    std::constructible_from<Applied, decltype(std::declval<Cursor>().current())>;

template<typename Applied, typename Cursor>
concept default_head = (!stateful_layer<Applied, Cursor>) &&
    (!passthrough_layer<Applied, Cursor>) &&
    (!stateful_head<Applied, Cursor>);

} // namespace detail

template<typename... Ts>
struct apply_each;

template<>
struct apply_each<> {
    apply_each() = default;
    explicit apply_each(empty_pack) {}
};

template<typename T, typename... Ts>
struct apply_each<T, Ts...>
    : apply_one<T>::template apply<apply_each<Ts...>> {
    using prev_t    = apply_each<Ts...>;
    using applied_t = typename apply_one<T>::template apply<prev_t>;

    apply_each() = default;

    // 1) Stateful layer: (next_pack, desc)
    template<std::size_t I, typename Tuple>
        requires detail::stateful_layer<applied_t, arg_cursor<I, Tuple>>
    explicit apply_each(arg_cursor<I, Tuple> cur)
        : applied_t(cur.next(), cur.current()) {}

    // 2) Stateless passthrough layer: `using Base::Base;`
    template<std::size_t I, typename Tuple>
        requires detail::passthrough_layer<applied_t, arg_cursor<I, Tuple>>
    explicit apply_each(arg_cursor<I, Tuple> cur)
        : applied_t(cur.next()) {}

    // 3) Truncating stateful head: (desc)
    template<std::size_t I, typename Tuple>
        requires detail::stateful_head<applied_t, arg_cursor<I, Tuple>>
    explicit apply_each(arg_cursor<I, Tuple> cur)
        : applied_t(cur.current()) {}

    // 4) Truncating default head (e.g., redirect_to<T>)
    template<std::size_t I, typename Tuple>
        requires detail::default_head<applied_t, arg_cursor<I, Tuple>>
    explicit apply_each(arg_cursor<I, Tuple>)
        : applied_t() {}

    // Compile-time level lookup hosted on apply_each (avoids CRTP Derived in open_level_base)
    template<typename Tag, std::size_t N = applied_t::template level_of<Tag>()>
        requires (has_level<applied_t, Tag> && N <= applied_t::template level_of<Tag>())
    constexpr auto& get_level() noexcept {
        constexpr bool prev_has_n = []() constexpr {
            if constexpr (has_level<prev_t, Tag>) {
                return prev_t::template level_of<Tag>() == N;
            } else {
                return false;
            }
        }();
        if constexpr (applied_t::template level_of<Tag>() == N && !prev_has_n) {
            return static_cast<applied_t&>(*this);
        } else {
            return prev_t::template get_level<Tag, N>();
        }
    }

    template<typename Tag, std::size_t N = applied_t::template level_of<Tag>()>
        requires (has_level<applied_t, Tag> && N <= applied_t::template level_of<Tag>())
    constexpr const auto& get_level() const noexcept {
        constexpr bool prev_has_n = []() constexpr {
            if constexpr (has_level<prev_t, Tag>) {
                return prev_t::template level_of<Tag>() == N;
            } else {
                return false;
            }
        }();
        if constexpr (applied_t::template level_of<Tag>() == N && !prev_has_n) {
            return static_cast<const applied_t&>(*this);
        } else {
            return prev_t::template get_level<Tag, N>();
        }
    }
};

// ============================================================
// 4. Reverse Ts... directly into apply_each<...>
// ============================================================
template<typename Acc, typename... Rest>
struct reverse_to_apply_each;

template<typename... Acc>
struct reverse_to_apply_each<apply_each<Acc...>> {
    using type = apply_each<Acc...>;
};

template<typename... Acc, typename T, typename... Rest>
struct reverse_to_apply_each<apply_each<Acc...>, T, Rest...>
    : reverse_to_apply_each<apply_each<T, Acc...>, Rest...> {};

template<typename... Ts>
using reverse_apply_each_t = typename reverse_to_apply_each<apply_each<>, Ts...>::type;

// ============================================================
// 5. layered<Base = default_base, Ts...>
//    Inheritance: Base <-- Ts[0] <-- ... <-- Ts[N-1] <-- layered
// ============================================================
template<typename Base = default_base, typename... Ts>
struct layered : reverse_apply_each_t<redirect_to<Base>, Ts...> {
    using base_t = reverse_apply_each_t<redirect_to<Base>, Ts...>;

    layered() = default;

    layered(Ts... ts)
        requires (sizeof...(Ts) > 0)
        : layered(detail::from_tuple_tag{},
                  std::forward_as_tuple(redirect_to<Base>{}, std::move(ts)...)) {}

    layered(redirect_to<Base> head, Ts... ts)
        : layered(detail::from_tuple_tag{},
                  std::forward_as_tuple(std::move(head), std::move(ts)...)) {}

private:
    template<typename Tuple>
    explicit layered(detail::from_tuple_tag, Tuple&& tup)
        : base_t(arg_cursor<sizeof...(Ts), Tuple>{ tup }) {}
};

template<typename... Ts>
layered(Ts...) -> layered<default_base, Ts...>;

template<typename Head, typename... Ts>
layered(redirect_to<Head>, Ts...) -> layered<Head, Ts...>;

} // namespace win32pp
