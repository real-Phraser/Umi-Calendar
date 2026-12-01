#include "tray_panel.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <iterator>

#include "app_messages.hpp"
#include "d2d_paint.hpp"
#include "theme.hpp"
#include "window_proc.hpp"

namespace segah {
namespace {

constexpr wchar_t kTrayPanelClass[] = L"UmiCalendarTrayPanel";
constexpr UINT_PTR kAnimationTimerId = 1;

constexpr wchar_t kTitleText[] = L"Umi Calendar";
constexpr wchar_t kSubtitlePersian[] = L"سه‌گاه";
constexpr wchar_t kSubtitleEnglish[] = L"Segah · v1.0.0";

constexpr wchar_t kDarkThemeLabel[] = L"Dark theme";
constexpr wchar_t kGlassThemeLabel[] = L"Glass theme";
constexpr wchar_t kEnglishLabel[] = L"English";
constexpr wchar_t kStartupLabel[] = L"Start with Windows";
constexpr wchar_t kSuppressNativeLabel[] = L"Suppress clock flyout";
constexpr wchar_t kAboutLabel[] = L"About";
constexpr wchar_t kExitLabel[] = L"Exit";

// One entry of the panel: the label the card draws and the command it sends
// back. An action closes the card first, and a destructive action colours
// itself red on hover.
struct RowSpec {
    const wchar_t* label;
    UINT command;
    bool destructive;
};

constexpr RowSpec kRows[] = {
    {kDarkThemeLabel, kTrayDarkThemeCommand, false},
    {kGlassThemeLabel, kTrayGlassThemeCommand, false},
    {kEnglishLabel, kTrayEnglishCommand, false},
    {kStartupLabel, kTrayStartupCommand, false},
    {kSuppressNativeLabel, kTraySuppressNativeCommand, false},
    {kAboutLabel, kTrayAboutCommand, false},
    {kExitLabel, kTrayExitCommand, true},
};

// The header separator sits after the five switches, the second one before
// the two actions; the row indices where each group starts and ends.
constexpr size_t kToggleCount = 5;
constexpr size_t kRowCount = std::size(kRows);

}  // namespace

TrayPanel::~TrayPanel() {
    Destroy();
}

bool TrayPanel::Create(GraphicsDevice& device, HINSTANCE instance) {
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
    windowClass.lpszClassName = kTrayPanelClass;

    if (RegisterClassExW(&windowClass) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        Destroy();
        return false;
    }
    classRegistered_ = true;

    window_ = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
                              kTrayPanelClass, L"Umi Calendar", WS_POPUP, 0, 0, 0, 0, nullptr,
                              nullptr, instance, this);
    if (window_ == nullptr || !surface_.Initialize(device) || !surface_.BindWindow(window_)) {
        Destroy();
        return false;
    }
    motion_.Attach(device.CompositionDevice(), surface_.Visual(), surface_.Effects());
    return true;
}

void TrayPanel::Destroy() {
    StopAnimationTimer();
    if (window_ != nullptr && (IsWindow(window_) != 0)) {
        DestroyWindow(window_);
    }
    window_ = nullptr;
    surface_.Shutdown();
    motion_.Attach(nullptr, nullptr, nullptr);
    if (classRegistered_ && instance_ != nullptr) {
        UnregisterClassW(kTrayPanelClass, instance_);
        classRegistered_ = false;
    }
    device_ = nullptr;
    rows_.clear();
    hoveredRow_ = -1;
    previousForeground_ = nullptr;
}

