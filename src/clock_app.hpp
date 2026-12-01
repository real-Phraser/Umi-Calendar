#pragma once

#include <windows.h>

#include <atomic>
#include <mutex>
#include <vector>

#include "about_window.hpp"
#include "calendar_service.hpp"
#include "graphics_device.hpp"
#include "native_calendar.hpp"
#include "taskbar_clock_locator.hpp"
#include "theme.hpp"
#include "tooltip_window.hpp"
#include "tray_icon.hpp"
#include "tray_panel.hpp"

namespace segah {

// Watches the cursor and opens a compact popover above the taskbar clock with
// the weekday name, the Jalali, Gregorian and Hijri dates and the occasions of
// the day. The native clock is left alone by default; an opt-in tray switch can
// replace its flyout with this popover.
class ClockApp {
public:
    explicit ClockApp(HINSTANCE instance);
    ~ClockApp();

    ClockApp(const ClockApp&) = delete;
    ClockApp& operator=(const ClockApp&) = delete;

    bool Initialize();
    int Run();

    // Set by the installer-launched first run (--after-install): the popover
    // reveals itself once so the user sees the app started, then behaves
    // normally. Cleared by an outside click or by hovering the clock.
    void SetRevealOnStart() { revealOnStart_ = true; }

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK MouseHookProc(int code, WPARAM wParam, LPARAM lParam);
    static BOOL CALLBACK HideNativeFlyoutProc(HWND window, LPARAM lParam);
    LRESULT HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

    bool CreateMessageWindow();
    void Shutdown();
    void OnPoll();
    void OnTrayEvent(LPARAM lParam);
    void ShowTrayMenu();
    void HandleTrayCommand(UINT command);
    TrayPanelState CurrentTrayPanelState() const;
    ThemeSettings CurrentTheme() const;
    void ShowAbout();
    void AddTrayIcon();
    void ResetHover();
    void DismissForOutsideClick(POINT screenPoint);
    // Swallows a click that lands on the taskbar clock while the native flyout
    // is being replaced, so Windows never opens its own calendar. Returns true
    // when the click was consumed and must not reach the taskbar.
    bool HandleClockClick(POINT screenPoint);
    bool NativeSuppressionActive() const;
    bool ShouldSuppressNativeFlyout(HWND window) const;
    void SuppressNativeClockTooltip();
    void RefreshPopoverContent(const CalendarSnapshot& snapshot);
    const ClockPlacement& PreferredPlacement() const;
    static RECT PlacementBounds(const ClockPlacement& placement);

    static bool CursorOverClock(const ClockPlacement& placement, POINT cursor);
    static bool TaskbarIsUnderClock(const ClockPlacement& placement);

    // The low-level mouse hook sees the click before the window underneath it,
    // which is what lets an outside click close the cards at once. The hook
    // procedure has no context of its own, so the owner is kept here.
    static ClockApp* mouseHookOwner_;
    HHOOK mouseHook_ = nullptr;

    HINSTANCE instance_ = nullptr;
    HWND window_ = nullptr;
    HICON icon_ = nullptr;
    UINT taskbarCreatedMessage_ = 0;
    UINT_PTR pollTimerId_ = 0;

    GraphicsDevice graphics_;
    TrayIcon tray_;
    TaskbarClockLocator locator_;
    CalendarService calendar_;
    TooltipWindow tooltip_;
    AboutWindow about_;
    TrayPanel trayPanel_;

    // Every taskbar the locator currently sees; placement_ is the one the
    // cursor is on (or the last one it was on), which the popover anchors to.
    mutable std::mutex placementsMutex_;
    std::vector<ClockPlacement> placements_;
    ClockPlacement placement_;

    // The popover content only changes when the API snapshot or the local day
    // changes, so it is rebuilt on demand instead of on every poll tick.
    PopoverContent popoverContent_;
    PopoverContent shownContent_;
    CalendarSnapshot contentSnapshot_{};
    Date contentDay_{};
    bool contentDayValid_ = false;

    bool shuttingDown_ = false;
    bool hovering_ = false;
    bool clickSuppressed_ = false;
    bool hasShownContent_ = false;
    bool revealOnStart_ = false;
    bool darkTheme_ = true;
    bool glassTheme_ = false;
    bool englishLanguage_ = false;
    // Off by default: out of the box the taskbar clock keeps behaving exactly
    // as Windows ships it. The tray switch turns the replacement on.
    bool suppressNativeClock_ = false;
    ULONGLONG lastTrayRetryTick_ = 0;
    ULONGLONG lastTopMostTick_ = 0;
    ULONGLONG lastNativeSweepTick_ = 0;
    std::atomic<ULONGLONG> hoverSinceTick_{0};
};

}  // namespace segah
