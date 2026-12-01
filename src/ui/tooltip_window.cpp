#include "tooltip_window.hpp"

#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cwchar>
#include <iterator>
#include <string>
#include <vector>

#include "d2d_paint.hpp"
#include "jalali.hpp"
#include "window_proc.hpp"

namespace segah {
namespace {

constexpr wchar_t kTooltipClass[] = L"SegahTooltipWindow";
constexpr UINT_PTR kAnimationTimerId = 1;

struct DateRow {
    std::wstring date;
    std::wstring month;
};

struct EventLayout {
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    int height = 0;
    float firstLineCenter = 0.0F;
    bool holiday = false;
    std::wstring url;
    std::wstring text;
};

constexpr wchar_t kGithubUrl[] = L"https://github.com/real-Phraser";
constexpr wchar_t kLanguageToggleText[] = L"EN/FA";
constexpr wchar_t kOfflineNoteEnglish[] =
    L"Time.ir data has not been received; the dates are approximate and calculated with less accuracy.";

// The GitHub mark is the 16 by 16 Octicons path. Direct2D has no path-string
// parser, so the SVG commands are read here and fed to a geometry sink.
constexpr char kGithubMarkPath[] =
    "M8 0C3.58 0 0 3.58 0 8c0 3.54 2.29 6.53 5.47 7.59.4.07.55-.17.55-.38 0-.19-.01-.82-.01-1.49-2.01.37-2.53-.49-2.69-.94-.09-.23-.48-.94-.82-1.13-.28-.15-.68-.52-.01-.53.63-.01 1.08.58 1.23.82.72 1.21 1.87.87 2.33.66.07-.52.28-.87.51-1.07-1.78-.2-3.64-.89-3.64-3.95 0-.87.31-1.59.82-2.15-.08-.2-.36-1.02.08-2.12 0 0 .67-.21 2.2.82.64-.18 1.32-.27 2-.27.68 0 1.36.09 2 .27 1.53-1.04 2.2-.82 2.2-.82.44 1.1.16 1.92.08 2.12.51.56.82 1.27.82 2.15 0 3.07-1.87 3.75-3.65 3.95.29.25.54.73.54 1.48 0 1.07-.01 1.93-.01 2.2 0 .21.15.46.55.38A8.013 8.013 0 0016 8c0-4.42-3.58-8-8-8z";

Microsoft::WRL::ComPtr<ID2D1PathGeometry> CreateGithubGeometry(ID2D1Factory1* factory) {
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> geometry;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (factory == nullptr || FAILED(factory->CreatePathGeometry(geometry.ReleaseAndGetAddressOf())) ||
        FAILED(geometry->Open(sink.ReleaseAndGetAddressOf()))) {
        return nullptr;
    }
    const std::string path(kGithubMarkPath);
    size_t pos = 0;
    const auto isSeparator = [](char c) {
        return c == ' ' || c == ',' || c == '\t' || c == '\r' || c == '\n';
    };
    const auto isNumberStart = [](char c) {
        return (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+';
    };
    const auto skipSeparators = [&] {
        while (pos < path.size() && isSeparator(path[pos])) {
            ++pos;
        }
    };
    const auto readNumber = [&]() -> float {
        skipSeparators();
        const size_t start = pos;
        if (pos < path.size() && (path[pos] == '-' || path[pos] == '+')) {
            ++pos;
        }
        bool seenDot = false;
        while (pos < path.size()) {
            const char c = path[pos];
            if (c >= '0' && c <= '9') {
                ++pos;
            } else if (c == '.' && !seenDot) {
                seenDot = true;
                ++pos;
            } else {
                break;
            }
        }
        return std::strtof(path.substr(start, pos - start).c_str(), nullptr);
    };
    const auto readFlag = [&]() -> bool {
        skipSeparators();
        if (pos >= path.size()) {
            return false;
        }
        const bool value = path[pos] == '1';
        ++pos;
        return value;
    };

    float currentX = 0.0F;
    float currentY = 0.0F;
    float startX = 0.0F;
    float startY = 0.0F;
    float controlX = 0.0F;
    float controlY = 0.0F;
    char command = 0;
    bool figureOpen = false;
    bool previousCubic = false;
    bool valid = true;
    while (valid) {
        skipSeparators();
        if (pos >= path.size()) {
            break;
        }
        const char c = path[pos];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
            command = c;
            ++pos;
        } else if (!isNumberStart(c)) {
            valid = false;
            break;
        }
        const bool relative = command >= 'a' && command <= 'z';
        const char upper = relative ? static_cast<char>(command - 'a' + 'A') : command;
        const float offsetX = relative ? currentX : 0.0F;
        const float offsetY = relative ? currentY : 0.0F;
        switch (upper) {
            case 'M': {
                const float x = readNumber() + offsetX;
                const float y = readNumber() + offsetY;
                if (figureOpen) {
                    sink->EndFigure(D2D1_FIGURE_END_OPEN);
                }
                sink->BeginFigure(D2D1::Point2F(x, y), D2D1_FIGURE_BEGIN_FILLED);
                figureOpen = true;
                currentX = startX = x;
                currentY = startY = y;
                command = relative ? 'l' : 'L';
                previousCubic = false;
                break;
            }
            case 'L': {
                const float x = readNumber() + offsetX;
                const float y = readNumber() + offsetY;
                sink->AddLine(D2D1::Point2F(x, y));
                currentX = x;
                currentY = y;
                previousCubic = false;
                break;
            }
            case 'H': {
                const float x = readNumber() + offsetX;
                sink->AddLine(D2D1::Point2F(x, currentY));
                currentX = x;
                previousCubic = false;
                break;
            }
            case 'V': {
                const float y = readNumber() + offsetY;
                sink->AddLine(D2D1::Point2F(currentX, y));
                currentY = y;
                previousCubic = false;
                break;
            }
            case 'C': {
                const float x1 = readNumber() + offsetX;
                const float y1 = readNumber() + offsetY;
                const float x2 = readNumber() + offsetX;
                const float y2 = readNumber() + offsetY;
                const float x = readNumber() + offsetX;
                const float y = readNumber() + offsetY;
                sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2),
                                                    D2D1::Point2F(x, y)));
                controlX = x2;
                controlY = y2;
                currentX = x;
                currentY = y;
                previousCubic = true;
                break;
            }
            case 'S': {
                const float x2 = readNumber() + offsetX;
                const float y2 = readNumber() + offsetY;
                const float x = readNumber() + offsetX;
                const float y = readNumber() + offsetY;
                const float x1 = previousCubic ? 2.0F * currentX - controlX : currentX;
                const float y1 = previousCubic ? 2.0F * currentY - controlY : currentY;
                sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2),
                                                    D2D1::Point2F(x, y)));
                controlX = x2;
                controlY = y2;
                currentX = x;
                currentY = y;
                previousCubic = true;
                break;
            }
            case 'A': {
                const float rx = readNumber();
                const float ry = readNumber();
                const float rotation = readNumber();
                const bool largeArc = readFlag();
                const bool sweep = readFlag();
                const float x = readNumber() + offsetX;
                const float y = readNumber() + offsetY;
                sink->AddArc(D2D1::ArcSegment(
                    D2D1::Point2F(x, y), D2D1::SizeF(rx, ry), rotation,
                    sweep ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                    largeArc ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
                currentX = x;
                currentY = y;
                previousCubic = false;
                break;
            }
            case 'Z': {
                if (figureOpen) {
                    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                    figureOpen = false;
                }
                currentX = startX;
                currentY = startY;
                previousCubic = false;
                command = 0;
                break;
            }
            default:
                valid = false;
                break;
        }
    }
    if (valid && figureOpen) {
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
    }
    if (!valid || FAILED(sink->Close())) {
        return nullptr;
    }
    return geometry;
}

