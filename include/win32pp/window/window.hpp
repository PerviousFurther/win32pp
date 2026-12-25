#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "win32pp/core/layered.hpp"
#include "win32pp/window/dispatcher.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace win32pp {

// ============================================================
// Message & render loops
// ============================================================
inline int run_message_loop() noexcept {
    ::MSG msg{};
    for (;;) {
        ::BOOL ret = ::GetMessageW(&msg, nullptr, 0, 0);
        if (ret <= 0) {
            return ret == 0 ? static_cast<int>(msg.wParam) : -1;
        }
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }
}

inline bool pump_messages() noexcept {
    ::MSG msg{};
    while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            return false;
        }
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }
    return true;
}

// High-refresh-rate render loop: drains pending Win32 messages, then invokes on_frame()
// Paced natively by DXGI SwapChain VSync (60 / 120 / 144 / 165 / 240+ Hz)
template<typename OnFrame>
inline int run_render_loop(OnFrame&& on_frame) noexcept {
    ::MSG msg{};
    for (;;) {
        while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                return static_cast<int>(msg.wParam);
            }
            ::TranslateMessage(&msg);
            ::DispatchMessageW(&msg);
        }
        on_frame();
    }
}

// ============================================================
// Window creation parameters, WndProc bridge & window_base
// ============================================================
struct create_params {
    std::wstring class_name;
    std::wstring title;
    ::DWORD      style       = WS_OVERLAPPEDWINDOW;
    ::DWORD      ex_style    = 0;
    int          x           = CW_USEDEFAULT;
    int          y           = CW_USEDEFAULT;
    int          width       = CW_USEDEFAULT;
    int          height      = CW_USEDEFAULT;
    ::HWND       parent      = nullptr;
    ::HMENU      menu        = nullptr;
    ::HINSTANCE  instance    = ::GetModuleHandleW(nullptr);
    ::UINT       class_style = CS_HREDRAW | CS_VREDRAW;
    ::HCURSOR    cursor      = ::LoadCursorW(nullptr, IDC_ARROW);
    ::HBRUSH     background  = reinterpret_cast<::HBRUSH>(COLOR_WINDOW + 1);
};

