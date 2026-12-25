#include "win32pp/win32pp.hpp"
#include "win32pp/graphics/d2d.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>

namespace {

constexpr float kPi = 3.1415926535f;

bool pt_in_rect(float x, float y, const ::D2D1_RECT_F& r) noexcept {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

float lerp(float a, float b, float t) noexcept {
    return a + (b - a) * (std::clamp)(t, 0.0f, 1.0f);
}

struct text_format_cache {
    std::unordered_map<std::uint64_t, win32pp::com_ptr<::IDWriteTextFormat>> map;

    ::IDWriteTextFormat* get(
        ::IDWriteFactory& dw,
        float size,
        ::DWRITE_FONT_WEIGHT weight,
        ::DWRITE_TEXT_ALIGNMENT align,
        ::DWRITE_PARAGRAPH_ALIGNMENT valign
    ) {
        std::uint64_t key =
            (static_cast<std::uint64_t>(std::lround(size * 10.0f)) << 32) |
            (static_cast<std::uint64_t>(weight) << 16) |
            (static_cast<std::uint64_t>(align) << 8) |
            static_cast<std::uint64_t>(valign);

        auto it = map.find(key);
        if (it != map.end()) {
            return it->second.get();
        }

        win32pp::com_ptr<::IDWriteTextFormat> fmt;
        if (FAILED(dw.CreateTextFormat(
                L"Segoe UI Variable Text", nullptr, weight,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                size, L"en-us", fmt.put()))) {
            return nullptr;
        }
        fmt->SetTextAlignment(align);
        fmt->SetParagraphAlignment(valign);
        auto* raw = fmt.get();
        map.emplace(key, std::move(fmt));
        return raw;
    }
};

struct ui_state {
    int   active_tab      = 0;
    float tab_indicator_y = 0.0f;
    bool  spotlight_on    = true;
    float toggle_anim     = 1.0f;
    float glow_x          = 480.0f;
    float glow_y          = 300.0f;
    int   pulse_count     = 0;
    float ripple_radius   = 0.0f;
    float ripple_alpha    = 0.0f;
    float ripple_x        = 0.0f;
    float ripple_y        = 0.0f;
    bool  wave_turbo      = false;

    float elapsed_sec     = 0.0f;
    float dt_sec          = 0.008f;
    float smooth_fps      = 60.0f;

    text_format_cache            fmt_cache{};
    std::array<::D2D1_RECT_F, 3> caption_btns{};
    std::array<::D2D1_RECT_F, 3> nav_items{};
    ::D2D1_RECT_F                toggle_rect{};
    ::D2D1_RECT_F                cta_rect{};
    ::D2D1_RECT_F                wave_card_rect{};
};

void draw_text(
    ::ID2D1DeviceContext& ctx, ::IDWriteFactory& dw, text_format_cache& cache,
    std::wstring_view text, const ::D2D1_RECT_F& rect, ::ID2D1Brush* brush, float size,
    ::DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL,
    ::DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
    ::DWRITE_PARAGRAPH_ALIGNMENT valign = DWRITE_PARAGRAPH_ALIGNMENT_CENTER
) {
    if (auto* fmt = cache.get(dw, size, weight, align, valign)) {
        ctx.DrawTextW(text.data(), static_cast<::UINT32>(text.size()), fmt, rect, brush);
    }
}

} // namespace

int WINAPI wWinMain(::HINSTANCE, ::HINSTANCE, ::PWSTR, int cmd_show) {
    using namespace win32pp;

    ui_state ui{};

    auto app = window{
        window_config{
            .title  = L"win32pp studio",
            .width  = 980,
            .height = 640,
        },
        dpi_aware{},
        dwm_backdrop{ backdrop_kind::mica, theme_mode::dark },
        borderless_frame{ 44, 8, 138 },
        pointer_tracker{},
        d2d_surface{},
        on<WM_LBUTTONUP>([&](auto& self, const message&) {
            const float mx = self.mouse_x();
            const float my = self.mouse_y();

            if (pt_in_rect(mx, my, ui.caption_btns[0])) { ::ShowWindow(self.hwnd(), SW_MINIMIZE); return; }
            if (pt_in_rect(mx, my, ui.caption_btns[1])) { ::ShowWindow(self.hwnd(), ::IsZoomed(self.hwnd()) ? SW_RESTORE : SW_MAXIMIZE); return; }
            if (pt_in_rect(mx, my, ui.caption_btns[2])) { ::PostMessageW(self.hwnd(), WM_CLOSE, 0, 0); return; }
            for (int i = 0; i < 3; ++i) {
                if (pt_in_rect(mx, my, ui.nav_items[static_cast<std::size_t>(i)])) { ui.active_tab = i; return; }
            }
            if (pt_in_rect(mx, my, ui.toggle_rect)) { ui.spotlight_on = !ui.spotlight_on; return; }
            if (pt_in_rect(mx, my, ui.cta_rect)) {
                ++ui.pulse_count;
                ui.ripple_x = mx; ui.ripple_y = my; ui.ripple_radius = 8.0f; ui.ripple_alpha = 0.75f;
                return;
            }
            if (pt_in_rect(mx, my, ui.wave_card_rect)) { ui.wave_turbo = !ui.wave_turbo; }
        }),
        on_render{ [&](auto& self, ::ID2D1DeviceContext& ctx) {
            auto* dw = self.dwrite_factory();
            if (!dw) return;

            const ::D2D1_SIZE_F sz = ctx.GetSize();
            const float W  = sz.width;
            const float H  = sz.height;
            const float t  = ui.elapsed_sec;
            const float dt = (std::clamp)(ui.dt_sec, 0.0005f, 0.05f);
            const float mx = self.mouse_x();
            const float my = self.mouse_y();

            const float smooth = 1.0f - std::exp(-14.0f * dt);
            if (self.is_mouse_inside()) {
                ui.glow_x = lerp(ui.glow_x, mx, smooth);
                ui.glow_y = lerp(ui.glow_y, my, smooth);
            }
            ui.toggle_anim = lerp(ui.toggle_anim, ui.spotlight_on ? 1.0f : 0.0f, smooth);
            if (ui.ripple_alpha > 0.005f) {
                ui.ripple_radius += 460.0f * dt;
                ui.ripple_alpha  *= std::exp(-3.4f * dt);
            }

            ctx.Clear(::D2D1::ColorF(0.04f, 0.05f, 0.08f, 0.35f));

            if (ui.toggle_anim > 0.01f) {
                const ::D2D1_GRADIENT_STOP stops[] = {
                    { 0.00f, ::D2D1::ColorF(0.26f, 0.56f, 1.00f, 0.24f * ui.toggle_anim) },
                    { 0.45f, ::D2D1::ColorF(0.55f, 0.32f, 0.98f, 0.12f * ui.toggle_anim) },
                    { 1.00f, ::D2D1::ColorF(0.00f, 0.00f, 0.00f, 0.00f) }
                };
                com_ptr<::ID2D1GradientStopCollection> stop_col;
                com_ptr<::ID2D1RadialGradientBrush> glow_brush;
                if (SUCCEEDED(ctx.CreateGradientStopCollection(stops, 3, stop_col.put())) &&
                    SUCCEEDED(ctx.CreateRadialGradientBrush(
                        ::D2D1::RadialGradientBrushProperties(::D2D1::Point2F(ui.glow_x, ui.glow_y), ::D2D1::Point2F(0.0f, 0.0f), 340.0f, 340.0f),
                        stop_col.get(), glow_brush.put()))) {
                    ctx.FillRectangle(::D2D1::RectF(0, 0, W, H), glow_brush.get());
                }
            }

            auto make_brush = [&](::D2D1_COLOR_F c) {
                com_ptr<::ID2D1SolidColorBrush> b;
                ctx.CreateSolidColorBrush(c, b.put());
                return b;
            };

            auto b_text      = make_brush(::D2D1::ColorF(0.95f, 0.96f, 0.99f, 1.0f));
            auto b_muted     = make_brush(::D2D1::ColorF(0.62f, 0.67f, 0.78f, 1.0f));
            auto b_glass     = make_brush(::D2D1::ColorF(1.00f, 1.00f, 1.00f, 0.055f));
            auto b_glass_hi  = make_brush(::D2D1::ColorF(1.00f, 1.00f, 1.00f, 0.095f));
            auto b_border    = make_brush(::D2D1::ColorF(1.00f, 1.00f, 1.00f, 0.11f));
            auto b_border_hi = make_brush(::D2D1::ColorF(0.42f, 0.76f, 1.00f, 0.55f));
            auto b_accent    = make_brush(::D2D1::ColorF(0.32f, 0.72f, 1.00f, 1.0f));
            auto b_purple    = make_brush(::D2D1::ColorF(0.64f, 0.44f, 1.00f, 1.0f));
            auto b_green     = make_brush(::D2D1::ColorF(0.24f, 0.88f, 0.62f, 1.0f));
            auto b_close_hov = make_brush(::D2D1::ColorF(0.90f, 0.24f, 0.29f, 0.90f));
            auto b_divider   = make_brush(::D2D1::ColorF(1.00f, 1.00f, 1.00f, 0.08f));

            const float cap_h = static_cast<float>(self.caption_height_dip());
            ctx.DrawLine(::D2D1::Point2F(0, cap_h), ::D2D1::Point2F(W, cap_h), b_divider.get(), 1.0f);

            const float dot_pulse = 0.65f + 0.35f * std::sin(t * 3.0f);
            auto b_dot_glow = make_brush(::D2D1::ColorF(0.24f, 0.88f, 0.62f, 0.28f * dot_pulse));
            ctx.FillEllipse(::D2D1::Ellipse(::D2D1::Point2F(24.0f, cap_h * 0.5f), 8.0f, 8.0f), b_dot_glow.get());
            ctx.FillEllipse(::D2D1::Ellipse(::D2D1::Point2F(24.0f, cap_h * 0.5f), 4.0f, 4.0f), b_green.get());

            draw_text(ctx, *dw, ui.fmt_cache, L"win32pp studio", ::D2D1::RectF(40.0f, 0.0f, 220.0f, cap_h), b_text.get(), 14.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);

            ::D2D1_ROUNDED_RECT badge = ::D2D1::RoundedRect(::D2D1::RectF(165.0f, 12.0f, 325.0f, 32.0f), 10.0f, 10.0f);
            ctx.FillRoundedRectangle(badge, b_glass.get());
            ctx.DrawRoundedRectangle(badge, b_border.get(), 1.0f);
            draw_text(ctx, *dw, ui.fmt_cache, L"Direct2D 1.1 · VSync", badge.rect, b_accent.get(), 11.0f, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_TEXT_ALIGNMENT_CENTER);

            const float bw = 46.0f;
            const std::array<std::wstring_view, 3> btn_labels = { L"\u2014", L"\u25A1", L"\u2715" };
            for (int i = 0; i < 3; ++i) {
                float left = W - bw * static_cast<float>(3 - i);
                ::D2D1_RECT_F r = ::D2D1::RectF(left, 0.0f, left + bw, cap_h);
                ui.caption_btns[static_cast<std::size_t>(i)] = r;
                if (pt_in_rect(mx, my, r)) {
                    ctx.FillRectangle(r, i == 2 ? b_close_hov.get() : b_glass_hi.get());
                }
                draw_text(ctx, *dw, ui.fmt_cache, btn_labels[static_cast<std::size_t>(i)], r, b_text.get(), 13.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
            }

            const float side_w = 206.0f;
            ctx.FillRectangle(::D2D1::RectF(0.0f, cap_h, side_w, H), make_brush(::D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.14f)).get());
            ctx.DrawLine(::D2D1::Point2F(side_w, cap_h), ::D2D1::Point2F(side_w, H), b_divider.get(), 1.0f);

            const std::array<std::wstring_view, 3> nav_names = { L"Overview", L"Glass & Glow", L"Telemetry" };
            const float nav_start_y = cap_h + 22.0f;
            const float nav_h       = 40.0f;
            const float nav_gap     = 8.0f;

            const float target_ind_y = nav_start_y + static_cast<float>(ui.active_tab) * (nav_h + nav_gap);
            if (ui.tab_indicator_y == 0.0f) ui.tab_indicator_y = target_ind_y;
            ui.tab_indicator_y = lerp(ui.tab_indicator_y, target_ind_y, smooth);

            for (int i = 0; i < 3; ++i) {
                float y = nav_start_y + static_cast<float>(i) * (nav_h + nav_gap);
                ::D2D1_RECT_F r = ::D2D1::RectF(16.0f, y, side_w - 16.0f, y + nav_h);
                ui.nav_items[static_cast<std::size_t>(i)] = r;

                const bool active  = (ui.active_tab == i);
                const bool hovered = pt_in_rect(mx, my, r);
                if (active || hovered) {
                    ctx.FillRoundedRectangle(::D2D1::RoundedRect(r, 10.0f, 10.0f), active ? b_glass_hi.get() : b_glass.get());
                }
                if (active) {
                    ctx.DrawRoundedRectangle(::D2D1::RoundedRect(r, 10.0f, 10.0f), b_border.get(), 1.0f);
                }
                draw_text(ctx, *dw, ui.fmt_cache, nav_names[static_cast<std::size_t>(i)],
                          ::D2D1::RectF(r.left + 16.0f, r.top, r.right - 12.0f, r.bottom),
                          active ? b_text.get() : b_muted.get(),
                          13.5f, active ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL);
            }

            ctx.FillRoundedRectangle(
                ::D2D1::RoundedRect(::D2D1::RectF(18.0f, ui.tab_indicator_y + 10.0f, 22.0f, ui.tab_indicator_y + nav_h - 10.0f), 2.0f, 2.0f),
                b_accent.get());

            draw_text(ctx, *dw, ui.fmt_cache, L"DXGI Waitable VSync\nNative Refresh Rate",
                      ::D2D1::RectF(20.0f, H - 56.0f, side_w - 16.0f, H - 16.0f), b_muted.get(), 11.0f);

            const float pad   = 24.0f;
            const float cx    = side_w + pad;
            const float cw    = (std::max)(200.0f, W - side_w - pad * 2.0f);
            float       cur_y = cap_h + 22.0f;

            const std::array<std::wstring_view, 3> page_titles = { L"Modern Native Surface", L"Interactive Glass & Spotlight", L"Live Render Telemetry" };
            draw_text(ctx, *dw, ui.fmt_cache, page_titles[static_cast<std::size_t>(ui.active_tab)],
                      ::D2D1::RectF(cx, cur_y, cx + cw, cur_y + 32.0f), b_text.get(), 22.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            cur_y += 46.0f;

            const float card_gap = 14.0f;
            const float kpi_w    = (cw - card_gap * 2.0f) / 3.0f;
            const float kpi_h    = 88.0f;

            wchar_t fps_buf[48]{};
            std::swprintf(fps_buf, 48, L"%.0f FPS · %.1f ms", ui.smooth_fps, dt * 1000.0f);
            wchar_t dpi_buf[32]{};
            std::swprintf(dpi_buf, 32, L"%u DPI (%.0f%%)", self.dpi(), self.dpi_scale() * 100.0f);
            std::wstring pulse_str = std::to_wstring(ui.pulse_count) + L" pulses";

            const std::array<std::wstring_view, 3> kpi_labels = { L"REFRESH RATE", L"DISPLAY SCALE", L"INTERACTIONS" };
            const std::array<std::wstring_view, 3> kpi_vals   = { fps_buf, dpi_buf, pulse_str };
            const std::array<::ID2D1SolidColorBrush*, 3> kpi_colors = { b_accent.get(), b_purple.get(), b_green.get() };

            for (int i = 0; i < 3; ++i) {
                float x = cx + static_cast<float>(i) * (kpi_w + card_gap);
                ::D2D1_RECT_F r = ::D2D1::RectF(x, cur_y, x + kpi_w, cur_y + kpi_h);
                ::D2D1_ROUNDED_RECT rr = ::D2D1::RoundedRect(r, 14.0f, 14.0f);
                const bool hov = pt_in_rect(mx, my, r);

                ctx.FillRoundedRectangle(rr, hov ? b_glass_hi.get() : b_glass.get());
                ctx.DrawRoundedRectangle(rr, hov ? b_border_hi.get() : b_border.get(), 1.0f);

                draw_text(ctx, *dw, ui.fmt_cache, kpi_labels[static_cast<std::size_t>(i)],
                          ::D2D1::RectF(r.left + 16.0f, r.top + 14.0f, r.right - 16.0f, r.top + 32.0f),
                          b_muted.get(), 10.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
                draw_text(ctx, *dw, ui.fmt_cache, kpi_vals[static_cast<std::size_t>(i)],
                          ::D2D1::RectF(r.left + 16.0f, r.top + 36.0f, r.right - 16.0f, r.bottom - 14.0f),
                          kpi_colors[static_cast<std::size_t>(i)], 19.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            }
            cur_y += kpi_h + 18.0f;

            const float footer_h = 74.0f;
            const float wave_h   = (std::max)(140.0f, H - cur_y - footer_h - 24.0f);
            ui.wave_card_rect    = ::D2D1::RectF(cx, cur_y, cx + cw, cur_y + wave_h);
            ::D2D1_ROUNDED_RECT wave_rr = ::D2D1::RoundedRect(ui.wave_card_rect, 16.0f, 16.0f);
            const bool wave_hov = pt_in_rect(mx, my, ui.wave_card_rect);

            ctx.FillRoundedRectangle(wave_rr, wave_hov ? b_glass_hi.get() : b_glass.get());
            ctx.DrawRoundedRectangle(wave_rr, wave_hov ? b_border_hi.get() : b_border.get(), 1.0f);

            draw_text(ctx, *dw, ui.fmt_cache,
                      ui.wave_turbo ? L"Real-time Direct2D Signal (Turbo Mode · click to slow)"
                                    : L"Real-time Direct2D Signal (click card for Turbo)",
                      ::D2D1::RectF(cx + 18.0f, cur_y + 12.0f, cx + cw - 18.0f, cur_y + 34.0f),
                      b_muted.get(), 12.0f, DWRITE_FONT_WEIGHT_MEDIUM);

            if (auto* factory = self.d2d_factory()) {
                com_ptr<::ID2D1PathGeometry> line_geo;
                com_ptr<::ID2D1PathGeometry> fill_geo;
                if (SUCCEEDED(factory->CreatePathGeometry(line_geo.put())) &&
                    SUCCEEDED(factory->CreatePathGeometry(fill_geo.put()))) {
                    com_ptr<::ID2D1GeometrySink> line_sink;
                    com_ptr<::ID2D1GeometrySink> fill_sink;
                    if (SUCCEEDED(line_geo->Open(line_sink.put())) &&
                        SUCCEEDED(fill_geo->Open(fill_sink.put()))) {
                        const float left_x  = cx + 20.0f;
                        const float right_x = cx + cw - 20.0f;
                        const float base_y  = cur_y + wave_h - 18.0f;
                        const float mid_y   = cur_y + 42.0f + (wave_h - 66.0f) * 0.5f;
                        const float amp     = (wave_h - 78.0f) * 0.36f;
                        const float speed   = ui.wave_turbo ? 4.8f : 1.9f;
                        const float freq_k  = 1.0f + static_cast<float>(ui.active_tab) * 0.65f;

                        constexpr int kSteps = 80;
                        auto sample_pt = [&](int i) {
                            float u = static_cast<float>(i) / static_cast<float>(kSteps);
                            float x = left_x + u * (right_x - left_x);
                            float env = std::sin(u * kPi);
                            float y = mid_y
                                    - std::sin(u * 4.0f * kPi * freq_k - t * speed) * amp * env
                                    - std::cos(u * 7.0f * kPi + t * speed * 0.6f) * (amp * 0.35f) * env;
                            return ::D2D1::Point2F(x, y);
                        };

                        ::D2D1_POINT_2F p0 = sample_pt(0);
                        line_sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
                        fill_sink->BeginFigure(::D2D1::Point2F(left_x, base_y), D2D1_FIGURE_BEGIN_FILLED);
                        fill_sink->AddLine(p0);
                        for (int i = 1; i <= kSteps; ++i) {
                            ::D2D1_POINT_2F p = sample_pt(i);
                            line_sink->AddLine(p);
                            fill_sink->AddLine(p);
                        }
                        fill_sink->AddLine(::D2D1::Point2F(right_x, base_y));
                        line_sink->EndFigure(D2D1_FIGURE_END_OPEN);
                        fill_sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                        line_sink->Close();
                        fill_sink->Close();

                        const ::D2D1_GRADIENT_STOP fstops[] = {
                            { 0.0f, ::D2D1::ColorF(0.32f, 0.72f, 1.00f, 0.30f) },
                            { 1.0f, ::D2D1::ColorF(0.64f, 0.44f, 1.00f, 0.00f) }
                        };
                        com_ptr<::ID2D1GradientStopCollection> fcol;
                        com_ptr<::ID2D1LinearGradientBrush> fbrush;
                        if (SUCCEEDED(ctx.CreateGradientStopCollection(fstops, 2, fcol.put())) &&
                            SUCCEEDED(ctx.CreateLinearGradientBrush(
                                ::D2D1::LinearGradientBrushProperties(::D2D1::Point2F(left_x, cur_y + 40.0f), ::D2D1::Point2F(left_x, base_y)),
                                fcol.get(), fbrush.put()))) {
                            ctx.FillGeometry(fill_geo.get(), fbrush.get());
                        }

                        const ::D2D1_GRADIENT_STOP sstops[] = {
                            { 0.0f, ::D2D1::ColorF(0.24f, 0.88f, 0.62f, 0.95f) },
                            { 0.5f, ::D2D1::ColorF(0.32f, 0.72f, 1.00f, 1.00f) },
                            { 1.0f, ::D2D1::ColorF(0.68f, 0.46f, 1.00f, 0.95f) }
                        };
                        com_ptr<::ID2D1GradientStopCollection> scol;
                        com_ptr<::ID2D1LinearGradientBrush> sbrush;
                        if (SUCCEEDED(ctx.CreateGradientStopCollection(sstops, 3, scol.put())) &&
                            SUCCEEDED(ctx.CreateLinearGradientBrush(
                                ::D2D1::LinearGradientBrushProperties(::D2D1::Point2F(left_x, mid_y), ::D2D1::Point2F(right_x, mid_y)),
                                scol.get(), sbrush.put()))) {
                            ctx.DrawGeometry(line_geo.get(), sbrush.get(), 2.5f);
                        }
                    }
                }
            }

            const float bar_y = cur_y + wave_h + 16.0f;
            ::D2D1_RECT_F bar_r = ::D2D1::RectF(cx, bar_y, cx + cw, bar_y + 56.0f);
            ctx.FillRoundedRectangle(::D2D1::RoundedRect(bar_r, 14.0f, 14.0f), b_glass.get());
            ctx.DrawRoundedRectangle(::D2D1::RoundedRect(bar_r, 14.0f, 14.0f), b_border.get(), 1.0f);

            ui.toggle_rect = ::D2D1::RectF(cx + 18.0f, bar_y + 15.0f, cx + 66.0f, bar_y + 41.0f);
            auto b_track = make_brush(::D2D1::ColorF(
                lerp(0.25f, 0.28f, ui.toggle_anim),
                lerp(0.28f, 0.68f, ui.toggle_anim),
                lerp(0.34f, 1.00f, ui.toggle_anim),
                0.95f
            ));
            ctx.FillRoundedRectangle(::D2D1::RoundedRect(ui.toggle_rect, 13.0f, 13.0f), b_track.get());
            const float knob_x = lerp(ui.toggle_rect.left + 13.0f, ui.toggle_rect.right - 13.0f, ui.toggle_anim);
            ctx.FillEllipse(::D2D1::Ellipse(::D2D1::Point2F(knob_x, bar_y + 28.0f), 9.5f, 9.5f), b_text.get());

            draw_text(ctx, *dw, ui.fmt_cache, L"Aurora Spotlight",
                      ::D2D1::RectF(cx + 78.0f, bar_y, cx + 250.0f, bar_y + 56.0f),
                      b_text.get(), 13.5f, DWRITE_FONT_WEIGHT_MEDIUM);

            ui.cta_rect = ::D2D1::RectF(cx + cw - 156.0f, bar_y + 10.0f, cx + cw - 14.0f, bar_y + 46.0f);
            const bool cta_hov = pt_in_rect(mx, my, ui.cta_rect);
            const ::D2D1_GRADIENT_STOP btn_stops[] = {
                { 0.0f, cta_hov ? ::D2D1::ColorF(0.38f, 0.78f, 1.00f, 1.0f) : ::D2D1::ColorF(0.26f, 0.64f, 0.98f, 1.0f) },
                { 1.0f, cta_hov ? ::D2D1::ColorF(0.70f, 0.48f, 1.00f, 1.0f) : ::D2D1::ColorF(0.56f, 0.36f, 0.96f, 1.0f) }
            };
            com_ptr<::ID2D1GradientStopCollection> bcol;
            com_ptr<::ID2D1LinearGradientBrush> bgrad;
            if (SUCCEEDED(ctx.CreateGradientStopCollection(btn_stops, 2, bcol.put())) &&
                SUCCEEDED(ctx.CreateLinearGradientBrush(
                    ::D2D1::LinearGradientBrushProperties(::D2D1::Point2F(ui.cta_rect.left, ui.cta_rect.top), ::D2D1::Point2F(ui.cta_rect.right, ui.cta_rect.bottom)),
                    bcol.get(), bgrad.put()))) {
                ctx.FillRoundedRectangle(::D2D1::RoundedRect(ui.cta_rect, 10.0f, 10.0f), bgrad.get());
            }
            draw_text(ctx, *dw, ui.fmt_cache, L"Trigger Pulse", ui.cta_rect, b_text.get(), 13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);

            if (ui.ripple_alpha > 0.01f) {
                auto b_rip = make_brush(::D2D1::ColorF(0.45f, 0.82f, 1.0f, ui.ripple_alpha));
                ctx.DrawEllipse(::D2D1::Ellipse(::D2D1::Point2F(ui.ripple_x, ui.ripple_y), ui.ripple_radius, ui.ripple_radius), b_rip.get(), 2.0f);
            }
        } }
    };

    if (!win32pp::create(app)) {
        return 1;
    }

    app.show(cmd_show);
    app.update();

    ::LARGE_INTEGER freq{};
    ::LARGE_INTEGER start{};
    ::LARGE_INTEGER prev{};
    ::QueryPerformanceFrequency(&freq);
    ::QueryPerformanceCounter(&start);
    prev = start;

    return run_render_loop([&] {
        if (!app.is_valid() || ::IsIconic(app.hwnd())) {
            ::WaitMessage();
            ::QueryPerformanceCounter(&prev);
            return;
        }

        ::LARGE_INTEGER now{};
        ::QueryPerformanceCounter(&now);
        float dt = static_cast<float>(now.QuadPart - prev.QuadPart) / static_cast<float>(freq.QuadPart);
        prev     = now;

        ui.dt_sec      = dt;
        ui.elapsed_sec = static_cast<float>(now.QuadPart - start.QuadPart) / static_cast<float>(freq.QuadPart);
        if (dt > 0.0001f) {
            ui.smooth_fps = lerp(ui.smooth_fps, 1.0f / dt, 0.1f);
        }

        (void)app.draw_now(1);
    });
}
