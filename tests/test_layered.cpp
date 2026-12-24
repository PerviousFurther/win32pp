#include "win32pp/core/layered.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

#define REQUIRE(expr)                                                               \
    do {                                                                            \
        if (!(expr)) {                                                              \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": " #expr "\n"; \
            std::exit(1);                                                           \
        }                                                                           \
    } while (false)

static std::vector<std::string> log_events;

struct top {
    int x = 0;

    template<typename Base>
    struct apply : Base {
        int x;
        apply(auto&& base, top d) : Base(std::forward<decltype(base)>(base)), x(d.x) {
            log_events.push_back("ctor:top(" + std::to_string(x) + ")");
        }
        ~apply() { log_events.push_back("dtor:top"); }

        std::string who() const { return "top"; }
    };
};

struct middle_stateless {
    template<typename Base>
    struct apply : Base {
        using Base::Base;
        std::string mid_tag() const { return "mid"; }
    };
};

struct bottom {
    int y = 0;

    template<typename Base>
    struct apply : Base {
        int y;
        apply(auto&& base, bottom d) : Base(std::forward<decltype(base)>(base)), y(d.y) {
            log_events.push_back("ctor:bottom(" + std::to_string(y) + ")");
        }
        ~apply() { log_events.push_back("dtor:bottom"); }

        std::string who() const { return Base::who() + "->bottom"; }
    };
};

struct move_only_desc {
    std::unique_ptr<int> ptr;

    template<typename Base>
    struct apply : Base {
        std::unique_ptr<int> ptr;
        apply(auto&& base, move_only_desc d)
            : Base(std::forward<decltype(base)>(base)), ptr(std::move(d.ptr)) {}
    };
};

struct i_window {
    virtual ~i_window() = default;
    virtual std::string render() const { return "i_window"; }
};

struct custom_renderer {
    template<typename Base>
    struct apply : Base {
        using Base::Base;
        std::string render() const override { return Base::render() + "+custom"; }
    };
};

struct virtual_head {
    std::string title;

    template<typename Base>
    struct apply : i_window {
        std::string title;
        explicit apply(virtual_head h) : title(std::move(h.title)) {
            log_events.push_back("ctor:head(" + title + ")");
        }
        std::string render() const override { return title; }
    };
};

template<>
struct win32pp::apply_one<int> {
    template<typename Base>
    struct apply : Base {
        int magic;
        apply(auto&& base, int v) : Base(std::forward<decltype(base)>(base)), magic(v) {}
    };
};

int main() {
    // 1. Default base + CTAD + move-only descriptor
    {
        log_events.clear();
        win32pp::layered obj{
            top{10},
            middle_stateless{},
            move_only_desc{ std::make_unique<int>(99) },
            bottom{20}
        };

        static_assert(std::is_same_v<
            decltype(obj),
            win32pp::layered<win32pp::default_base, top, middle_stateless, move_only_desc, bottom>>);
        static_assert(std::is_base_of_v<win32pp::default_base, decltype(obj)>);
        REQUIRE(obj.x == 10);
        REQUIRE(obj.y == 20);
        REQUIRE(*obj.ptr == 99);
        REQUIRE(obj.who() == "top->bottom");
        REQUIRE(obj.mid_tag() == "mid");
    }
    REQUIRE((log_events == std::vector<std::string>{
        "ctor:top(10)", "ctor:bottom(20)", "dtor:bottom", "dtor:top"
    }));

    // 2. CTAD sugar: first arg redirect_to<i_window>{} switches Base template parameter
    {
        win32pp::layered wnd{ win32pp::redirect_to<i_window>{}, custom_renderer{} };
        static_assert(std::is_same_v<decltype(wnd), win32pp::layered<i_window, custom_renderer>>);
        static_assert(std::is_base_of_v<i_window, decltype(wnd)>);
        static_assert(!std::is_base_of_v<win32pp::default_base, decltype(wnd)>);

        i_window* ptr = &wnd;
        REQUIRE(ptr->render() == "i_window+custom");
    }

    // 3. Explicit Base template parameter
    {
        win32pp::layered<i_window, custom_renderer> wnd{ custom_renderer{} };
        REQUIRE(wnd.render() == "i_window+custom");

        win32pp::layered<i_window, custom_renderer> wnd_default;
        REQUIRE(wnd_default.render() == "i_window+custom");
    }

    // 4. Only redirect_to<i_window>{}
    {
        win32pp::layered wnd{ win32pp::redirect_to<i_window>{} };
        static_assert(std::is_same_v<decltype(wnd), win32pp::layered<i_window>>);
        REQUIRE(wnd.render() == "i_window");
    }

    // 5. Truncating stateful head + apply_one<int> specialization
    {
        log_events.clear();
        win32pp::layered wnd{ virtual_head{"MainWnd"}, 777, custom_renderer{} };
        static_assert(std::is_base_of_v<i_window, decltype(wnd)>);
        static_assert(!std::is_base_of_v<win32pp::default_base, decltype(wnd)>);

        i_window* ptr = &wnd;
        REQUIRE(ptr->render() == "MainWnd+custom");
        REQUIRE(wnd.magic == 777);
        REQUIRE((log_events == std::vector<std::string>{"ctor:head(MainWnd)"}));
    }

    // 6. Empty layered & copy CTAD
    {
        win32pp::layered<> empty_obj;
        static_assert(std::is_base_of_v<win32pp::default_base, decltype(empty_obj)>);

        win32pp::layered a{ top{5}, bottom{6} };
        win32pp::layered b{ a };
        static_assert(std::is_same_v<decltype(a), decltype(b)>);
        REQUIRE(b.x == 5 && b.y == 6);
    }

    std::cout << "[test_layered] All checks passed!\n";
    return 0;
}
