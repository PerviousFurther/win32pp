#include "win32pp/win32pp.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#define REQUIRE(expr)                                                               \
    do {                                                                            \
        if (!(expr)) {                                                              \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": " #expr "\n"; \
            std::exit(1);                                                           \
        }                                                                           \
    } while (false)

int main() {
    using namespace win32pp;

    constexpr UINT WM_PING   = WM_APP + 1;
    constexpr UINT WM_BUBBLE = WM_APP + 2;

    std::vector<std::string> trace;
    bool created_with_valid_hwnd = false;

    auto wnd = layered{
        redirect_to<window_base>{},
        window_title{ L"Initial Title" },
        window_title{ L"win32pp test window" }, // Later layer overrides earlier layer
        window_size{ 320, 240 },
        on<WM_CREATE>([&](auto& self, const message&) {
            created_with_valid_hwnd = (self.hwnd() != nullptr);
            trace.push_back("WM_CREATE");
        }),
        // Earlier layer handles WM_BUBBLE as fallback
        on<WM_BUBBLE>([&](const message& m) -> LRESULT {
            trace.push_back("bubble:base");
            return static_cast<LRESULT>(m.wparam + 100);
        }),
        // Later layer intercepts WM_BUBBLE first, returns nullopt to bubble down when wparam == 1
        on<WM_BUBBLE>([&](const message& m) -> msg_result {
            trace.push_back("bubble:top");
            if (m.wparam == 1) {
                return std::nullopt; // let base handle it
            }
            return static_cast<LRESULT>(m.wparam * 2);
        }),
        on<WM_PING>([](const message& m) -> LRESULT {
            return static_cast<LRESULT>(m.wparam + m.lparam);
        }),
        quit_on_destroy{}
    };

    HWND hwnd = win32pp::create(wnd);
    REQUIRE(hwnd != nullptr);
    REQUIRE(wnd.hwnd() == hwnd);
    REQUIRE(wnd.is_valid());
    REQUIRE(created_with_valid_hwnd);
    REQUIRE(wnd.title() == L"win32pp test window");

    // Test direct message handling
    REQUIRE(wnd.send(WM_PING, 17, 25) == 42);

    // Test message bubbling: wparam == 1 falls through top -> base
    trace.clear();
    REQUIRE(wnd.send(WM_BUBBLE, 1) == 101);
    REQUIRE((trace == std::vector<std::string>{ "bubble:top", "bubble:base" }));

    // Test message interception: wparam == 5 handled by top directly
    trace.clear();
    REQUIRE(wnd.send(WM_BUBBLE, 5) == 10);
    REQUIRE((trace == std::vector<std::string>{ "bubble:top" }));

    // Second distinct layered window type in the same process (verifies per-type auto class registration)
    auto wnd2 = layered{
        redirect_to<window_base>{},
        window_title{ L"second window" },
        on<WM_PING>([]() -> LRESULT { return 999; })
    };
    REQUIRE(win32pp::create(wnd2) != nullptr);
    REQUIRE(wnd2.send(WM_PING) == 999);
    REQUIRE(wnd.send(WM_PING, 1, 2) == 3);
    wnd2.destroy();
    REQUIRE(!wnd2.is_valid());

    // Destroy main window -> quit_on_destroy posts WM_QUIT
    wnd.destroy();
    REQUIRE(!wnd.is_valid());
    REQUIRE(wnd.hwnd() == nullptr);
    REQUIRE(run_message_loop() == 0);

    std::cout << "[test_window] All checks passed!\n";
    return 0;
}
