#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

#include "card_motion.hpp"
#include "composition_surface.hpp"
#include "graphics_device.hpp"
#include "theme.hpp"

namespace segah {

// The About card: only the about content itself (credit for the Vazirmatn
// typeface and for time.ir, an optional support section with the card number and
// a soft copy button, and the maker's link). It uses the same milky-white
// gradient, rounded card, embedded font and fade/slide entrance as the date
// popover, but unlike it the About card is interactive: the links open in the
// default browser and the copy button turns into a check mark while the number
// sits on the clipboard.
class AboutWindow {
public:
    AboutWindow() = default;
    ~AboutWindow();

    AboutWindow(const AboutWindow&) = delete;
    AboutWindow& operator=(const AboutWindow&) = delete;

    bool Create(GraphicsDevice& device, HINSTANCE instance);
    void Destroy();

    // anchor is the clock rectangle the card points at; monitor is the monitor
    // it must stay inside.
    bool Show(HWND owner, const RECT& anchor, const RECT& monitor, UINT dpi);
    // restoreForeground is false when another window is taking the focus (an
    // outside click or an activation change), so the card does not pull it back.
    void Hide(bool restoreForeground = true);
    // Puts the open card back at the top of the topmost band if another window
    // has slipped above it.
    void EnsureTopMost();
    // The About card follows the same independent Glass/Dark switches as the
    // calendar popover and the tray panel.
    void SetTheme(const ThemeSettings& theme);

    // The card's screen rectangle, used to keep the calendar popover open for a
    // moment after the card closes.
    bool ScreenRect(RECT& rect) const;

private:
    enum class Target : std::uint8_t {
        None,
        Copy,
        TimeIr,
        Author,
    };

    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

    bool Render();
    void Animate();
    void OnCopyTimer();
    void StartAnimationTimer();
    void StopAnimationTimer();

    Target HitTest(POINT screenPoint) const;
    void UpdateHover(POINT screenPoint);
    void CopyCardNumber();
    void DrawHeart(D2D1_POINT_2F center, float size, ID2D1Brush* brush);

    HWND window_ = nullptr;
    HWND owner_ = nullptr;
    HWND previousForeground_ = nullptr;
    GraphicsDevice* device_ = nullptr;
    HINSTANCE instance_ = nullptr;
    bool classRegistered_ = false;
    CompositionSurface surface_;
    CardMotion motion_;

    RECT anchor_{};
    RECT monitor_{};
    UINT dpi_ = 96;
    ThemeSettings theme_{true, false};

    int bodyLeft_ = 0;
    int bodyTop_ = 0;
    int bodyWidth_ = 0;
    int bodyHeight_ = 0;
    float radius_ = 16.0F;
    float scale_ = 1.0F;

    RECT copyRect_{};
    RECT timeIrRect_{};
    RECT authorRect_{};

    Target hovered_ = Target::None;
    bool copied_ = false;
    ULONGLONG copiedUntil_ = 0;

    int slideDistance_ = 8;
};

}  // namespace segah
