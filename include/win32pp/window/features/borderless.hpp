#pragma once

#include "win32pp/core/level.hpp"
#include "win32pp/window/features/dpi.hpp"
#include "win32pp/window/window.hpp"

#include <windows.h>

#include <tuple>
#include <utility>

namespace win32pp {

struct borderless_tag {};

struct borderless_frame {
    int caption_height      = 44;
    int resize_border       = 8;
    int right_buttons_width = 138;

    template<typename Base>
    struct apply : open_level_base<Base, borderless_tag> {
        using base_t = open_level_base<Base, borderless_tag>;

        int caption_h_;
        int resize_border_;
        int right_buttons_w_;

        apply(auto&& base, borderless_frame d)
            : base_t(std::forward<decltype(base)>(base))
            , caption_h_(d.caption_height)
            , resize_border_(d.resize_border)
            , right_buttons_w_(d.right_buttons_width) {}

        msg_result on_nccalcsize(const message& m) const noexcept {
            if (m.wparam == TRUE) {
                auto* params = reinterpret_cast<::NCCALCSIZE_PARAMS*>(m.lparam);
                if (::IsZoomed(m.hwnd)) {
                    ::HMONITOR mon = ::MonitorFromWindow(m.hwnd, MONITOR_DEFAULTTONEAREST);
                    ::MONITORINFO mi{};
                    mi.cbSize = sizeof(mi);
                    if (::GetMonitorInfoW(mon, &mi)) {
                        params->rgrc[0] = mi.rcWork;
                    }
                }
                return ::LRESULT{ 0 };
            }
            return std::nullopt;
        }

        msg_result on_nchittest(const message& m) const noexcept {
            ::POINT pt{
                static_cast<int>(static_cast<short>(LOWORD(m.lparam))),
                static_cast<int>(static_cast<short>(HIWORD(m.lparam)))
            };
            ::RECT wr{};
            ::GetWindowRect(m.hwnd, &wr);

            const int border  = to_px(resize_border_);
            const int cap_h   = to_px(caption_h_);
            const int btn_w   = to_px(right_buttons_w_);
            const bool zoomed = (::IsZoomed(m.hwnd) != FALSE);

            if (!zoomed) {
                const bool left   = pt.x < wr.left + border;
                const bool right  = pt.x >= wr.right - border;
                const bool top    = pt.y < wr.top + border;
                const bool bottom = pt.y >= wr.bottom - border;

                if (top && left)     return ::LRESULT{ HTTOPLEFT };
                if (top && right)    return ::LRESULT{ HTTOPRIGHT };
                if (bottom && left)  return ::LRESULT{ HTBOTTOMLEFT };
                if (bottom && right) return ::LRESULT{ HTBOTTOMRIGHT };
                if (left)            return ::LRESULT{ HTLEFT };
                if (right)           return ::LRESULT{ HTRIGHT };
                if (top)             return ::LRESULT{ HTTOP };
                if (bottom)          return ::LRESULT{ HTBOTTOM };
            }

            if (pt.y < wr.top + cap_h && pt.x < wr.right - btn_w) {
                return ::LRESULT{ HTCAPTION };
            }
            return ::LRESULT{ HTCLIENT };
        }

        static constexpr auto msg_handler = std::tuple{
            std::tuple{ WM_CREATE, [](auto&, const message& m, auto&& next) -> msg_result {
                auto res = next(m);
                ::SetWindowPos(
                    m.hwnd, nullptr, 0, 0, 0, 0,
                    SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE
                );
                return res;
            } },
            std::tuple{ WM_NCCALCSIZE, &apply::on_nccalcsize },
            std::tuple{ WM_NCHITTEST,  &apply::on_nchittest }
        };

        [[nodiscard]] int caption_height_dip() const noexcept { return caption_h_; }

    private:
        int to_px(int dip) const noexcept {
            if constexpr (has_level<Base, dpi_tag>) {
                return this->template get_level<dpi_tag>().scale_px(dip);
            } else {
                return dip;
            }
        }
    };
};

} // namespace win32pp
