#include "clock_app.hpp"

#include <winreg.h>

#include <algorithm>
#include <cwchar>
#include <iterator>
#include <string>

#include "app_messages.hpp"
#include "resource_ids.hpp"
#include "window_proc.hpp"

namespace segah {
namespace {

constexpr wchar_t kMessageWindowClass[] = L"UmiCalendarMessageWindow";

// Run-at-logon entry that the tray menu toggles. It lives in the current user's
// own Run key, so it never needs elevation and is easy to remove again.
constexpr wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"UmiCalendar";

std::wstring QuotedExecutablePath() {
    wchar_t buffer[MAX_PATH * 2]{};
    const DWORD length = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    if (length == 0 || length >= std::size(buffer)) {
        return {};
    }
    return L"\"" + std::wstring(buffer, length) + L"\"";
}

bool StartupEntryEnabled() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t value[1024]{};
    DWORD bytes = sizeof(value);
    DWORD type = 0;
    const LONG status = RegQueryValueExW(key, kRunValueName, nullptr, &type,
                                         reinterpret_cast<BYTE*>(value), &bytes);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS || type != REG_SZ) {
        return false;
    }
    const std::wstring command = QuotedExecutablePath();
    return !command.empty() && command == value;
}

bool SetStartupEntry(bool enabled) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS) {
        return false;
    }
    LONG status = ERROR_SUCCESS;
    const std::wstring command = QuotedExecutablePath();
    if (!enabled) {
        status = RegDeleteValueW(key, kRunValueName);
        if (status == ERROR_FILE_NOT_FOUND) {
            status = ERROR_SUCCESS;
        }
    } else if (command.empty()) {
        status = ERROR_INVALID_PARAMETER;
    } else {
        status = RegSetValueExW(key, kRunValueName, 0, REG_SZ,
                                reinterpret_cast<const BYTE*>(command.c_str()),
                                static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    }
    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}

// Running at logon is on unless the user turns it off, so a fresh copy starts
// itself with Windows. The choice is remembered separately from the Run entry,
// otherwise an unchecked menu item would silently come back on the next launch.
constexpr wchar_t kSettingsKeyPath[] = L"Software\\AyubSoftware\\Segah";
constexpr wchar_t kStartAtLogonValue[] = L"StartAtLogon";

bool StartAtLogonPreferred() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kSettingsKeyPath, 0, KEY_QUERY_VALUE, &key) !=
        ERROR_SUCCESS) {
        return true;
    }
    DWORD value = 0;
    DWORD bytes = sizeof(value);
    DWORD type = 0;
    const LONG status = RegQueryValueExW(key, kStartAtLogonValue, nullptr, &type,
                                         reinterpret_cast<BYTE*>(&value), &bytes);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS || type != REG_DWORD || bytes != sizeof(value)) {
        return true;
    }
    return value != 0;
}

void RememberStartAtLogon(bool enabled) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kSettingsKeyPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                        &key, nullptr) != ERROR_SUCCESS) {
        return;
    }
    const DWORD value = enabled ? 1 : 0;
    RegSetValueExW(key, kStartAtLogonValue, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value),
                   sizeof(value));
    RegCloseKey(key);
}

constexpr wchar_t kDarkThemeValue[] = L"DarkTheme";

bool DarkThemePreferred() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kSettingsKeyPath, 0, KEY_QUERY_VALUE, &key) !=
        ERROR_SUCCESS) {
        return true;
    }
    DWORD value = 1;
    DWORD bytes = sizeof(value);
    DWORD type = 0;
    const LONG status = RegQueryValueExW(key, kDarkThemeValue, nullptr, &type,
                                         reinterpret_cast<BYTE*>(&value), &bytes);
    RegCloseKey(key);
    return status != ERROR_SUCCESS || type != REG_DWORD || bytes != sizeof(value) || value != 0;
}

void RememberDarkTheme(bool enabled) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kSettingsKeyPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                        &key, nullptr) != ERROR_SUCCESS) {
        return;
    }
    const DWORD value = enabled ? 1 : 0;
    RegSetValueExW(key, kDarkThemeValue, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value),
                   sizeof(value));
    RegCloseKey(key);
}

constexpr wchar_t kGlassThemeValue[] = L"GlassTheme";
constexpr wchar_t kEnglishValue[] = L"EnglishLanguage";
constexpr wchar_t kSuppressNativeClockValue[] = L"SuppressNativeClock";

