#pragma once

#include <windows.h>

#include <d2d1_1.h>

#include "d2d_paint.hpp"

namespace segah {

// The two visual switches are deliberately independent: glass changes the
// material (translucency, sheen, border light) and dark changes the palette.
// Every card builds its colours from this one struct, so the four combinations
// (light, light glass, dark, dark glass) stay consistent across the popover,
// the tray panel and the About card.
struct ThemeSettings {
    bool dark = false;
    bool glass = false;
};

struct ThemePalette {
    bool dark = false;
    bool glass = false;

    D2D1_COLOR_F glassTint{};
    D2D1_COLOR_F glassSheen{};
    D2D1_COLOR_F darkBody{};
    D2D1_COLOR_F border{};
    D2D1_COLOR_F text{};
    D2D1_COLOR_F muted{};
    D2D1_COLOR_F occasion{};
    D2D1_COLOR_F holiday{};
    D2D1_COLOR_F separator{};
    D2D1_COLOR_F link{};
    D2D1_COLOR_F day{};
    D2D1_COLOR_F accent{};
    D2D1_COLOR_F destructive{};
    D2D1_COLOR_F hoverTint{};
    D2D1_COLOR_F offTrack{};
    D2D1_COLOR_F knob{};
    D2D1_COLOR_F chip{};
    D2D1_COLOR_F chipBorder{};
    D2D1_COLOR_F check{};
    D2D1_COLOR_F badgeTop{};
    D2D1_COLOR_F badgeBottom{};
};

inline ThemePalette MakeThemePalette(const ThemeSettings& theme) {
    ThemePalette palette;
    palette.dark = theme.dark;
    palette.glass = theme.glass;

    palette.glassTint = theme.dark ? Color(24, 28, 36, 0.58F) : Color(255, 255, 255, 0.55F);
    palette.glassSheen = theme.dark ? Color(255, 255, 255, 0.14F) : Color(255, 255, 255, 0.60F);
    palette.darkBody = Color(27, 29, 34, 0.98F);

    palette.border = theme.glass
                         ? (theme.dark ? Color(255, 255, 255, 0.22F)
                                       : Color(255, 255, 255, 0.90F))
                         : (theme.dark ? Color(67, 72, 82) : Color(221, 211, 196));
    palette.text = theme.dark ? Color(238, 240, 244) : Color(37, 33, 28);
    palette.muted = theme.dark ? Color(150, 157, 170) : Color(122, 113, 101);
    palette.occasion = theme.dark ? Color(202, 207, 216) : Color(63, 57, 49);
    palette.holiday = theme.dark ? Color(255, 112, 112) : Color(190, 43, 43);
    palette.separator = theme.dark ? Color(58, 63, 73) : Color(231, 223, 211);
    palette.link = theme.dark ? Color(115, 184, 255) : Color(150, 94, 42);
    palette.day = theme.dark ? Color(130, 178, 235) : Color(168, 128, 80);
    palette.accent = theme.dark ? Color(115, 184, 255) : Color(58, 110, 200);
    palette.destructive = theme.dark ? Color(255, 112, 112) : Color(190, 43, 43);
    palette.hoverTint = theme.dark ? Color(255, 255, 255, 0.07F) : Color(0, 0, 0, 0.05F);
    palette.offTrack = theme.dark ? Color(74, 80, 92) : Color(216, 209, 197);
    palette.knob = theme.dark ? Color(245, 246, 248) : Color(255, 255, 255);
    palette.chip = theme.dark ? Color(36, 39, 46) : Color(255, 252, 246);
    palette.chipBorder = theme.dark ? Color(70, 75, 86) : Color(236, 227, 213);
    palette.check = theme.dark ? Color(98, 210, 145) : Color(45, 120, 78);
    palette.badgeTop = theme.dark ? Color(108, 158, 246) : Color(74, 126, 224);
    palette.badgeBottom = theme.dark ? Color(58, 110, 220) : Color(44, 92, 180);
    return palette;
}

}  // namespace segah
