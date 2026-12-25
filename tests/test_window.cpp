#include "win32pp/win32pp.hpp"
#include "win32pp/graphics/d2d.hpp"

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

inline win32pp::msg_result test_free_passthrough(const win32pp::message&) noexcept {
    return std::nullopt;
}

struct test_tuple_handler_layer {
    int factor = 3;

    template<typename Base>
    struct apply : Base {
        int factor_;
        int free_hits_ = 0;

        apply(auto&& base, test_tuple_handler_layer d)
            : Base(std::forward<decltype(base)>(base)), factor_(d.factor) {}

        ::LRESULT on_mul(const win32pp::message& m) const noexcept {
            return static_cast<::LRESULT>(m.wparam) * factor_;
        }

        static constexpr auto msg_handler = std::tuple{
            WM_APP + 10,
            &test_free_passthrough,
            [](auto& self, const win32pp::message&) -> win32pp::msg_result {
                ++self.free_hits_;
                return std::nullopt;
            },
            &apply::on_mul
        };
    };
};

struct test_lifecycle_layer {
    const char* name;
    std::vector<std::string>* log;

    template<typename Base>
    struct apply : Base {
        const char* name_;
        std::vector<std::string>* log_;

        apply(auto&& base, test_lifecycle_layer d)
            : Base(std::forward<decltype(base)>(base))
            , name_(d.name)
            , log_(d.log) {}

        void init() {
            log_->push_back(std::string("init:pre:") + name_);
            Base::init();
            REQUIRE(this->hwnd() != nullptr);
            log_->push_back(std::string("init:post:") + name_);
        }

        void destroy() noexcept {
            if (this->hwnd() != nullptr) {
                log_->push_back(std::string("destroy:with_hwnd:") + name_);
            }
            Base::destroy();
        }
    };
};