// Shown when today's page was never downloaded or parsed, so the dates and the
// events come from the local conversion rather than from time.ir.
// clang-format off: Persian literals make clang-format's byte-based
// column count non-idempotent, so this block keeps its manual wrapping.
constexpr wchar_t kOfflineNote[] =
    L"داده‌های time.ir دریافت نشده است؛ تاریخ‌ها تقریبی و با دقت کمتر محاسبه "
    L"شده‌اند.";
// clang-format on

// An occasion that has no page of its own is searched on Google when it is
// clicked. The text is Persian, so it is percent-encoded from UTF-8; only the
// characters RFC 3986 leaves unreserved are kept as they are, and a space is
// written as the + that a search query expects.
std::wstring GoogleSearchUrl(const std::wstring& text) {
    static constexpr wchar_t kHexDigits[] = L"0123456789ABCDEF";
    std::wstring url = L"https://www.google.com/search?q=";
    const int length = static_cast<int>(text.size());
    const int size =
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), length, nullptr, 0, nullptr, nullptr);
    if (size <= 0) {
        return url;
    }
    std::string utf8(static_cast<size_t>(size), '\0');
    if (WideCharToMultiByte(CP_UTF8, 0, text.c_str(), length, utf8.data(), size, nullptr,
                            nullptr) <= 0) {
        return url;
    }
    for (const char raw : utf8) {
        const unsigned char byte = static_cast<unsigned char>(raw);
        if ((byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') ||
            (byte >= '0' && byte <= '9') || byte == '-' || byte == '_' || byte == '.' ||
            byte == '~') {
            url.push_back(static_cast<wchar_t>(byte));
        } else if (byte == ' ') {
            url.push_back(L'+');
        } else {
            url.push_back(L'%');
            url.push_back(kHexDigits[byte / 16]);
            url.push_back(kHexDigits[byte % 16]);
        }
    }
    return url;
}

}  // namespace

TooltipWindow::~TooltipWindow() {
    Destroy();
}

