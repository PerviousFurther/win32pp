#pragma once

#include "win32pp/window/window_base.hpp"

#include <concepts>
#include <string>
#include <type_traits>
#include <utility>

namespace win32pp {

// ============================================================
// Declarative creation-parameter descriptors
// ============================================================

struct window_title {
    std::wstring text;

    template<typename Base>
    struct apply : Base {
        std::wstring title_;

        apply(auto&& base, window_title d)
            : Base(std::forward<decltype(base)>(base)), title_(std::move(d.text)) {}

        void configure_create(create_params& p) const {
            Base::configure_create(p);
            p.title = title_;
        }
    };
};

struct window_size {
    int width  = CW_USEDEFAULT;
    int height = CW_USEDEFAULT;

    template<typename Base>
    struct apply : Base {
        int width_;
        int height_;

        apply(auto&& base, window_size d)
            : Base(std::forward<decltype(base)>(base)), width_(d.width), height_(d.height) {}

        void configure_create(create_params& p) const {
            Base::configure_create(p);
            p.width  = width_;
            p.height = height_;
        }
    };
};

struct window_pos {
    int x = CW_USEDEFAULT;
    int y = CW_USEDEFAULT;

    template<typename Base>
    struct apply : Base {
        int x_;
        int y_;

        apply(auto&& base, window_pos d)
            : Base(std::forward<decltype(base)>(base)), x_(d.x), y_(d.y) {}

        void configure_create(create_params& p) const {
            Base::configure_create(p);
            p.x = x_;
            p.y = y_;
        }
    };
};

struct window_style {
    DWORD style    = WS_OVERLAPPEDWINDOW;
    DWORD ex_style = 0;

    template<typename Base>
    struct apply : Base {
        DWORD style_;
        DWORD ex_style_;

        apply(auto&& base, window_style d)
            : Base(std::forward<decltype(base)>(base)), style_(d.style), ex_style_(d.ex_style) {}

        void configure_create(create_params& p) const {
            Base::configure_create(p);
            p.style    = style_;
            p.ex_style = ex_style_;
        }
    };
};

struct window_class_name {
    std::wstring name;

    template<typename Base>
    struct apply : Base {
        std::wstring name_;

        apply(auto&& base, window_class_name d)
            : Base(std::forward<decltype(base)>(base)), name_(std::move(d.name)) {}

        void configure_create(create_params& p) const {
            Base::configure_create(p);
            p.class_name = name_;
        }
    };
};

// ============================================================
// Message-handling descriptors
// ============================================================

namespace detail {

template<typename Fn, typename Self>
msg_result invoke_msg_handler(Fn& fn, Self& self, const message& m) {
    auto dispatch_ret = [](auto&& invoke) -> msg_result {
        using R = std::invoke_result_t<decltype(invoke)>;
        if constexpr (std::is_void_v<R>) {
            invoke();
            return LRESULT{ 0 };
        } else if constexpr (std::same_as<std::remove_cvref_t<R>, msg_result>) {
            return invoke();
        } else {
            return static_cast<LRESULT>(invoke());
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

// Handle a specific compile-time message ID
template<UINT Msg, typename Fn>
struct message_handler {
    Fn fn;

    template<typename Base>
    struct apply : Base {
        Fn fn_;

        apply(auto&& base, message_handler d)
            : Base(std::forward<decltype(base)>(base)), fn_(std::move(d.fn)) {}

        msg_result on_message(const message& m) {
            if (m.msg == Msg) {
                if (auto res = detail::invoke_msg_handler(fn_, *this, m)) {
                    return res;
                }
            }
            return Base::on_message(m);
        }
    };
};

template<UINT Msg, typename Fn>
constexpr auto on(Fn&& fn) {
    return message_handler<Msg, std::decay_t<Fn>>{ std::forward<Fn>(fn) };
}

// Generic message interceptor returning msg_result
template<typename Fn>
struct message_filter {
    Fn fn;

    template<typename Base>
    struct apply : Base {
        Fn fn_;

        apply(auto&& base, message_filter d)
            : Base(std::forward<decltype(base)>(base)), fn_(std::move(d.fn)) {}

        msg_result on_message(const message& m) {
            if (auto res = detail::invoke_msg_handler(fn_, *this, m)) {
                return res;
            }
            return Base::on_message(m);
        }
    };
};

template<typename Fn>
message_filter(Fn) -> message_filter<Fn>;

// RAII WM_PAINT descriptor: calls fn(self, hdc, ps) or fn(hdc, ps)
template<typename Fn>
struct paint_with {
    Fn fn;

    template<typename Base>
    struct apply : Base {
        Fn fn_;

        apply(auto&& base, paint_with d)
            : Base(std::forward<decltype(base)>(base)), fn_(std::move(d.fn)) {}

        msg_result on_message(const message& m) {
            if (m.msg == WM_PAINT) {
                PAINTSTRUCT ps{};
                HDC hdc = ::BeginPaint(m.hwnd, &ps);
                if constexpr (std::invocable<Fn&, apply&, HDC, const PAINTSTRUCT&>) {
                    fn_(*this, hdc, ps);
                } else {
                    fn_(hdc, ps);
                }
                ::EndPaint(m.hwnd, &ps);
                return LRESULT{ 0 };
            }
            return Base::on_message(m);
        }
    };
};

template<typename Fn>
paint_with(Fn) -> paint_with<Fn>;

// Stateless descriptor: PostQuitMessage(0) on WM_DESTROY
struct quit_on_destroy {
    template<typename Base>
    struct apply : Base {
        using Base::Base;

        msg_result on_message(const message& m) {
            if (m.msg == WM_DESTROY) {
                ::PostQuitMessage(0);
                return LRESULT{ 0 };
            }
            return Base::on_message(m);
        }
    };
};

} // namespace win32pp