bool ReadFlag(const wchar_t* name, bool fallback) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kSettingsKeyPath, 0, KEY_QUERY_VALUE, &key) !=
        ERROR_SUCCESS) {
        return fallback;
    }
    DWORD value = 0;
    DWORD bytes = sizeof(value);
    DWORD type = 0;
    const LONG status =
        RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(&value), &bytes);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS || type != REG_DWORD || bytes != sizeof(value)) {
        return fallback;
    }
    return value != 0;
}

void WriteFlag(const wchar_t* name, bool enabled) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kSettingsKeyPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                        &key, nullptr) != ERROR_SUCCESS) {
        return;
    }
    const DWORD value = enabled ? 1 : 0;
    RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
    RegCloseKey(key);
}

bool SameOccasions(const std::vector<Occasion>& a, const std::vector<Occasion>& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t index = 0; index < a.size(); ++index) {
        if (a[index].text != b[index].text || a[index].url != b[index].url ||
            a[index].holiday != b[index].holiday) {
            return false;
        }
    }
    return true;
}

bool SameContent(const PopoverContent& a, const PopoverContent& b) {
    return a.hasHijri == b.hasHijri && a.holiday == b.holiday && a.holidayKnown == b.holidayKnown &&
           a.fromApi == b.fromApi && SameOccasions(a.occasions, b.occasions) &&
           a.jalali.year == b.jalali.year && a.jalali.month == b.jalali.month &&
           a.jalali.day == b.jalali.day && a.gregorian.year == b.gregorian.year &&
           a.gregorian.month == b.gregorian.month && a.gregorian.day == b.gregorian.day &&
           a.hijri.year == b.hijri.year && a.hijri.month == b.hijri.month &&
           a.hijri.day == b.hijri.day && a.jalaliMonthName == b.jalaliMonthName &&
           a.gregorianMonthName == b.gregorianMonthName && a.hijriMonthName == b.hijriMonthName &&
           a.weekday == b.weekday;
}

bool SameDate(const Date& a, const Date& b) {
    return a.year == b.year && a.month == b.month && a.day == b.day;
}

bool SameSnapshot(const CalendarSnapshot& a, const CalendarSnapshot& b) {
    return a.valid == b.valid && SameDate(a.jalali, b.jalali) &&
           SameDate(a.gregorian, b.gregorian) && SameDate(a.hijri, b.hijri) &&
           a.jalaliMonthName == b.jalaliMonthName && a.hijriMonthName == b.hijriMonthName &&
           a.holiday == b.holiday && SameOccasions(a.occasions, b.occasions);
}

bool IsNativeTooltipClass(const wchar_t* className) {
    static const wchar_t* const kTooltipClasses[] = {
        L"tooltips_class32",
        L"XamlExplorerHostIslandWindow",
        L"Xaml_WindowedPopupClass",
        L"Windows.UI.Core.CoreWindow",
        L"Microsoft.UI.Content.DesktopChildSiteBridge",
        L"DirectUIHWND",
    };
    return std::any_of(std::begin(kTooltipClasses), std::end(kTooltipClasses),
                       [&](const wchar_t* candidate) { return wcscmp(className, candidate) == 0; });
}

// The window classes the modern shell uses for its taskbar flyouts. Only these
// are ever hidden by the fallback sweep, so ordinary tooltips and unrelated
// DirectUI surfaces are left alone.
bool IsNativeFlyoutClass(const wchar_t* className) {
    static const wchar_t* const kFlyoutClasses[] = {
        L"XamlExplorerHostIslandWindow",
        L"Xaml_WindowedPopupClass",
        L"Windows.UI.Core.CoreWindow",
        L"Microsoft.UI.Content.DesktopChildSiteBridge",
        L"Windows.UI.Composition.DesktopWindowContentBridge",
    };
    return std::any_of(std::begin(kFlyoutClasses), std::end(kFlyoutClasses),
                       [&](const wchar_t* candidate) { return wcscmp(className, candidate) == 0; });
}

struct FlyoutEnumContext {
    ClockApp* owner = nullptr;
};

}  // namespace

ClockApp* ClockApp::mouseHookOwner_ = nullptr;

ClockApp::ClockApp(HINSTANCE instance) : instance_(instance) {}

ClockApp::~ClockApp() {
    Shutdown();
}

