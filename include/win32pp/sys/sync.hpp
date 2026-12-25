#pragma once

#include "win32pp/sys/error.hpp"
#include "win32pp/sys/handle.hpp"

#include <windows.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace win32pp {

// ============================================================
// Composable kernel synchronization descriptors (EBO-preserving)
// ============================================================
struct signalable {
    template<typename Base>
    struct apply : Base {
        static_assert(kernel_handle<Base>,
                      "win32pp::signalable requires a kernel handle in an upper layer");

        using Base::Base;

        bool set() const noexcept {
            return this->is_valid() && (::SetEvent(this->native_handle()) != FALSE);
        }

        bool reset_event() const noexcept {
            return this->is_valid() && (::ResetEvent(this->native_handle()) != FALSE);
        }

        bool pulse() const noexcept {
            return this->is_valid() && (::PulseEvent(this->native_handle()) != FALSE);
        }
    };
};

struct mutex_releasable {
    template<typename Base>
    struct apply : Base {
        static_assert(kernel_handle<Base>,
                      "win32pp::mutex_releasable requires a kernel handle in an upper layer");

        using Base::Base;

        bool release_mutex() const noexcept {
            return this->is_valid() && (::ReleaseMutex(this->native_handle()) != FALSE);
        }
    };
};

struct semaphore_releasable {
    template<typename Base>
    struct apply : Base {
        static_assert(kernel_handle<Base>,
                      "win32pp::semaphore_releasable requires a kernel handle in an upper layer");

        using Base::Base;

        bool release(long count = 1, long* previous_count = nullptr) const noexcept {
            return this->is_valid() && (::ReleaseSemaphore(this->native_handle(), count, previous_count) != FALSE);
        }
    };
};

struct timer_controllable {
    template<typename Base>
    struct apply : Base {
        static_assert(kernel_handle<Base>,
                      "win32pp::timer_controllable requires a kernel handle in an upper layer");

        using Base::Base;

        // Relative due time in 100-nanosecond intervals (positive value = relative delay)
        bool set_relative_100ns(std::int64_t delay_100ns, long period_ms = 0, bool resume = false) const noexcept {
            if (!this->is_valid()) {
                return false;
            }
            ::LARGE_INTEGER due{};
            due.QuadPart = (delay_100ns > 0) ? -delay_100ns : delay_100ns;
            return ::SetWaitableTimer(
                this->native_handle(),
                &due,
                period_ms,
                nullptr,
                nullptr,
                resume ? TRUE : FALSE
            ) != FALSE;
        }

        bool set_relative_ms(std::int64_t delay_ms, long period_ms = 0, bool resume = false) const noexcept {
            return set_relative_100ns(delay_ms * 10'000LL, period_ms, resume);
        }

        bool cancel() const noexcept {
            return this->is_valid() && (::CancelWaitableTimer(this->native_handle()) != FALSE);
        }
    };
};

// ============================================================
// Strong kernel synchronization handle types (sizeof == sizeof(HANDLE))
// ============================================================
using event_handle          = handle_object<::HANDLE, invalid_null, close_kernel_handle, waitable, signalable>;
using mutex_handle          = handle_object<::HANDLE, invalid_null, close_kernel_handle, waitable, mutex_releasable>;
using semaphore_handle      = handle_object<::HANDLE, invalid_null, close_kernel_handle, waitable, semaphore_releasable>;
using waitable_timer_handle = handle_object<::HANDLE, invalid_null, close_kernel_handle, waitable, timer_controllable>;

// ============================================================
// Factory functions
// ============================================================
[[nodiscard]] inline result<event_handle> make_event(
    bool manual_reset   = true,
    bool initial_state  = false,
    std::wstring_view name = {}
) noexcept {
    const std::wstring name_buf(name);
    ::HANDLE h = ::CreateEventW(
        nullptr,
        manual_reset ? TRUE : FALSE,
        initial_state ? TRUE : FALSE,
        name.empty() ? nullptr : name_buf.c_str()
    );
    if (!h) {
        return fail_last_error();
    }
    return event_handle(h);
}

[[nodiscard]] inline result<mutex_handle> make_mutex(
    bool initial_owner     = false,
    std::wstring_view name = {}
) noexcept {
    const std::wstring name_buf(name);
    ::HANDLE h = ::CreateMutexW(
        nullptr,
        initial_owner ? TRUE : FALSE,
        name.empty() ? nullptr : name_buf.c_str()
    );
    if (!h) {
        return fail_last_error();
    }
    return mutex_handle(h);
}

[[nodiscard]] inline result<semaphore_handle> make_semaphore(
    long initial_count,
    long max_count,
    std::wstring_view name = {}
) noexcept {
    const std::wstring name_buf(name);
    ::HANDLE h = ::CreateSemaphoreW(
        nullptr,
        initial_count,
        max_count,
        name.empty() ? nullptr : name_buf.c_str()
    );
    if (!h) {
        return fail_last_error();
    }
    return semaphore_handle(h);
}

[[nodiscard]] inline result<waitable_timer_handle> make_waitable_timer(
    bool high_resolution   = true,
    bool manual_reset      = true,
    std::wstring_view name = {}
) noexcept {
    const std::wstring name_buf(name);
    const wchar_t* name_ptr = name.empty() ? nullptr : name_buf.c_str();

    ::DWORD flags = manual_reset ? CREATE_WAITABLE_TIMER_MANUAL_RESET : 0u;
#ifdef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
    if (high_resolution) {
        flags |= CREATE_WAITABLE_TIMER_HIGH_RESOLUTION;
    }
#else
    (void)high_resolution;
#endif

    ::HANDLE h = ::CreateWaitableTimerExW(nullptr, name_ptr, flags, TIMER_ALL_ACCESS);
#ifdef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
    if (!h && high_resolution) {
        flags &= ~CREATE_WAITABLE_TIMER_HIGH_RESOLUTION;
        h = ::CreateWaitableTimerExW(nullptr, name_ptr, flags, TIMER_ALL_ACCESS);
    }
#endif
    if (!h) {
        return fail_last_error();
    }
    return waitable_timer_handle(h);
}

// ============================================================
// Multi-object wait helpers (constrained by waitable_handle)
// ============================================================
template<waitable_handle... Hs>
    requires (sizeof...(Hs) > 0 && sizeof...(Hs) <= MAXIMUM_WAIT_OBJECTS)
[[nodiscard]] inline ::DWORD wait_any(::DWORD timeout_ms, const Hs&... handles) noexcept {
    const std::array<::HANDLE, sizeof...(Hs)> raw{ handles.native_handle()... };
    return ::WaitForMultipleObjectsEx(
        static_cast<::DWORD>(raw.size()),
        raw.data(),
        FALSE,
        timeout_ms,
        FALSE
    );
}

template<waitable_handle... Hs>
    requires (sizeof...(Hs) > 0 && sizeof...(Hs) <= MAXIMUM_WAIT_OBJECTS)
[[nodiscard]] inline ::DWORD wait_all(::DWORD timeout_ms, const Hs&... handles) noexcept {
    const std::array<::HANDLE, sizeof...(Hs)> raw{ handles.native_handle()... };
    return ::WaitForMultipleObjectsEx(
        static_cast<::DWORD>(raw.size()),
        raw.data(),
        TRUE,
        timeout_ms,
        FALSE
    );
}

// ============================================================
// User-mode lightweight synchronization primitives
// (std::unique_lock / std::shared_lock compatible)
// ============================================================
class srw_lock {
public:
    constexpr srw_lock() noexcept = default;
    srw_lock(const srw_lock&)            = delete;
    srw_lock& operator=(const srw_lock&) = delete;

