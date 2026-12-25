#pragma once

#include "win32pp/core/level.hpp"
#include "win32pp/window/window.hpp"

#include <dwmapi.h>
#include <windows.h>

#include <tuple>
#include <utility>

namespace win32pp {

struct backdrop_tag {};

enum class backdrop_kind : ::DWORD {
    auto_backdrop = 0,
    none          = 1,
    mica          = 2,
    acrylic       = 3,
    tabbed        = 4
};

enum class theme_mode {
    follow_system,
    light,
    dark
};

namespace detail {

inline bool is_system_dark_mode() noexcept {
    ::DWORD value = 1;
    ::DWORD size  = sizeof(value);
    ::LSTATUS status = ::RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",
        RRF_RT_REG_DWORD,
        nullptr,
        &value,
        &size
    );
    return (status == ERROR_SUCCESS) ? (value == 0) : false;
}

} // namespace detail

struct dwm_backdrop {
    backdrop_kind kind  = backdrop_kind::mica;
    theme_mode    theme = theme_mode::follow_system;

    template<typename Base>
    struct apply : open_level_base<Base, backdrop_tag> {
        using base_t = open_level_base<Base, backdrop_tag>;

        backdrop_kind kind_;
        theme_mode    theme_;

        apply(auto&& base, dwm_backdrop d)
            : base_t(std::forward<decltype(base)>(base)), kind_(d.kind), theme_(d.theme) {}

        void configure_create(create_params& p) const {
            base_t::configure_create(p);
            if (kind_ != backdrop_kind::none) {
                p.background = nullptr;
            }
        }

        msg_result on_create_dwm(const message& m) const noexcept {
            apply_dwm_attributes(m.hwnd);
            return std::nullopt;
        }

        msg_result on_setting_change(const message& m) const noexcept {
            if (theme_ == theme_mode::follow_system) {
                apply_dark_mode(m.hwnd);
            }
            return std::nullopt;
        }

        static constexpr auto msg_handler = std::tuple{
            std::tuple{ WM_CREATE,        &apply::on_create_dwm },
            std::tuple{ WM_SETTINGCHANGE, &apply::on_setting_change }
        };

        [[nodiscard]] bool uses_transparency() const noexcept {
            return kind_ != backdrop_kind::none;
        }

        [[nodiscard]] bool is_dark() const noexcept {
            if (theme_ == theme_mode::dark) return true;
            if (theme_ == theme_mode::light) return false;
            return detail::is_system_dark_mode();
        }

    private:
        void apply_dark_mode(::HWND hwnd) const noexcept {
            constexpr ::DWORD kUseImmersiveDarkMode = 20;
            ::BOOL dark = is_dark() ? TRUE : FALSE;
            ::DwmSetWindowAttribute(hwnd, kUseImmersiveDarkMode, &dark, sizeof(dark));
        }

        void apply_dwm_attributes(::HWND hwnd) const noexcept {
            apply_dark_mode(hwnd);
            if (kind_ != backdrop_kind::none) {
                constexpr ::MARGINS margins{ -1, -1, -1, -1 };
                ::DwmExtendFrameIntoClientArea(hwnd, &margins);
            }
            constexpr ::DWORD kSystemBackdropType = 38;
            ::DWORD backdrop_val = static_cast<::DWORD>(kind_);
            ::DwmSetWindowAttribute(hwnd, kSystemBackdropType, &backdrop_val, sizeof(backdrop_val));
        }
    };
};

} // namespace win32pp