bool TooltipWindow::Create(GraphicsDevice& device, HINSTANCE instance) {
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
    windowClass.hCursor = nullptr;
    windowClass.lpszClassName = kTooltipClass;

    if (RegisterClassExW(&windowClass) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        Destroy();
        return false;
    }
    classRegistered_ = true;

    window_ = CreateWindowExW(
        WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
        kTooltipClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
    if (window_ == nullptr || !surface_.Initialize(device) || !surface_.BindWindow(window_)) {
        Destroy();
        return false;
    }
    motion_.Attach(device.CompositionDevice(), surface_.Visual(), surface_.Effects());
    return true;
}

void TooltipWindow::Destroy() {
    StopAnimationTimer();
    if (window_ != nullptr && (IsWindow(window_) != 0)) {
        DestroyWindow(window_);
    }
    window_ = nullptr;
    surface_.Shutdown();
    motion_.Attach(nullptr, nullptr, nullptr);
    if (classRegistered_ && instance_ != nullptr) {
        UnregisterClassW(kTooltipClass, instance_);
        classRegistered_ = false;
    }
    device_ = nullptr;
    links_.clear();
    hoveredLink_ = -1;
    hoveredGithub_ = false;
    hoveredLang_ = false;
}

bool TooltipWindow::Render(const PopoverContent& source, const RECT& clock, const RECT& monitor,
                           UINT dpi) {
    // The stored content is Persian; in English mode the labels are swapped on a copy.
    PopoverContent content = source;
    ApplyLanguage(content, english_);
    const bool rtl = !english_;
    const DWRITE_READING_DIRECTION reading =
        rtl ? DWRITE_READING_DIRECTION_RIGHT_TO_LEFT : DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
    ID2D1DeviceContext* const context = surface_.Context();
    ID2D1Factory1* const d2dFactory = device_->D2DFactory();
    IDWriteFactory5* const dwriteFactory = device_->TextFactory();
    if (context == nullptr || d2dFactory == nullptr || dwriteFactory == nullptr) {
        return false;
    }
    scale_ = static_cast<float>(dpi) / 96.0F;
    const float s = scale_;
    const int margin = std::max(8, static_cast<int>(std::lround(12.0F * s)));
    const int padding = std::max(11, static_cast<int>(std::lround(15.0F * s)));
    const int minimumBodyWidth = std::max(220, static_cast<int>(std::lround(248.0F * s)));
    const int rowHeight = std::max(21, static_cast<int>(std::lround(29.0F * s)));
    const int arrowWidth = std::max(10, static_cast<int>(std::lround(14.0F * s)));
    const int arrowHeight = std::max(6, static_cast<int>(std::lround(8.0F * s)));
    const int radius = std::max(9, static_cast<int>(std::lround(15.0F * s)));
    const int gap = std::max(4, static_cast<int>(std::lround(6.0F * s)));
    const int separatorGap = std::max(4, static_cast<int>(std::lround(6.0F * s)));
    int headerHeight = std::max(19, static_cast<int>(std::lround(26.0F * s)));
    const int headerGap = std::max(4, static_cast<int>(std::lround(7.0F * s)));
    const int holidayHeight = std::max(16, static_cast<int>(std::lround(21.0F * s)));
    const int holidayGap = std::max(2, static_cast<int>(std::lround(3.0F * s)));

    // English mode keeps Western digits; Persian mode writes them in Persian.
    const auto digits = [this](const std::wstring& text) -> std::wstring {
        return english_ ? text : ToPersianDigits(text);
    };
    std::vector<DateRow> rows;
    // The requested Shahanshahi year uses the modern 1180-year offset:
    // Jalali 1405 is displayed as 2585. Month and day follow the Jalali date.
    Date shahanshahi = content.jalali;
    shahanshahi.year += 1180;
    rows.push_back({digits(FormatDate(shahanshahi)), content.jalaliMonthName});
    rows.push_back({digits(FormatDate(content.jalali)), content.jalaliMonthName});
    rows.push_back({digits(FormatDate(content.gregorian)), content.gregorianMonthName});
    if (content.hasHijri) {
        rows.push_back({digits(FormatDate(content.hijri)), content.hijriMonthName});
    }

    const auto dateFormat = device_->CreateTextFormat(
        16.0F * s, rtl ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_READING_DIRECTION_LEFT_TO_RIGHT, DWRITE_WORD_WRAPPING_NO_WRAP,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    const auto monthFormat =
        device_->CreateTextFormat(16.0F * s, DWRITE_TEXT_ALIGNMENT_LEADING, reading,
                                  DWRITE_WORD_WRAPPING_NO_WRAP, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    const auto weekdayFormat =
        device_->CreateTextFormat(18.0F * s, DWRITE_TEXT_ALIGNMENT_LEADING, reading,
                                  DWRITE_WORD_WRAPPING_NO_WRAP, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    const auto occasionFormat =
        device_->CreateTextFormat(12.0F * s, DWRITE_TEXT_ALIGNMENT_LEADING, reading,
                                  DWRITE_WORD_WRAPPING_WRAP, DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    const auto holidayFormat =
        device_->CreateTextFormat(12.5F * s, DWRITE_TEXT_ALIGNMENT_LEADING, reading,
                                  DWRITE_WORD_WRAPPING_NO_WRAP, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    // The footer controls follow the reading direction, but are centred
    // vertically in the band between the separator above them and the card's
    // bottom edge instead of resting on that edge.
    const auto aboutFormat =
        device_->CreateTextFormat(12.5F * s, DWRITE_TEXT_ALIGNMENT_LEADING, reading,
                                  DWRITE_WORD_WRAPPING_NO_WRAP, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    const auto dayNumberFormat = device_->CreateTextFormat(
        54.0F * s, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT,
        DWRITE_WORD_WRAPPING_NO_WRAP, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    // The warning under the dates is deliberately quiet: small, brown, and
    // wrapped over as many lines as it needs.
    const auto noteFormat =
        device_->CreateTextFormat(11.5F * s, DWRITE_TEXT_ALIGNMENT_LEADING, reading,
                                  DWRITE_WORD_WRAPPING_WRAP, DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    if (dateFormat == nullptr || monthFormat == nullptr || weekdayFormat == nullptr ||
        occasionFormat == nullptr || holidayFormat == nullptr || aboutFormat == nullptr ||
        dayNumberFormat == nullptr || noteFormat == nullptr) {
        return false;
    }
    // A proportional baseline of 0 puts the first baseline at the layout top,
    // which makes the first occasion glyphs overlap the separator above them.
    // A factor of 1.0 keeps the normal font baseline.
    occasionFormat->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_PROPORTIONAL, 1.05F, 1.0F);
    occasionFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);

    // The header box is exactly as tall as the weekday line, so the empty band
    // above that line equals the padding that closes the card at the bottom.
    if (!content.weekday.empty()) {
        Microsoft::WRL::ComPtr<IDWriteTextLayout> weekdayLayout;
        if (SUCCEEDED(dwriteFactory->CreateTextLayout(
                content.weekday.c_str(), static_cast<UINT32>(content.weekday.size()),
                weekdayFormat.Get(), 4096.0F, 4096.0F, weekdayLayout.ReleaseAndGetAddressOf()))) {
            DWRITE_TEXT_METRICS weekdayMetrics{};
            if (SUCCEEDED(weekdayLayout->GetMetrics(&weekdayMetrics)) &&
                weekdayMetrics.height > 0.0F) {
                headerHeight = static_cast<int>(std::ceil(weekdayMetrics.height));
            }
        }
    }

    // The card always keeps its full width, so a day without events (offline,
    // no answer from time.ir, nothing listed) does not turn it into a different
    // shape. Only a monitor too narrow for that width pulls it back.
    const int bulletSpace = std::max(9, static_cast<int>(std::lround(13.0F * s)));
    std::vector<Occasion> events;
    events.reserve(content.occasions.size());
    for (const Occasion& occasion : content.occasions) {
        if (!occasion.text.empty()) {
            events.push_back(occasion);
        }
    }
    const int maximumBodyWidth = std::min(
        std::max(minimumBodyWidth, static_cast<int>(std::lround(340.0F * s))),
        std::max(minimumBodyWidth, static_cast<int>(monitor.right - monitor.left) - (margin * 4)));
    const int bodyWidth = maximumBodyWidth;

    // Without today's answer from time.ir the dates come from the local
    // conversion, which is only approximate; the card says so above the events
    // instead of presenting the fallback as the site's data.
    const int noteGap = std::max(4, static_cast<int>(std::lround(7.0F * s)));
    int noteHeight = 0;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> noteLayout;
    const std::wstring noteText =
        english_ ? std::wstring(kOfflineNoteEnglish) : std::wstring(kOfflineNote);
    if (!content.fromApi) {
        const float noteWidth = static_cast<float>(bodyWidth - (padding * 2));
        if (SUCCEEDED(dwriteFactory->CreateTextLayout(
                noteText.c_str(), static_cast<UINT32>(noteText.size()), noteFormat.Get(),
                noteWidth, 4096.0F, noteLayout.ReleaseAndGetAddressOf())) &&
            noteLayout != nullptr) {
            DWRITE_TEXT_METRICS metrics{};
            if (SUCCEEDED(noteLayout->GetMetrics(&metrics))) {
                noteHeight = std::max(1, static_cast<int>(std::ceil(metrics.height + 1.0F)));
            }
        }
        if (noteHeight <= 0) {
            noteLayout.Reset();
        }
    }

    const int eventGap = std::max(2, static_cast<int>(std::lround(3.0F * s)));
    std::vector<EventLayout> eventLayouts;
    int eventsHeight = 0;
    for (size_t eventIndex = 0; eventIndex < events.size(); ++eventIndex) {
        const Occasion& occasion = events[eventIndex];
        EventLayout event;
        event.url = occasion.url;
        event.text = occasion.text;
        event.holiday = occasion.holiday;
        const float layoutWidth = static_cast<float>(bodyWidth - (padding * 2) - bulletSpace);
        if (SUCCEEDED(dwriteFactory->CreateTextLayout(occasion.text.c_str(),
                                                      static_cast<UINT32>(occasion.text.size()),
                                                      occasionFormat.Get(), layoutWidth, 4096.0F,
                                                      event.layout.ReleaseAndGetAddressOf())) &&
            event.layout != nullptr) {
            DWRITE_TEXT_METRICS metrics{};
            if (SUCCEEDED(event.layout->GetMetrics(&metrics))) {
                if (metrics.lineCount > 0) {
                    std::vector<DWRITE_LINE_METRICS> lines(metrics.lineCount);
                    UINT32 lineCount = 0;
                    if (SUCCEEDED(event.layout->GetLineMetrics(lines.data(), metrics.lineCount,
                                                               &lineCount)) &&
                        lineCount > 0) {
                        event.firstLineCenter = std::max(4.0F, lines[0].baseline - (4.2F * s));
                    }
                }
                event.height = std::max(1, static_cast<int>(std::ceil(metrics.height + 1.0F)));
            }
        }
        if (event.firstLineCenter <= 0.0F) {
            event.firstLineCenter = 8.0F * s;
        }
        if (event.height <= 0) {
            event.height = std::max(20, static_cast<int>(std::lround(24.0F * s)));
        }
        eventsHeight += event.height;
        eventLayouts.push_back(std::move(event));
    }
    if (eventLayouts.size() > 1) {
        eventsHeight += eventGap * static_cast<int>(eventLayouts.size() - 1);
    }

    const int aboutHeight = std::max(20, static_cast<int>(std::lround(26.0F * s)));
    // The About row closes the card, so it needs a quiet band around it: a wider
    // gap above its separator, a little air between the separator and the label,
    // and a real margin below the row instead of ending flush on the bottom edge.
    const int aboutGap = std::max(8, static_cast<int>(std::lround(14.0F * s)));
    const int aboutTopGap = std::max(4, static_cast<int>(std::lround(7.0F * s)));
    const int aboutBottomGap = std::max(6, static_cast<int>(std::lround(12.0F * s)));

    int contentHeight = headerHeight + headerGap + (static_cast<int>(rows.size()) * rowHeight);
    if (content.holiday) {
        contentHeight += holidayGap + holidayHeight;
    }
    if (noteLayout != nullptr) {
        contentHeight += noteGap + noteHeight;
    }
    if (!eventLayouts.empty()) {
        // The events sit between the separator and the footer with the same
        // padding above and below them as the rest of the card.
        contentHeight += separatorGap + 1 + padding + eventsHeight;
    }
    // The About row closes the card, with the same breathing room below it as
    // the rest of the card has at its sides.
    contentHeight += aboutGap + 1 + aboutTopGap + aboutHeight + aboutBottomGap;
    int bodyHeight = padding + contentHeight;
    bodyHeight = std::max(bodyHeight, (padding * 2) + rowHeight);

    bodyLeft_ = margin;
    bodyWidth_ = bodyWidth;
    bodyHeight_ = bodyHeight;
    arrowWidth_ = arrowWidth;
    arrowHeight_ = arrowHeight;
    radius_ = static_cast<float>(radius);

    const int width = bodyWidth + (margin * 2);
    const int aboveHeight = margin + bodyHeight + arrowHeight + margin;
    const int aboveTargetY = clock.top - gap - (margin + bodyHeight + arrowHeight);
    const int belowHeight = margin + arrowHeight + bodyHeight + margin;
    above_ = true;
    if (aboveTargetY < monitor.top + 2) {
        above_ = false;
    }
    if (!above_) {
        const int belowTargetY = clock.bottom + gap - margin;
        if (belowTargetY + belowHeight > monitor.bottom - 2) {
            above_ = true;
        }
    }

    const int clockCenter = (clock.left + clock.right) / 2;
    const int minimumX = monitor.left + 2;
    int maximumX = monitor.right - width - 2;
    maximumX = std::max(maximumX, minimumX);
    targetX_ = std::clamp(clockCenter - (width / 2), minimumX, maximumX);
    if (above_) {
        bodyTop_ = margin;
        targetY_ = std::max(static_cast<int>(monitor.top) + 2, aboveTargetY);
    } else {
        bodyTop_ = margin + arrowHeight;
        targetY_ = clock.bottom + gap - margin;
    }
    const int leftArrowLimit = bodyLeft_ + radius + (arrowWidth / 2);
    const int rightArrowLimit = bodyLeft_ + bodyWidth - radius - (arrowWidth / 2);
    arrowCenter_ = std::clamp(clockCenter - targetX_, leftArrowLimit, rightArrowLimit);
    slideDistance_ = std::max(4, static_cast<int>(std::lround(6.0F * s)));

    const int windowHeight = above_ ? aboveHeight : belowHeight;
    if (window_ != nullptr) {
        SetWindowPos(window_, HWND_TOPMOST, targetX_, targetY_, width, windowHeight,
                     SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    if (!surface_.EnsureSurface(width, windowHeight)) {
        return false;
    }

    context->BeginDraw();
    context->SetTransform(D2D1::Matrix3x2F::Identity());
    context->Clear(D2D1::ColorF(0.0F, 0.0F, 0.0F, 0.0F));

    const D2D1_RECT_F bodyRect = D2D1::RectF(
        static_cast<float>(bodyLeft_), static_cast<float>(bodyTop_),
        static_cast<float>(bodyLeft_ + bodyWidth), static_cast<float>(bodyTop_ + bodyHeight));
    const D2D1_ROUNDED_RECT bodyShape = D2D1::RoundedRect(bodyRect, radius_, radius_);

    // Glass changes only the material; dark changes only the palette. The two
    // are combined here, so dark glass is a first-class appearance rather than
    // a special case.
    const ThemePalette palette = MakeThemePalette(theme_);
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> bodyBrush;
    if (!theme_.dark && !theme_.glass) {
        bodyBrush = CreateCardBrush(context, bodyRect);
    }
    if (theme_.glass) {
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
        if (SUCCEEDED(context->CreateGradientStopCollection(sheenStops, 2, D2D1_GAMMA_1_0,
                                                            D2D1_EXTEND_MODE_CLAMP,
                                                            sheenStopCollection.ReleaseAndGetAddressOf())) &&
            SUCCEEDED(context->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(bodyRect.left, bodyRect.top),
                                                    D2D1::Point2F(bodyRect.left, bodyRect.bottom)),
                sheenStopCollection.Get(), sheenBrush.ReleaseAndGetAddressOf()))) {
            context->FillRoundedRectangle(bodyShape, sheenBrush.Get());
        }
    } else if (theme_.dark) {
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> darkBodyBrush;
        if (FAILED(context->CreateSolidColorBrush(palette.darkBody,
                                                  darkBodyBrush.ReleaseAndGetAddressOf()))) {
            context->EndDraw();
            return false;
        }
        context->FillRoundedRectangle(bodyShape, darkBodyBrush.Get());
    } else {
        if (bodyBrush == nullptr) {
            context->EndDraw();
            return false;
        }
        context->FillRoundedRectangle(bodyShape, bodyBrush.Get());
    }

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> borderBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> textBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> occasionBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> holidayBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> separatorBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> linkBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> dayNumberBrush;
    if (FAILED(context->CreateSolidColorBrush(palette.border, borderBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.text, textBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.occasion,
                                             occasionBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.holiday,
                                             holidayBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.separator,
                                             separatorBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.link, linkBrush.ReleaseAndGetAddressOf())) ||
        FAILED(context->CreateSolidColorBrush(palette.day,
                                             dayNumberBrush.ReleaseAndGetAddressOf()))) {
        context->EndDraw();
        return false;
    }
    context->DrawRoundedRectangle(bodyShape, borderBrush.Get(), 1.0F);

    // The arrow fill starts one pixel inside the body so it does not paint over
    // the border seam; its two slanted edges are stroked to continue the line.
    const float baseY = above_ ? bodyRect.bottom - 1.0F : bodyRect.top + 1.0F;
    const float tipY = above_ ? bodyRect.bottom + static_cast<float>(arrowHeight)
                              : bodyRect.top - static_cast<float>(arrowHeight);
    const D2D1_POINT_2F arrowPoints[3] = {
        D2D1::Point2F(static_cast<float>(arrowCenter_) - (static_cast<float>(arrowWidth) / 2.0F),
                      baseY),
        D2D1::Point2F(static_cast<float>(arrowCenter_) + (static_cast<float>(arrowWidth) / 2.0F),
                      baseY),
        D2D1::Point2F(static_cast<float>(arrowCenter_), tipY),
    };
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> arrowBrush;
    const D2D1_COLOR_F arrowColor =
        theme_.glass ? palette.glassTint
                     : theme_.dark ? palette.darkBody
                                   : (above_ ? Color(246, 240, 229) : Color(255, 253, 248));
    if (FAILED(context->CreateSolidColorBrush(arrowColor, arrowBrush.ReleaseAndGetAddressOf()))) {
        context->EndDraw();
        return false;
    }
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> arrowGeometry;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> arrowSink;
    if (SUCCEEDED(d2dFactory->CreatePathGeometry(arrowGeometry.ReleaseAndGetAddressOf())) &&
        SUCCEEDED(arrowGeometry->Open(arrowSink.ReleaseAndGetAddressOf()))) {
        arrowSink->BeginFigure(arrowPoints[0], D2D1_FIGURE_BEGIN_FILLED);
        arrowSink->AddLine(arrowPoints[1]);
        arrowSink->AddLine(arrowPoints[2]);
        arrowSink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (SUCCEEDED(arrowSink->Close())) {
            context->FillGeometry(arrowGeometry.Get(), arrowBrush.Get());
            context->DrawLine(arrowPoints[0], arrowPoints[2], borderBrush.Get(), 1.0F);
            context->DrawLine(arrowPoints[1], arrowPoints[2], borderBrush.Get(), 1.0F);
        }
    }

    const float right = static_cast<float>(bodyLeft_ + bodyWidth - padding);
    const float left = static_cast<float>(bodyLeft_ + padding);

    // The day number occupies the free column opposite the date column: left
    // for Persian, right for English. Everything else mirrors with it, so the
    // whole card follows the language direction instead of only swapping text.
    wchar_t dayBuffer[8]{};
    swprintf_s(dayBuffer, L"%d", english_ ? content.gregorian.day : content.jalali.day);
    const std::wstring dayText = digits(dayBuffer);
    float dayTextWidth = 0.0F;
    float dayTextHeight = 0.0F;
    {
        Microsoft::WRL::ComPtr<IDWriteTextLayout> probe;
        if (SUCCEEDED(dwriteFactory->CreateTextLayout(
                dayText.c_str(), static_cast<UINT32>(dayText.size()), dayNumberFormat.Get(),
                4096.0F, 4096.0F, probe.ReleaseAndGetAddressOf())) &&
            probe != nullptr) {
            DWRITE_TEXT_METRICS metrics{};
            if (SUCCEEDED(probe->GetMetrics(&metrics))) {
                dayTextWidth =
                    std::ceil(std::max(metrics.widthIncludingTrailingWhitespace, metrics.width));
                dayTextHeight = std::ceil(metrics.height);
            }
        }
    }
    const float dayColumnGap = std::max(3.0F, 6.0F * s);
    const float dayColumnWidth = (dayTextWidth > 0.0F ? dayTextWidth : 24.0F * s) + dayColumnGap;
    const float contentLeft = rtl ? left + dayColumnWidth : left;
    const float contentRight = rtl ? right : right - dayColumnWidth;
    const float dateColumnWidth = 90.0F * s;
    const float columnGap = 8.0F * s;
    const float textAreaWidth = std::max(1.0F, contentRight - contentLeft);
    const float monthColumnWidth =
        std::max(1.0F, textAreaWidth - dateColumnWidth - columnGap);
    float dateLeft = 0.0F;
    float dateRight = 0.0F;
    float monthLeft = 0.0F;
    float monthRight = 0.0F;
    if (rtl) {
        dateRight = right;
        dateLeft = right - dateColumnWidth;
        monthRight = dateLeft - columnGap;
        monthLeft = monthRight - monthColumnWidth;
    } else {
        dateLeft = left;
        dateRight = left + dateColumnWidth;
        monthLeft = dateRight + columnGap;
        monthRight = monthLeft + monthColumnWidth;
    }
    const float blockTop = static_cast<float>(bodyTop_ + padding);
    float rowTop = blockTop;
    if (!content.weekday.empty()) {
        const D2D1_RECT_F weekdayRect = D2D1::RectF(
            contentLeft, rowTop, contentRight, rowTop + static_cast<float>(headerHeight));
        context->DrawText(content.weekday.c_str(), static_cast<UINT32>(content.weekday.size()),
                          weekdayFormat.Get(), weekdayRect,
                          content.holiday ? holidayBrush.Get() : textBrush.Get(),
                          D2D1_DRAW_TEXT_OPTIONS_NONE, DWRITE_MEASURING_MODE_NATURAL);
    }
    rowTop += static_cast<float>(headerHeight);
    if (content.holiday) {
        rowTop += static_cast<float>(holidayGap);
        const D2D1_RECT_F holidayRect =
            D2D1::RectF(contentLeft, rowTop, contentRight,
                        rowTop + static_cast<float>(holidayHeight));
        const wchar_t* const kHolidayNote = L"امروز تعطیل است";
        const std::wstring holidayNote =
            english_ ? std::wstring(L"Today is a holiday") : std::wstring(kHolidayNote);
        context->DrawText(holidayNote.c_str(), static_cast<UINT32>(holidayNote.size()),
                          holidayFormat.Get(), holidayRect, holidayBrush.Get(),
                          D2D1_DRAW_TEXT_OPTIONS_NONE, DWRITE_MEASURING_MODE_NATURAL);
        rowTop += static_cast<float>(holidayHeight);
    }
    rowTop += static_cast<float>(headerGap);
    for (const DateRow& row : rows) {
        const D2D1_RECT_F dateRect =
            D2D1::RectF(dateLeft, rowTop, dateRight, rowTop + static_cast<float>(rowHeight));
        const D2D1_RECT_F monthRect =
            D2D1::RectF(monthLeft, rowTop, monthRight, rowTop + static_cast<float>(rowHeight));
        context->DrawText(row.date.c_str(), static_cast<UINT32>(row.date.size()), dateFormat.Get(),
                          dateRect, textBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE,
                          DWRITE_MEASURING_MODE_NATURAL);
        context->DrawText(row.month.c_str(), static_cast<UINT32>(row.month.size()),
                          monthFormat.Get(), monthRect, textBrush.Get(),
                          D2D1_DRAW_TEXT_OPTIONS_NONE, DWRITE_MEASURING_MODE_NATURAL);
        rowTop += static_cast<float>(rowHeight);
    }

    // The warning closes the date block, right under the last date row.
    if (noteLayout != nullptr) {
        rowTop += static_cast<float>(noteGap);
        context->DrawTextLayout(D2D1::Point2F(left, rowTop), noteLayout.Get(), linkBrush.Get(),
                                D2D1_DRAW_TEXT_OPTIONS_NONE);
        rowTop += static_cast<float>(noteHeight);
    }

    const auto measureWidth = [&](const std::wstring& text, IDWriteTextFormat* format) -> float {
        Microsoft::WRL::ComPtr<IDWriteTextLayout> probe;
        if (SUCCEEDED(dwriteFactory->CreateTextLayout(
                text.c_str(), static_cast<UINT32>(text.size()), format, 4096.0F, 4096.0F,
                probe.ReleaseAndGetAddressOf())) &&
            probe != nullptr) {
            DWRITE_TEXT_METRICS metrics{};
            if (SUCCEEDED(probe->GetMetrics(&metrics))) {
                return std::ceil(std::max(metrics.widthIncludingTrailingWhitespace, metrics.width));
            }
        }
        return 0.0F;
    };

    // Measure the edge of the text block that faces the day column. The day
    // number is then centred in the real whitespace that is left, not in a
    // guessed fixed column.
    float textInnerEdge = rtl ? right : left;
    if (!content.weekday.empty()) {
        const float weekdayWidth = measureWidth(content.weekday, weekdayFormat.Get());
        if (weekdayWidth > 0.0F) {
            textInnerEdge = rtl ? std::min(textInnerEdge, contentRight - weekdayWidth)
                                : std::max(textInnerEdge, contentLeft + weekdayWidth);
        }
    }
    for (const DateRow& row : rows) {
        const float dateWidth = measureWidth(row.date, dateFormat.Get());
        if (dateWidth > 0.0F) {
            textInnerEdge = rtl ? std::min(textInnerEdge, dateRight - dateWidth)
                                : std::max(textInnerEdge, dateLeft + dateWidth);
        }
        const float monthWidth = measureWidth(row.month, monthFormat.Get());
        if (monthWidth > 0.0F) {
            textInnerEdge = rtl ? std::min(textInnerEdge, monthRight - monthWidth)
                                : std::max(textInnerEdge, monthLeft + monthWidth);
        }
    }
    float dayBandLeft = left;
    float dayBandWidth = 0.0F;
    if (rtl) {
        textInnerEdge = std::max(textInnerEdge, contentLeft);
        dayBandWidth = std::max(dayTextWidth, textInnerEdge - dayColumnGap - left);
    } else {
        textInnerEdge = std::min(textInnerEdge, contentRight);
        dayBandWidth = std::max(dayTextWidth, right - (textInnerEdge + dayColumnGap));
        dayBandLeft = right - dayBandWidth;
    }

    // The day number is the quiet counterweight to the date column: large, low
    // contrast, and centred both ways in the free band, whatever the number of
    // digits.
    Microsoft::WRL::ComPtr<IDWriteTextLayout> dayLayout;
    if (SUCCEEDED(dwriteFactory->CreateTextLayout(
            dayText.c_str(), static_cast<UINT32>(dayText.size()), dayNumberFormat.Get(),
            dayBandWidth, std::max(dayTextHeight, 1.0F), dayLayout.ReleaseAndGetAddressOf())) &&
        dayLayout != nullptr) {
        const float dayTop = blockTop + std::max(0.0F, (rowTop - blockTop - dayTextHeight) * 0.5F);
        context->DrawTextLayout(D2D1::Point2F(dayBandLeft, dayTop), dayLayout.Get(),
                                content.holiday ? holidayBrush.Get() : dayNumberBrush.Get(),
                                D2D1_DRAW_TEXT_OPTIONS_NONE);
    }

    links_.clear();
    if (!eventLayouts.empty()) {
        rowTop += static_cast<float>(separatorGap);
        const float separatorTop = rowTop;
        context->DrawLine(D2D1::Point2F(left, separatorTop), D2D1::Point2F(right, separatorTop),
                          separatorBrush.Get(), 1.0F);
        rowTop += 1.0F + static_cast<float>(padding);
        int linkIndex = 0;
        for (const EventLayout& event : eventLayouts) {
            const bool hovered = linkIndex == hoveredLink_;
            ID2D1Brush* const eventBrush =
                (event.holiday || hovered) ? holidayBrush.Get() : occasionBrush.Get();
            const float eventTextLeft = rtl ? left : left + bulletSpace;
            context->DrawTextLayout(D2D1::Point2F(eventTextLeft, rowTop), event.layout.Get(),
                                    eventBrush, D2D1_DRAW_TEXT_OPTIONS_NONE);
            const float bulletRadius = std::max(1.5F, 1.9F * s);
            const float bulletX = rtl ? right - bulletRadius - (2.0F * s)
                                      : left + bulletRadius + (2.0F * s);
            context->FillEllipse(
                D2D1::Ellipse(D2D1::Point2F(bulletX, rowTop + event.firstLineCenter), bulletRadius,
                              bulletRadius),
                eventBrush);
            // Every occasion is clickable: one with its own page opens that page,
            // and one without a page is searched on Google instead.
            LinkHit hit;
            hit.rect.left = static_cast<LONG>(left);
            hit.rect.right = static_cast<LONG>(right);
            hit.rect.top = static_cast<LONG>(rowTop);
            hit.rect.bottom = static_cast<LONG>(rowTop + static_cast<float>(event.height));
            hit.url = event.url;
            hit.text = event.text;
            links_.push_back(std::move(hit));
            ++linkIndex;
            rowTop += static_cast<float>(event.height) + static_cast<float>(eventGap);
        }
    }

    rowTop += static_cast<float>(aboutGap);
    context->DrawLine(D2D1::Point2F(left, rowTop), D2D1::Point2F(right, rowTop),
                      separatorBrush.Get(), 1.0F);
    rowTop += 1.0F;
    rowTop += static_cast<float>(aboutTopGap);

    // The footer holds two controls on one line: the GitHub mark on the
    // reading-end side and the EN/FA switch on the reading-start side.
    const float footerTop = rowTop;
    const float footerBottom = rowTop + static_cast<float>(aboutHeight);
    const float iconSize = std::max(12.0F, 14.0F * s);
    const float iconLeft = rtl ? left : right - iconSize;
    githubRect_.left = static_cast<LONG>(iconLeft);
    githubRect_.top = static_cast<LONG>(footerTop);
    githubRect_.right = static_cast<LONG>(iconLeft + iconSize);
    githubRect_.bottom = static_cast<LONG>(footerBottom);
    const auto githubGeometry = CreateGithubGeometry(d2dFactory);
    if (githubGeometry != nullptr) {
        const float iconScale = iconSize / 16.0F;
        const float iconTop = footerTop + (static_cast<float>(aboutHeight) - iconSize) * 0.5F;
        context->SetTransform(D2D1::Matrix3x2F::Scale(iconScale, iconScale) *
                              D2D1::Matrix3x2F::Translation(iconLeft, iconTop));
        context->FillGeometry(githubGeometry.Get(),
                              hoveredGithub_ ? holidayBrush.Get() : linkBrush.Get());
        context->SetTransform(D2D1::Matrix3x2F::Identity());
    }

    const float languageWidth = measureWidth(kLanguageToggleText, aboutFormat.Get());
    if (rtl) {
        langRect_.right = static_cast<LONG>(right);
        langRect_.left = static_cast<LONG>(right - std::max(1.0F, languageWidth + 2.0F));
    } else {
        langRect_.left = static_cast<LONG>(left);
        langRect_.right = static_cast<LONG>(left + std::max(1.0F, languageWidth + 2.0F));
    }
    langRect_.top = static_cast<LONG>(footerTop);
    langRect_.bottom = static_cast<LONG>(footerBottom);
    context->DrawText(kLanguageToggleText, static_cast<UINT32>(std::size(kLanguageToggleText) - 1),
                      aboutFormat.Get(), D2D1::RectF(left, footerTop, right, footerBottom),
                      hoveredLang_ ? holidayBrush.Get() : linkBrush.Get(),
                      D2D1_DRAW_TEXT_OPTIONS_NONE, DWRITE_MEASURING_MODE_NATURAL);

    if (hoveredLink_ >= static_cast<int>(links_.size())) {
        hoveredLink_ = -1;
    }

    const HRESULT drawResult = context->EndDraw();
    if (FAILED(drawResult)) {
        return false;
    }
    return surface_.Present();
}

void TooltipWindow::SetTheme(const ThemeSettings& theme) {
    theme_ = theme;
    Refresh();
}

void TooltipWindow::SetEnglish(bool enabled) {
    if (english_ == enabled && pendingEnglish_ == enabled) {
        return;
    }
    if (languageTransition_ && english_ == enabled) {
        // The user changed their mind before the midpoint: the old language is
        // still the one on screen, so cancel the fade instead of flashing the
        // card back to full opacity halfway through it.
        pendingEnglish_ = enabled;
        languageTransition_ = false;
        StopAnimationTimer();
        motion_.ApplyFrame(255, 0);
        return;
    }
    pendingEnglish_ = enabled;
    if (!motion_.IsVisible() || motion_.phase() != CardMotion::Phase::Shown) {
        // Nothing is on screen to animate, or an entrance/exit is already
        // running: switch immediately so the next frame is already correct.
        english_ = enabled;
        languageTransition_ = false;
        if (motion_.IsVisible()) {
            Refresh();
        }
        return;
    }
    BeginLanguageTransition();
}

void TooltipWindow::BeginLanguageTransition() {
    languageTransition_ = true;
    languageSwitched_ = false;
    languageTransitionStart_ = GetTickCount64();
    StartAnimationTimer();
}

void TooltipWindow::AnimateLanguageTransition() {
    // A short fade-out, swap, fade-in. The card keeps its screen position and
    // size until the midpoint, so the change reads as one smooth repaint rather
    // than a jump between two layouts.
    constexpr double kFadeOutMs = 80.0;
    constexpr double kFadeInMs = 140.0;
    constexpr double kTotalMs = kFadeOutMs + kFadeInMs;
    const double elapsed = static_cast<double>(GetTickCount64() - languageTransitionStart_);

    if (!languageSwitched_ && elapsed >= kFadeOutMs) {
        english_ = pendingEnglish_;
        languageSwitched_ = true;
        Render(lastContent_, lastClock_, lastMonitor_, lastDpi_);
    }

    int alpha = 255;
    if (elapsed < kFadeOutMs) {
        const double t = std::clamp(elapsed / kFadeOutMs, 0.0, 1.0);
        const double eased = 1.0 - std::pow(1.0 - t, 2.0);
        alpha = static_cast<int>(std::lround(255.0 * (1.0 - eased)));
    } else {
        const double t = std::clamp((elapsed - kFadeOutMs) / kFadeInMs, 0.0, 1.0);
        const double eased = 1.0 - std::pow(1.0 - t, 3.0);
        alpha = static_cast<int>(std::lround(255.0 * eased));
    }

    if (elapsed >= kTotalMs) {
        alpha = 255;
        languageTransition_ = false;
        StopAnimationTimer();
    }
    motion_.ApplyFrame(alpha, 0);
}

void TooltipWindow::Refresh() {
    if (window_ == nullptr || !motion_.IsVisible()) {
        return;
    }
    if (!Render(lastContent_, lastClock_, lastMonitor_, lastDpi_)) {
        return;
    }
    SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    if (!languageTransition_) {
        motion_.ApplyFrame(motion_.alpha(), 0);
    }
}

int TooltipWindow::HitTestLink(POINT screenPoint) const {
    if (window_ == nullptr || links_.empty()) {
        return -1;
    }
    POINT point = screenPoint;
    if (ScreenToClient(window_, &point) == 0) {
        return -1;
    }
    for (size_t index = 0; index < links_.size(); ++index) {
        if (PtInRect(&links_[index].rect, point) != 0) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

void TooltipWindow::HandleMouseMove(POINT screenPoint) {
    const int hit = HitTestLink(screenPoint);
    POINT point = screenPoint;
    const bool overControl = window_ != nullptr && ScreenToClient(window_, &point) != FALSE;
    const bool overGithub = overControl && PtInRect(&githubRect_, point) != FALSE;
    const bool overLang = overControl && PtInRect(&langRect_, point) != FALSE;
    if (hit != hoveredLink_ || overGithub != hoveredGithub_ || overLang != hoveredLang_) {
        hoveredLink_ = hit;
        hoveredGithub_ = overGithub;
        hoveredLang_ = overLang;
        Refresh();
    }

    SetCursor(LoadCursorW(nullptr, (hit >= 0 || overGithub || overLang) ? IDC_HAND : IDC_ARROW));
}

void TooltipWindow::HandleClick(POINT screenPoint) {
    if (window_ != nullptr) {
        POINT point = screenPoint;
        if (ScreenToClient(window_, &point) != FALSE) {
            if (PtInRect(&githubRect_, point) != FALSE) {
                ShellExecuteW(nullptr, L"open", kGithubUrl, nullptr, nullptr, SW_SHOWNORMAL);
                return;
            }
            if (PtInRect(&langRect_, point) != FALSE) {
                if (languageHandler_) {
                    languageHandler_();
                }
                return;
            }
        }
    }
    const int hit = HitTestLink(screenPoint);
    if (hit < 0 || static_cast<size_t>(hit) >= links_.size()) {
        return;
    }
    const LinkHit& link = links_[static_cast<size_t>(hit)];
    const std::wstring url = link.url.empty() ? GoogleSearchUrl(link.text) : link.url;
    if (!url.empty()) {
        ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

bool TooltipWindow::ContainsPoint(POINT point, int tolerance) const {
    if (window_ == nullptr || !motion_.IsVisible()) {
        return false;
    }
    RECT rect{};
    if (GetWindowRect(window_, &rect) == 0) {
        return false;
    }
    // A small tolerance keeps the card open while the pointer just grazes its
    // edge, so a slip of the mouse no longer makes the whole popover vanish.
    if (tolerance > 0) {
        InflateRect(&rect, tolerance, tolerance);
    }
    return PtInRect(&rect, point) != FALSE;
}

LRESULT CALLBACK TooltipWindow::WindowProc(HWND window, UINT message, WPARAM wParam,
                                           LPARAM lParam) {
    return WindowProcDispatch<TooltipWindow>(window, message, wParam, lParam,
                                             &TooltipWindow::HandleMessage);
}

LRESULT TooltipWindow::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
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
            return MA_NOACTIVATE;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT track{};
            track.cbSize = sizeof(track);
            track.dwFlags = TME_LEAVE;
            track.hwndTrack = window;
            TrackMouseEvent(&track);
            POINT point{};
            GetCursorPos(&point);
            HandleMouseMove(point);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT point{};
            GetCursorPos(&point);
            HandleClick(point);
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
            return 0;
        case WM_MOUSELEAVE:
            if (hoveredLink_ >= 0 || hoveredGithub_ || hoveredLang_) {
                hoveredLink_ = -1;
                hoveredGithub_ = false;
                hoveredLang_ = false;
                Refresh();
            }
            return 0;
        case WM_SETCURSOR:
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

bool TooltipWindow::Show(const PopoverContent& content, const RECT& clock, const RECT& monitor,
                         UINT dpi) {
    if (window_ == nullptr || content.jalali.year == 0) {
        return false;
    }
    lastContent_ = content;
    lastClock_ = clock;
    lastMonitor_ = monitor;
    lastDpi_ = dpi;
    hoveredLink_ = -1;
    hoveredGithub_ = false;
    hoveredLang_ = false;
    languageTransition_ = false;
    english_ = pendingEnglish_;
    if (!Render(content, clock, monitor, dpi)) {
        return false;
    }

    motion_.BeginShow(slideDistance_, above_ ? 1 : -1);
    StartAnimationTimer();

    SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    if (IsWindowVisible(window_) == 0) {
        ShowWindow(window_, SW_SHOWNOACTIVATE);
    }
    return true;
}

bool TooltipWindow::Update(const PopoverContent& content, const RECT& clock, const RECT& monitor,
                           UINT dpi) {
    if (window_ == nullptr || content.jalali.year == 0 || !motion_.IsVisible()) {
        return false;
    }
    lastContent_ = content;
    lastClock_ = clock;
    lastMonitor_ = monitor;
    lastDpi_ = dpi;
    if (!Render(content, clock, monitor, dpi)) {
        return false;
    }
    SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    if (!languageTransition_) {
        motion_.ApplyFrame(motion_.alpha(), 0);
    }
    if (IsWindowVisible(window_) == 0) {
        ShowWindow(window_, SW_SHOWNOACTIVATE);
    }
    return true;
}

void TooltipWindow::Hide() {
    if (!motion_.IsVisible() || motion_.phase() == CardMotion::Phase::Hiding) {
        return;
    }
    languageTransition_ = false;
    hoveredLink_ = -1;
    hoveredGithub_ = false;
    hoveredLang_ = false;
    motion_.BeginHide(motion_.alpha(), slideDistance_, above_ ? 1 : -1);
    StartAnimationTimer();
}

void TooltipWindow::HideNow() {
    StopAnimationTimer();
    languageTransition_ = false;
    hoveredLink_ = -1;
    hoveredGithub_ = false;
    hoveredLang_ = false;
    motion_.HideNow();
    if (window_ != nullptr) {
        ShowWindow(window_, SW_HIDE);
    }
}

void TooltipWindow::EnsureTopMost() {
    if (window_ == nullptr || !motion_.IsVisible() || (IsWindowVisible(window_) == 0)) {
        return;
    }
    SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

void TooltipWindow::Animate() {
    if (languageTransition_) {
        AnimateLanguageTransition();
        return;
    }
    if (!motion_.IsAnimating()) {
        StopAnimationTimer();
        return;
    }
    if (motion_.Tick()) {
        if (motion_.phase() == CardMotion::Phase::Hidden) {
            ShowWindow(window_, SW_HIDE);
        }
        StopAnimationTimer();
    }
}

void TooltipWindow::StartAnimationTimer() {
    if (window_ == nullptr) {
        return;
    }
    KillTimer(window_, kAnimationTimerId);
    SetTimer(window_, kAnimationTimerId, 15, nullptr);
}

void TooltipWindow::StopAnimationTimer() {
    if (window_ != nullptr) {
        KillTimer(window_, kAnimationTimerId);
    }
}

}  // namespace segah