bool ClockApp::Initialize() {
    if (instance_ == nullptr) {
        return false;
    }

    icon_ = LoadIconW(instance_, MAKEINTRESOURCEW(IDI_APP_ICON));
    if (icon_ == nullptr) {
        icon_ = LoadIconW(nullptr, IDI_APPLICATION);
    }
    if (icon_ == nullptr) {
        return false;
    }

    taskbarCreatedMessage_ = RegisterWindowMessageW(L"TaskbarCreated");

    if (!CreateMessageWindow()) {
        return false;
    }
    if (!graphics_.Initialize(instance_)) {
        return false;
    }
    if (!tooltip_.Create(graphics_, instance_)) {
        return false;
    }
    darkTheme_ = DarkThemePreferred();
    glassTheme_ = ReadFlag(kGlassThemeValue, false);
    englishLanguage_ = ReadFlag(kEnglishValue, false);
    suppressNativeClock_ = ReadFlag(kSuppressNativeClockValue, false);
    tooltip_.SetTheme(CurrentTheme());
    tooltip_.SetEnglish(englishLanguage_);
    tooltip_.SetLanguageHandler([this] {
        englishLanguage_ = !englishLanguage_;
        WriteFlag(kEnglishValue, englishLanguage_);
        tooltip_.SetEnglish(englishLanguage_);
        trayPanel_.SetState(CurrentTrayPanelState());
    });
    if (!about_.Create(graphics_, instance_)) {
        return false;
    }
    about_.SetTheme(CurrentTheme());
    if (!trayPanel_.Create(graphics_, instance_)) {
        return false;
    }
    trayPanel_.SetCommandHandler([this](UINT command) { HandleTrayCommand(command); });

    // The tray toggle starts out checked, so a fresh copy registers itself for
    // logon; an earlier "off" choice is respected and never re-enabled here.
    if (StartAtLogonPreferred()) {
        SetStartupEntry(true);
    }

    locator_.Start();
    calendar_.Start();
    calendar_.RequestToday();
    AddTrayIcon();

    // Every click is checked at once against the cards, so a click on any other
    // window closes them immediately instead of waiting for the pointer to
    // wander away on its own. A failure here only loses that shortcut.
    mouseHookOwner_ = this;
    mouseHook_ = SetWindowsHookExW(WH_MOUSE_LL, MouseHookProc, instance_, 0);

    pollTimerId_ = SetTimer(window_, kPollTimerId, kPollIntervalMs, nullptr);
    return pollTimerId_ != 0;
}

bool ClockApp::CreateMessageWindow() {
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hInstance = instance_;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kMessageWindowClass;

    if (RegisterClassExW(&windowClass) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    // A 1x1 window gives the tray menu a real foreground owner. It is moved
    // completely off screen and is never shown to the user.
    window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_LAYERED, kMessageWindowClass, L"Umi Calendar",
                              WS_POPUP, -32000, -32000, 1, 1, nullptr, nullptr, instance_, this);
    if (window_ == nullptr) {
        return false;
    }
    ShowWindow(window_, SW_SHOWNOACTIVATE);
    return true;
}

int ClockApp::Run() {
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    Shutdown();
    return static_cast<int>(message.wParam);
}

void ClockApp::Shutdown() {
    if (shuttingDown_) {
        return;
    }
    shuttingDown_ = true;

    if (mouseHook_ != nullptr) {
        UnhookWindowsHookEx(mouseHook_);
        mouseHook_ = nullptr;
    }
    if (mouseHookOwner_ == this) {
        mouseHookOwner_ = nullptr;
    }

    if (pollTimerId_ != 0 && window_ != nullptr) {
        KillTimer(window_, kPollTimerId);
        pollTimerId_ = 0;
    }

    tooltip_.Destroy();
    about_.Destroy();
    trayPanel_.Destroy();
    graphics_.Shutdown();
    calendar_.Stop();
    locator_.Stop();
    tray_.Remove();

    if (window_ != nullptr) {
        DestroyWindow(window_);
        window_ = nullptr;
    }
    UnregisterClassW(kMessageWindowClass, instance_);
}

LRESULT CALLBACK ClockApp::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    return WindowProcDispatch<ClockApp>(window, message, wParam, lParam, &ClockApp::HandleMessage);
}

