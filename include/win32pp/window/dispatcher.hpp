#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "win32pp/core/layered.hpp"

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>

namespace win32pp {

struct message {
    ::HWND   hwnd   = nullptr;
    ::UINT   msg    = 0;
    ::WPARAM wparam = 0;
    ::LPARAM lparam = 0;
};

using msg_result = std::optional<::LRESULT>;

template<typename Chain>
struct msg_dispatch_entry {
    using thunk_t = msg_result (*)(Chain&, const message&);

    ::UINT  msg   = 0;
    thunk_t thunk = nullptr;
};

namespace detail {

// ============================================================
// Tuple-based msg_handler protocol:
//   Single message: static constexpr auto msg_handler = std::tuple{ WM_X, cb1, cb2... };
//   Multi message:  static constexpr auto msg_handler = std::tuple{
//                       std::tuple{ WM_A, cb... },
//                       std::tuple{ WM_B, cb... }
//                   };
// ============================================================
template<typename T>
concept is_msg_entry = requires {
    typename std::tuple_size<std::remove_cvref_t<T>>::type;
} && (std::tuple_size_v<std::remove_cvref_t<T>> >= 2)
  && std::integral<std::remove_cvref_t<std::tuple_element_t<0, std::remove_cvref_t<T>>>>;

template<typename T>
concept has_msg_handler = requires {
    T::msg_handler;
};

template<typename T>
concept is_catch_all_layer = requires {
    { T::catch_all_messages } -> std::convertible_to<bool>;
} && static_cast<bool>(T::catch_all_messages);

template<typename Applied, typename Prev>
consteval bool has_own_msg_handler() noexcept {
    if constexpr (!has_msg_handler<Applied>) {
        return false;
    } else if constexpr (!has_msg_handler<Prev>) {
        return true;
    } else if constexpr (!std::same_as<decltype(&Applied::msg_handler), decltype(&Prev::msg_handler)>) {
        return true;
    } else {
        return static_cast<const void*>(&Applied::msg_handler)
            != static_cast<const void*>(&Prev::msg_handler);
    }
}

template<typename Applied>
consteval std::size_t msg_entry_count() noexcept {
    if constexpr (!has_msg_handler<Applied>) {
        return 0;
    } else if constexpr (is_msg_entry<decltype(Applied::msg_handler)>) {
        return 1;
    } else {
        return std::tuple_size_v<std::remove_cvref_t<decltype(Applied::msg_handler)>>;
    }
}

template<typename Applied, std::size_t I>
consteval ::UINT msg_entry_id() noexcept {
    if constexpr (is_msg_entry<decltype(Applied::msg_handler)>) {
        static_assert(I == 0);
        return static_cast<::UINT>(std::get<0>(Applied::msg_handler));
    } else {
        return static_cast<::UINT>(std::get<0>(std::get<I>(Applied::msg_handler)));
    }
}

template<typename Applied, std::size_t I>
constexpr const auto& msg_entry_at() noexcept {
    if constexpr (is_msg_entry<decltype(Applied::msg_handler)>) {
        static_assert(I == 0);
        return Applied::msg_handler;
    } else {
        return std::get<I>(Applied::msg_handler);
    }
}

template<typename Applied, typename Prev>
consteval std::size_t own_msg_count() noexcept {
    if constexpr (has_own_msg_handler<Applied, Prev>()) {
        return msg_entry_count<Applied>();
    } else {
        return 0;
    }
}

template<typename Node>
consteval std::size_t total_msg_count_chain() noexcept {
    if constexpr (std::same_as<Node, apply_each<>>) {
        return 0;
    } else {
        using applied_t = typename Node::applied_t;
        using prev_t    = typename Node::prev_t;
        if constexpr (std::derived_from<Node, prev_t>) {
            return own_msg_count<applied_t, prev_t>() + total_msg_count_chain<prev_t>();
        } else {
            return msg_entry_count<applied_t>();
        }
    }
}

template<std::size_t Cap>
struct unique_msg_list {
    std::array<::UINT, (Cap > 0 ? Cap : 1)> data{};
    std::size_t count = 0;

