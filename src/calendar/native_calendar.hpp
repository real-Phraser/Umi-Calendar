#pragma once

#include <string>
#include <vector>

#include "calendar_service.hpp"
#include "jalali.hpp"

namespace segah {

struct PopoverContent {
    Date jalali{};
    Date gregorian{};
    Date hijri{};
    bool hasHijri = false;
    std::wstring jalaliMonthName;
    std::wstring gregorianMonthName;
    std::wstring hijriMonthName;
    // Persian name of the weekday, e.g. "یکشنبه". Always available, also when
    // the API is offline, because it only depends on the Gregorian date.
    std::wstring weekday;
    // The day's events in the order time.ir lists them, each with the address
    // of its own page on the site.
    std::vector<Occasion> occasions;
    bool holiday = false;
    bool holidayKnown = false;
    bool fromApi = false;
};

// Builds the immediate local fallback (Jalali, Gregorian and an approximate
// Hijri date). This is shown before the API responds, and remains the whole
// popover when it is offline.
PopoverContent MakeLocalPopoverContent();

// Merges the latest API snapshot with the local date. When the snapshot is
// missing or stale, the local fallback is returned unchanged.
PopoverContent MakePopoverContent(const CalendarSnapshot& snapshot);

// Replaces the weekday and month names with English ones when english is set.
// The dates themselves are unchanged; only the labels differ.
void ApplyLanguage(PopoverContent& content, bool english);

}  // namespace segah
