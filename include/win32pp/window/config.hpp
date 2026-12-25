#pragma once

#include "win32pp/window/window.hpp"

#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace win32pp {

struct window_config {
    std::wstring title           = L"";
    int          width           = CW_USEDEFAULT;
    int          height          = CW_USEDEFAULT;
    int          x               = CW_USEDEFAULT;
    int          y               = CW_USEDEFAULT;
    ::DWORD      style           = WS_OVERLAPPEDWINDOW;
    ::DWORD      ex_style        = 0;
    std::wstring class_name      = L"";
    bool         quit_on_destroy = true;

    template<typename Base>
    struct apply : Base {
        std::wstring title_;
        int          width_;
        int          height_;
        int          x_;
        int          y_;
        ::DWORD      style_;
        ::DWORD      ex_style_;
        std::wstring class_name_;
        bool         quit_on_destroy_;

        apply(auto&& base, window_config cfg)
            : Base(std::forward<decltype(base)>(base))
            , title_(std::move(cfg.title))
            , width_(cfg.width)
            , height_(cfg.height)
            , x_(cfg.x)
            , y_(cfg.y)
            , style_(cfg.style)
            , ex_style_(cfg.ex_style)
            , class_name_(std::move(cfg.class_name))
            , quit_on_destroy_(cfg.quit_on_destroy) {}

        void configure_create(create_params& p) const {
            Base::configure_create(p);
            if (!title_.empty())      p.title      = title_;
            if (width_  != CW_USEDEFAULT) p.width  = width_;
            if (height_ != CW_USEDEFAULT) p.height = height_;
            if (x_      != CW_USEDEFAULT) p.x      = x_;
            if (y_      != CW_USEDEFAULT) p.y      = y_;
            p.style    = style_;
            p.ex_style = ex_style_;
            if (!class_name_.empty()) p.class_name = class_name_;
        }

        msg_result on_set_text(const message& m) {
            if (m.lparam != 0) {
                title_ = reinterpret_cast<const wchar_t*>(m.lparam);
            }
            return std::nullopt;
        }

        msg_result on_size(const message& m) noexcept {
            width_  = static_cast<int>(LOWORD(m.lparam));
            height_ = static_cast<int>(HIWORD(m.lparam));
            return std::nullopt;
        }

        msg_result on_move(const message& m) noexcept {
            x_ = static_cast<int>(static_cast<short>(LOWORD(m.lparam)));
            y_ = static_cast<int>(static_cast<short>(HIWORD(m.lparam)));
            return std::nullopt;
        }

        static constexpr auto msg_handler = std::tuple{
            std::tuple{ WM_SETTEXT, &apply::on_set_text },
            std::tuple{ WM_SIZE,    &apply::on_size },
            std::tuple{ WM_MOVE,    &apply::on_move },
            std::tuple{ WM_DESTROY, [](auto& self, const message& m, auto&& next) -> msg_result {
                if (self.quit_on_destroy_) {
                    auto res = next(m);
                    ::PostQuitMessage(0);
                    return res ? res : msg_result{ ::LRESULT{ 0 } };
                }
                return next(m);
            } }
        };

        [[nodiscard]] const std::wstring& title() const noexcept { return title_; }
        [[nodiscard]] int width() const noexcept { return width_; }
        [[nodiscard]] int height() const noexcept { return height_; }
        [[nodiscard]] int x() const noexcept { return x_; }
        [[nodiscard]] int y() const noexcept { return y_; }

        bool set_title(std::wstring_view new_title) {
            title_.assign(new_title);
            if (this->hwnd()) {
                return ::SetWindowTextW(this->hwnd(), title_.c_str()) != FALSE;
            }
            return true;
        }

        bool set_size(int w, int h) noexcept {
            width_  = w;
            height_ = h;
            if (this->hwnd()) {
                return ::SetWindowPos(
                    this->hwnd(), nullptr, 0, 0, w, h,
                    SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE;
            }
            return true;
        }

        bool set_pos(int x, int y) noexcept {
            x_ = x;
            y_ = y;
            if (this->hwnd()) {
                return ::SetWindowPos(
                    this->hwnd(), nullptr, x, y, 0, 0,
                    SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE;
            }
            return true;
        }
    };
};

} // namespace win32pp