namespace detail {

template<typename Self>
::LRESULT CALLBACK static_wnd_proc(::HWND hwnd, ::UINT msg, ::WPARAM wp, ::LPARAM lp) noexcept {
    Self* self = nullptr;

    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<::CREATESTRUCTW*>(lp);
        self = static_cast<Self*>(cs->lpCreateParams);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<::LONG_PTR>(self));
        if (self) {
            self->attach_hwnd(hwnd);
        }
    } else {
        self = reinterpret_cast<Self*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    msg_result handled;
    if (self) {
        if constexpr (requires(Self& s, const message& m) { s.dispatch_message(m); }) {
            handled = self->dispatch_message(message{ hwnd, msg, wp, lp });
        } else {
            handled = self->on_message(message{ hwnd, msg, wp, lp });
        }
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
    ::WNDPROC proc = &static_wnd_proc<Self>;

    if (p.class_name.empty()) {
        static const std::wstring auto_name = make_unique_class_name(reinterpret_cast<const void*>(proc));
        resolved_name = auto_name;

        static const ::ATOM atom = [&]() -> ::ATOM {
            ::WNDCLASSEXW wc{};
            wc.cbSize        = sizeof(::WNDCLASSEXW);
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
    ::WNDCLASSEXW existing{};
    existing.cbSize = sizeof(::WNDCLASSEXW);
    if (::GetClassInfoExW(p.instance, resolved_name.c_str(), &existing)) {
        return true;
    }

    ::WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(::WNDCLASSEXW);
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
::HWND create(Self& self) {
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

    // Last-resort safety net if used outside win32pp::window<Ds...>:
    // sever GWLP_USERDATA before ::DestroyWindow so destroyed derived layers are never called.
    ~window_base() {
        if (hwnd_ && ::IsWindow(hwnd_)) {
            ::SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
            ::DestroyWindow(hwnd_);
        }
        hwnd_ = nullptr;
    }

    [[nodiscard]] ::HWND hwnd() const noexcept { return hwnd_; }
    [[nodiscard]] bool is_valid() const noexcept { return hwnd_ != nullptr && ::IsWindow(hwnd_) != FALSE; }

    void attach_hwnd(::HWND hwnd) noexcept { hwnd_ = hwnd; }
    void detach_hwnd() noexcept { hwnd_ = nullptr; }

    bool show(int cmd_show = SW_SHOWDEFAULT) const noexcept {
        return hwnd_ ? (::ShowWindow(hwnd_, cmd_show) != FALSE) : false;
    }

    bool update() const noexcept {
        return hwnd_ ? (::UpdateWindow(hwnd_) != FALSE) : false;
    }

    bool close() const noexcept {
        return post(WM_CLOSE);
    }

    // Default layered lifecycle hooks:
    // - Derived layers may optionally override init() / destroy() and chain Base::init() / Base::destroy().
    // - During destroy(), this->hwnd() remains valid until window_base::destroy() executes.
    void init() noexcept {}

    void destroy() noexcept {
        if (!hwnd_ || destroying_) {
            return;
        }
        destroying_ = true;
        if (::IsWindow(hwnd_)) {
            ::DestroyWindow(hwnd_);
        }
        hwnd_ = nullptr;
        destroying_ = false;
    }

    ::LRESULT send(::UINT msg, ::WPARAM wp = 0, ::LPARAM lp = 0) const noexcept {
        return hwnd_ ? ::SendMessageW(hwnd_, msg, wp, lp) : 0;
    }

    bool post(::UINT msg, ::WPARAM wp = 0, ::LPARAM lp = 0) const noexcept {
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

    [[nodiscard]] ::RECT client_rect() const noexcept {
        ::RECT rc{};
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
    ::HWND create(this Self& self) {
        return win32pp::create(self);
    }
#endif

private:
    ::HWND hwnd_       = nullptr;
    bool   destroying_ = false;
};

// ============================================================
// Dedicated window class inheriting from layered<window_base, Ds...>
// - Constructors only initialize C++ memory; create()/init() creates HWND & runs layer init() chain
// - ~window() invokes the layer destroy() chain while all layers & HWND are still alive
// - Hosts compile-time static callback table (static_dispatch_table<chain_t>)
// ============================================================
template<typename... Ds>
class window final : public layered<window_base, Ds...> {
public:
    using layered_t        = layered<window_base, Ds...>;
    using chain_t          = typename layered_t::base_t;
    using dispatch_table_t = static_dispatch_table<chain_t>;

    window() = default;

    explicit window(Ds... ds)
        requires (sizeof...(Ds) > 0)
        : layered_t(std::move(ds)...) {}

    ~window() {
        destroy();
    }

    ::HWND create() {
        if (this->is_valid()) {
            return this->hwnd();
        }
        ::HWND h = win32pp::create(*this);
        if (h) {
            chain_t::init();
        }
        return h;
    }

    bool init() {
        return create() != nullptr;
    }

    void destroy() noexcept {
        chain_t::destroy();
    }

    int run(int cmd_show = SW_SHOWDEFAULT) {
        if (!this->is_valid() && !create()) {
            return 1;
        }
        this->show(cmd_show);
        this->update();
        return run_message_loop();
    }

    msg_result dispatch_message(const message& m) {
        return dispatch_table_t::dispatch(static_cast<chain_t&>(*this), m);
    }

    static constexpr const auto& dispatch_table() noexcept {
        return dispatch_table_t::entries;
    }

    static constexpr std::size_t dispatched_message_count() noexcept {
        return dispatch_table_t::size;
    }

    static constexpr bool is_perfect_hash() noexcept {
        return dispatch_table_t::is_perfect_hash();
    }
};

template<typename... Ds>
window(Ds...) -> window<Ds...>;

} // namespace win32pp