    constexpr void add(::UINT m) noexcept {
        for (std::size_t i = 0; i < count; ++i) {
            if (data[i] == m) return;
        }
        data[count++] = m;
    }

    constexpr void sort() noexcept {
        for (std::size_t i = 1; i < count; ++i) {
            const ::UINT key = data[i];
            std::size_t j = i;
            while (j > 0 && data[j - 1] > key) {
                data[j] = data[j - 1];
                --j;
            }
            data[j] = key;
        }
    }
};

template<typename Applied, std::size_t Cap>
consteval void add_applied_msgs(unique_msg_list<Cap>& list) noexcept {
    constexpr std::size_t N = msg_entry_count<Applied>();
    [&]<std::size_t... Is>(std::index_sequence<Is...>) {
        (list.add(msg_entry_id<Applied, Is>()), ...);
    }(std::make_index_sequence<N>{});
}

template<typename Node, std::size_t Cap>
consteval void collect_chain_msgs(unique_msg_list<Cap>& list) noexcept {
    if constexpr (!std::same_as<Node, apply_each<>>) {
        using applied_t = typename Node::applied_t;
        using prev_t    = typename Node::prev_t;
        if constexpr (std::derived_from<Node, prev_t>) {
            if constexpr (has_own_msg_handler<applied_t, prev_t>()) {
                add_applied_msgs<applied_t>(list);
            }
            collect_chain_msgs<prev_t>(list);
        } else {
            if constexpr (has_msg_handler<applied_t>) {
                add_applied_msgs<applied_t>(list);
            }
        }
    }
}

template<typename Chain>
consteval auto collect_unique_msgs() noexcept {
    constexpr std::size_t total = total_msg_count_chain<Chain>();
    unique_msg_list<total> list{};
    collect_chain_msgs<Chain>(list);
    list.sort();
    return list;
}

template<typename Fn, typename Self, typename Next>
msg_result invoke_msg_callback(const Fn& fn, Self& self, const message& m, Next&& next) {
    auto wrap = [&](auto&& call) -> msg_result {
        using R = std::invoke_result_t<decltype(call)>;
        if constexpr (std::is_void_v<R>) {
            call();
            return ::LRESULT{ 0 };
        } else if constexpr (std::same_as<std::remove_cvref_t<R>, msg_result>) {
            return call();
        } else {
            return static_cast<::LRESULT>(call());
        }
    };

    if constexpr (std::is_member_function_pointer_v<std::remove_cvref_t<Fn>>) {
        if constexpr (std::invocable<const Fn&, Self&, const message&, Next&>) {
            return wrap([&] { return std::invoke(fn, self, m, next); });
        } else if constexpr (std::invocable<const Fn&, Self&, const message&>) {
            auto r = wrap([&] { return std::invoke(fn, self, m); });
            return r ? r : next(m);
        } else {
            auto r = wrap([&] { return std::invoke(fn, self); });
            return r ? r : next(m);
        }
    } else {
        if constexpr (std::invocable<const Fn&, Self&, const message&, Next&>) {
            return wrap([&] { return fn(self, m, next); });
        } else if constexpr (std::invocable<const Fn&, Self&, const message&>) {
            auto r = wrap([&] { return fn(self, m); });
            return r ? r : next(m);
        } else if constexpr (std::invocable<const Fn&, const message&>) {
            auto r = wrap([&] { return fn(m); });
            return r ? r : next(m);
        } else {
            auto r = wrap([&] { return fn(); });
            return r ? r : next(m);
        }
    }
}

template<std::size_t Idx, typename Entry, typename Self, typename Next>
msg_result invoke_entry_callbacks(const Entry& entry, Self& self, const message& m, Next&& outer_next) {
    constexpr std::size_t N = std::tuple_size_v<std::remove_cvref_t<Entry>>;
    auto chain_next = [&](const message& nm) -> msg_result {
        if constexpr (Idx + 1 < N) {
            return invoke_entry_callbacks<Idx + 1>(entry, self, nm, outer_next);
        } else {
            return outer_next(nm);
        }
    };
    return invoke_msg_callback(std::get<Idx>(entry), self, m, chain_next);
}

template<::UINT Msg, std::size_t I, typename Applied, typename Next>
msg_result invoke_matching_entries(Applied& self, const message& m, Next&& outer_next) {
    constexpr std::size_t N = msg_entry_count<Applied>();
    if constexpr (I >= N) {
        return outer_next(m);
    } else if constexpr (msg_entry_id<Applied, I>() == Msg) {
        auto next_entry = [&](const message& nm) -> msg_result {
            return invoke_matching_entries<Msg, I + 1>(self, nm, outer_next);
        };
        return invoke_entry_callbacks<1>(msg_entry_at<Applied, I>(), self, m, next_entry);
    } else {
        return invoke_matching_entries<Msg, I + 1>(self, m, outer_next);
    }
}

template<::UINT Msg>
msg_result dispatch_chain_for(apply_each<>&, const message&) noexcept {
    return std::nullopt;
}

template<::UINT Msg, typename T, typename... Ts>
msg_result dispatch_chain_for(apply_each<T, Ts...>& node, const message& m) {
    using node_t    = apply_each<T, Ts...>;
    using applied_t = typename node_t::applied_t;
    using prev_t    = typename node_t::prev_t;

    auto call_prev = [&](const message& nm) -> msg_result {
        if constexpr (std::derived_from<node_t, prev_t>) {
            return dispatch_chain_for<Msg>(static_cast<prev_t&>(node), nm);
        } else {
            (void)nm;
            return std::nullopt;
        }
    };

    if constexpr (is_catch_all_layer<T>) {
        return static_cast<applied_t&>(node).handle_message(m, call_prev);
    } else if constexpr (std::derived_from<node_t, prev_t>) {
        if constexpr (has_own_msg_handler<applied_t, prev_t>()) {
            return invoke_matching_entries<Msg, 0>(static_cast<applied_t&>(node), m, call_prev);
        } else {
            return call_prev(m);
        }
    } else {
        if constexpr (has_msg_handler<applied_t>) {
            return invoke_matching_entries<Msg, 0>(static_cast<applied_t&>(node), m, call_prev);
        } else {
            return call_prev(m);
        }
    }
}

inline msg_result dispatch_chain_catch_all(apply_each<>&, const message&) noexcept {
    return std::nullopt;
}

template<typename T, typename... Ts>
msg_result dispatch_chain_catch_all(apply_each<T, Ts...>& node, const message& m) {
    using node_t    = apply_each<T, Ts...>;
    using applied_t = typename node_t::applied_t;
    using prev_t    = typename node_t::prev_t;

    auto call_prev = [&](const message& nm) -> msg_result {
        if constexpr (std::derived_from<node_t, prev_t>) {
            return dispatch_chain_catch_all(static_cast<prev_t&>(node), nm);
        } else {
            (void)nm;
            return std::nullopt;
        }
    };

    if constexpr (is_catch_all_layer<T>) {
        return static_cast<applied_t&>(node).handle_message(m, call_prev);
    } else {
        return call_prev(m);
    }
}

consteval std::size_t next_pow2(std::size_t n) noexcept {
    std::size_t p = 4;
    while (p < n) {
        p <<= 1;
    }
    return p;
}

consteval unsigned log2_pow2(std::size_t p) noexcept {
    unsigned bits = 0;
    while (p > 1) {
        p >>= 1;
        ++bits;
    }
    return bits;
}

struct perfect_hash_params {
    std::uint32_t mult    = 0x9E3779B1u;
    unsigned      shift   = 30;
    bool          perfect = true;
};

template<std::size_t Buckets, std::size_t Cap>
consteval perfect_hash_params find_perfect_hash(const unique_msg_list<Cap>& msgs) noexcept {
    constexpr unsigned shift = 32u - log2_pow2(Buckets);
    if (msgs.count == 0) {
        return perfect_hash_params{ 0x9E3779B1u, shift, true };
    }

    std::uint32_t state = 0x9E3779B1u;
    for (std::size_t attempt = 0; attempt < 4096; ++attempt) {
        const std::uint32_t mult = state | 1u;
        std::array<bool, Buckets> used{};
        bool ok = true;
        for (std::size_t i = 0; i < msgs.count; ++i) {
            const std::size_t slot = static_cast<std::size_t>(
                (static_cast<std::uint32_t>(msgs.data[i]) * mult) >> shift
            );
            if (used[slot]) {
                ok = false;
                break;
            }
            used[slot] = true;
        }
        if (ok) {
            return perfect_hash_params{ mult, shift, true };
        }
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
    }
    return perfect_hash_params{ 0x9E3779B1u, shift, false };
}

} // namespace detail

template<typename Chain>
struct static_dispatch_table;

template<typename... Ts>
struct static_dispatch_table<apply_each<Ts...>> {
    using chain_t = apply_each<Ts...>;
    using entry_t = msg_dispatch_entry<chain_t>;

