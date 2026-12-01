#include "about_window.hpp"

#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <string>
#include <string_view>

#include "d2d_paint.hpp"
#include "window_proc.hpp"

namespace segah {
namespace {

constexpr wchar_t kAboutClass[] = L"SegahAboutWindow";
constexpr UINT_PTR kAnimationTimerId = 1;
constexpr UINT_PTR kCopyTimerId = 2;
constexpr UINT kCopyFeedbackMs = 1600;

constexpr wchar_t kCardNumber[] = L"6219861914432272";
constexpr wchar_t kCardDisplay[] = L"۶۲۱۹ ۸۶۱۹ ۱۴۴۳ ۲۲۷۲";
constexpr wchar_t kTimeIrLabel[] = L"time.ir";
constexpr wchar_t kTimeIrUrl[] = L"https://www.time.ir";
constexpr wchar_t kAuthorName[] = L"سیدایوب کوکبی";
constexpr wchar_t kAuthorUrl[] = L"https://x.com/ayub_kokabi";

constexpr wchar_t kTitle[] = L"About Umi Calendar";
constexpr wchar_t kSubtitle[] =
    L"تاریخ خورشیدی، قمری، میلادی به همراه مناسبت‌ها و "
    L"تعطیلات";
constexpr wchar_t kThanksHeading[] = L"با سپاس از:";
constexpr wchar_t kThanksFont[] = L"زنده یاد صابر راستی کردار برای فونت زیبای وزیرمتن";
constexpr wchar_t kThanksCalendar[] = L"سایت time.ir برای ارائه خدمات تقویم و زمان";
constexpr wchar_t kSupportTitle[] = L"Support Umi Calendar";
constexpr wchar_t kSupportBody[] =
    L"اگر مایل بودید می‌توانید از این پروژه "
    L"با شماره کارت زیر حمایت کنید:";
constexpr wchar_t kHeartLine[] = L"ساخته شده با عشق";
constexpr wchar_t kAuthorLine[] = L"سیدایوب کوکبی";

}  // namespace

AboutWindow::~AboutWindow() {
    Destroy();
}

bool AboutWindow::Create(GraphicsDevice& device, HINSTANCE instance) {
    if (window_ != nullptr) {
        return true;
    }
    device_ = &device;
    instance_ = instance;

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kAboutClass;

    if (RegisterClassExW(&windowClass) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        Destroy();
        return false;
    }
    classRegistered_ = true;

    window_ =
        CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kAboutClass,
                        L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
    if (window_ == nullptr || !surface_.Initialize(device) || !surface_.BindWindow(window_)) {
        Destroy();
        return false;
    }
    motion_.Attach(device.CompositionDevice(), surface_.Visual(), surface_.Effects());
    return true;
}

void AboutWindow::Destroy() {
    if (window_ != nullptr) {
        KillTimer(window_, kAnimationTimerId);
        KillTimer(window_, kCopyTimerId);
    }
    if (window_ != nullptr && (IsWindow(window_) != 0)) {
        DestroyWindow(window_);
    }
    window_ = nullptr;
    surface_.Shutdown();
    motion_.Attach(nullptr, nullptr, nullptr);
    if (classRegistered_ && instance_ != nullptr) {
        UnregisterClassW(kAboutClass, instance_);
        classRegistered_ = false;
    }
    device_ = nullptr;
    previousForeground_ = nullptr;
    hovered_ = Target::None;
    copied_ = false;
}

bool AboutWindow::Render() {
    ID2D1DeviceContext* const context = surface_.Context();
    ID2D1Factory1 const* const d2dFactory = device_->D2DFactory();
    IDWriteFactory5* const dwriteFactory = device_->TextFactory();
    if (context == nullptr || d2dFactory == nullptr || dwriteFactory == nullptr) {
        return false;
    }
    scale_ = static_cast<float>(dpi_) / 96.0F;
    const float s = scale_;
    const int margin = std::max(6, static_cast<int>(std::lround(10.0F * s)));
    const int extraBottom = std::max(6, static_cast<int>(std::lround(14.0F * s)));
    const int padding = std::max(16, static_cast<int>(std::lround(22.0F * s)));
    // The page breathes more above the title and below its last line than it
    // does at the sides, so the card no longer reads as vertically cramped.
    const int verticalPadding = std::max(20, static_cast<int>(std::lround(34.0F * s)));
    const int bodyWidth = std::max(310, static_cast<int>(std::lround(376.0F * s)));
    const int contentWidth = bodyWidth - (padding * 2);
    const int radius = std::max(10, static_cast<int>(std::lround(16.0F * s)));

    const auto titleFormat = device_->CreateTextFormat(19.0F * s, DWRITE_TEXT_ALIGNMENT_LEADING,
                                                       DWRITE_READING_DIRECTION_RIGHT_TO_LEFT,
                                                       DWRITE_WORD_WRAPPING_NO_WRAP);
    const auto subtitleFormat = device_->CreateTextFormat(12.0F * s, DWRITE_TEXT_ALIGNMENT_LEADING,
                                                          DWRITE_READING_DIRECTION_RIGHT_TO_LEFT,
                                                          DWRITE_WORD_WRAPPING_WRAP);
    const auto headingFormat = device_->CreateTextFormat(13.5F * s, DWRITE_TEXT_ALIGNMENT_LEADING,
                                                         DWRITE_READING_DIRECTION_RIGHT_TO_LEFT,
                                                         DWRITE_WORD_WRAPPING_NO_WRAP);
    const auto bodyFormat = device_->CreateTextFormat(12.0F * s, DWRITE_TEXT_ALIGNMENT_LEADING,
                                                      DWRITE_READING_DIRECTION_RIGHT_TO_LEFT,
                                                      DWRITE_WORD_WRAPPING_WRAP);
    const auto cardFormat = device_->CreateTextFormat(17.0F * s, DWRITE_TEXT_ALIGNMENT_LEADING,
                                                      DWRITE_READING_DIRECTION_LEFT_TO_RIGHT,
                                                      DWRITE_WORD_WRAPPING_NO_WRAP);
    const auto footerFormat = device_->CreateTextFormat(11.5F * s, DWRITE_TEXT_ALIGNMENT_CENTER,
                                                        DWRITE_READING_DIRECTION_RIGHT_TO_LEFT,
                                                        DWRITE_WORD_WRAPPING_NO_WRAP);
    if (titleFormat == nullptr || subtitleFormat == nullptr || headingFormat == nullptr ||
        bodyFormat == nullptr || cardFormat == nullptr || footerFormat == nullptr) {
        return false;
    }

    const auto makeLayout = [&](const wchar_t* text, IDWriteTextFormat* format, float layoutWidth,
                                Microsoft::WRL::ComPtr<IDWriteTextLayout>& out) -> float {
        out.Reset();
        if (FAILED(dwriteFactory->CreateTextLayout(text, static_cast<UINT32>(wcslen(text)), format,
                                                   layoutWidth, 4096.0F,
                                                   out.ReleaseAndGetAddressOf())) ||
            out == nullptr) {
            return 12.0F * s;
        }
        DWRITE_TEXT_METRICS metrics{};
        if (FAILED(out->GetMetrics(&metrics))) {
            return 12.0F * s;
        }
        return std::ceil(metrics.height + 0.5F);
    };

    const float cardPad = std::round(13.0F * s);
    const float chipHeight = std::round(42.0F * s);
    const float copySize = std::round(30.0F * s);
    const float innerWidth = static_cast<float>(contentWidth) - (cardPad * 2.0F);

    Microsoft::WRL::ComPtr<IDWriteTextLayout> titleLayout;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> subtitleLayout;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> thanksHeadingLayout;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> thanksFontLayout;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> thanksCalendarLayout;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> supportTitleLayout;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> supportBodyLayout;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> cardLayout;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> heartLineLayout;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> authorLineLayout;

    const float titleWidth = static_cast<float>(contentWidth);
    const float titleHeight = makeLayout(kTitle, titleFormat.Get(), titleWidth, titleLayout);
    const float subtitleHeight =
        makeLayout(kSubtitle, subtitleFormat.Get(), titleWidth, subtitleLayout);
    const float thanksHeadingHeight = makeLayout(
        kThanksHeading, headingFormat.Get(), static_cast<float>(contentWidth), thanksHeadingLayout);
    const float thanksFontHeight = makeLayout(kThanksFont, bodyFormat.Get(),
                                              static_cast<float>(contentWidth), thanksFontLayout);
    const float thanksCalendarHeight = makeLayout(
        kThanksCalendar, bodyFormat.Get(), static_cast<float>(contentWidth), thanksCalendarLayout);
    const float supportTitleHeight =
        makeLayout(kSupportTitle, headingFormat.Get(), innerWidth, supportTitleLayout);
    const float supportBodyHeight =
        makeLayout(kSupportBody, bodyFormat.Get(), innerWidth, supportBodyLayout);
    const float heartLineHeight = makeLayout(kHeartLine, footerFormat.Get(),
                                             static_cast<float>(contentWidth), heartLineLayout);
    const float authorLineHeight = makeLayout(kAuthorLine, footerFormat.Get(),
                                              static_cast<float>(contentWidth), authorLineLayout);

    const float cardHeight = (cardPad * 2.0F) + supportTitleHeight + (3.0F * s) +
                             supportBodyHeight + (9.0F * s) + chipHeight;

    // Only the about content is laid out: the dates and events belong to the
    // calendar popover, so clicking About never shows them again.
    float contentHeight = titleHeight + (4.0F * s) + subtitleHeight;
    contentHeight += (16.0F * s) + 1.0F + (16.0F * s);
    contentHeight +=
        thanksHeadingHeight + (4.0F * s) + thanksFontHeight + (4.0F * s) + thanksCalendarHeight;
    contentHeight += (16.0F * s) + 1.0F + (16.0F * s);
    contentHeight += cardHeight;
    contentHeight += 16.0F * s;
    contentHeight += heartLineHeight + (2.0F * s) + authorLineHeight;
    const int bodyHeight =
        static_cast<int>(std::lround(contentHeight + (static_cast<float>(verticalPadding) * 2.0F)));

    bodyLeft_ = margin;
    bodyTop_ = margin;
    bodyWidth_ = bodyWidth;
    bodyHeight_ = bodyHeight;
    radius_ = static_cast<float>(radius);

    const int windowWidth = bodyWidth + (margin * 2);
    const int windowHeight = bodyHeight + margin + extraBottom;
    const int gap = std::max(6, static_cast<int>(std::lround(10.0F * s)));
    const int anchorCenter = (anchor_.left + anchor_.right) / 2;
    int windowX = anchorCenter - (windowWidth / 2);
    const int minimumX = static_cast<int>(monitor_.left) + 4;
    const int maximumX = std::max(minimumX, static_cast<int>(monitor_.right) - windowWidth - 4);
    windowX = std::clamp(windowX, minimumX, maximumX);
    int windowY = anchor_.top - gap - bodyHeight - margin;
    windowY = std::max<LONG>(windowY, monitor_.top + 4);
    if (windowY + windowHeight > monitor_.bottom - 4) {
        windowY = std::max(monitor_.top + 4, monitor_.bottom - 4 - windowHeight);
    }

    SetWindowPos(window_, HWND_TOPMOST, windowX, windowY, windowWidth, windowHeight,
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    if (!surface_.EnsureSurface(windowWidth, windowHeight)) {
        return false;
    }

    context->BeginDraw();
    context->SetTransform(D2D1::Matrix3x2F::Identity());
    context->Clear(D2D1::ColorF(0.0F, 0.0F, 0.0F, 0.0F));

    const D2D1_RECT_F bodyRect = D2D1::RectF(
        static_cast<float>(bodyLeft_), static_cast<float>(bodyTop_),
        static_cast<float>(bodyLeft_ + bodyWidth_), static_cast<float>(bodyTop_ + bodyHeight_));
    const D2D1_ROUNDED_RECT bodyShape = D2D1::RoundedRect(bodyRect, radius_, radius_);

    const ThemePalette palette = MakeThemePalette(theme_);
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> bodyGradient;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> bodySolid;
    if (theme_.glass) {
        if (FAILED(context->CreateSolidColorBrush(palette.glassTint,
                                                  bodySolid.ReleaseAndGetAddressOf()))) {
            context->EndDraw();
            return false;
        }
    } else if (theme_.dark) {
        if (FAILED(context->CreateSolidColorBrush(palette.darkBody,
                                                  bodySolid.ReleaseAndGetAddressOf()))) {
            context->EndDraw();
            return false;
        }
    } else {
        bodyGradient = CreateCardBrush(context, bodyRect);
        if (bodyGradient == nullptr) {
            context->EndDraw();
            return false;
        }
    }

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> borderBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> textBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> mutedBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> linkBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> linkHoverBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> separatorBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> chipBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> chipBorderBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> heartBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> checkBrush;
    if (FAILED(context->CreateSolidColorBrush(palette.border,
                                              borderBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.text,
                                              textBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.muted,
                                              mutedBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.link,
                                              linkBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.holiday,
                                              linkHoverBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.separator,
                                              separatorBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.chip,
                                              chipBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.chipBorder,
                                              chipBorderBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.holiday,
                                              heartBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.check,
                                              checkBrush.ReleaseAndGetAddressOf()))) {
        context->EndDraw();
        return false;
    }

    context->FillRoundedRectangle(
        bodyShape, theme_.glass || theme_.dark ? static_cast<ID2D1Brush*>(bodySolid.Get())
                                              : bodyGradient.Get());
    if (theme_.glass) {
        const D2D1_GRADIENT_STOP sheenStops[2] = {
            {0.0F, palette.glassSheen},
            {0.55F, Color(255, 255, 255, 0.0F)},
        };
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> sheenStopsCollection;
        Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> sheenBrush;
        if (SUCCEEDED(context->CreateGradientStopCollection(
                sheenStops, 2, D2D1_GAMMA_1_0, D2D1_EXTEND_MODE_CLAMP,
                sheenStopsCollection.ReleaseAndGetAddressOf())) &&
            SUCCEEDED(context->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(bodyRect.left, bodyRect.top),
                                                    D2D1::Point2F(bodyRect.left, bodyRect.bottom)),
                sheenStopsCollection.Get(), sheenBrush.ReleaseAndGetAddressOf()))) {
            context->FillRoundedRectangle(bodyShape, sheenBrush.Get());
        }
    }
    context->DrawRoundedRectangle(bodyShape, borderBrush.Get(), 1.0F);

