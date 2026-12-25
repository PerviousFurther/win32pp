#pragma once

#include "win32pp/core/level.hpp"
#include "win32pp/window/features/dpi.hpp"
#include "win32pp/window/window.hpp"

#include <windows.h>

#include <tuple>

namespace win32pp {

struct pointer_tag {};

struct pointer_tracker {
    template<typename Base>
    struct apply : open_level_base<Base, pointer_tag> {
        using base_t = open_level_base<Base, pointer_tag>;
        using base_t::base_t;

        msg_result on_mouse_move(const message& m) noexcept {
            if (!tracking_leave_) {
                ::TRACKMOUSEEVENT tme{};
                tme.cbSize    = sizeof(tme);
                tme.dwFlags   = TME_LEAVE;
                tme.hwndTrack = m.hwnd;
                ::TrackMouseEvent(&tme);
                tracking_leave_ = true;
            }
            hovered_ = true;
            update_pos(m.lparam);
            return std::nullopt;
        }

        msg_result on_mouse_leave() noexcept {
            tracking_leave_ = false;
            hovered_        = false;
            pressed_        = false;
            return std::nullopt;
        }

        msg_result on_lbutton_down(const message& m) noexcept {
            pressed_ = true;
            update_pos(m.lparam);
            return std::nullopt;
        }

        msg_result on_lbutton_up(const message& m) noexcept {
            pressed_ = false;
            update_pos(m.lparam);
            return std::nullopt;
        }

        static constexpr auto msg_handler = std::tuple{
            std::tuple{ WM_MOUSEMOVE,   &apply::on_mouse_move },
            std::tuple{ WM_MOUSELEAVE,  &apply::on_mouse_leave },
            std::tuple{ WM_LBUTTONDOWN, &apply::on_lbutton_down },
            std::tuple{ WM_LBUTTONUP,   &apply::on_lbutton_up }
        };

        [[nodiscard]] float mouse_x() const noexcept { return mouse_x_; }
        [[nodiscard]] float mouse_y() const noexcept { return mouse_y_; }
        [[nodiscard]] bool is_mouse_inside() const noexcept { return hovered_; }
        [[nodiscard]] bool is_mouse_pressed() const noexcept { return pressed_; }

    private:
        void update_pos(::LPARAM lp) noexcept {
            float scale = 1.0f;
            if constexpr (has_level<Base, dpi_tag>) {
                scale = this->template get_level<dpi_tag>().dpi_scale();
            }
            mouse_x_ = static_cast<float>(static_cast<short>(LOWORD(lp))) / scale;
            mouse_y_ = static_cast<float>(static_cast<short>(HIWORD(lp))) / scale;
        }

        float mouse_x_        = -1000.0f;
        float mouse_y_        = -1000.0f;
        bool  hovered_        = false;
        bool  pressed_        = false;
        bool  tracking_leave_ = false;
    };
};

} // namespace win32pp
