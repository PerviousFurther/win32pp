#pragma once

#include "win32pp/sys/com_ptr.hpp"
#include "win32pp/sys/handle.hpp"
#include "win32pp/core/level.hpp"
#include "win32pp/window/features/dpi.hpp"
#include "win32pp/window/features/dwm.hpp"
#include "win32pp/window/window.hpp"

#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwrite.h>
#include <dxgi1_3.h>

#include <tuple>
#include <algorithm>
#include <concepts>
#include <utility>

namespace win32pp {

struct d2d_surface_tag {};

struct d2d_surface {
    template<typename Base>
    struct apply : open_level_base<Base, d2d_surface_tag> {
        using base_t = open_level_base<Base, d2d_surface_tag>;
        using base_t::base_t;

        static constexpr bool uses_composition_v = has_level<Base, backdrop_tag>;

        msg_result on_size_d2d(const message& m) noexcept {
            auto w = static_cast<::UINT>(LOWORD(m.lparam));
            auto h = static_cast<::UINT>(HIWORD(m.lparam));
            if (w > 0 && h > 0 && swap_chain_) {
                resize_swap_chain(w, h);
            }
            return std::nullopt;
        }

        ::LRESULT on_erase_bkgnd() const noexcept {
            return 1;
        }

        static constexpr auto msg_handler = std::tuple{
            std::tuple{ WM_CREATE, [](auto& self, const message& m, auto&& next) -> msg_result {
                auto res = next(m);
                (void)self.ensure_device_resources(m.hwnd);
                return res;
            } },
            std::tuple{ WM_SIZE, &apply::on_size_d2d },
            std::tuple{ WM_DPICHANGED, [](auto& self, const message& m, auto&& next) -> msg_result {
                auto res = next(m);
                self.sync_dpi(m.hwnd);
                return res;
            } },
            std::tuple{ WM_ERASEBKGND, &apply::on_erase_bkgnd },
            std::tuple{ WM_DESTROY, [](auto& self, const message& m, auto&& next) -> msg_result {
                self.release_device_resources();
                return next(m);
            } }
        };

        template<typename DrawFn>
        bool render_frame(DrawFn&& draw_fn, ::UINT sync_interval = 1) {
            ::HWND hwnd = this->hwnd();
            if (!hwnd || !ensure_device_resources(hwnd)) {
                return false;
            }

            // Wait for DXGI frame latency handle (low-latency native refresh-rate pacing)
            if (frame_waitable_ && sync_interval > 0) {
                ::WaitForSingleObjectEx(frame_waitable_.get(), 1000, TRUE);
            }

            d2d_context_->BeginDraw();
            draw_fn(*d2d_context_);
            ::HRESULT hr = d2d_context_->EndDraw();

            if (hr == D2DERR_RECREATE_TARGET) {
                release_device_resources();
                return false;
            }
            if (FAILED(hr)) {
                return false;
            }

            hr = swap_chain_->Present(sync_interval, 0);
            if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
                release_device_resources();
                return false;
            }
            return SUCCEEDED(hr);
        }

        [[nodiscard]] ::ID2D1Factory1* d2d_factory() const noexcept { return d2d_factory_.get(); }
        [[nodiscard]] ::ID2D1DeviceContext* d2d_context() const noexcept { return d2d_context_.get(); }
        [[nodiscard]] ::IDWriteFactory* dwrite_factory() const noexcept { return dwrite_factory_.get(); }
        [[nodiscard]] bool is_d2d_ready() const noexcept { return d2d_context_ && swap_chain_ && target_bitmap_; }
        [[nodiscard]] bool is_using_composition() const noexcept { return dcomp_device_ != nullptr; }

    private:
        bool use_composition_runtime() const noexcept {
            if constexpr (uses_composition_v) {
                return this->template get_level<backdrop_tag>().uses_transparency();
            } else {
                return false;
            }
        }

        float query_dpi(::HWND hwnd) const noexcept {
            if constexpr (has_level<Base, dpi_tag>) {
                return static_cast<float>(this->template get_level<dpi_tag>().dpi());
            } else {
                ::UINT d = hwnd ? ::GetDpiForWindow(hwnd) : 96u;
                return static_cast<float>(d != 0 ? d : 96u);
            }
        }

        void sync_dpi(::HWND hwnd) noexcept {
            if (d2d_context_) {
                float dpi = query_dpi(hwnd);
                d2d_context_->SetDpi(dpi, dpi);
            }
        }