    const float left = static_cast<float>(bodyLeft_ + padding);
    const float right = static_cast<float>(bodyLeft_ + bodyWidth_ - padding);
    float y = static_cast<float>(bodyTop_ + verticalPadding);

    context->DrawTextLayout(D2D1::Point2F(left, y), titleLayout.Get(), textBrush.Get(),
                            D2D1_DRAW_TEXT_OPTIONS_NONE);
    y += titleHeight + (4.0F * s);
    context->DrawTextLayout(D2D1::Point2F(left, y), subtitleLayout.Get(), mutedBrush.Get(),
                            D2D1_DRAW_TEXT_OPTIONS_NONE);
    y += subtitleHeight + (16.0F * s);
    context->DrawLine(D2D1::Point2F(left, y), D2D1::Point2F(right, y), separatorBrush.Get(), 1.0F);
    y += 1.0F + (16.0F * s);

    context->DrawTextLayout(D2D1::Point2F(left, y), thanksHeadingLayout.Get(), textBrush.Get(),
                            D2D1_DRAW_TEXT_OPTIONS_NONE);
    y += thanksHeadingHeight + (4.0F * s);
    context->DrawTextLayout(D2D1::Point2F(left, y), thanksFontLayout.Get(), mutedBrush.Get(),
                            D2D1_DRAW_TEXT_OPTIONS_NONE);
    y += thanksFontHeight + (4.0F * s);

