#pragma once

#include "win32pp/window/window.hpp"

#include <concepts>
#include <tuple>
#include <type_traits>
#include <utility>

namespace win32pp {

namespace detail {

template<typename Fn, typename Self>
msg_result invoke_msg_handler(Fn& fn, Self& self, const message& m) {
    auto dispatch_ret = [](auto&& invoke) -> msg_result {
        using R = std::invoke_result_t<decltype(invoke)>;
        if constexpr (std::is_void_v<R>) {
            invoke();
            return ::LRESULT{ 0 };
        } else if constexpr (std::same_as<std::remove_cvref_t<R>, msg_result>) {
            return invoke();
        } else {
            return static_cast<::LRESULT>(invoke());
        }
    };

    if constexpr (std::invocable<Fn&, Self&, const message&>) {
        return dispatch_ret([&] { return fn(self, m); });
    } else if constexpr (std::invocable<Fn&, const message&>) {
        return dispatch_ret([&] { return fn(m); });
    } else {
        static_assert(std::invocable<Fn&>, "Handler must be invocable with (self, msg), (msg), or ()");
        return dispatch_ret([&] { return fn(); });
    }
}

} // namespace detail

template<::UINT Msg, typename Fn>
struct message_handler {
    Fn fn;

    template<typename Base>
    struct apply : Base {
        Fn fn_;

        apply(auto&& base, message_handler d)
            : Base(std::forward<decltype(base)>(base)), fn_(std::move(d.fn)) {}

        static constexpr auto msg_handler = std::tuple{
            Msg,
            [](auto& self, const message& m) -> msg_result {
                return detail::invoke_msg_handler(self.fn_, self, m);
            }
        };
    };
};

template<::UINT Msg, typename Fn>
constexpr auto on(Fn&& fn) {
    return message_handler<Msg, std::decay_t<Fn>>{ std::forward<Fn>(fn) };
}

template<typename Fn>
struct message_filter {
    static constexpr bool catch_all_messages = true;

    Fn fn;

    template<typename Base>
    struct apply : Base {
        Fn fn_;

        apply(auto&& base, message_filter d)
            : Base(std::forward<decltype(base)>(base)), fn_(std::move(d.fn)) {}

        template<typename Next>
        msg_result handle_message(const message& m, Next&& next) {
            if (auto res = detail::invoke_msg_handler(fn_, *this, m)) {
                return res;
            }
            return next(m);
        }
    };
};

template<typename Fn>
message_filter(Fn) -> message_filter<Fn>;

struct quit_on_destroy {
    template<typename Base>
    struct apply : Base {
        using Base::Base;

        static constexpr auto msg_handler = std::tuple{
            WM_DESTROY,
            [](auto&, const message& m, auto&& next) -> msg_result {
                auto res = next(m);
                ::PostQuitMessage(0);
                return res ? res : msg_result{ ::LRESULT{ 0 } };
            }
        };
    };
};

} // namespace win32pp
