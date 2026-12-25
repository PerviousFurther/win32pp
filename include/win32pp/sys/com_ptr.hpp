#pragma once

#include <objbase.h>
#include <unknwn.h>

#include <concepts>
#include <cstddef>
#include <utility>

namespace win32pp {

// ============================================================
// RAII COM apartment initializer (STA / MTA)
// ============================================================
enum class com_init_mode : ::DWORD {
    sta = COINIT_APARTMENTTHREADED,
    mta = COINIT_MULTITHREADED
};

class com_apartment {
public:
    explicit com_apartment(com_init_mode mode = com_init_mode::sta, bool disable_ole1_dde = true) noexcept {
        const ::DWORD flags = static_cast<::DWORD>(mode) | (disable_ole1_dde ? COINIT_DISABLE_OLE1DDE : 0u);
        hr_ = ::CoInitializeEx(nullptr, flags);
        should_uninit_ = SUCCEEDED(hr_);
    }

    com_apartment(const com_apartment&)            = delete;
    com_apartment& operator=(const com_apartment&) = delete;

    com_apartment(com_apartment&& other) noexcept
        : hr_(other.hr_)
        , should_uninit_(std::exchange(other.should_uninit_, false)) {}

    com_apartment& operator=(com_apartment&& other) noexcept {
        if (this != &other) {
            if (should_uninit_) {
                ::CoUninitialize();
            }
            hr_            = other.hr_;
            should_uninit_ = std::exchange(other.should_uninit_, false);
        }
        return *this;
    }

    ~com_apartment() noexcept {
        if (should_uninit_) {
            ::CoUninitialize();
        }
    }

    [[nodiscard]] ::HRESULT hr() const noexcept { return hr_; }
    [[nodiscard]] bool ok() const noexcept { return SUCCEEDED(hr_); }
    [[nodiscard]] explicit operator bool() const noexcept { return ok(); }

private:
    ::HRESULT hr_            = E_FAIL;
    bool      should_uninit_ = false;
};

// ============================================================
// Lightweight COM intrusive smart pointer
// ============================================================
template<typename T>
class com_ptr {
public:
    constexpr com_ptr() noexcept = default;
    constexpr com_ptr(std::nullptr_t) noexcept {}

    explicit com_ptr(T* ptr) noexcept : ptr_(ptr) {
        add_ref();
    }

    com_ptr(const com_ptr& other) noexcept : ptr_(other.ptr_) {
        add_ref();
    }

    com_ptr(com_ptr&& other) noexcept : ptr_(std::exchange(other.ptr_, nullptr)) {}

    template<typename U>
        requires std::convertible_to<U*, T*>
    com_ptr(const com_ptr<U>& other) noexcept : ptr_(other.get()) {
        add_ref();
    }

    ~com_ptr() noexcept {
        release();
    }

    com_ptr& operator=(std::nullptr_t) noexcept {
        reset();
        return *this;
    }

    com_ptr& operator=(const com_ptr& other) noexcept {
        if (this != &other) {
            release();
            ptr_ = other.ptr_;
            add_ref();
        }
        return *this;
    }

    com_ptr& operator=(com_ptr&& other) noexcept {
        if (this != &other) {
            release();
            ptr_ = std::exchange(other.ptr_, nullptr);
        }
        return *this;
    }

    void reset() noexcept {
        release();
    }

    void attach(T* ptr) noexcept {
        release();
        ptr_ = ptr;
    }

    [[nodiscard]] T* detach() noexcept {
        return std::exchange(ptr_, nullptr);
    }

    [[nodiscard]] T* get() const noexcept { return ptr_; }
    [[nodiscard]] T* operator->() const noexcept { return ptr_; }
    [[nodiscard]] T& operator*() const noexcept { return *ptr_; }
    [[nodiscard]] explicit operator bool() const noexcept { return ptr_ != nullptr; }

    [[nodiscard]] T** put() noexcept {
        reset();
        return &ptr_;
    }

    [[nodiscard]] void** put_void() noexcept {
        reset();
        return reinterpret_cast<void**>(&ptr_);
    }

    template<typename U>
    [[nodiscard]] com_ptr<U> as() const noexcept {
        com_ptr<U> out;
        if (ptr_) {
            (void)ptr_->QueryInterface(__uuidof(U), out.put_void());
        }
        return out;
    }

    friend bool operator==(const com_ptr& a, const com_ptr& b) noexcept { return a.ptr_ == b.ptr_; }
    friend bool operator==(const com_ptr& a, std::nullptr_t) noexcept { return a.ptr_ == nullptr; }

private:
    void add_ref() noexcept {
        if (ptr_) {
            ptr_->AddRef();
        }
    }

    void release() noexcept {
        if (auto* p = std::exchange(ptr_, nullptr)) {
            p->Release();
        }
    }

    T* ptr_ = nullptr;
};

} // namespace win32pp