    timeIrRect_ = {};
    const size_t timeIrStart = std::wstring_view(kThanksCalendar).find(kTimeIrLabel);
    if (timeIrStart != std::wstring_view::npos) {
        ID2D1SolidColorBrush* const timeIrBrush =
            hovered_ == Target::TimeIr ? linkHoverBrush.Get() : linkBrush.Get();
        thanksCalendarLayout->SetDrawingEffect(timeIrBrush,
                                               DWRITE_TEXT_RANGE{
                                                   static_cast<UINT32>(timeIrStart),
                                                   static_cast<UINT32>(std::size(kTimeIrLabel) - 1),
                                               });
        DWRITE_HIT_TEST_METRICS hit{};
        UINT32 actual = 0;
        if (SUCCEEDED(thanksCalendarLayout->HitTestTextRange(
                static_cast<UINT32>(timeIrStart), static_cast<UINT32>(std::size(kTimeIrLabel) - 1),
                0.0F, 0.0F, &hit, 1, &actual)) &&
            actual > 0) {
            timeIrRect_.left = static_cast<LONG>(left + hit.left);
            timeIrRect_.top = static_cast<LONG>(y + hit.top);
            timeIrRect_.right = static_cast<LONG>(left + hit.left + hit.width);
            timeIrRect_.bottom = static_cast<LONG>(y + hit.top + hit.height);
        }
    }
    context->DrawTextLayout(D2D1::Point2F(left, y), thanksCalendarLayout.Get(), mutedBrush.Get(),
                            D2D1_DRAW_TEXT_OPTIONS_NONE);
    y += thanksCalendarHeight + (16.0F * s);
    context->DrawLine(D2D1::Point2F(left, y), D2D1::Point2F(right, y), separatorBrush.Get(), 1.0F);
    y += 1.0F + (16.0F * s);

