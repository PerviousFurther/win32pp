#pragma once

#include "win32pp/core/level.hpp"
#include "win32pp/window/window.hpp"

#include <windows.h>

#include <cmath>
#include <tuple>

namespace win32pp {

struct dpi_tag {};

struct dpi_aware {
    template<typename Base>
    struct apply : open_level_base<Base, dpi_tag> {
        using base_t = open_level_base<Base, dpi_tag>;
        using base_t::base_t;

        void configure_create(create_params& p) const {
            ensure_process_dpi_awareness();
            base_t::configure_create(p);
        }

        msg_result on_create_dpi(const message& m) noexcept {
            if (::UINT d = ::GetDpiForWindow(m.hwnd); d != 0) {
                dpi_ = d;
            }
            return std::nullopt;
        }

        msg_result on_dpi_changed(const message& m) noexcept {
            dpi_ = static_cast<::UINT>(HIWORD(m.wparam));
            if (const auto* suggested = reinterpret_cast<const ::RECT*>(m.lparam)) {
                ::SetWindowPos(
                    m.hwnd, nullptr,
                    suggested->left, suggested->top,
                    suggested->right - suggested->left,
                    suggested->bottom - suggested->top,
                    SWP_NOZORDER | SWP_NOACTIVATE
                );
            }
            return std::nullopt;
        }

        static constexpr auto msg_handler = std::tuple{
            std::tuple{ WM_NCCREATE,   &apply::on_create_dpi },
            std::tuple{ WM_CREATE,     &apply::on_create_dpi },
            std::tuple{ WM_DPICHANGED, &apply::on_dpi_changed }
        };

        [[nodiscard]] ::UINT dpi() const noexcept { return dpi_; }
        [[nodiscard]] float dpi_scale() const noexcept { return static_cast<float>(dpi_) / 96.0f; }

        [[nodiscard]] int scale_px(int logical_px) const noexcept {
            return static_cast<int>(std::lround(static_cast<float>(logical_px) * dpi_scale()));
        }

    private:
        static void ensure_process_dpi_awareness() noexcept {
            static const bool initialized = [] {
                ::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
                return true;
            }();
            (void)initialized;
        }

        ::UINT dpi_ = 96;
    };
};

} // namespace win32pp