    static constexpr auto unique_msgs    = detail::collect_unique_msgs<chain_t>();
    static constexpr std::size_t size    = unique_msgs.count;
    static constexpr std::size_t buckets = (size > 0) ? detail::next_pow2(size * 2) : 1;
    static constexpr auto hash_params    = detail::find_perfect_hash<buckets>(unique_msgs);

    template<::UINT Msg>
    static msg_result invoke_for(chain_t& root, const message& m) {
        return detail::dispatch_chain_for<Msg>(root, m);
    }

    static consteval auto make_entries() noexcept {
        return []<std::size_t... Is>(std::index_sequence<Is...>) {
            return std::array<entry_t, sizeof...(Is)>{
                entry_t{ unique_msgs.data[Is], &invoke_for<unique_msgs.data[Is]> }...
            };
        }(std::make_index_sequence<size>{});
    }

    static constexpr std::array<entry_t, size> entries = make_entries();

    static consteval auto make_hash_table() noexcept {
        std::array<entry_t, buckets> tbl{};
        for (std::size_t i = 0; i < size; ++i) {
            const auto& e = entries[i];
            std::size_t idx = static_cast<std::size_t>(
                (static_cast<std::uint32_t>(e.msg) * hash_params.mult) >> hash_params.shift
            );
            while (tbl[idx].thunk != nullptr) {
                idx = (idx + 1) & (buckets - 1);
            }
            tbl[idx] = e;
        }
        return tbl;
    }