    const D2D1_ROUNDED_RECT cardShape =
        D2D1::RoundedRect(D2D1::RectF(left, y, right, y + cardHeight), 12.0F * s, 12.0F * s);
    context->FillRoundedRectangle(cardShape, chipBrush.Get());
    context->DrawRoundedRectangle(cardShape, chipBorderBrush.Get(), 1.0F);

    float cardY = y + cardPad;
    context->DrawTextLayout(D2D1::Point2F(left + cardPad, cardY), supportTitleLayout.Get(),
                            textBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
    cardY += supportTitleHeight + (3.0F * s);
    context->DrawTextLayout(D2D1::Point2F(left + cardPad, cardY), supportBodyLayout.Get(),
                            mutedBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
    cardY += supportBodyHeight + (9.0F * s);

    const float chipLeft = left + cardPad;
    const float chipRight = right - cardPad;
    const D2D1_ROUNDED_RECT chipShape = D2D1::RoundedRect(
        D2D1::RectF(chipLeft, cardY, chipRight, cardY + chipHeight), 9.0F * s, 9.0F * s);
    context->FillRoundedRectangle(chipShape, chipBrush.Get());
    context->DrawRoundedRectangle(chipShape, chipBorderBrush.Get(), 1.0F);

    // The number reads left to right in Persian digits and the soft copy button
    // sits on the right, mirroring the earlier arrangement.
    copyRect_.right = static_cast<LONG>(chipRight - (8.0F * s));
    copyRect_.left = static_cast<LONG>(static_cast<float>(copyRect_.right) - copySize);
    copyRect_.top = static_cast<LONG>(cardY + ((chipHeight - copySize) / 2.0F));
    copyRect_.bottom = static_cast<LONG>(static_cast<float>(copyRect_.top) + copySize);

    const float numberLeft = chipLeft + (12.0F * s);
    const float numberRight = static_cast<float>(copyRect_.left) - (10.0F * s);
    const float cardTextHeight = makeLayout(kCardDisplay, cardFormat.Get(),
                                            std::max(1.0F, numberRight - numberLeft), cardLayout);
    context->DrawTextLayout(
        D2D1::Point2F(numberLeft, cardY + ((chipHeight - cardTextHeight) / 2.0F)), cardLayout.Get(),
        textBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);

    const D2D1_POINT_2F copyCenter = D2D1::Point2F(
        (static_cast<float>(copyRect_.left) + static_cast<float>(copyRect_.right)) / 2.0F,
        (static_cast<float>(copyRect_.top) + static_cast<float>(copyRect_.bottom)) / 2.0F);
    if (copied_) {
        const float check = 4.5F * s;
        context->DrawLine(
            D2D1::Point2F(copyCenter.x - check, copyCenter.y),
            D2D1::Point2F(copyCenter.x - (check * 0.2F), copyCenter.y + (check * 0.8F)),
            checkBrush.Get(), 2.0F * s);
        context->DrawLine(
            D2D1::Point2F(copyCenter.x - (check * 0.2F), copyCenter.y + (check * 0.8F)),
            D2D1::Point2F(copyCenter.x + check, copyCenter.y - (check * 0.7F)), checkBrush.Get(),
            2.0F * s);
    } else {
        ID2D1SolidColorBrush* const iconBrush =
            hovered_ == Target::Copy ? linkHoverBrush.Get() : mutedBrush.Get();
        const float icon = 5.0F * s;
        const D2D1_ROUNDED_RECT back = D2D1::RoundedRect(
            D2D1::RectF(copyCenter.x - icon, copyCenter.y - icon, copyCenter.x + (icon * 0.55F),
                        copyCenter.y + (icon * 0.55F)),
            2.0F * s, 2.0F * s);
        const D2D1_ROUNDED_RECT front = D2D1::RoundedRect(
            D2D1::RectF(copyCenter.x - (icon * 0.55F), copyCenter.y - (icon * 0.55F),
                        copyCenter.x + icon, copyCenter.y + icon),
            2.0F * s, 2.0F * s);
        context->DrawRoundedRectangle(back, iconBrush, 1.4F * s);
        context->FillRoundedRectangle(front, chipBrush.Get());
        context->DrawRoundedRectangle(front, iconBrush, 1.4F * s);
    }

    y += cardHeight + (16.0F * s);

    DWRITE_TEXT_METRICS heartMetrics{};
    const bool hasHeartMetrics =
        heartLineLayout != nullptr && SUCCEEDED(heartLineLayout->GetMetrics(&heartMetrics));
    const float heartLineWidth = hasHeartMetrics ? heartMetrics.width : 0.0F;
    const float heartSize = 11.0F * s;
    const float heartY = y + (heartLineHeight / 2.0F);
    context->DrawTextLayout(D2D1::Point2F(left, y), heartLineLayout.Get(), mutedBrush.Get(),
                            D2D1_DRAW_TEXT_OPTIONS_NONE);
    if (heartLineWidth > 0.0F) {
        const float heartX =
            ((left + right) / 2.0F) - (heartLineWidth / 2.0F) - (5.0F * s) - heartSize;
        DrawHeart(D2D1::Point2F(heartX + (heartSize / 2.0F), heartY), heartSize, heartBrush.Get());
    }
    y += heartLineHeight + (2.0F * s);

    authorRect_ = {};
    const size_t authorStart = std::wstring_view(kAuthorLine).find(kAuthorName);
    if (authorStart != std::wstring_view::npos) {
        ID2D1SolidColorBrush* const authorBrush =
            hovered_ == Target::Author ? linkHoverBrush.Get() : linkBrush.Get();
        authorLineLayout->SetDrawingEffect(authorBrush,
                                           DWRITE_TEXT_RANGE{
                                               static_cast<UINT32>(authorStart),
                                               static_cast<UINT32>(std::size(kAuthorName) - 1),
                                           });
        DWRITE_HIT_TEST_METRICS hit{};
        UINT32 actual = 0;
        if (SUCCEEDED(authorLineLayout->HitTestTextRange(
                static_cast<UINT32>(authorStart), static_cast<UINT32>(std::size(kAuthorName) - 1),
                0.0F, 0.0F, &hit, 1, &actual)) &&
            actual > 0) {
            authorRect_.left = static_cast<LONG>(left + hit.left);
            authorRect_.top = static_cast<LONG>(y + hit.top);
            authorRect_.right = static_cast<LONG>(left + hit.left + hit.width);
            authorRect_.bottom = static_cast<LONG>(y + hit.top + hit.height);
        }
    }
    context->DrawTextLayout(D2D1::Point2F(left, y), authorLineLayout.Get(), mutedBrush.Get(),
                            D2D1_DRAW_TEXT_OPTIONS_NONE);

    const HRESULT drawResult = context->EndDraw();
    if (FAILED(drawResult)) {
        return false;
    }
    return surface_.Present();
}

void AboutWindow::DrawHeart(D2D1_POINT_2F center, float size, ID2D1Brush* brush) {
    ID2D1Factory1* const d2dFactory = device_->D2DFactory();
    ID2D1DeviceContext* const context = surface_.Context();
    if (d2dFactory == nullptr || context == nullptr || brush == nullptr) {
        return;
    }
    const float half = size * 0.5F;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> geometry;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(d2dFactory->CreatePathGeometry(geometry.ReleaseAndGetAddressOf())) ||
        FAILED(geometry->Open(sink.ReleaseAndGetAddressOf()))) {
        return;
    }
    sink->BeginFigure(D2D1::Point2F(center.x, center.y + (half * 0.95F)), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine(D2D1::Point2F(center.x - half, center.y - (half * 0.12F)));
    sink->AddLine(D2D1::Point2F(center.x + half, center.y - (half * 0.12F)));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (FAILED(sink->Close())) {
        return;
    }
    context->FillGeometry(geometry.Get(), brush);
    const float lobeRadius = half * 0.53F;
    context->FillEllipse(
        D2D1::Ellipse(D2D1::Point2F(center.x - (half * 0.47F), center.y - (half * 0.38F)),
                      lobeRadius, lobeRadius),
        brush);
    context->FillEllipse(
        D2D1::Ellipse(D2D1::Point2F(center.x + (half * 0.47F), center.y - (half * 0.38F)),
                      lobeRadius, lobeRadius),
        brush);
}

AboutWindow::Target AboutWindow::HitTest(POINT screenPoint) const {
    if (window_ == nullptr) {
        return Target::None;
    }
    POINT point = screenPoint;
    if (ScreenToClient(window_, &point) == 0) {
        return Target::None;
    }
    if (PtInRect(&copyRect_, point) != 0) {
        return Target::Copy;
    }
    if (PtInRect(&timeIrRect_, point) != 0) {
        return Target::TimeIr;
    }
    if (PtInRect(&authorRect_, point) != 0) {
        return Target::Author;
    }
    return Target::None;
}

void AboutWindow::UpdateHover(POINT screenPoint) {
    const Target target = HitTest(screenPoint);
    if (target != hovered_) {
        hovered_ = target;
        Render();
        motion_.ApplyFrame(motion_.alpha(), 0);
    }
    const bool link =
        target == Target::Copy || target == Target::TimeIr || target == Target::Author;
    SetCursor(LoadCursorW(nullptr, link ? IDC_HAND : IDC_ARROW));
}

void AboutWindow::CopyCardNumber() {
    if (window_ == nullptr) {
        return;
    }
    const size_t bytes = std::size(kCardNumber) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (memory == nullptr) {
        return;
    }
    void* data = GlobalLock(memory);
    if (data == nullptr) {
        GlobalFree(memory);
        return;
    }
    std::memcpy(data, kCardNumber, bytes);
    GlobalUnlock(memory);
    if (OpenClipboard(window_) == 0) {
        GlobalFree(memory);
        return;
    }
    EmptyClipboard();
    if (SetClipboardData(CF_UNICODETEXT, memory) == nullptr) {
        GlobalFree(memory);
    }
    CloseClipboard();

    copied_ = true;
    copiedUntil_ = GetTickCount64() + kCopyFeedbackMs;
    SetTimer(window_, kCopyTimerId, 100, nullptr);
    Render();
    motion_.ApplyFrame(motion_.alpha(), 0);
}

void AboutWindow::OnCopyTimer() {
    if (window_ == nullptr) {
        return;
    }
    if (GetTickCount64() < copiedUntil_) {
        return;
    }
    KillTimer(window_, kCopyTimerId);
    if (!copied_) {
        return;
    }
    copied_ = false;
    Render();
    motion_.ApplyFrame(motion_.alpha(), 0);
}

LRESULT CALLBACK AboutWindow::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    return WindowProcDispatch<AboutWindow>(window, message, wParam, lParam,
                                           &AboutWindow::HandleMessage);
}

LRESULT AboutWindow::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_MOUSEACTIVATE:
            return MA_ACTIVATE;
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) {
                // Another window is taking over: never pull the focus back.
                Hide(false);
            }
            return 0;
        case WM_MOUSEMOVE: {
            POINT point{};
            GetCursorPos(&point);
            UpdateHover(point);
            return 0;
        }
        case WM_SETCURSOR:
            return TRUE;
        case WM_LBUTTONDOWN: {
            POINT point{};
            GetCursorPos(&point);
            switch (HitTest(point)) {
                case Target::Copy:
                    CopyCardNumber();
                    break;
                case Target::TimeIr:
                    ShellExecuteW(nullptr, L"open", kTimeIrUrl, nullptr, nullptr, SW_SHOWNORMAL);
                    break;
                case Target::Author:
                    ShellExecuteW(nullptr, L"open", kAuthorUrl, nullptr, nullptr, SW_SHOWNORMAL);
                    break;
                default:
                    break;
            }
            return 0;
        }
        case WM_LBUTTONUP:
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                Hide();
            }
            return 0;
        case WM_TIMER:
            if (wParam == kAnimationTimerId) {
                Animate();
                return 0;
            }
            if (wParam == kCopyTimerId) {
                OnCopyTimer();
                return 0;
            }
            break;
        case WM_NCHITTEST:
        case WM_ERASEBKGND:
            return HTCLIENT;
        case WM_PAINT:
            ValidateRect(window, nullptr);
            return 0;
        case WM_DESTROY:
            KillTimer(window, kAnimationTimerId);
            KillTimer(window, kCopyTimerId);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

