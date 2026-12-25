#include "win32pp/win32pp.hpp"
#include "win32pp/graphics/d2d.hpp"

#include <string>

int WINAPI wWinMain(::HINSTANCE, ::HINSTANCE, ::PWSTR, int cmd_show) {
    using namespace win32pp;

    int clicks = 0;

    win32pp::window wnd{
        window_config{
            .title  = L"win32pp - Modern Direct2D 1.1 + Win11 Mica",
            .width  = 720,
            .height = 440,
        },
        dpi_aware{},
        dwm_backdrop{ backdrop_kind::mica, theme_mode::follow_system },
        d2d_surface{},
        on<WM_LBUTTONDOWN>([&](auto& self, const message&) {
            ++clicks;
            self.set_title(L"win32pp - Clicks: " + std::to_wstring(clicks));
            self.invalidate(false);
        }),
        on_render{ [&](auto& self, ::ID2D1DeviceContext& ctx) {
            ctx.Clear(::D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

            const bool dark = self.is_dark();
            const ::D2D1_SIZE_F sz = ctx.GetSize();

            com_ptr<::ID2D1SolidColorBrush> card_brush;
            ctx.CreateSolidColorBrush(
                dark ? ::D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.08f)
                     : ::D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.55f),
                card_brush.put()
            );

            com_ptr<::ID2D1SolidColorBrush> accent_brush;
            ctx.CreateSolidColorBrush(
                dark ? ::D2D1::ColorF(0.38f, 0.80f, 1.0f, 0.85f)
                     : ::D2D1::ColorF(0.00f, 0.47f, 0.84f, 0.90f),
                accent_brush.put()
            );

            com_ptr<::ID2D1SolidColorBrush> text_brush;
            ctx.CreateSolidColorBrush(
                dark ? ::D2D1::ColorF(0.95f, 0.95f, 0.97f, 1.0f)
                     : ::D2D1::ColorF(0.10f, 0.10f, 0.12f, 1.0f),
                text_brush.put()
            );

            const ::D2D1_ROUNDED_RECT card = ::D2D1::RoundedRect(
                ::D2D1::RectF(36.0f, 36.0f, sz.width - 36.0f, sz.height - 36.0f),
                16.0f,
                16.0f
            );
            if (card_brush) {
                ctx.FillRoundedRectangle(card, card_brush.get());
            }
            if (accent_brush) {
                ctx.DrawRoundedRectangle(card, accent_brush.get(), 1.5f);
            }

            com_ptr<::IDWriteTextFormat> fmt;
            if (auto* dw = self.dwrite_factory()) {
                dw->CreateTextFormat(
                    L"Segoe UI Variable Display",
                    nullptr,
                    DWRITE_FONT_WEIGHT_SEMI_BOLD,
                    DWRITE_FONT_STYLE_NORMAL,
                    DWRITE_FONT_STRETCH_NORMAL,
                    22.0f,
                    L"en-us",
                    fmt.put()
                );
            }
            if (fmt && text_brush) {
                fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

                std::wstring text =
                    L"Hello win32pp (Direct2D 1.1 + DirectComposition + Mica)\n"
                    L"DPI: " + std::to_wstring(self.dpi()) +
                    L"  |  Clicks: " + std::to_wstring(clicks);

                ctx.DrawTextW(
                    text.c_str(),
                    static_cast<::UINT32>(text.size()),
                    fmt.get(),
                    card.rect,
                    text_brush.get()
                );
            }
        } }
    };

    return wnd.run(cmd_show);
}
