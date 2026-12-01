#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "card_motion.hpp"
#include "composition_surface.hpp"
#include "graphics_device.hpp"
#include "native_calendar.hpp"
#include "theme.hpp"

namespace segah {

// A compact popover that opens with the weekday name (red on holidays, with a
// small "امروز تعطیل است" note below it), followed by the Jalali, Gregorian and
// Hijri dates and the day's events, and closes with a footer row. Every event
// opens in the default browser: one with its own page goes to that page on
// time.ir, and one without a page is searched on Google. The day number is set
// large and centred in the free band opposite the date column, and each event
// carries a bullet; the whole layout mirrors for Persian and English. Colours
// come from the shared ThemeSettings, so light, glass, dark and dark-glass are
// independent choices. Rendering is done entirely with Direct2D on a
// DirectComposition surface owned by the shared GraphicsDevice.
class TooltipWindow {
public:
    TooltipWindow() = default;
    ~TooltipWindow();

    TooltipWindow(const TooltipWindow&) = delete;
    TooltipWindow& operator=(const TooltipWindow&) = delete;

    bool Create(GraphicsDevice& device, HINSTANCE instance);
    void Destroy();

    bool Show(const PopoverContent& content, const RECT& clock, const RECT& monitor, UINT dpi);
    bool Update(const PopoverContent& content, const RECT& clock, const RECT& monitor, UINT dpi);
    void Hide();
    // Takes the card off the screen at once, with no closing animation, for the
    // moments when another window has to take over immediately.
    void HideNow();
    bool IsVisible() const { return motion_.IsVisible(); }
    // Puts the open card back at the top of the topmost band if another window
    // has slipped above it.
    void EnsureTopMost();
    void SetTheme(const ThemeSettings& theme);
    // Language changes are animated while the card is open. The stored content
    // and the selected date are untouched; only the rendered labels and the
    // reading direction change, halfway through a short cross-fade.
    void SetEnglish(bool enabled);

    // True while the popover itself is under the point, so the caller can keep
    // it open while the pointer travels from the clock to one of the links. A
    // positive tolerance also accepts points up to that many pixels outside the
    // card, so a near miss does not close it.
    bool ContainsPoint(POINT point, int tolerance = 0) const;

    // Invoked when the EN/FA switch on the card is clicked.
    void SetLanguageHandler(std::function<void()> handler) { languageHandler_ = std::move(handler); }

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

    bool Render(const PopoverContent& content, const RECT& clock, const RECT& monitor, UINT dpi);
    void Refresh();
    int HitTestLink(POINT screenPoint) const;
    void HandleMouseMove(POINT screenPoint);
    void HandleClick(POINT screenPoint);
    void Animate();
    void AnimateLanguageTransition();
    void BeginLanguageTransition();
    void StartAnimationTimer();
    void StopAnimationTimer();

    HWND window_ = nullptr;
    GraphicsDevice* device_ = nullptr;
    HINSTANCE instance_ = nullptr;
    bool classRegistered_ = false;
    CompositionSurface surface_;
    CardMotion motion_;

    int targetX_ = 0;
    int targetY_ = 0;
    int slideDistance_ = 6;
    bool above_ = true;
    ThemeSettings theme_{true, false};
    bool english_ = false;

    // A language switch keeps the old rendering during the fade-out, swaps the
    // direction and labels at the midpoint, then fades the new layout back in.
    bool pendingEnglish_ = false;
    bool languageTransition_ = false;
    bool languageSwitched_ = false;
    ULONGLONG languageTransitionStart_ = 0;

    int bodyLeft_ = 0;
    int bodyTop_ = 0;
    int bodyWidth_ = 0;
    int bodyHeight_ = 0;
    int arrowWidth_ = 0;
    int arrowHeight_ = 0;
    int arrowCenter_ = 0;
    float radius_ = 14.0F;
    float scale_ = 1.0F;

    // One clickable event row of the rendered card, in client coordinates.
    // url is empty when the occasion has no page of its own, in which case a
    // click searches its text on Google.
    struct LinkHit {
        RECT rect{};
        std::wstring url;
        std::wstring text;
    };
    std::vector<LinkHit> links_;
    int hoveredLink_ = -1;

    // The GitHub mark and the EN/FA switch sit on the bottom row.
    RECT githubRect_{};
    RECT langRect_{};
    bool hoveredGithub_ = false;
    bool hoveredLang_ = false;
    std::function<void()> languageHandler_;

    PopoverContent lastContent_;
    RECT lastClock_{};
    RECT lastMonitor_{};
    UINT lastDpi_ = 96;
};

}  // namespace segah
