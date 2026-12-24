#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#if !defined(WIN32PP_NO_STD)
#  include <cstdint>
#  include <optional>
#  include <string>
#  include <string_view>
#endif

namespace win32pp {

struct message {
    HWND   hwnd   = nullptr;
    UINT   msg    = 0;
    WPARAM wparam = 0;
    LPARAM lparam = 0;
};

using msg_result = std::optional<LRESULT>;

struct create_params {
    std::wstring class_name;
    std::wstring title;
    DWORD        style       = WS_OVERLAPPEDWINDOW;
    DWORD        ex_style    = 0;
    int          x           = CW_USEDEFAULT;
    int          y           = CW_USEDEFAULT;
    int          width       = CW_USEDEFAULT;
    int          height      = CW_USEDEFAULT;
    HWND         parent      = nullptr;
    HMENU        menu        = nullptr;
    HINSTANCE    instance    = ::GetModuleHandleW(nullptr);
    UINT         class_style = CS_HREDRAW | CS_VREDRAW;
    HCURSOR      cursor      = ::LoadCursorW(nullptr, IDC_ARROW);
    HBRUSH       background  = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
};

namespace detail {

template<typename Self>
LRESULT CALLBACK static_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) noexcept {
    Self* self = nullptr;

    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<Self*>(cs->lpCreateParams);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self) {
            self->attach_hwnd(hwnd);
        }
    } else {
        self = reinterpret_cast<Self*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    msg_result handled;
    if (self) {
        handled = self->on_message(message{ hwnd, msg, wp, lp });
        if (msg == WM_NCDESTROY) {
            self->detach_hwnd();
            ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        }
    }

    if (handled.has_value()) {
        return *handled;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

inline std::wstring make_unique_class_name(const void* proc_addr) {
    static constexpr wchar_t hex[] = L"0123456789ABCDEF";
    auto val = reinterpret_cast<std::uintptr_t>(proc_addr);
    std::wstring name = L"win32pp_cls_";
    for (int shift = static_cast<int>(sizeof(val) * 8) - 4; shift >= 0; shift -= 4) {
        name.push_back(hex[(val >> shift) & 0xF]);
    }
    return name;
}

template<typename Self>
bool ensure_window_class_registered(const create_params& p, std::wstring& resolved_name) {
    WNDPROC proc = &static_wnd_proc<Self>;

    if (p.class_name.empty()) {
        static const std::wstring auto_name = make_unique_class_name(reinterpret_cast<const void*>(proc));
        resolved_name = auto_name;

        static const ATOM atom = [&]() -> ATOM {
            WNDCLASSEXW wc{};
            wc.cbSize        = sizeof(WNDCLASSEXW);
            wc.style         = p.class_style;
            wc.lpfnWndProc   = proc;
            wc.hInstance     = p.instance;
            wc.hCursor       = p.cursor;
            wc.hbrBackground = p.background;
            wc.lpszClassName = auto_name.c_str();
            return ::RegisterClassExW(&wc);
        }();
        return atom != 0;
    }

    resolved_name = p.class_name;
    WNDCLASSEXW existing{};
    existing.cbSize = sizeof(WNDCLASSEXW);
    if (::GetClassInfoExW(p.instance, resolved_name.c_str(), &existing)) {
        return true;
    }

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(WNDCLASSEXW);
    wc.style         = p.class_style;
    wc.lpfnWndProc   = proc;
    wc.hInstance     = p.instance;
    wc.hCursor       = p.cursor;
    wc.hbrBackground = p.background;
    wc.lpszClassName = resolved_name.c_str();
    if (::RegisterClassExW(&wc) != 0) {
        return true;
    }
    return ::GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

} // namespace detail

template<typename Self>
HWND create(Self& self) {
    create_params p{};
    self.configure_create(p);

    std::wstring class_name;
    if (!detail::ensure_window_class_registered<Self>(p, class_name)) {
        return nullptr;
    }

    return ::CreateWindowExW(
        p.ex_style,
        class_name.c_str(),
        p.title.c_str(),
        p.style,
        p.x,
        p.y,
        p.width,
        p.height,
        p.parent,
        p.menu,
        p.instance,
        &self
    );
}

class window_base {
public:
    window_base() = default;

    // Non-copyable & non-movable: GWLP_USERDATA stores `this`
    window_base(const window_base&) = delete;
    window_base& operator=(const window_base&) = delete;
    window_base(window_base&&) = delete;
    window_base& operator=(window_base&&) = delete;

    ~window_base() {
        destroy();
    }

    [[nodiscard]] HWND hwnd() const noexcept { return hwnd_; }
    [[nodiscard]] bool is_valid() const noexcept { return hwnd_ != nullptr && ::IsWindow(hwnd_) != FALSE; }

    void attach_hwnd(HWND hwnd) noexcept { hwnd_ = hwnd; }
    void detach_hwnd() noexcept { hwnd_ = nullptr; }

    bool show(int cmd_show = SW_SHOWDEFAULT) const noexcept {
        return hwnd_ ? (::ShowWindow(hwnd_, cmd_show) != FALSE) : false;
    }

    bool update() const noexcept {
        return hwnd_ ? (::UpdateWindow(hwnd_) != FALSE) : false;
    }

    void destroy() noexcept {
        if (hwnd_ && ::IsWindow(hwnd_)) {
            ::DestroyWindow(hwnd_);
        }
        hwnd_ = nullptr;
    }

    LRESULT send(UINT msg, WPARAM wp = 0, LPARAM lp = 0) const noexcept {
        return hwnd_ ? ::SendMessageW(hwnd_, msg, wp, lp) : 0;
    }

    bool post(UINT msg, WPARAM wp = 0, LPARAM lp = 0) const noexcept {
        return hwnd_ ? (::PostMessageW(hwnd_, msg, wp, lp) != FALSE) : false;
    }

    bool set_title(std::wstring_view title) const {
        if (!hwnd_) return false;
        std::wstring buf(title);
        return ::SetWindowTextW(hwnd_, buf.c_str()) != FALSE;
    }

    [[nodiscard]] std::wstring title() const {
        if (!hwnd_) return {};
        int len = ::GetWindowTextLengthW(hwnd_);
        if (len <= 0) return {};
        std::wstring buf(static_cast<std::size_t>(len), L'\0');
        ::GetWindowTextW(hwnd_, buf.data(), len + 1);
        return buf;
    }

    [[nodiscard]] RECT client_rect() const noexcept {
        RECT rc{};
        if (hwnd_) {
            ::GetClientRect(hwnd_, &rc);
        }
        return rc;
    }

    bool invalidate(bool erase = true) const noexcept {
        return hwnd_ ? (::InvalidateRect(hwnd_, nullptr, erase ? TRUE : FALSE) != FALSE) : false;
    }

    // Default layer hooks
    void configure_create(create_params&) const noexcept {}
    msg_result on_message(const message&) noexcept { return std::nullopt; }

#if defined(__cpp_explicit_this_parameter) && __cpp_explicit_this_parameter >= 202110L
    template<typename Self>
    HWND create(this Self& self) {
        return win32pp::create(self);
    }
#endif

private:
    HWND hwnd_ = nullptr;
};

} // namespace win32pp
