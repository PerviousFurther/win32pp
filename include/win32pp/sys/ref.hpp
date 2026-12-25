#pragma once

#include "win32pp/core/level.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace win32pp {

struct ref_counted_tag {};

// ============================================================
// Intrusive reference-counting descriptor (zero virtual overhead)
// ============================================================
struct ref_counted {
    template<typename Base>
    struct apply : open_level_base<Base, ref_counted_tag> {
        using base_t = open_level_base<Base, ref_counted_tag>;
        using base_t::base_t;

        apply(const apply&)            = delete;
        apply& operator=(const apply&) = delete;

        std::uint32_t add_ref() const noexcept {
            return ref_count_.fetch_add(1, std::memory_order_relaxed) + 1;
        }

        std::uint32_t release_ref() const noexcept {
            return ref_count_.fetch_sub(1, std::memory_order_acq_rel) - 1;
        }

        [[nodiscard]] std::uint32_t use_count() const noexcept {
            return ref_count_.load(std::memory_order_acquire);
        }

    private:
        mutable std::atomic<std::uint32_t> ref_count_{ 0 };
    };
};

// ============================================================
// Lightweight intrusive smart pointer (com_ptr-like semantics)
// ============================================================
template<typename T>
class ref_ptr {
public:
    constexpr ref_ptr() noexcept = default;
    constexpr ref_ptr(std::nullptr_t) noexcept {}

    explicit ref_ptr(T* ptr, bool add = true) noexcept : ptr_(ptr) {
        if (ptr_ && add) {
            ptr_->add_ref();
        }
    }

    ref_ptr(const ref_ptr& other) noexcept : ptr_(other.ptr_) {
        if (ptr_) {
            ptr_->add_ref();
        }
    }

    ref_ptr(ref_ptr&& other) noexcept : ptr_(std::exchange(other.ptr_, nullptr)) {}

    template<typename U>
        requires std::convertible_to<U*, T*>
    ref_ptr(const ref_ptr<U>& other) noexcept : ptr_(other.get()) {
        if (ptr_) {
            ptr_->add_ref();
        }
    }

    template<typename U>
        requires std::convertible_to<U*, T*>
    ref_ptr(ref_ptr<U>&& other) noexcept : ptr_(other.detach()) {}

    ~ref_ptr() noexcept { reset(); }

    ref_ptr& operator=(std::nullptr_t) noexcept {
        reset();
        return *this;
    }

    ref_ptr& operator=(const ref_ptr& other) noexcept {
        if (this != &other) {
            ref_ptr tmp(other);
            swap(tmp);
        }
        return *this;
    }

    ref_ptr& operator=(ref_ptr&& other) noexcept {
        if (this != &other) {
            reset();
            ptr_ = std::exchange(other.ptr_, nullptr);
        }
        return *this;
    }

    void reset() noexcept {
        if (ptr_) {
            T* p = std::exchange(ptr_, nullptr);
            if (p->release_ref() == 0) {
                delete p;
            }
        }
    }

    [[nodiscard]] T* detach() noexcept {
        return std::exchange(ptr_, nullptr);
    }

    void swap(ref_ptr& other) noexcept {
        std::swap(ptr_, other.ptr_);
    }

    [[nodiscard]] T* get() const noexcept { return ptr_; }
    [[nodiscard]] T* operator->() const noexcept { return ptr_; }
    [[nodiscard]] T& operator*() const noexcept { return *ptr_; }
    [[nodiscard]] explicit operator bool() const noexcept { return ptr_ != nullptr; }

    friend bool operator==(const ref_ptr& a, const ref_ptr& b) noexcept { return a.ptr_ == b.ptr_; }
    friend bool operator==(const ref_ptr& a, std::nullptr_t) noexcept { return a.ptr_ == nullptr; }

private:
    T* ptr_ = nullptr;
};

template<typename T, typename... Args>
[[nodiscard]] ref_ptr<T> make_ref(Args&&... args) {
    return ref_ptr<T>(new T(std::forward<Args>(args)...));
}

// ============================================================
// Bind a ref_ptr<T> into a layered chain (e.g. window -> sys resource)
// ============================================================
template<typename Tag, typename T>
struct bind_ref {
    ref_ptr<T> resource;

    template<typename Base>
    struct apply : open_level_base<Base, Tag> {
        using base_t = open_level_base<Base, Tag>;

        ref_ptr<T> resource_;

        apply(auto&& base, bind_ref d)
            : base_t(std::forward<decltype(base)>(base))
            , resource_(std::move(d.resource)) {}

        [[nodiscard]] T* resource_ptr() const noexcept { return resource_.get(); }
        [[nodiscard]] T& resource() const noexcept { return *resource_; }
        [[nodiscard]] const ref_ptr<T>& resource_ref() const noexcept { return resource_; }
    };
};

template<typename Tag, typename T>
constexpr auto use_ref(ref_ptr<T> res) {
    return bind_ref<Tag, T>{ std::move(res) };
}

} // namespace win32pp