        bool ensure_factories() noexcept {
            if (!d2d_factory_) {
                ::D2D1_FACTORY_OPTIONS opts{};
                ::HRESULT hr = ::D2D1CreateFactory(
                    D2D1_FACTORY_TYPE_SINGLE_THREADED,
                    __uuidof(::ID2D1Factory1),
                    &opts,
                    d2d_factory_.put_void()
                );
                if (FAILED(hr)) return false;
            }
            if (!dwrite_factory_) {
                ::HRESULT hr = ::DWriteCreateFactory(
                    DWRITE_FACTORY_TYPE_SHARED,
                    __uuidof(::IDWriteFactory),
                    reinterpret_cast<::IUnknown**>(dwrite_factory_.put())
                );
                if (FAILED(hr)) return false;
            }
            return true;
        }

        bool ensure_device_resources(::HWND hwnd) noexcept {
            if (is_d2d_ready()) {
                return true;
            }
            if (!ensure_factories()) {
                return false;
            }

            constexpr ::UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
            constexpr ::D3D_FEATURE_LEVEL levels[] = {
                D3D_FEATURE_LEVEL_11_1,
                D3D_FEATURE_LEVEL_11_0,
                D3D_FEATURE_LEVEL_10_1,
                D3D_FEATURE_LEVEL_10_0
            };

            ::HRESULT hr = ::D3D11CreateDevice(
                nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                levels, static_cast<::UINT>(std::size(levels)), D3D11_SDK_VERSION,
                d3d_device_.put(), nullptr, nullptr
            );
            if (FAILED(hr)) {
                hr = ::D3D11CreateDevice(
                    nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags,
                    levels, static_cast<::UINT>(std::size(levels)), D3D11_SDK_VERSION,
                    d3d_device_.put(), nullptr, nullptr
                );
                if (FAILED(hr)) {
                    release_device_resources();
                    return false;
                }
            }

            auto dxgi_device = d3d_device_.template as<::IDXGIDevice>();
            if (!dxgi_device) {
                release_device_resources();
                return false;
            }

            if (FAILED(d2d_factory_->CreateDevice(dxgi_device.get(), d2d_device_.put())) ||
                FAILED(d2d_device_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, d2d_context_.put()))) {
                release_device_resources();
                return false;
            }

            com_ptr<::IDXGIAdapter> adapter;
            com_ptr<::IDXGIFactory2> dxgi_factory;
            if (FAILED(dxgi_device->GetAdapter(adapter.put())) ||
                FAILED(adapter->GetParent(__uuidof(::IDXGIFactory2), dxgi_factory.put_void()))) {
                release_device_resources();
                return false;
            }

            ::RECT rc{};
            ::GetClientRect(hwnd, &rc);
            ::UINT width  = static_cast<::UINT>((std::max)(1L, rc.right - rc.left));
            ::UINT height = static_cast<::UINT>((std::max)(1L, rc.bottom - rc.top));

            const bool want_comp = use_composition_runtime();
            swap_chain_flags_    = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

            ::DXGI_SWAP_CHAIN_DESC1 desc{};
            desc.Width       = width;
            desc.Height      = height;
            desc.Format      = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc  = { 1, 0 };
            desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            desc.BufferCount = 2;
            desc.Scaling     = want_comp ? DXGI_SCALING_STRETCH : DXGI_SCALING_NONE;
            desc.SwapEffect  = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            desc.AlphaMode   = want_comp ? DXGI_ALPHA_MODE_PREMULTIPLIED : DXGI_ALPHA_MODE_IGNORE;
            desc.Flags       = swap_chain_flags_;

            if (want_comp) {
                if (FAILED(dxgi_factory->CreateSwapChainForComposition(
                        dxgi_device.get(), &desc, nullptr, swap_chain_.put())) ||
                    FAILED(::DCompositionCreateDevice(
                        dxgi_device.get(), __uuidof(::IDCompositionDevice), dcomp_device_.put_void())) ||
                    FAILED(dcomp_device_->CreateTargetForHwnd(hwnd, TRUE, dcomp_target_.put())) ||
                    FAILED(dcomp_device_->CreateVisual(dcomp_visual_.put())) ||
                    FAILED(dcomp_visual_->SetContent(swap_chain_.get())) ||
                    FAILED(dcomp_target_->SetRoot(dcomp_visual_.get())) ||
                    FAILED(dcomp_device_->Commit())) {
                    release_device_resources();
                    return false;
                }
            } else {
                if (FAILED(dxgi_factory->CreateSwapChainForHwnd(
                        d3d_device_.get(), hwnd, &desc, nullptr, nullptr, swap_chain_.put()))) {
                    release_device_resources();
                    return false;
                }
            }

