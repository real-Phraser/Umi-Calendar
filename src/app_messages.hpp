#pragma once

#include <windows.h>

namespace segah {

constexpr UINT kTrayCallbackMessage = WM_APP + 1;
constexpr UINT_PTR kPollTimerId = 1;
constexpr UINT kPollIntervalMs = 50;
constexpr ULONGLONG kTrayRetryIntervalMs = 5000;

// How long a hover may wait for the first API answer of the day before the
// popover is shown with the local fallback instead.
constexpr ULONGLONG kPopoverDataWaitMs = 1200;

// A pointer that only passes over the date on its way to a click must not
// flash the popover, so the card opens only after this much steady hover.
constexpr ULONGLONG kPopoverHoverDelayMs = 500;

// Other topmost windows can slip above the cards now and then; they are put
// back on top this often while visible.
constexpr ULONGLONG kTopMostReassertIntervalMs = 500;

// The fallback sweep that hides a native flyout which slipped through is kept
// off the 50 ms poll path: enumerating every top-level window 20 times a second
// is needless work while the card is simply being read.
constexpr ULONGLONG kNativeSweepIntervalMs = 200;

constexpr UINT kTrayDarkThemeCommand = 40001;
constexpr UINT kTrayStartupCommand = 40002;
constexpr UINT kTrayExitCommand = 40003;
constexpr UINT kTrayAboutCommand = 40004;
constexpr UINT kTrayGlassThemeCommand = 40005;
constexpr UINT kTrayEnglishCommand = 40006;
constexpr UINT kTraySuppressNativeCommand = 40007;

constexpr wchar_t kInstanceMutexName[] = L"Local\\Segah.Instance";

}  // namespace segah
