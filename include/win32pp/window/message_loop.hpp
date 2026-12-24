#pragma once

#include <windows.h>

namespace win32pp {

inline int run_message_loop() noexcept {
    MSG msg{};
    for (;;) {
        BOOL ret = ::GetMessageW(&msg, nullptr, 0, 0);
        if (ret <= 0) {
            return ret == 0 ? static_cast<int>(msg.wParam) : -1;
        }
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }
}

inline bool pump_messages() noexcept {
    MSG msg{};
    while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            return false;
        }
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }
    return true;
}

} // namespace win32pp