            if (auto sc2 = swap_chain_.template as<::IDXGISwapChain2>()) {
                (void)sc2->SetMaximumFrameLatency(1);
                frame_waitable_.reset(sc2->GetFrameLatencyWaitableObject());
            }

            if (!bind_back_buffer(hwnd)) {
                release_device_resources();
                return false;
            }

            return true;
        }

        bool bind_back_buffer(::HWND hwnd) noexcept {
            com_ptr<::IDXGISurface> surface;
            if (FAILED(swap_chain_->GetBuffer(0, __uuidof(::IDXGISurface), surface.put_void()))) {
                return false;
            }

            float dpi = query_dpi(hwnd);
            ::D2D1_BITMAP_PROPERTIES1 props = ::D2D1::BitmapProperties1(
                D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                ::D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                dpi,
                dpi
            );

            if (FAILED(d2d_context_->CreateBitmapFromDxgiSurface(surface.get(), &props, target_bitmap_.put()))) {
                return false;
            }

            d2d_context_->SetTarget(target_bitmap_.get());
            d2d_context_->SetDpi(dpi, dpi);
            return true;
        }

        void resize_swap_chain(::UINT width, ::UINT height) noexcept {
            if (!swap_chain_ || !d2d_context_) return;

            d2d_context_->SetTarget(nullptr);
            target_bitmap_.reset();

            ::HRESULT hr = swap_chain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, swap_chain_flags_);
            if (SUCCEEDED(hr)) {
                (void)bind_back_buffer(this->hwnd());
                if (dcomp_device_) {
                    (void)dcomp_device_->Commit();
                }
            } else if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
                release_device_resources();
            }
        }

        void release_device_resources() noexcept {
            if (d2d_context_) {
                d2d_context_->SetTarget(nullptr);
            }
            frame_waitable_.reset();
            target_bitmap_.reset();
            dcomp_visual_.reset();
            dcomp_target_.reset();
            dcomp_device_.reset();
            swap_chain_.reset();
            d2d_context_.reset();
            d2d_device_.reset();
            d3d_device_.reset();
        }

        com_ptr<::ID2D1Factory1>       d2d_factory_;
        com_ptr<::IDWriteFactory>      dwrite_factory_;
        com_ptr<::ID3D11Device>        d3d_device_;
        com_ptr<::ID2D1Device>         d2d_device_;
        com_ptr<::ID2D1DeviceContext>  d2d_context_;
        com_ptr<::IDXGISwapChain1>     swap_chain_;
        com_ptr<::ID2D1Bitmap1>        target_bitmap_;
        com_ptr<::IDCompositionDevice> dcomp_device_;
        com_ptr<::IDCompositionTarget> dcomp_target_;
        com_ptr<::IDCompositionVisual> dcomp_visual_;
        unique_handle                  frame_waitable_;
        ::UINT                         swap_chain_flags_ = 0;
    };
};

// ============================================================
// Direct2D 1.1 render descriptor (requires d2d_surface above)
// ============================================================
template<typename Fn>
struct on_render {
    Fn fn;

    template<typename Base>
    struct apply : Base {
        static_assert(has_level<Base, d2d_surface_tag>,
                      "win32pp::on_render requires win32pp::d2d_surface in an upper layer");

        Fn fn_;

        apply(auto&& base, on_render d)
            : Base(std::forward<decltype(base)>(base)), fn_(std::move(d.fn)) {}

        bool draw_now(::UINT sync_interval = 1) {
            return this->render_frame([&](::ID2D1DeviceContext& ctx) {
                if constexpr (std::invocable<Fn&, apply&, ::ID2D1DeviceContext&>) {
                    fn_(*this, ctx);
                } else {
                    fn_(ctx);
                }
            }, sync_interval);
        }

        ::LRESULT on_paint(const message& m) {
            struct paint_scope {
                ::HWND hwnd;
                ::PAINTSTRUCT ps{};
                explicit paint_scope(::HWND h) noexcept : hwnd(h) { ::BeginPaint(hwnd, &ps); }
                ~paint_scope() noexcept { ::EndPaint(hwnd, &ps); }
            } scope(m.hwnd);
            (void)draw_now(1);
            return 0;
        }

        static constexpr auto msg_handler = std::tuple{
            WM_PAINT, &apply::on_paint
        };
    };
};

template<typename Fn>
on_render(Fn) -> on_render<Fn>;

} // namespace win32pp
