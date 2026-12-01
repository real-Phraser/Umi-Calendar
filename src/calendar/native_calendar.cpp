#include "native_calendar.hpp"
#include <windows.h>

#include "jalali.hpp"

namespace segah {
namespace {

std::wstring JalaliMonthName(int month) {
    static const wchar_t* const kNames[] = {
        L"فروردین", L"اردیبهشت", L"خرداد", L"تیر", L"مرداد", L"شهریور",
        L"مهر",     L"آبان",     L"آذر",   L"دی",  L"بهمن",  L"اسفند",
    };
    if (month < 1 || month > 12) {
        return {};
    }
    return kNames[month - 1];
}

std::wstring GregorianMonthName(int month) {
    static const wchar_t* const kNames[] = {
        L"ژانویه", L"فوریه", L"مارس",    L"آوریل", L"مه",     L"ژوئن",
        L"ژوئیه",  L"اوت",   L"سپتامبر", L"اکتبر", L"نوامبر", L"دسامبر",
    };
    if (month < 1 || month > 12) {
        return {};
    }
    return kNames[month - 1];
}

std::wstring HijriMonthName(int month) {
    static const wchar_t* const kNames[] = {
        L"محرم",
        L"صفر",
        L"ربیع‌الاول",
        L"ربیع‌الثانی",
        L"جمادی‌الاول",
        L"جمادی‌الثانی",
        L"رجب",
        L"شعبان",
        L"رمضان",
        L"شوال",
        L"ذی‌القعده",
        L"ذی‌الحجه",
    };
    if (month < 1 || month > 12) {
        return {};
    }
    return kNames[month - 1];
}

bool SameDate(const Date& a, const Date& b) {
    return a.year == b.year && a.month == b.month && a.day == b.day;
}

// Sakamoto's day-of-week; 0 is Sunday.
int DayOfWeek(const Date& date) {
    if (date.month < 1 || date.month > 12 || date.day < 1 || date.day > 31) {
        return -1;
    }
    static const int kMonthOffsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    int year = date.year;
    if (date.month < 3) {
        --year;
    }
    return (year + (year / 4) - (year / 100) + (year / 400) + kMonthOffsets[date.month - 1] +
            date.day) %
           7;
}

std::wstring WeekdayName(const Date& date) {
    static const wchar_t* const kNames[] = {
        L"یک‌شنبه",
        L"دوشنبه",
        L"سه‌شنبه",
        L"چهارشنبه",
        L"پنج‌شنبه",
        L"جمعه",
        L"شنبه",
    };
    const int index = DayOfWeek(date);
    if (index < 0 || index > 6) {
        return {};
    }
    return kNames[index];
}

Date LocalGregorian() {
    SYSTEMTIME localTime{};
    GetLocalTime(&localTime);
    return Date{
        static_cast<int>(localTime.wYear),
        static_cast<int>(localTime.wMonth),
        static_cast<int>(localTime.wDay),
    };
}

}  // namespace

PopoverContent MakeLocalPopoverContent() {
    PopoverContent content;
    content.gregorian = LocalGregorian();
    content.jalali =
        GregorianToJalali(content.gregorian.year, content.gregorian.month, content.gregorian.day);
    content.jalaliMonthName = JalaliMonthName(content.jalali.month);
    content.gregorianMonthName = GregorianMonthName(content.gregorian.month);
    content.weekday = WeekdayName(content.gregorian);
    content.hijri =
        GregorianToHijri(content.gregorian.year, content.gregorian.month, content.gregorian.day);
    content.hasHijri = content.hijri.year > 0;
    content.hijriMonthName = HijriMonthName(content.hijri.month);
    return content;
}

PopoverContent MakePopoverContent(const CalendarSnapshot& snapshot) {
    PopoverContent content = MakeLocalPopoverContent();
    // Trust the snapshot only when it describes today's physical day. The
    // Gregorian date is the reliable anchor; the Jalali conversion is local.
    if (!snapshot.valid || !SameDate(snapshot.gregorian, content.gregorian)) {
        return content;
    }
    content.jalali = snapshot.jalali;
    content.gregorian = snapshot.gregorian;
    content.jalaliMonthName = snapshot.jalaliMonthName.empty()
                                  ? JalaliMonthName(snapshot.jalali.month)
                                  : snapshot.jalaliMonthName;
    content.gregorianMonthName = GregorianMonthName(snapshot.gregorian.month);
    // The API sometimes has no moon block for a day; keep the locally
    // calculated Hijri date in that case instead of hiding the row.
    if (snapshot.hijri.year > 0) {
        content.hijri = snapshot.hijri;
        content.hasHijri = true;
        content.hijriMonthName = snapshot.hijriMonthName.empty()
                                     ? HijriMonthName(snapshot.hijri.month)
                                     : snapshot.hijriMonthName;
    }
    content.weekday = WeekdayName(content.gregorian);
    content.occasions = snapshot.occasions;
    content.holiday = snapshot.holiday;
    content.holidayKnown = true;
    content.fromApi = true;
    return content;
}

// English observances. The Solar Hijri rows come from the English Wikipedia list
// "List of observances set by the Solar Hijri calendar"; the Hijri (lunar) rows
// are the Iranian official observances from the Wikipedia list of Islamic
// observances. Month and day are the calendar's own numbers, so no conversion
// of the event's date is needed. Names are English; the events are local data.
struct EnglishObservance {
    bool solar;  // true: Solar Hijri month and day; false: Hijri month and day
    int month;
    int day;
    const wchar_t* name;
    bool holiday;
};

constexpr EnglishObservance kEnglishObservances[] = {
    {true, 1, 1, L"Nowruz (Persian New Year)", true},
    {true, 1, 2, L"Nowruz (Persian New Year)", true},
    {true, 1, 3, L"Nowruz (Persian New Year)", true},
    {true, 1, 4, L"Nowruz (Persian New Year)", true},
    {true, 1, 12, L"Islamic Republic Day", true},
    {true, 1, 13, L"Sizdah Bedar", true},
    {true, 2, 12, L"Teacher's Day (Iran)", false},
    {true, 3, 14, L"Anniversary of the Death of Khomeini", true},
    {true, 3, 15, L"Anniversary of the 15 Khordad Uprising", true},
    {true, 4, 13, L"Tirgan (mid-summer festival)", false},
    {true, 5, 7, L"Amordadegan Festival", false},
    {true, 6, 1, L"National Doctors' Day (Iran)", false},
    {true, 6, 3, L"Day of Combat Against British Colonialism", true},
    {true, 6, 31, L"Start of Sacred Defence Week", false},
    {true, 7, 10, L"Mehregan (autumn festival)", false},
    {true, 8, 7, L"Cyrus the Great Day", false},
    {true, 9, 16, L"Student Day (Iran)", false},
    {true, 9, 30, L"Yalda Night (winter solstice)", false},
    {true, 10, 1, L"Khorram Rooz (Persian New Year, ancient)", false},
    {true, 11, 10, L"Sadeh", false},
    {true, 11, 22, L"Anniversary of the Islamic Revolution", true},
    {true, 12, 5, L"Sepandarmazgan (Persian Day of Love)", false},
    {true, 12, 15, L"Arbor Day (Iran)", false},
    {true, 12, 29, L"Nationalization of the Oil Industry", true},
    {false, 1, 1, L"Islamic New Year", true},
    {false, 1, 9, L"Tasu'a", true},
    {false, 1, 10, L"Ashura", true},
    {false, 2, 28, L"Demise of the Prophet and Imam Hasan", true},
    {false, 2, 30, L"Martyrdom of Imam Reza", true},
    {false, 3, 12, L"Mawlid al-Nabi (Sunni)", false},
    {false, 3, 17, L"Birth of the Prophet (Shia)", true},
    {false, 7, 13, L"Birth of Imam Ali", true},
    {false, 8, 15, L"Birth of Imam Mahdi", true},
    {false, 9, 1, L"Start of Ramadan", false},
    {false, 9, 21, L"Martyrdom of Imam Ali", true},
    {false, 9, 23, L"Laylat al-Qadr (Night of Power)", true},
    {false, 10, 1, L"Eid al-Fitr", true},
    {false, 11, 25, L"Dahw al-Ard (Earth Spreading)", true},
    {false, 12, 9, L"Day of Arafah", true},
    {false, 12, 10, L"Eid al-Adha", true},
    {false, 12, 18, L"Eid al-Ghadir", true},
};

// Fills the card's events and holiday flag from the English table above, for
// today's dates. Holidays are listed first, as on the Persian card.
void FillEnglishOccasions(PopoverContent& content) {
    content.occasions.clear();
    content.holiday = false;
    for (const bool wantHoliday : {true, false}) {
        for (const EnglishObservance& item : kEnglishObservances) {
            if (item.holiday != wantHoliday) {
                continue;
            }
            const bool matches =
                item.solar ? (content.jalali.month == item.month && content.jalali.day == item.day)
                           : (content.hasHijri && content.hijri.month == item.month &&
                              content.hijri.day == item.day);
            if (!matches) {
                continue;
            }
            Occasion occasion;
            occasion.text = item.name;
            occasion.holiday = item.holiday;
            content.occasions.push_back(occasion);
            if (item.holiday) {
                content.holiday = true;
            }
        }
    }
}

void ApplyLanguage(PopoverContent& content, bool english) {
    if (!english) {
        return;
    }
    static const wchar_t* const kWeekdays[] = {L"Sunday",   L"Monday", L"Tuesday", L"Wednesday",
                                               L"Thursday", L"Friday", L"Saturday"};
    static const wchar_t* const kGregorianMonths[] = {
        L"January", L"February", L"March",     L"April",   L"May",      L"June",
        L"July",    L"August",   L"September", L"October", L"November", L"December"};
    static const wchar_t* const kJalaliMonths[] = {
        L"Farvardin", L"Ordibehesht", L"Khordad", L"Tir",     L"Mordad", L"Shahrivar",
        L"Mehr",      L"Aban",        L"Azar",    L"Dey",     L"Bahman", L"Esfand"};
    static const wchar_t* const kHijriMonths[] = {
        L"Muharram",         L"Safar",          L"Rabi al-awwal", L"Rabi al-thani",
        L"Jumada al-awwal",  L"Jumada al-thani", L"Rajab",         L"Sha'ban",
        L"Ramadan",          L"Shawwal",        L"Dhu al-Qi'dah", L"Dhu al-Hijjah"};

    const int weekday = DayOfWeek(content.gregorian);
    if (weekday >= 0 && weekday <= 6) {
        content.weekday = kWeekdays[weekday];
    }
    if (content.gregorian.month >= 1 && content.gregorian.month <= 12) {
        content.gregorianMonthName = kGregorianMonths[content.gregorian.month - 1];
    }
    if (content.jalali.month >= 1 && content.jalali.month <= 12) {
        content.jalaliMonthName = kJalaliMonths[content.jalali.month - 1];
    }
    if (content.hijri.month >= 1 && content.hijri.month <= 12) {
        content.hijriMonthName = kHijriMonths[content.hijri.month - 1];
    }

    FillEnglishOccasions(content);
}

}  // namespace segah
