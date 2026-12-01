#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "card_motion.hpp"
#include "composition_surface.hpp"
#include "graphics_device.hpp"

namespace segah {

// The switches and the state the tray panel shows, kept in one place so the
// card and the caller always agree on what is currently on.
struct TrayPanelState {
    bool darkTheme = true;
    bool glassTheme = false;
    bool english = false;
    bool startWithWindows = true;
    bool suppressNativeClock = false;
};

// The panel that replaces the plain Win32 menu of the tray icon: a compact
// Direct2D card carrying the Umi Calendar badge, the theme, language, startup
// and native-clock switches, and the About and Exit actions. Unlike the calendar popover
// it takes the foreground while it is open, so Esc closes it and losing focus
// closes it too, exactly like the native menu it replaces. Rendering, fonts
// and the fade/slide entrance come from the shared GraphicsDevice and
// CardMotion the other cards already use.
class TrayPanel {
public:
    TrayPanel() = default;
    ~TrayPanel();

    TrayPanel(const TrayPanel&) = delete;
    TrayPanel& operator=(const TrayPanel&) = delete;

    bool Create(GraphicsDevice& device, HINSTANCE instance);
    void Destroy();

    // anchor is the cursor position over the tray icon; dpi is the dpi of the
    // monitor the panel opens on. The card is placed above the anchor when
    // there is room, and flips below it for a taskbar at the top. owner is
    // the message window the tray icon belongs to, which keeps the panel in
    // the same thread and takes it down with the app.
    bool Show(POINT anchor, UINT dpi, const TrayPanelState& state, HWND owner = nullptr);
    // restoreForeground is false when another window is taking the focus (an
    // outside click or an activation change), so the panel does not pull it back.
    void Hide(bool restoreForeground = true);
    bool IsVisible() const { return motion_.IsVisible(); }

    // True for a short while after the panel left the screen, so a tray event
    // that lands right after a close is read as the request to close and does
    // not open the panel a second time.
    bool HiddenRecently(ULONGLONG windowMs) const;

    // Puts the open card back at the top of the topmost band if another
    // window has slipped above it.
    void EnsureTopMost();

    // True while the panel itself is under the point, so the caller can keep
    // it open while the pointer is on it. A positive tolerance also accepts
    // points up to that many pixels outside the card.
    bool ContainsPoint(POINT point, int tolerance = 0) const;

    // Re-renders the open card after a toggle changed, and is also how the
    // caller hands the next state to a card that is not up yet.
    void SetState(const TrayPanelState& state);

    // Called with one of the kTray*Command ids. Toggle commands arrive while
    // the panel stays open, so the caller updates its state and calls
    // SetState; the actions arrive after the panel has closed itself.
    void SetCommandHandler(std::function<void(UINT)> handler) {
        commandHandler_ = std::move(handler);
    }

private:
    enum class RowKind : std::uint8_t {
        Toggle,
        Action,
    };

    struct Row {
        RECT rect{};
        UINT command = 0;
        RowKind kind = RowKind::Action;
        bool destructive = false;
    };

    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

    bool Render();
    void Refresh();
    int HitTestRow(POINT screenPoint) const;
    void UpdateHover(POINT screenPoint);
    void Invoke(const Row& row);
    void Animate();
    void StartAnimationTimer();
    void StopAnimationTimer();

    HWND window_ = nullptr;
    HWND previousForeground_ = nullptr;
    GraphicsDevice* device_ = nullptr;
    HINSTANCE instance_ = nullptr;
    bool classRegistered_ = false;
    CompositionSurface surface_;
    CardMotion motion_;

    POINT anchor_{};
    UINT dpi_ = 96;
    TrayPanelState state_{};
    std::function<void(UINT)> commandHandler_;

    int bodyLeft_ = 0;
    int bodyTop_ = 0;
    int bodyWidth_ = 0;
    int bodyHeight_ = 0;
    float radius_ = 14.0F;
    float scale_ = 1.0F;
    int slideDistance_ = 6;
    bool above_ = true;

    // The two rules that break the row stack, kept so the drawing pass puts
    // them exactly where the layout pass measured them.
    float headerSeparatorY_ = 0.0F;
    float groupSeparatorY_ = 0.0F;

    std::vector<Row> rows_;
    int hoveredRow_ = -1;

    ULONGLONG hiddenAtTick_ = 0;
};

}  // namespace segah