bool TrayPanel::Render() {
    if (device_ == nullptr) {
        return false;
    }
    ID2D1DeviceContext* const context = surface_.Context();
    if (context == nullptr) {
        return false;
    }

    scale_ = static_cast<float>(dpi_) / 96.0F;
    const float s = scale_;
    const int margin = std::max(4, static_cast<int>(std::lround(5.0F * s)));
    const int padding = std::max(10, static_cast<int>(std::lround(13.0F * s)));
    const int radius = std::max(9, static_cast<int>(std::lround(14.0F * s)));
    const int rowHeight = std::max(26, static_cast<int>(std::lround(34.0F * s)));
    const int rowRadius = std::max(6, static_cast<int>(std::lround(8.0F * s)));
    const int rowGap = std::max(2, static_cast<int>(std::lround(3.0F * s)));
    const int headerGap = std::max(8, static_cast<int>(std::lround(12.0F * s)));
    const int separatorGap = std::max(6, static_cast<int>(std::lround(9.0F * s)));
    const int badgeSize = std::max(24, static_cast<int>(std::lround(30.0F * s)));
    const int bodyWidth = std::max(210, static_cast<int>(std::lround(246.0F * s)));
    const int minimumBodyHeight = (padding * 2) + rowHeight;

    const float rowHeightF = static_cast<float>(rowHeight);
    const float titleHeight = 19.0F * s;
    const float subtitleHeight = 14.0F * s;
    const float headerBlock =
        std::max(static_cast<float>(badgeSize), titleHeight + subtitleHeight);

    const auto labelFormat = device_->CreateTextFormat(
        13.0F * s, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT,
        DWRITE_WORD_WRAPPING_NO_WRAP, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    const auto titleFormat = device_->CreateTextFormat(
        15.0F * s, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT,
        DWRITE_WORD_WRAPPING_NO_WRAP, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    const auto subtitleFormat = device_->CreateTextFormat(
        11.0F * s, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT,
        DWRITE_WORD_WRAPPING_NO_WRAP, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (labelFormat == nullptr || titleFormat == nullptr || subtitleFormat == nullptr) {
        return false;
    }
    titleFormat->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD);

    bodyLeft_ = margin;
    bodyTop_ = margin;
    bodyWidth_ = bodyWidth;
    radius_ = static_cast<float>(radius);

    const float left = static_cast<float>(bodyLeft_ + padding);
    const float right = static_cast<float>(bodyLeft_ + bodyWidth - padding);

    // ---- layout pass: every row rectangle is measured before anything is
    // drawn, so the body height is exactly the stack that gets painted.
    rows_.clear();
    headerSeparatorY_ = static_cast<float>(bodyTop_ + padding) + headerBlock +
                        static_cast<float>(headerGap);
    float cursor = headerSeparatorY_ + 1.0F + static_cast<float>(separatorGap);
    for (size_t index = 0; index < kToggleCount; ++index) {
        Row row;
        row.rect.left = static_cast<LONG>(left);
        row.rect.right = static_cast<LONG>(right);
        row.rect.top = static_cast<LONG>(cursor);
        row.rect.bottom = static_cast<LONG>(cursor + rowHeightF);
        row.command = kRows[index].command;
        row.kind = RowKind::Toggle;
        rows_.push_back(row);
        cursor += rowHeightF;
        if (index + 1 < kToggleCount) {
            cursor += static_cast<float>(rowGap);
        }
    }
    groupSeparatorY_ = cursor + static_cast<float>(separatorGap);
    cursor = groupSeparatorY_ + 1.0F + static_cast<float>(separatorGap);
    for (size_t index = kToggleCount; index < kRowCount; ++index) {
        Row row;
        row.rect.left = static_cast<LONG>(left);
        row.rect.right = static_cast<LONG>(right);
        row.rect.top = static_cast<LONG>(cursor);
        row.rect.bottom = static_cast<LONG>(cursor + rowHeightF);
        row.command = kRows[index].command;
        row.kind = RowKind::Action;
        row.destructive = kRows[index].destructive;
        rows_.push_back(row);
        cursor += rowHeightF;
        if (index + 1 < kRowCount) {
            cursor += static_cast<float>(rowGap);
        }
    }

    int bodyHeight =
        static_cast<int>(std::ceil(cursor + static_cast<float>(padding) -
                                   static_cast<float>(bodyTop_)));
    bodyHeight = std::max(bodyHeight, minimumBodyHeight);
    bodyHeight_ = bodyHeight;

    const int windowWidth = bodyWidth + (margin * 2);
    const int windowHeight = bodyHeight + (margin * 2);

    // ---- placement: up and to the left of the cursor, the way the native
    // tray menu does, and flipped to the other side for a top taskbar.
    const int gap = std::max(6, static_cast<int>(std::lround(8.0F * s)));
    RECT work{};
    HMONITOR monitor = MonitorFromPoint(anchor_, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (monitor != nullptr && GetMonitorInfoW(monitor, &info) != 0) {
        work = info.rcWork;
    } else {
        work.left = 0;
        work.top = 0;
        work.right = GetSystemMetrics(SM_CXSCREEN);
        work.bottom = GetSystemMetrics(SM_CYSCREEN);
    }

    int windowX = anchor_.x + gap - windowWidth;
    int windowY = anchor_.y - gap - windowHeight;
    above_ = true;
    if (windowY < work.top + 2) {
        above_ = false;
        windowY = anchor_.y + gap;
    }
    const int minimumX = static_cast<int>(work.left) + 2;
    const int maximumX = std::max(minimumX, static_cast<int>(work.right) - windowWidth - 2);
    windowX = std::clamp(windowX, minimumX, maximumX);
    windowY = std::clamp(windowY, static_cast<int>(work.top) + 2,
                         std::max(static_cast<int>(work.top) + 2,
                                  static_cast<int>(work.bottom) - windowHeight - 2));
    slideDistance_ = std::max(4, static_cast<int>(std::lround(6.0F * s)));

    SetWindowPos(window_, HWND_TOPMOST, windowX, windowY, windowWidth, windowHeight,
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    if (!surface_.EnsureSurface(windowWidth, windowHeight)) {
        return false;
    }

    // ---- drawing pass
    context->BeginDraw();
    context->SetTransform(D2D1::Matrix3x2F::Identity());
    context->Clear(D2D1::ColorF(0.0F, 0.0F, 0.0F, 0.0F));

    const D2D1_RECT_F bodyRect = D2D1::RectF(
        static_cast<float>(bodyLeft_), static_cast<float>(bodyTop_),
        static_cast<float>(bodyLeft_ + bodyWidth), static_cast<float>(bodyTop_ + bodyHeight));
    const D2D1_ROUNDED_RECT bodyShape = D2D1::RoundedRect(bodyRect, radius_, radius_);

    const ThemeSettings theme{state_.darkTheme, state_.glassTheme};
    const ThemePalette palette = MakeThemePalette(theme);
    if (theme.glass) {
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> glassBrush;
        if (FAILED(context->CreateSolidColorBrush(palette.glassTint,
                                                  glassBrush.ReleaseAndGetAddressOf()))) {
            context->EndDraw();
            return false;
        }
        context->FillRoundedRectangle(bodyShape, glassBrush.Get());
        const D2D1_GRADIENT_STOP sheenStops[2] = {
            {0.0F, palette.glassSheen},
            {0.55F, Color(255, 255, 255, 0.0F)},
        };
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> sheenStopCollection;
        Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> sheenBrush;
        if (SUCCEEDED(context->CreateGradientStopCollection(
                sheenStops, 2, D2D1_GAMMA_1_0, D2D1_EXTEND_MODE_CLAMP,
                sheenStopCollection.ReleaseAndGetAddressOf())) &&
            SUCCEEDED(context->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(bodyRect.left, bodyRect.top),
                                                    D2D1::Point2F(bodyRect.left, bodyRect.bottom)),
                sheenStopCollection.Get(), sheenBrush.ReleaseAndGetAddressOf()))) {
            context->FillRoundedRectangle(bodyShape, sheenBrush.Get());
        }
    } else if (theme.dark) {
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> darkBrush;
        if (FAILED(context->CreateSolidColorBrush(palette.darkBody,
                                                  darkBrush.ReleaseAndGetAddressOf()))) {
            context->EndDraw();
            return false;
        }
        context->FillRoundedRectangle(bodyShape, darkBrush.Get());
    } else {
        Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> bodyBrush =
            CreateCardBrush(context, bodyRect);
        if (bodyBrush == nullptr) {
            context->EndDraw();
            return false;
        }
        context->FillRoundedRectangle(bodyShape, bodyBrush.Get());
    }

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> borderBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> textBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> mutedBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> separatorBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> accentBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> destructiveBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> offTrackBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> knobBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> hoverBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> destructiveTintBrush;
    if (FAILED(context->CreateSolidColorBrush(palette.border,
                                              borderBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.text,
                                              textBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.muted,
                                              mutedBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.separator,
                                              separatorBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.accent,
                                              accentBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.destructive,
                                              destructiveBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.offTrack,
                                              offTrackBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.knob,
                                              knobBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.hoverTint,
                                              hoverBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(
            Color(190, 43, 43, theme.dark ? 0.16F : 0.10F),
            destructiveTintBrush.ReleaseAndGetAddressOf()))) {
        context->EndDraw();
        return false;
    }
    context->DrawRoundedRectangle(bodyShape, borderBrush.Get(), 1.0F);

    // ---- brand block: an accent badge with a clock mark, the product name
    // and the Persian or English name of the project under it.
    const D2D1_RECT_F badgeRect = D2D1::RectF(
        left, static_cast<float>(bodyTop_ + padding), left + static_cast<float>(badgeSize),
        static_cast<float>(bodyTop_ + padding) + static_cast<float>(badgeSize));
    const D2D1_COLOR_F badgeTop = palette.badgeTop;
    const D2D1_COLOR_F badgeBottom = palette.badgeBottom;
    const D2D1_GRADIENT_STOP badgeStops[2] = {{0.0F, badgeTop}, {1.0F, badgeBottom}};
    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> badgeStopCollection;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> badgeBrush;
    if (SUCCEEDED(context->CreateGradientStopCollection(
            badgeStops, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP,
            badgeStopCollection.ReleaseAndGetAddressOf())) &&
        SUCCEEDED(context->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(D2D1::Point2F(badgeRect.left, badgeRect.top),
                                                D2D1::Point2F(badgeRect.left, badgeRect.bottom)),
            badgeStopCollection.Get(), badgeBrush.ReleaseAndGetAddressOf()))) {
        const float badgeRadius = static_cast<float>(badgeSize) * 0.28F;
        context->FillRoundedRectangle(D2D1::RoundedRect(badgeRect, badgeRadius, badgeRadius),
                                      badgeBrush.Get());
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> markBrush;
        if (SUCCEEDED(context->CreateSolidColorBrush(Color(255, 255, 255, 0.96F),
                                                     markBrush.ReleaseAndGetAddressOf()))) {
            const D2D1_POINT_2F center{
                (badgeRect.left + badgeRect.right) * 0.5F,
                (badgeRect.top + badgeRect.bottom) * 0.5F,
            };
            const float markRadius = static_cast<float>(badgeSize) * 0.30F;
            context->DrawEllipse(D2D1::Ellipse(center, markRadius, markRadius), markBrush.Get(),
                                 1.6F * s);
            context->DrawLine(
                center, D2D1::Point2F(center.x, center.y - markRadius * 0.58F), markBrush.Get(),
                1.6F * s);
            context->DrawLine(center,
                              D2D1::Point2F(center.x + markRadius * 0.44F,
                                            center.y + markRadius * 0.20F),
                              markBrush.Get(), 1.6F * s);
        }
    }

    const float textLeft = left + static_cast<float>(badgeSize) + 8.0F * s;
    const float headerTop = static_cast<float>(bodyTop_ + padding);
    const float titleTop =
        headerTop + std::max(0.0F, (headerBlock - titleHeight - subtitleHeight) * 0.5F);
    context->DrawText(kTitleText, static_cast<UINT32>(std::size(kTitleText) - 1), titleFormat.Get(),
                      D2D1::RectF(textLeft, titleTop, right, titleTop + titleHeight),
                      textBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE, DWRITE_MEASURING_MODE_NATURAL);
    const wchar_t* const subtitle = state_.english ? kSubtitleEnglish : kSubtitlePersian;
    context->DrawText(subtitle, static_cast<UINT32>(std::wcslen(subtitle)), subtitleFormat.Get(),
                      D2D1::RectF(textLeft, titleTop + titleHeight, right,
                                  titleTop + titleHeight + subtitleHeight),
                      mutedBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE, DWRITE_MEASURING_MODE_NATURAL);

    context->DrawLine(D2D1::Point2F(left, headerSeparatorY_),
                      D2D1::Point2F(right, headerSeparatorY_), separatorBrush.Get(), 1.0F);
    context->DrawLine(D2D1::Point2F(left, groupSeparatorY_),
                      D2D1::Point2F(right, groupSeparatorY_), separatorBrush.Get(), 1.0F);

    // ---- rows
    const float switchWidth = 34.0F * s;
    const float switchHeight = 18.0F * s;
    for (size_t index = 0; index < rows_.size(); ++index) {
        const Row& row = rows_[index];
        const bool hovered = static_cast<int>(index) == hoveredRow_;
        const D2D1_RECT_F rowRect = D2D1::RectF(static_cast<float>(row.rect.left),
                                                static_cast<float>(row.rect.top),
                                                static_cast<float>(row.rect.right),
                                                static_cast<float>(row.rect.bottom));
        if (hovered) {
            const D2D1_ROUNDED_RECT hoverShape =
                D2D1::RoundedRect(rowRect, static_cast<float>(rowRadius),
                                  static_cast<float>(rowRadius));
            context->FillRoundedRectangle(
                hoverShape, row.destructive ? destructiveTintBrush.Get() : hoverBrush.Get());
        }

        const float labelLeft = static_cast<float>(row.rect.left) + 12.0F * s;
        float labelRight = static_cast<float>(row.rect.right) - 12.0F * s;
        if (row.kind == RowKind::Toggle) {
            const float switchRight = static_cast<float>(row.rect.right) - 12.0F * s;
            const float switchLeft = switchRight - switchWidth;
            const float switchTop =
                static_cast<float>(row.rect.top) + (rowHeightF - switchHeight) * 0.5F;
            labelRight = switchLeft - 8.0F * s;

            const bool on = row.command == kTrayDarkThemeCommand        ? state_.darkTheme
                            : row.command == kTrayGlassThemeCommand     ? state_.glassTheme
                            : row.command == kTrayEnglishCommand        ? state_.english
                            : row.command == kTraySuppressNativeCommand ? state_.suppressNativeClock
                                                                        : state_.startWithWindows;
            const D2D1_RECT_F track =
                D2D1::RectF(switchLeft, switchTop, switchRight, switchTop + switchHeight);
            const float trackRadius = switchHeight * 0.5F;
            context->FillRoundedRectangle(D2D1::RoundedRect(track, trackRadius, trackRadius),
                                          on ? accentBrush.Get() : offTrackBrush.Get());
            const float knobRadius = trackRadius - 2.0F * s;
            const float knobCenterX =
                on ? (switchRight - 2.0F * s - knobRadius) : (switchLeft + 2.0F * s + knobRadius);
            context->FillEllipse(
                D2D1::Ellipse(D2D1::Point2F(knobCenterX, switchTop + switchHeight * 0.5F),
                              knobRadius, knobRadius),
                knobBrush.Get());
        } else if (row.command == kTrayAboutCommand) {
            const float chevron = 5.0F * s;
            const float chevronRight = static_cast<float>(row.rect.right) - 12.0F * s;
            const float chevronLeft = chevronRight - chevron;
            const float chevronCenter =
                static_cast<float>(row.rect.top) + rowHeightF * 0.5F;
            labelRight = chevronLeft - 8.0F * s;
            context->DrawLine(D2D1::Point2F(chevronLeft, chevronCenter - chevron),
                              D2D1::Point2F(chevronRight, chevronCenter), mutedBrush.Get(),
                              1.4F * s);
            context->DrawLine(D2D1::Point2F(chevronRight, chevronCenter),
                              D2D1::Point2F(chevronLeft, chevronCenter + chevron),
                              mutedBrush.Get(), 1.4F * s);
        }

        const RowSpec& spec = kRows[index];
        ID2D1Brush* const labelBrush =
            (row.destructive && hovered) ? destructiveBrush.Get()
                                         : (hovered ? accentBrush.Get() : textBrush.Get());
        context->DrawText(spec.label, static_cast<UINT32>(std::wcslen(spec.label)),
                          labelFormat.Get(),
                          D2D1::RectF(labelLeft, static_cast<float>(row.rect.top), labelRight,
                                      static_cast<float>(row.rect.bottom)),
                          labelBrush, D2D1_DRAW_TEXT_OPTIONS_NONE, DWRITE_MEASURING_MODE_NATURAL);
    }

    const HRESULT drawResult = context->EndDraw();
    if (FAILED(drawResult)) {
        return false;
    }
    return surface_.Present();
}

void TrayPanel::Refresh() {
    if (window_ == nullptr || !motion_.IsVisible()) {
        return;
    }
    if (!Render()) {
        return;
    }
    SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    motion_.ApplyFrame(motion_.alpha(), 0);
}

int TrayPanel::HitTestRow(POINT screenPoint) const {
    if (window_ == nullptr) {
        return -1;
    }
    POINT point = screenPoint;
    if (ScreenToClient(window_, &point) == 0) {
        return -1;
    }
    for (size_t index = 0; index < rows_.size(); ++index) {
        if (PtInRect(&rows_[index].rect, point) != 0) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

void TrayPanel::UpdateHover(POINT screenPoint) {
    const int hit = HitTestRow(screenPoint);
    if (hit != hoveredRow_) {
        hoveredRow_ = hit;
        Refresh();
    }
    SetCursor(LoadCursorW(nullptr, hit >= 0 ? IDC_HAND : IDC_ARROW));
}

void TrayPanel::Invoke(const Row& row) {
    // Copied out first: an action closes the card, and closing clears the row
    // list this reference points into.
    const UINT command = row.command;
    const bool toggle = row.kind == RowKind::Toggle;
    if (!toggle) {
        // An action closes the card first, so the window it opens never has
        // the panel sitting on top of it.
        Hide();
    }
    if (commandHandler_) {
        commandHandler_(command);
    }
}

bool TrayPanel::Show(POINT anchor, UINT dpi, const TrayPanelState& state, HWND owner) {
    if (window_ == nullptr) {
        return false;
    }
    anchor_ = anchor;
    dpi_ = dpi != 0 ? dpi : 96;
    state_ = state;
    hoveredRow_ = -1;

    if (owner != nullptr) {
        SetWindowLongPtrW(window_, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
    }
    if (!Render()) {
        return false;
    }

    previousForeground_ = GetForegroundWindow();
    motion_.BeginShow(slideDistance_, above_ ? 1 : -1);
    SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    if (IsWindowVisible(window_) == 0) {
        ShowWindow(window_, SW_SHOW);
    }
    SetForegroundWindow(window_);
    SetFocus(window_);
    StartAnimationTimer();
    return true;
}

void TrayPanel::Hide(bool restoreFocus) {
    hiddenAtTick_ = GetTickCount64();
    if (!motion_.IsVisible()) {
        return;
    }
    const bool restoreForeground = restoreFocus && window_ != nullptr &&
                                   previousForeground_ != nullptr &&
                                   GetForegroundWindow() == window_ &&
                                   IsWindow(previousForeground_) != 0;
    StopAnimationTimer();
    motion_.HideNow();
    if (window_ != nullptr) {
        ShowWindow(window_, SW_HIDE);
    }
    hoveredRow_ = -1;
    rows_.clear();
    if (restoreForeground) {
        SetForegroundWindow(previousForeground_);
    }
    previousForeground_ = nullptr;
}

bool TrayPanel::HiddenRecently(ULONGLONG windowMs) const {
    if (hiddenAtTick_ == 0) {
        return false;
    }
    return GetTickCount64() - hiddenAtTick_ < windowMs;
}

void TrayPanel::EnsureTopMost() {
    if (window_ == nullptr || !motion_.IsVisible() || (IsWindowVisible(window_) == 0)) {
        return;
    }
    SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

bool TrayPanel::ContainsPoint(POINT point, int tolerance) const {
    if (window_ == nullptr || !motion_.IsVisible()) {
        return false;
    }
    RECT rect{};
    if (GetWindowRect(window_, &rect) == 0) {
        return false;
    }
    if (tolerance > 0) {
        InflateRect(&rect, tolerance, tolerance);
    }
    return PtInRect(&rect, point) != FALSE;
}

void TrayPanel::SetState(const TrayPanelState& state) {
    state_ = state;
    if (motion_.IsVisible()) {
        Refresh();
    }
}

LRESULT CALLBACK TrayPanel::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    return WindowProcDispatch<TrayPanel>(window, message, wParam, lParam,
                                         &TrayPanel::HandleMessage);
}

LRESULT TrayPanel::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_NCHITTEST: {
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            RECT rect{};
            if (GetWindowRect(window_, &rect) == 0) {
                return HTTRANSPARENT;
            }
            const RECT body{
                rect.left + bodyLeft_,
                rect.top + bodyTop_,
                rect.left + bodyLeft_ + bodyWidth_,
                rect.top + bodyTop_ + bodyHeight_,
            };
            return (PtInRect(&body, point) != 0) ? HTCLIENT : HTTRANSPARENT;
        }
        case WM_MOUSEACTIVATE:
            return MA_ACTIVATE;
        case WM_ACTIVATE:
            // Losing focus closes the card, which is what a native menu does.
            // The window taking the focus keeps it; never pull it back here.
            if (LOWORD(wParam) == WA_INACTIVE && motion_.IsVisible()) {
                Hide(false);
            }
            return 0;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT track{};
            track.cbSize = sizeof(track);
            track.dwFlags = TME_LEAVE;
            track.hwndTrack = window;
            TrackMouseEvent(&track);
            POINT point{};
            GetCursorPos(&point);
            UpdateHover(point);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT point{};
            GetCursorPos(&point);
            const int hit = HitTestRow(point);
            if (hit >= 0 && static_cast<size_t>(hit) < rows_.size()) {
                Invoke(rows_[static_cast<size_t>(hit)]);
            }
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
            return 0;
        case WM_MOUSELEAVE:
            if (hoveredRow_ >= 0) {
                hoveredRow_ = -1;
                Refresh();
            }
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE || wParam == VK_APPS) {
                Hide();
            }
            return 0;
        case WM_SETCURSOR: {
            POINT point{};
            GetCursorPos(&point);
            SetCursor(LoadCursorW(nullptr, HitTestRow(point) >= 0 ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        case WM_ERASEBKGND:
            return TRUE;
        case WM_PAINT:
            ValidateRect(window, nullptr);
            return 0;
        case WM_TIMER:
            if (wParam == kAnimationTimerId) {
                Animate();
                return 0;
            }
            break;
        case WM_DESTROY:
            KillTimer(window, kAnimationTimerId);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void TrayPanel::Animate() {
    if (!motion_.IsAnimating()) {
        StopAnimationTimer();
        return;
    }
    if (motion_.Tick()) {
        if (motion_.phase() == CardMotion::Phase::Hidden && window_ != nullptr) {
            ShowWindow(window_, SW_HIDE);
        }
        StopAnimationTimer();
    }
}

void TrayPanel::StartAnimationTimer() {
    if (window_ == nullptr) {
        return;
    }
    KillTimer(window_, kAnimationTimerId);
    SetTimer(window_, kAnimationTimerId, 15, nullptr);
}

void TrayPanel::StopAnimationTimer() {
    if (window_ != nullptr) {
        KillTimer(window_, kAnimationTimerId);
    }
}

}  // namespace segah