int main() {
    using namespace win32pp;

    constexpr ::UINT WM_PING   = WM_APP + 1;
    constexpr ::UINT WM_BUBBLE = WM_APP + 2;
    constexpr ::UINT WM_FILTER = WM_APP + 3;

    std::vector<std::string> trace;
    bool created_with_valid_hwnd = false;

    // 1. Dedicated win32pp::window + window_config (default quit_on_destroy = true) + compile-time dispatcher
    win32pp::window wnd{
        window_config{
            .title  = L"win32pp test window",
            .width  = 320,
            .height = 240,
        },
        on<WM_CREATE>([&](auto& self, const message&) {
            created_with_valid_hwnd = (self.hwnd() != nullptr);
            trace.push_back("WM_CREATE");
        }),
        on<WM_BUBBLE>([&](const message& m) -> ::LRESULT {
            trace.push_back("bubble:base");
            return static_cast<::LRESULT>(m.wparam + 100);
        }),
        on<WM_BUBBLE>([&](const message& m) -> msg_result {
            trace.push_back("bubble:top");
            if (m.wparam == 1) {
                return std::nullopt;
            }
            return static_cast<::LRESULT>(m.wparam * 2);
        }),
        on<WM_PING>([](const message& m) -> ::LRESULT {
            return static_cast<::LRESULT>(m.wparam + m.lparam);
        }),
        message_filter{ [&](const message& m) -> msg_result {
            if (m.msg == WM_FILTER) {
                return static_cast<::LRESULT>(m.wparam * 10);
            }
            return std::nullopt;
        } }
    };

    // Unique dispatched message IDs: WM_SETTEXT, WM_SIZE, WM_MOVE, WM_DESTROY, WM_CREATE, WM_BUBBLE, WM_PING = 7
    using MainWndT = decltype(wnd);
    static_assert(MainWndT::dispatched_message_count() == 7);
    static_assert(MainWndT::dispatch_table().size() == 7);
    static_assert(MainWndT::is_perfect_hash());
    static_assert([]() consteval {
        const auto& tbl = MainWndT::dispatch_table();
        for (std::size_t i = 0; i < tbl.size(); ++i) {
            if (tbl[i].thunk == nullptr) return false;
            if (i > 0 && tbl[i - 1].msg >= tbl[i].msg) return false;
        }
        return true;
    }());

    ::HWND hwnd = wnd.create();
    REQUIRE(hwnd != nullptr);
    REQUIRE(wnd.hwnd() == hwnd);
    REQUIRE(wnd.is_valid());
    REQUIRE(created_with_valid_hwnd);
    REQUIRE(wnd.title() == L"win32pp test window");

    REQUIRE(wnd.set_size(400, 300));
    ::RECT rc = wnd.client_rect();
    REQUIRE(wnd.width() == (rc.right - rc.left));
    REQUIRE(wnd.height() == (rc.bottom - rc.top));

    REQUIRE(::SetWindowTextW(hwnd, L"Changed Externally") != FALSE);
    REQUIRE(wnd.title() == L"Changed Externally");

    REQUIRE(wnd.send(WM_PING, 17, 25) == 42);
    REQUIRE(wnd.send(WM_FILTER, 7) == 70);

    trace.clear();
    REQUIRE(wnd.send(WM_BUBBLE, 1) == 101);
    REQUIRE((trace == std::vector<std::string>{ "bubble:top", "bubble:base" }));

    trace.clear();
    REQUIRE(wnd.send(WM_BUBBLE, 5) == 10);
    REQUIRE((trace == std::vector<std::string>{ "bubble:top" }));

    // 2. Win11 Mica + DPI + Direct2D 1.1 + DirectComposition via win32pp::window
    {
        int render_calls = 0;
        win32pp::window modern_wnd{
            window_config{
                .title           = L"modern d2d1.1 window",
                .width           = 360,
                .height          = 240,
                .quit_on_destroy = false,
            },
            dpi_aware{},
            dwm_backdrop{ backdrop_kind::mica, theme_mode::dark },
            d2d_surface{},
            on_render{ [&](auto& self, ::ID2D1DeviceContext& ctx) {
                ++render_calls;
                ctx.Clear(::D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
                REQUIRE(self.dpi() >= 96);
            } }
        };

        using ModernT = decltype(modern_wnd);
        static_assert(has_level<ModernT, dpi_tag>);
        static_assert(has_level<ModernT, backdrop_tag>);
        static_assert(has_level<ModernT, d2d_surface_tag>);
        static_assert(ModernT::uses_composition_v);

        REQUIRE(modern_wnd.create() != nullptr);
        REQUIRE(modern_wnd.is_d2d_ready());
        REQUIRE(modern_wnd.is_using_composition());
        REQUIRE(modern_wnd.dwrite_factory() != nullptr);

        REQUIRE(modern_wnd.render_frame([&](::ID2D1DeviceContext& ctx) {
            ++render_calls;
            ctx.Clear(::D2D1::ColorF(0.1f, 0.2f, 0.3f, 0.5f));
        }));
        REQUIRE(render_calls == 1);

        REQUIRE(modern_wnd.set_size(480, 320));
        REQUIRE(modern_wnd.is_d2d_ready());
        modern_wnd.destroy();
        REQUIRE(!modern_wnd.is_valid());
    }

    // 3. Opaque Direct2D 1.1 window without dwm_backdrop (automatically skips DirectComposition)
    {
        win32pp::window opaque_wnd{
            window_config{ .width = 200, .height = 150, .quit_on_destroy = false },
            d2d_surface{}
        };

        using OpaqueT = decltype(opaque_wnd);
        static_assert(!has_level<OpaqueT, backdrop_tag>);
        static_assert(!OpaqueT::uses_composition_v);

        REQUIRE(opaque_wnd.create() != nullptr);
        REQUIRE(opaque_wnd.is_d2d_ready());
        REQUIRE(!opaque_wnd.is_using_composition());
        REQUIRE(opaque_wnd.render_frame([](::ID2D1DeviceContext& ctx) {
            ctx.Clear(::D2D1::ColorF(::D2D1::ColorF::CornflowerBlue));
        }));
        opaque_wnd.destroy();
    }

    // 3b. Chained init() / destroy() lifecycle (including automatic ~window() cleanup with valid hwnd)
    {
        std::vector<std::string> life_log;

        {
            win32pp::window life_wnd{
                window_config{ .width = 160, .height = 120, .quit_on_destroy = false },
                test_lifecycle_layer{ "A", &life_log },
                test_lifecycle_layer{ "B", &life_log }
            };
            REQUIRE(life_log.empty()); // Constructor only initializes memory
            REQUIRE(life_wnd.init());
            REQUIRE(life_wnd.is_valid());
            // Do NOT call destroy() manually -> ~window() must run destroy() chain while hwnd & layers are alive
        }

        const std::vector<std::string> expected_life = {
            "init:pre:B",
            "init:pre:A",
            "init:post:A",
            "init:post:B",
            "destroy:with_hwnd:B",
            "destroy:with_hwnd:A"
        };
        REQUIRE(life_log == expected_life);
    }

    // 4. Destroy main window -> window_config's default quit_on_destroy posts WM_QUIT
    wnd.destroy();
    REQUIRE(!wnd.is_valid());
    REQUIRE(wnd.hwnd() == nullptr);
    REQUIRE(run_message_loop() == 0);

    // 5. Custom tuple msg_handler (free fn + lambda + member fn chained for one message, O(1) perfect hash)
    {
        win32pp::window tuple_wnd{
            window_config{ .width = 160, .height = 120, .quit_on_destroy = false },
            test_tuple_handler_layer{ 7 }
        };
        static_assert(decltype(tuple_wnd)::is_perfect_hash());
        REQUIRE(tuple_wnd.init());
        REQUIRE(tuple_wnd.send(WM_APP + 10, 6) == 42);
        REQUIRE(tuple_wnd.free_hits_ == 1);
    }

    std::cout << "[test_window] All checks passed!\n";
    return 0;
}
