#pragma once

#include "win32pp/sys/error.hpp"
#include "win32pp/sys/handle.hpp"

#include <windows.h>

#include <concepts>
#include <cstdint>
#include <memory>
#include <type_traits>
#include <utility>

namespace win32pp {

// ============================================================
// Win32 threadpool handle closers (handle_object compatible)
// ============================================================
struct tp_work_closer {
    void operator()(::PTP_WORK w) const noexcept {
        ::WaitForThreadpoolWorkCallbacks(w, TRUE);
        ::CloseThreadpoolWork(w);
    }
};

struct tp_timer_closer {
    void operator()(::PTP_TIMER t) const noexcept {
        ::SetThreadpoolTimer(t, nullptr, 0, 0);
        ::WaitForThreadpoolTimerCallbacks(t, TRUE);
        ::CloseThreadpoolTimer(t);
    }
};

struct tp_wait_closer {
    void operator()(::PTP_WAIT w) const noexcept {
        ::SetThreadpoolWait(w, nullptr, nullptr);
        ::WaitForThreadpoolWaitCallbacks(w, TRUE);
        ::CloseThreadpoolWait(w);
    }
};

using close_tp_work  = close_with<tp_work_closer>;
using close_tp_timer = close_with<tp_timer_closer>;
using close_tp_wait  = close_with<tp_wait_closer>;

struct tp_work_ops {
    template<typename Base>
    struct apply : Base {
        static_assert(handle_with_closer<Base, tp_work_closer>,
                      "win32pp::tp_work_ops requires close_tp_work in an upper layer");

        using Base::Base;

        void submit() const noexcept {
            if (this->is_valid()) {
                ::SubmitThreadpoolWork(this->native_handle());
            }
        }

        void wait(bool cancel_pending = false) const noexcept {
            if (this->is_valid()) {
                ::WaitForThreadpoolWorkCallbacks(this->native_handle(), cancel_pending ? TRUE : FALSE);
            }
        }
    };
};

struct tp_timer_ops {
    template<typename Base>
    struct apply : Base {
        static_assert(handle_with_closer<Base, tp_timer_closer>,
                      "win32pp::tp_timer_ops requires close_tp_timer in an upper layer");

        using Base::Base;

        void set_relative_ms(std::int64_t delay_ms, ::DWORD period_ms = 0, ::DWORD window_ms = 0) const noexcept {
            if (!this->is_valid()) {
                return;
            }
            ::ULARGE_INTEGER ui{};
            ui.QuadPart = static_cast<std::uint64_t>(-(delay_ms * 10'000LL));
            ::FILETIME ft{};
            ft.dwLowDateTime  = ui.LowPart;
            ft.dwHighDateTime = ui.HighPart;
            ::SetThreadpoolTimer(this->native_handle(), &ft, period_ms, window_ms);
        }

        void stop() const noexcept {
            if (this->is_valid()) {
                ::SetThreadpoolTimer(this->native_handle(), nullptr, 0, 0);
            }
        }

        void wait(bool cancel_pending = false) const noexcept {
            if (this->is_valid()) {
                ::WaitForThreadpoolTimerCallbacks(this->native_handle(), cancel_pending ? TRUE : FALSE);
            }
        }
    };
};

struct tp_wait_ops {
    template<typename Base>
    struct apply : Base {
        static_assert(handle_with_closer<Base, tp_wait_closer>,
                      "win32pp::tp_wait_ops requires close_tp_wait in an upper layer");

        using Base::Base;

        void arm(::HANDLE h, ::PFILETIME timeout = nullptr) const noexcept {
            if (this->is_valid()) {
                ::SetThreadpoolWait(this->native_handle(), h, timeout);
            }
        }

        void disarm() const noexcept {
            if (this->is_valid()) {
                ::SetThreadpoolWait(this->native_handle(), nullptr, nullptr);
            }
        }

        void wait(bool cancel_pending = false) const noexcept {
            if (this->is_valid()) {
                ::WaitForThreadpoolWaitCallbacks(this->native_handle(), cancel_pending ? TRUE : FALSE);
            }
        }
    };
};

using tp_work  = handle_object<::PTP_WORK,  invalid_null, close_tp_work,  tp_work_ops>;
using tp_timer = handle_object<::PTP_TIMER, invalid_null, close_tp_timer, tp_timer_ops>;
using tp_wait  = handle_object<::PTP_WAIT,  invalid_null, close_tp_wait,  tp_wait_ops>;

// ============================================================
// Fire-and-forget callable submission to the default Win32 pool
// ============================================================
template<std::invocable Fn>
[[nodiscard]] inline result<void> submit_threadpool_work(Fn&& fn) {
    using decayed_t = std::decay_t<Fn>;
    auto task = std::make_unique<decayed_t>(std::forward<Fn>(fn));

    auto* raw_cb = +[](::PTP_CALLBACK_INSTANCE, ::PVOID ctx) {
        std::unique_ptr<decayed_t> owned(static_cast<decayed_t*>(ctx));
        (*owned)();
    };

    if (::TrySubmitThreadpoolCallback(raw_cb, task.get(), nullptr) == FALSE) {
        return fail_last_error();
    }
    (void)task.release();
    return {};
}

[[nodiscard]] inline result<tp_work> make_tp_work(::PTP_WORK_CALLBACK cb, void* ctx = nullptr) noexcept {
    ::PTP_WORK w = ::CreateThreadpoolWork(cb, ctx, nullptr);
    if (!w) {
        return fail_last_error();
    }
    return tp_work(w);
}

[[nodiscard]] inline result<tp_timer> make_tp_timer(::PTP_TIMER_CALLBACK cb, void* ctx = nullptr) noexcept {
    ::PTP_TIMER t = ::CreateThreadpoolTimer(cb, ctx, nullptr);
    if (!t) {
        return fail_last_error();
    }
    return tp_timer(t);
}

[[nodiscard]] inline result<tp_wait> make_tp_wait(::PTP_WAIT_CALLBACK cb, void* ctx = nullptr) noexcept {
    ::PTP_WAIT w = ::CreateThreadpoolWait(cb, ctx, nullptr);
    if (!w) {
        return fail_last_error();
    }
    return tp_wait(w);
}

} // namespace win32pp
