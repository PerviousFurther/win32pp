#pragma once

#include <windows.h>

#include <cstdint>

namespace win32pp {

// ============================================================
// High-resolution QPC clock (window-independent)
// ============================================================
class qpc_clock {
public:
    qpc_clock() noexcept {
        ::QueryPerformanceFrequency(&freq_);
        reset();
    }

    void reset() noexcept {
        ::QueryPerformanceCounter(&start_tick_);
        last_tick_ = start_tick_;
        elapsed_   = 0.0f;
        dt_        = 0.0f;
    }

    // Advance clock and return delta seconds since previous tick()
    float tick() noexcept {
        ::LARGE_INTEGER now{};
        ::QueryPerformanceCounter(&now);
        const double inv_freq = 1.0 / static_cast<double>(freq_.QuadPart);
        dt_        = static_cast<float>(static_cast<double>(now.QuadPart - last_tick_.QuadPart) * inv_freq);
        elapsed_   = static_cast<float>(static_cast<double>(now.QuadPart - start_tick_.QuadPart) * inv_freq);
        last_tick_ = now;
        return dt_;
    }

    [[nodiscard]] float elapsed_seconds() const noexcept { return elapsed_; }
    [[nodiscard]] float delta_seconds() const noexcept { return dt_; }

    [[nodiscard]] static std::int64_t now_ticks() noexcept {
        ::LARGE_INTEGER t{};
        ::QueryPerformanceCounter(&t);
        return t.QuadPart;
    }

    [[nodiscard]] static std::int64_t frequency() noexcept {
        static const std::int64_t freq = [] {
            ::LARGE_INTEGER f{};
            ::QueryPerformanceFrequency(&f);
            return f.QuadPart;
        }();
        return freq;
    }

private:
    ::LARGE_INTEGER freq_{};
    ::LARGE_INTEGER start_tick_{};
    ::LARGE_INTEGER last_tick_{};
    float           elapsed_ = 0.0f;
    float           dt_      = 0.0f;
};

} // namespace win32pp