    void lock() noexcept { ::AcquireSRWLockExclusive(&lock_); }
    [[nodiscard]] bool try_lock() noexcept { return ::TryAcquireSRWLockExclusive(&lock_) != 0; }
    void unlock() noexcept { ::ReleaseSRWLockExclusive(&lock_); }

    void lock_shared() noexcept { ::AcquireSRWLockShared(&lock_); }
    [[nodiscard]] bool try_lock_shared() noexcept { return ::TryAcquireSRWLockShared(&lock_) != 0; }
    void unlock_shared() noexcept { ::ReleaseSRWLockShared(&lock_); }

    [[nodiscard]] ::PSRWLOCK native_handle() noexcept { return &lock_; }

private:
    ::SRWLOCK lock_ = SRWLOCK_INIT;
};

class critical_section {
public:
    explicit critical_section(::DWORD spin_count = 4000) noexcept {
        (void)::InitializeCriticalSectionAndSpinCount(&cs_, spin_count);
    }

    ~critical_section() noexcept {
        ::DeleteCriticalSection(&cs_);
    }

    critical_section(const critical_section&)            = delete;
    critical_section& operator=(const critical_section&) = delete;

    void lock() noexcept { ::EnterCriticalSection(&cs_); }
    [[nodiscard]] bool try_lock() noexcept { return ::TryEnterCriticalSection(&cs_) != FALSE; }
    void unlock() noexcept { ::LeaveCriticalSection(&cs_); }

    [[nodiscard]] ::LPCRITICAL_SECTION native_handle() noexcept { return &cs_; }

private:
    ::CRITICAL_SECTION cs_{};
};

class condition_var {
public:
    constexpr condition_var() noexcept = default;
    condition_var(const condition_var&)            = delete;
    condition_var& operator=(const condition_var&) = delete;

    void notify_one() noexcept { ::WakeConditionVariable(&cv_); }
    void notify_all() noexcept { ::WakeAllConditionVariable(&cv_); }

    bool wait(srw_lock& mtx, ::DWORD timeout_ms = INFINITE) noexcept {
        return ::SleepConditionVariableSRW(&cv_, mtx.native_handle(), timeout_ms, 0) != FALSE;
    }

    bool wait_shared(srw_lock& mtx, ::DWORD timeout_ms = INFINITE) noexcept {
        return ::SleepConditionVariableSRW(
            &cv_,
            mtx.native_handle(),
            timeout_ms,
            CONDITION_VARIABLE_LOCKMODE_SHARED
        ) != FALSE;
    }

    bool wait(critical_section& cs, ::DWORD timeout_ms = INFINITE) noexcept {
        return ::SleepConditionVariableCS(&cv_, cs.native_handle(), timeout_ms) != FALSE;
    }

    [[nodiscard]] ::PCONDITION_VARIABLE native_handle() noexcept { return &cv_; }

private:
    ::CONDITION_VARIABLE cv_ = CONDITION_VARIABLE_INIT;
};

} // namespace win32pp