    static constexpr std::array<entry_t, buckets> hash_table = make_hash_table();

    static constexpr bool is_perfect_hash() noexcept {
        return hash_params.perfect;
    }

    static msg_result dispatch(chain_t& root, const message& m) {
        if constexpr (size > 0) {
            const std::size_t idx = static_cast<std::size_t>(
                (static_cast<std::uint32_t>(m.msg) * hash_params.mult) >> hash_params.shift
            );
            if constexpr (hash_params.perfect) {
                const auto& slot = hash_table[idx];
                if (slot.thunk && slot.msg == m.msg) {
                    return slot.thunk(root, m);
                }
            } else {
                for (std::size_t step = 0; step < buckets; ++step) {
                    const auto& slot = hash_table[(idx + step) & (buckets - 1)];
                    if (!slot.thunk) {
                        break;
                    }
                    if (slot.msg == m.msg) {
                        return slot.thunk(root, m);
                    }
                }
            }
        }
        return detail::dispatch_chain_catch_all(root, m);
    }
};

namespace detail {

template<typename... Ts>
msg_result dispatch_apply_each(apply_each<Ts...>& root, const message& m) {
    return static_dispatch_table<apply_each<Ts...>>::dispatch(root, m);
}

template<typename... Ts>
consteval std::size_t unique_msg_count_of(const apply_each<Ts...>*) noexcept {
    return static_dispatch_table<apply_each<Ts...>>::size;
}

} // namespace detail

} // namespace win32pp