bool AboutWindow::Show(HWND owner, const RECT& anchor, const RECT& monitor, UINT dpi) {
    if (window_ == nullptr) {
        return false;
    }
    owner_ = owner;
    anchor_ = anchor;
    monitor_ = monitor;
    dpi_ = dpi;
    hovered_ = Target::None;
    copied_ = false;
    KillTimer(window_, kCopyTimerId);

    SetWindowLongPtrW(window_, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
    if (!Render()) {
        return false;
    }

    previousForeground_ = GetForegroundWindow();
    motion_.BeginShow(slideDistance_, 1, 170.0);
    SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    ShowWindow(window_, SW_SHOW);
    SetForegroundWindow(window_);
    StartAnimationTimer();
    return true;
}

void AboutWindow::Hide(bool restoreFocus) {
    if (!motion_.IsVisible()) {
        return;
    }
    const bool restoreForeground = restoreFocus && window_ != nullptr &&
                                   previousForeground_ != nullptr &&
                                   GetForegroundWindow() == window_ &&
                                   IsWindow(previousForeground_) != 0;
    KillTimer(window_, kCopyTimerId);
    StopAnimationTimer();
    motion_.HideNow();
    if (window_ != nullptr) {
        ShowWindow(window_, SW_HIDE);
    }
    if (restoreForeground) {
        SetForegroundWindow(previousForeground_);
    }
    previousForeground_ = nullptr;
    hovered_ = Target::None;
    copied_ = false;
}

void AboutWindow::SetTheme(const ThemeSettings& theme) {
    theme_ = theme;
    if (motion_.IsVisible()) {
        Render();
        motion_.ApplyFrame(motion_.alpha(), 0);
    }
}

void AboutWindow::EnsureTopMost() {
    if (window_ == nullptr || !motion_.IsVisible() || (IsWindowVisible(window_) == 0)) {
        return;
    }
    SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

bool AboutWindow::ScreenRect(RECT& rect) const {
    if (window_ == nullptr || (IsWindow(window_) == 0) || (IsWindowVisible(window_) == 0)) {
        return false;
    }
    return GetWindowRect(window_, &rect) != FALSE;
}

void AboutWindow::Animate() {
    if (motion_.phase() != CardMotion::Phase::Showing) {
        StopAnimationTimer();
        return;
    }
    if (motion_.Tick()) {
        StopAnimationTimer();
    }
}

void AboutWindow::StartAnimationTimer() {
    if (window_ == nullptr) {
        return;
    }
    KillTimer(window_, kAnimationTimerId);
    SetTimer(window_, kAnimationTimerId, 15, nullptr);
}

void AboutWindow::StopAnimationTimer() {
    if (window_ != nullptr) {
        KillTimer(window_, kAnimationTimerId);
    }
}

}  // namespace segah
