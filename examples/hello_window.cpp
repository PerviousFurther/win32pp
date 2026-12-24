#include "win32pp/win32pp.hpp"

#include <string>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int cmd_show) {
    using namespace win32pp;

    int clicks = 0;

    auto wnd = layered{
        redirect_to<window_base>{},
        window_title{ L"win32pp - Layered Modern Win32" },
        window_size{ 640, 400 },
        on<WM_LBUTTONDOWN>([&](auto& self, const message&) {
            ++clicks;
            self.set_title(L"win32pp - Clicks: " + std::to_wstring(clicks));
            self.invalidate();
        }),
        paint_with{ [&](auto& self, HDC hdc, const PAINTSTRUCT&) {
            RECT rc = self.client_rect();
            std::wstring text = L"Hello from win32pp!\nClicks: " + std::to_wstring(clicks);
            ::SetBkMode(hdc, TRANSPARENT);
            ::DrawTextW(hdc, text.c_str(), -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } },
        quit_on_destroy{}
    };

    if (!win32pp::create(wnd)) {
        return 1;
    }

    wnd.show(cmd_show);
    wnd.update();
    return run_message_loop();
}