LRESULT ClockApp::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_TIMER:
            if (wParam == kPollTimerId) {
                OnPoll();
                return 0;
            }
            break;
        case kTrayCallbackMessage:
            OnTrayEvent(lParam);
            return 0;
        case WM_COMMAND:
            HandleTrayCommand(LOWORD(wParam));
            return 0;
        case WM_CLOSE:
            Shutdown();
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        case WM_QUERYENDSESSION:
            return TRUE;
        case WM_ENDSESSION:
            if (wParam != 0) {
                Shutdown();
            }
            return 0;
        case WM_TIMECHANGE:
        case WM_DISPLAYCHANGE:
        case WM_SETTINGCHANGE:
        case WM_DPICHANGED:
            ResetHover();
            return 0;
        case WM_POWERBROADCAST:
            if (wParam == PBT_APMSUSPEND) {
                ResetHover();
            }
            return TRUE;
        default:
            break;
    }

    if (taskbarCreatedMessage_ != 0 && message == taskbarCreatedMessage_) {
        AddTrayIcon();
        ResetHover();
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

const ClockPlacement& ClockApp::PreferredPlacement() const {
    if (placement_.valid) {
        return placement_;
    }
    for (const ClockPlacement& candidate : placements_) {
        if (candidate.valid) {
            return candidate;
        }
    }
    return placement_;
}

void ClockApp::OnPoll() {
    if (shuttingDown_) {
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (!tray_.IsAdded() && now - lastTrayRetryTick_ >= kTrayRetryIntervalMs) {
        AddTrayIcon();
    }
    calendar_.RequestToday();

    // Keep the cards above every other window, including other topmost ones
    // that appear later (taskbar flyouts, notifications, full-screen apps).
    if (now - lastTopMostTick_ >= kTopMostReassertIntervalMs) {
        lastTopMostTick_ = now;
        tooltip_.EnsureTopMost();
        about_.EnsureTopMost();
        trayPanel_.EnsureTopMost();
    }

    {
        const auto found = locator_.Placements();
        std::lock_guard<std::mutex> lock(placementsMutex_);
        placements_ = found;
    }

    POINT cursor{};
    const bool haveCursor = GetCursorPos(&cursor) != FALSE;

    // The active placement is the taskbar whose clock sits under the cursor.
    // While the pointer is elsewhere (on the popover, say) the previous one is
    // kept as long as its taskbar still exists, so the card does not jump.
    bool foundUnderCursor = false;
    if (haveCursor) {
        for (const ClockPlacement& candidate : placements_) {
            if (!candidate.valid) {
                continue;
            }
            RECT hit = candidate.clock;
            InflateRect(&hit, 1, 1);
            if (PtInRect(&hit, cursor) != FALSE) {
                placement_ = candidate;
                foundUnderCursor = true;
                break;
            }
        }
    }
    if (!foundUnderCursor) {
        bool stillThere = false;
        for (const ClockPlacement& candidate : placements_) {
            if (candidate.taskbarWindow == placement_.taskbarWindow && candidate.valid) {
                placement_ = candidate;
                stillThere = true;
                break;
            }
        }
        if (!stillThere) {
            placement_ = {};
            for (const ClockPlacement& candidate : placements_) {
                if (candidate.valid) {
                    placement_ = candidate;
                    break;
                }
            }
        }
    }

    RefreshPopoverContent(calendar_.Snapshot());

    // The tray panel owns the screen while it is open: the popover stays away
    // until it closes, so the two cards never compete for the same corner.
    if (trayPanel_.IsVisible()) {
        return;
    }

    // While the About card is up it owns the screen: the calendar popover goes
    // away at once, without its closing animation, and stays away until the user
    // comes back, instead of lingering beside or behind the About card.
    RECT aboutRect{};
    if (about_.ScreenRect(aboutRect)) {
        if (hovering_ || tooltip_.IsVisible()) {
            hovering_ = false;
            hasShownContent_ = false;
            tooltip_.HideNow();
        }
        return;
    }

    // First run after install: keep the popover on screen until the user
    // clicks outside or moves onto the clock, where normal hover takes over.
    if (revealOnStart_ && haveCursor && placement_.valid && CursorOverClock(placement_, cursor)) {
        revealOnStart_ = false;
    }
    if (revealOnStart_) {
        if (placement_.valid && placement_.taskbarVisible) {
            if (!tooltip_.IsVisible()) {
                if (tooltip_.Show(popoverContent_, placement_.clock, placement_.monitor,
                                  placement_.dpi)) {
                    shownContent_ = popoverContent_;
                    hasShownContent_ = true;
                    hovering_ = true;
                }
            } else if (hasShownContent_ && !SameContent(shownContent_, popoverContent_) &&
                       tooltip_.Update(popoverContent_, placement_.clock, placement_.monitor,
                                       placement_.dpi)) {
                shownContent_ = popoverContent_;
            }
            return;
        }
    }

    if (!haveCursor || !placement_.valid || !placement_.taskbarVisible) {
        ResetHover();
        return;
    }

    const PopoverContent& content = popoverContent_;
    const bool overClock = CursorOverClock(placement_, cursor);
    // The card stays open while the pointer travels from the clock to one of
    // the events, so its links can be clicked without the popover vanishing.
    // It also forgives a near miss: within a short distance of the card or of
    // the About card the popover waits, and only a clear move away closes it.
    const int dpi = placement_.dpi != 0 ? static_cast<int>(placement_.dpi) : 96;
    const int proximity = std::max(10, ((34 * dpi) + 48) / 96);
    const auto nearRect = [proximity](RECT rect, POINT point) {
        InflateRect(&rect, proximity, proximity);
        return PtInRect(&rect, point) != FALSE;
    };
    const bool overPopover = tooltip_.IsVisible() && tooltip_.ContainsPoint(cursor, proximity);
    const bool nearAbout = about_.ScreenRect(aboutRect) && nearRect(aboutRect, cursor);
    if (!overClock && !overPopover && !nearAbout) {
        clickSuppressed_ = false;
        ResetHover();
        return;
    }

    // A click on the clock belongs to Windows: it opens the calendar flyout.
    // Do not immediately cover that flyout with our own popover. Wait until
    // the pointer actually leaves the clock before offering the popover again.
    // When the replacement is active the low-level hook has already swallowed
    // the click, so there is no native flyout to avoid and the card may open.
    if (overClock && !NativeSuppressionActive()) {
        if (GetAsyncKeyState(VK_LBUTTON) < 0 || GetAsyncKeyState(VK_RBUTTON) < 0 ||
            GetAsyncKeyState(VK_MBUTTON) < 0) {
            clickSuppressed_ = true;
            ResetHover();
            return;
        }
        if (clickSuppressed_) {
            ResetHover();
            return;
        }
    }

    // The fallback sweep only runs while the replacement is on, the pointer is
    // actually near the clock or the card, and a little time has passed since
    // the last sweep. It never runs on every poll tick.
    if (NativeSuppressionActive() && (overClock || tooltip_.IsVisible()) &&
        now - lastNativeSweepTick_ >= kNativeSweepIntervalMs) {
        lastNativeSweepTick_ = now;
        SuppressNativeClockTooltip();
    }
    if (!TaskbarIsUnderClock(placement_)) {
        ResetHover();
        return;
    }

    ULONGLONG hoverSince = hoverSinceTick_.load(std::memory_order_relaxed);
    if (hoverSince == 0) {
        hoverSinceTick_.store(now, std::memory_order_relaxed);
        hoverSince = now;
    }

    // A click on the date belongs to Windows, so a pointer that is only passing
    // over it should not open the card. Require a short steady hover first.
    if (!tooltip_.IsVisible() && now - hoverSince < kPopoverHoverDelayMs) {
        return;
    }

    // Do not open the popover with the local fallback while the first API
    // answer of the day is still on its way: when it lands a moment later the
    // card would visibly grow by a row (the Hijri date). A short wait keeps
    // the card stable; if the request takes longer, show the fallback anyway.
    if (!tooltip_.IsVisible() && !content.fromApi && calendar_.IsPending() &&
        now - hoverSince < kPopoverDataWaitMs) {
        return;
    }

    // The card is only considered open once Show() actually succeeded, so a
    // failed surface or render never leaves hovering_ stuck true and the next
    // poll keeps retrying the entrance instead of assuming it is on screen.
    if (!tooltip_.IsVisible()) {
        if (tooltip_.Show(content, placement_.clock, placement_.monitor, placement_.dpi)) {
            hovering_ = true;
            shownContent_ = content;
            hasShownContent_ = true;
        } else {
            hovering_ = false;
        }
        return;
    }

    hovering_ = true;
    if (hasShownContent_ && !SameContent(shownContent_, content) &&
        tooltip_.Update(content, placement_.clock, placement_.monitor, placement_.dpi)) {
        shownContent_ = content;
    }
}

void ClockApp::RefreshPopoverContent(const CalendarSnapshot& snapshot) {
    SYSTEMTIME localTime{};
    GetLocalTime(&localTime);
    const Date today{
        static_cast<int>(localTime.wYear),
        static_cast<int>(localTime.wMonth),
        static_cast<int>(localTime.wDay),
    };
    if (contentDayValid_ && SameDate(contentDay_, today) &&
        SameSnapshot(contentSnapshot_, snapshot)) {
        return;
    }
    popoverContent_ = MakePopoverContent(snapshot);
    contentSnapshot_ = snapshot;
    contentDay_ = today;
    contentDayValid_ = true;
}

bool ClockApp::NativeSuppressionActive() const {
    // The replacement is opt-in and only exists while the app is running, so
    // Windows keeps its own clock untouched unless the user turned this on.
    return suppressNativeClock_ && !shuttingDown_;
}

RECT ClockApp::PlacementBounds(const ClockPlacement& placement) {
    // The shell flyout opens above the clock and is much wider and taller than
    // the clock button, so the sweep watches a generous band above it. The band
    // is scaled with the taskbar's DPI: a 100% monitor and a 200% monitor need
    // very different heights for the same flyout.
    const int dpi = placement.dpi != 0 ? static_cast<int>(placement.dpi) : 96;
    const int horizontal = std::max(32, MulDiv(40, dpi, 96));
    const int vertical = std::max(260, MulDiv(460, dpi, 96));
    RECT bounds = placement.clock;
    bounds.left -= horizontal;
    bounds.right += horizontal;
    bounds.top -= vertical;
    bounds.bottom += MulDiv(8, dpi, 96);
    return bounds;
}

bool ClockApp::ShouldSuppressNativeFlyout(HWND window) const {
    if (!NativeSuppressionActive() || window == nullptr || IsWindowVisible(window) == 0) {
        return false;
    }
    DWORD processId = 0;
    GetWindowThreadProcessId(window, &processId);
    if (processId == GetCurrentProcessId()) {
        return false;
    }
    wchar_t className[64]{};
    if (GetClassNameW(window, className, static_cast<int>(std::size(className))) == 0) {
        return false;
    }
    // The calendar flyout is one of the XAML hosts; the little hover tooltip is
    // a plain tooltips_class32 window. Both are replaced while the switch is on,
    // but each has its own size envelope so unrelated popups survive.
    const bool flyoutClass = IsNativeFlyoutClass(className);
    const bool tooltipClass = wcscmp(className, L"tooltips_class32") == 0;
    if (!flyoutClass && !tooltipClass) {
        return false;
    }
    RECT rect{};
    if (GetWindowRect(window, &rect) == 0) {
        return false;
    }
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    if (width <= 0 || height <= 0) {
        return false;
    }
    const ClockPlacement& placement = PreferredPlacement();
    if (!placement.valid) {
        return false;
    }
    const int dpi = placement.dpi != 0 ? static_cast<int>(placement.dpi) : 96;
    // The calendar flyout is a large panel; a tiny XAML popup is something else.
    if (flyoutClass && (width < 140 || height < 100)) {
        return false;
    }
    // A tooltip is small; anything bigger is not the clock's own hint.
    if (tooltipClass && (width > MulDiv(480, dpi, 96) || height > MulDiv(200, dpi, 96))) {
        return false;
    }
    RECT overlap{};
    const RECT bounds = PlacementBounds(placement);
    return IntersectRect(&overlap, &rect, &bounds) != 0;
}

BOOL CALLBACK ClockApp::HideNativeFlyoutProc(HWND window, LPARAM lParam) {
    auto const* context = reinterpret_cast<FlyoutEnumContext*>(lParam);
    if (context == nullptr || context->owner == nullptr) {
        return TRUE;
    }
    if (context->owner->ShouldSuppressNativeFlyout(window)) {
        ShowWindow(window, SW_HIDE);
    }
    return TRUE;
}

void ClockApp::SuppressNativeClockTooltip() {
    if (!NativeSuppressionActive()) {
        return;
    }
    FlyoutEnumContext context;
    context.owner = this;
    EnumWindows(HideNativeFlyoutProc, reinterpret_cast<LPARAM>(&context));
}

void ClockApp::ResetHover() {
    hoverSinceTick_.store(0, std::memory_order_relaxed);
    hovering_ = false;
    hasShownContent_ = false;
    tooltip_.Hide();
}

bool ClockApp::HandleClockClick(POINT screenPoint) {
    if (!NativeSuppressionActive()) {
        return false;
    }
    // Look at the live placement list rather than the cached one, so a click
    // that lands right after a taskbar rebuild is still recognised.
    std::vector<ClockPlacement> placements;
    {
        std::lock_guard<std::mutex> lock(placementsMutex_);
        placements = placements_;
    }
    for (const ClockPlacement& candidate : placements) {
        if (candidate.valid && CursorOverClock(candidate, screenPoint)) {
            placement_ = candidate;
            // A click is also a request to see the card, so the next poll may
            // skip the steady-hover delay and show it at once.
            const ULONGLONG now = GetTickCount64();
            hoverSinceTick_.store(now > kPopoverHoverDelayMs ? now - kPopoverHoverDelayMs : 1,
                                  std::memory_order_relaxed);
            return true;
        }
    }
    return false;
}

LRESULT CALLBACK ClockApp::MouseHookProc(int code, WPARAM wParam, LPARAM lParam) {
    ClockApp* const self = mouseHookOwner_;
    if (code == HC_ACTION && self != nullptr) {
        const bool down = wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN ||
                          wParam == WM_MBUTTONDOWN || wParam == WM_XBUTTONDOWN;
        const bool up = wParam == WM_LBUTTONUP || wParam == WM_RBUTTONUP ||
                        wParam == WM_MBUTTONUP || wParam == WM_XBUTTONUP;
        if (down || up) {
            const auto* const info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
            if (info != nullptr) {
                // Only the left click opens the shell calendar. Both halves are
                // swallowed while the replacement is on; splitting them would
                // let the shell still react to the remaining half. Right and
                // middle clicks keep their normal taskbar meaning.
                const bool left = wParam == WM_LBUTTONDOWN || wParam == WM_LBUTTONUP;
                if (left && self->HandleClockClick(info->pt)) {
                    return 1;
                }
                if (down) {
                    self->DismissForOutsideClick(info->pt);
                }
            }
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

// A click outside every card closes them all at once: the popover leaves the
// screen without its closing animation and the About card is hidden, so the
// window that was just clicked is never left with a lingering topmost card in
// front of it. A click inside a card belongs to that card, so its links and
// buttons keep working.
void ClockApp::DismissForOutsideClick(POINT screenPoint) {
    if (shuttingDown_) {
        return;
    }
    const bool popoverOpen = tooltip_.IsVisible();
    RECT aboutRect{};
    const bool aboutOpen = about_.ScreenRect(aboutRect);
    const bool panelOpen = trayPanel_.IsVisible();
    if (!popoverOpen && !aboutOpen && !panelOpen) {
        return;
    }
    if (panelOpen && trayPanel_.ContainsPoint(screenPoint)) {
        return;
    }
    if (popoverOpen && tooltip_.ContainsPoint(screenPoint)) {
        return;
    }
    if (aboutOpen && PtInRect(&aboutRect, screenPoint) != FALSE) {
        return;
    }
    if (panelOpen) {
        trayPanel_.Hide(false);
    }
    tooltip_.HideNow();
    about_.Hide(false);
    revealOnStart_ = false;
    ResetHover();
}

bool ClockApp::CursorOverClock(const ClockPlacement& placement, POINT cursor) {
    RECT hit = placement.clock;
    InflateRect(&hit, 1, 1);
    return PtInRect(&hit, cursor) != FALSE;
}

bool ClockApp::TaskbarIsUnderClock(const ClockPlacement& placement) {
    if (placement.taskbarWindow == nullptr) {
        return false;
    }
    const POINT center{
        (placement.clock.left + placement.clock.right) / 2,
        (placement.clock.top + placement.clock.bottom) / 2,
    };
    HWND hit = WindowFromPoint(center);
    if (hit == nullptr) {
        return false;
    }
    wchar_t className[64]{};
    if ((GetClassNameW(hit, className, static_cast<int>(std::size(className))) > 0) &&
        (IsNativeTooltipClass(className) || wcscmp(className, L"SegahTooltipWindow") == 0)) {
        return true;
    }

    return GetAncestor(hit, GA_ROOT) == placement.taskbarWindow;
}

void ClockApp::OnTrayEvent(LPARAM lParam) {
    if (shuttingDown_) {
        return;
    }
    const UINT event = LOWORD(lParam);
    if (event == WM_CONTEXTMENU || event == NIN_SELECT || event == NIN_KEYSELECT) {
        ShowTrayMenu();
    }
}

void ClockApp::AddTrayIcon() {
    lastTrayRetryTick_ = GetTickCount64();
    if (tray_.IsAdded() || window_ == nullptr || icon_ == nullptr) {
        return;
    }
    tray_.Add(window_, icon_, L"Umi Calendar");
}

TrayPanelState ClockApp::CurrentTrayPanelState() const {
    TrayPanelState state;
    state.darkTheme = darkTheme_;
    state.glassTheme = glassTheme_;
    state.english = englishLanguage_;
    state.startWithWindows = StartupEntryEnabled();
    state.suppressNativeClock = suppressNativeClock_;
    return state;
}

ThemeSettings ClockApp::CurrentTheme() const {
    ThemeSettings theme;
    theme.dark = darkTheme_;
    theme.glass = glassTheme_;
    return theme;
}

void ClockApp::ShowTrayMenu() {
    if (shuttingDown_ || window_ == nullptr) {
        return;
    }
    if (trayPanel_.IsVisible()) {
        trayPanel_.Hide();
        return;
    }
    // The low-level mouse hook closes the panel before the tray icon sees the
    // click, so a tray event that lands right after a close must not open it
    // again: that click was itself the request to close.
    if (trayPanel_.HiddenRecently(600)) {
        return;
    }
    ResetHover();

    POINT cursor{};
    GetCursorPos(&cursor);
    UINT dpi = placement_.dpi;
    if (dpi == 0 && window_ != nullptr) {
        dpi = GetDpiForWindow(window_);
    }
    trayPanel_.Show(cursor, dpi != 0 ? dpi : 96, CurrentTrayPanelState(), window_);
}

void ClockApp::HandleTrayCommand(UINT command) {
    if (shuttingDown_) {
        return;
    }
    switch (command) {
        case kTrayDarkThemeCommand:
            darkTheme_ = !darkTheme_;
            RememberDarkTheme(darkTheme_);
            tooltip_.SetTheme(CurrentTheme());
            about_.SetTheme(CurrentTheme());
            break;
        case kTrayGlassThemeCommand:
            glassTheme_ = !glassTheme_;
            WriteFlag(kGlassThemeValue, glassTheme_);
            tooltip_.SetTheme(CurrentTheme());
            about_.SetTheme(CurrentTheme());
            break;
        case kTrayEnglishCommand:
            englishLanguage_ = !englishLanguage_;
            WriteFlag(kEnglishValue, englishLanguage_);
            tooltip_.SetEnglish(englishLanguage_);
            break;
        case kTraySuppressNativeCommand:
            suppressNativeClock_ = !suppressNativeClock_;
            WriteFlag(kSuppressNativeClockValue, suppressNativeClock_);
            // Turning the replacement off restores Windows exactly as it was;
            // nothing was patched or unhooked, only a click filter was skipped.
            clickSuppressed_ = false;
            break;
        case kTrayStartupCommand: {
            const bool enabled = !StartupEntryEnabled();
            SetStartupEntry(enabled);
            RememberStartAtLogon(enabled);
            break;
        }
        case kTrayAboutCommand:
            ShowAbout();
            return;
        case kTrayExitCommand:
            Shutdown();
            return;
        default:
            return;
    }
    // Only the switches reach this line; they repaint the open panel with the
    // value that was just written.
    trayPanel_.SetState(CurrentTrayPanelState());
}

void ClockApp::ShowAbout() {
    if (shuttingDown_ || window_ == nullptr) {
        return;
    }
    ResetHover();
    // The About card is about to appear, so the popover must not be seen any
    // longer: it leaves the screen at once instead of fading out behind it.
    tooltip_.HideNow();

    const ClockPlacement& placement = PreferredPlacement();
    RECT anchor = placement.clock;
    RECT monitor = placement.monitor;
    UINT dpi = placement.dpi;
    if (!placement.valid) {
        POINT cursor{};
        GetCursorPos(&cursor);
        HMONITOR handle = MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (handle != nullptr && (GetMonitorInfoW(handle, &info) != 0)) {
            monitor = info.rcMonitor;
            anchor = RECT{
                info.rcWork.right - 200,
                info.rcWork.bottom - 40,
                info.rcWork.right,
                info.rcWork.bottom,
            };
        }
        dpi = GetDpiForSystem();
    }
    about_.SetTheme(CurrentTheme());
    about_.Show(window_, anchor, monitor, dpi);
}

}  // namespace segah
