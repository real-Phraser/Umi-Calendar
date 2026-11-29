#include "calendar_service.hpp"
#include <windows.h>

#include <winhttp.h>

#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cwctype>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace segah {
namespace {

using std::wstring;

bool DecodeUtf8(std::string_view text, size_t& index, uint32_t& codePoint) {
    if (index >= text.size()) {
        return false;
    }
    const uint32_t first = static_cast<uint32_t>(static_cast<unsigned char>(text[index]));
    if (first < 0x80U) {
        codePoint = first;
        ++index;
        return true;
    }

    int extra = 0;
    uint32_t value = 0;
    if ((first & 0xE0U) == 0xC0U) {
        extra = 1;
        value = first & 0x1FU;
    } else if ((first & 0xF0U) == 0xE0U) {
        extra = 2;
        value = first & 0x0FU;
    } else if ((first & 0xF8U) == 0xF0U) {
        extra = 3;
        value = first & 0x07U;
    } else {
        return false;
    }
    if (index + static_cast<size_t>(extra) >= text.size()) {
        return false;
    }
    for (int i = 1; i <= extra; ++i) {
        const uint32_t next =
            static_cast<uint32_t>(static_cast<unsigned char>(text[index + static_cast<size_t>(i)]));
        if ((next & 0xC0U) != 0x80U) {
            return false;
        }
        value = (value << 6U) | (next & 0x3FU);
    }
    index += static_cast<size_t>(extra) + 1;
    codePoint = value;
    return true;
}

void AppendCodePoint(std::wstring& out, uint32_t codePoint) {
    if (codePoint <= 0xFFFF) {
        out.push_back(static_cast<wchar_t>(codePoint));
        return;
    }
    codePoint -= 0x10000U;
    out.push_back(static_cast<wchar_t>(0xD800U + (codePoint >> 10U)));
    out.push_back(static_cast<wchar_t>(0xDC00U + (codePoint & 0x3FFU)));
}

bool Utf8ToWide(std::string_view text, wstring& out) {
    out.clear();
    out.reserve(text.size());
    size_t index = 0;
    while (index < text.size()) {
        uint32_t codePoint = 0;
        if (!DecodeUtf8(text, index, codePoint)) {
            return false;
        }
        AppendCodePoint(out, codePoint);
    }
    return true;
}

void AppendUtf8(std::string& out, uint32_t codePoint) {
    if (codePoint < 0x80U) {
        out.push_back(static_cast<char>(codePoint));
    } else if (codePoint < 0x800U) {
        out.push_back(static_cast<char>(0xC0U | (codePoint >> 6U)));
        out.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
    } else if (codePoint < 0x10000U) {
        out.push_back(static_cast<char>(0xE0U | (codePoint >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xF0U | (codePoint >> 18U)));
        out.push_back(static_cast<char>(0x80U | ((codePoint >> 12U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
    }
}

void WideToUtf8(const wstring& text, std::string& out) {
    out.clear();
    out.reserve(text.size());
    for (size_t index = 0; index < text.size(); ++index) {
        uint32_t codePoint = static_cast<uint32_t>(text[index]);
        if (codePoint >= 0xD800 && codePoint <= 0xDBFF && index + 1 < text.size()) {
            const uint32_t low = static_cast<uint32_t>(text[index + 1]);
            if (low >= 0xDC00 && low <= 0xDFFF) {
                codePoint = 0x10000U + ((codePoint - 0xD800U) << 10U) + (low - 0xDC00U);
                ++index;
            }
        }
        AppendUtf8(out, codePoint);
    }
}

bool DigitValue(wchar_t character, int& value) {
    if (character >= L'0' && character <= L'9') {
        value = static_cast<int>(character - L'0');
        return true;
    }
    if (character >= 0x06F0 && character <= 0x06F9) {
        value = (character - 0x06F0);
        return true;
    }
    if (character >= 0x0660 && character <= 0x0669) {
        value = (character - 0x0660);
        return true;
    }
    return false;
}

// Embedding marks, left-to-right marks and the Arabic letter mark only steer the
// layout of the page; they must not leak into the text the popover shows.
bool IsBidiMark(wchar_t character) {
    return character == 0x200E || character == 0x200F || character == 0x061C ||
           (character >= 0x202A && character <= 0x202E) ||
           (character >= 0x2066 && character <= 0x2069);
}

bool IsHtmlSpace(wchar_t character) {
    return character == L' ' || character == L'\t' || character == L'\r' || character == L'\n' ||
           character == 0x00A0 || character == 0x200B;
}

wstring Trim(std::wstring_view text) {
    size_t first = 0;
    size_t last = text.size();
    while (first < last && (IsHtmlSpace(text[first]) || IsBidiMark(text[first]))) {
        ++first;
    }
    while (last > first && (IsHtmlSpace(text[last - 1]) || IsBidiMark(text[last - 1]))) {
        --last;
    }
    return wstring(text.substr(first, last - first));
}

wstring DecodeEntities(std::wstring_view text) {
    wstring out;
    out.reserve(text.size());
    for (size_t index = 0; index < text.size(); ++index) {
        const wchar_t character = text[index];
        if (character != L'&') {
            out.push_back(character);
            continue;
        }
        const size_t end = text.find(L';', index + 1);
        if (end == std::wstring_view::npos || end - index > 12) {
            out.push_back(L'&');
            continue;
        }
        const std::wstring_view entity = text.substr(index + 1, end - index - 1);
        if (entity == L"amp") {
            out.push_back(L'&');
        } else if (entity == L"lt") {
            out.push_back(L'<');
        } else if (entity == L"gt") {
            out.push_back(L'>');
        } else if (entity == L"quot") {
            out.push_back(L'"');
        } else if (entity == L"apos") {
            out.push_back(L'\'');
        } else if (entity == L"nbsp") {
            out.push_back(L' ');
        } else if (!entity.empty() && entity.front() == L'#') {
            int value = -1;
            if (entity.size() > 2 && (entity[1] == L'x' || entity[1] == L'X')) {
                int hex = 0;
                bool ok = true;
                for (size_t i = 2; i < entity.size() && ok; ++i) {
                    const wchar_t digit = entity[i];
                    int digitValue = 0;
                    if (digit >= L'0' && digit <= L'9') {
                        digitValue = static_cast<int>(digit - L'0');
                    } else if (digit >= L'a' && digit <= L'f') {
                        digitValue = static_cast<int>(digit - L'a') + 10;
                    } else if (digit >= L'A' && digit <= L'F') {
                        digitValue = static_cast<int>(digit - L'A') + 10;
                    } else {
                        ok = false;
                    }
                    hex = (hex * 16) + digitValue;
                }
                if (ok) {
                    value = hex;
                }
            } else if (entity.size() > 1) {
                int decimal = 0;
                bool ok = true;
                for (size_t i = 1; i < entity.size() && ok; ++i) {
                    int digitValue = 0;
                    ok = DigitValue(entity[i], digitValue);
                    decimal = (decimal * 10) + digitValue;
                }
                if (ok) {
                    value = decimal;
                }
            }
            if (value > 0 && value <= 0x10FFFF) {
                AppendCodePoint(out, static_cast<uint32_t>(value));
                index = end;
                continue;
            }
            out.push_back(L'&');
            continue;
        } else {
            out.push_back(L'&');
            continue;
        }
        index = end;
    }
    return out;
}

// Drops every tag and comment and collapses the whitespace runs, so the text
// reads exactly like the rendered page.
wstring TextOf(std::wstring_view html) {
    wstring plain;
    plain.reserve(html.size());
    size_t index = 0;
    while (index < html.size()) {
        if (html.compare(index, 4, L"<!--") == 0) {
            const size_t end = html.find(L"-->", index + 4);
            index = end == std::wstring_view::npos ? html.size() : end + 3;
            continue;
        }
        const wchar_t character = html[index];
        if (character == L'<') {
            const size_t end = html.find(L'>', index);
            if (end == std::wstring_view::npos) {
                break;
            }
            if (html.compare(index, 3, L"<br") == 0 || html.compare(index, 4, L"</p>") == 0 ||
                html.compare(index, 5, L"</div") == 0) {
                plain.push_back(L' ');
            }
            index = end + 1;
            continue;
        }
        plain.push_back(character);
        ++index;
    }

    wstring text = DecodeEntities(plain);
    wstring collapsed;
    collapsed.reserve(text.size());
    bool pendingSpace = false;
    for (const wchar_t character : text) {
        if (IsHtmlSpace(character)) {
            pendingSpace = !collapsed.empty();
            continue;
        }
        if (pendingSpace) {
            collapsed.push_back(L' ');
            pendingSpace = false;
        }
        collapsed.push_back(character);
    }
    return Trim(collapsed);
}

// A tiny tag reader rather than a full HTML parser: the app only needs to walk
// the page's own elements, so build-generated class names that change whenever
// the site is redeployed no longer decide whether the day parses.
struct TagInfo {
    wstring name;
    bool closing = false;
    bool selfClosing = false;
    size_t tagEnd = 0;  // index of the closing '>'
};

// The content of an element, between its opening and closing tags.
struct ElementRange {
    size_t contentStart = 0;
    size_t contentEnd = 0;
    size_t afterEnd = 0;  // index just past the closing tag
};

bool IsTagNameChar(wchar_t character) {
    return (character >= L'a' && character <= L'z') || (character >= L'A' && character <= L'Z') ||
           (character >= L'0' && character <= L'9') || character == L'-' || character == L':';
}

bool IsNameBoundary(wchar_t character) {
    return IsHtmlSpace(character) || character == L'>' || character == L'/';
}

bool IsVoidTag(const wstring& name) {
    static const wchar_t* const kVoidTags[] = {
        L"area",  L"base", L"br",   L"col",   L"embed",  L"hr",    L"img",
        L"input", L"link", L"meta", L"param", L"source", L"track", L"wbr",
    };
    return std::any_of(std::begin(kVoidTags), std::end(kVoidTags),
                       [&](const wchar_t* candidate) { return name == candidate; });
}

bool ReadTagAt(const wstring& html, size_t position, TagInfo& tag) {
    if (position >= html.size() || html[position] != L'<') {
        return false;
    }
    size_t index = position + 1;
    if (index < html.size() && html[index] == L'/') {
        tag.closing = true;
        ++index;
    }
    const size_t nameStart = index;
    while (index < html.size() && IsTagNameChar(html[index])) {
        ++index;
    }
    if (index == nameStart || index >= html.size() || !IsNameBoundary(html[index])) {
        return false;
    }
    tag.name.assign(html, nameStart, index - nameStart);
    const size_t end = html.find(L'>', index);
    if (end == wstring::npos) {
        return false;
    }
    tag.tagEnd = end;
    tag.selfClosing = end > position && html[end - 1] == L'/';
    return true;
}

// Walks to the closing tag that matches this opening tag, counting nested
// elements with the same name so a sibling item never ends the wrong one.
bool FindElementEnd(const wstring& html, const TagInfo& open, size_t& afterEnd) {
    int depth = 1;
    size_t position = open.tagEnd + 1;
    while (position < html.size()) {
        const size_t next = html.find(L'<', position);
        if (next == wstring::npos) {
            return false;
        }
        if (html.compare(next, 4, L"<!--") == 0) {
            const size_t commentEnd = html.find(L"-->", next + 4);
            if (commentEnd == wstring::npos) {
                return false;
            }
            position = commentEnd + 3;
            continue;
        }
        TagInfo tag;
        if (!ReadTagAt(html, next, tag)) {
            position = next + 1;
            continue;
        }
        if (tag.name == open.name) {
            if (tag.closing) {
                if (--depth == 0) {
                    afterEnd = tag.tagEnd + 1;
                    return true;
                }
            } else if (!tag.selfClosing) {
                ++depth;
            }
        }
        position = tag.tagEnd + 1;
    }
    return false;
}

void SkipIgnorable(const wstring& html, size_t& position, size_t limit) {
    while (position < limit) {
        const wchar_t character = html[position];
        if (IsHtmlSpace(character) || IsBidiMark(character)) {
            ++position;
            continue;
        }
        if (html.compare(position, 4, L"<!--") == 0) {
            const size_t end = html.find(L"-->", position + 4);
            position = end == wstring::npos || end >= limit ? limit : end + 3;
            continue;
        }
        break;
    }
}

// The next element with this tag at the same level, i.e. XPath's
// following-sibling axis. Elements with other names in between are skipped the
// way the browser's sibling axis skips them.
bool NextSiblingElement(const wstring& html, size_t position, const wchar_t* name, size_t limit,
                        ElementRange& range) {
    for (;;) {
        SkipIgnorable(html, position, limit);
        if (position >= limit || html[position] != L'<') {
            return false;
        }
        TagInfo tag;
        if (!ReadTagAt(html, position, tag) || tag.closing) {
            return false;
        }
        size_t elementEnd = tag.tagEnd + 1;
        if (!tag.selfClosing && !IsVoidTag(tag.name) && !FindElementEnd(html, tag, elementEnd)) {
            return false;
        }
        if (tag.name == name) {
            range.contentStart = tag.tagEnd + 1;
            range.contentEnd = tag.selfClosing || IsVoidTag(tag.name)
                                   ? tag.tagEnd + 1
                                   : elementEnd - tag.name.size() - 3;
            range.afterEnd = elementEnd;
            return true;
        }
        position = elementEnd;
    }
}

// normalize-space() in the XPath selectors ignores runs of spacing; the page
// also writes zero-width non-joiner inside some labels, which must not decide a
// match, so both are dropped before comparing.
wstring ComparisonKey(std::wstring_view text) {
    wstring key;
    key.reserve(text.size());
    bool pendingSpace = false;
    for (const wchar_t character : text) {
        if (character == 0x200C) {
            continue;
        }
        if (IsHtmlSpace(character) || IsBidiMark(character)) {
            pendingSpace = !key.empty();
            continue;
        }
        if (pendingSpace) {
            key.push_back(L' ');
            pendingSpace = false;
        }
        key.push_back(character);
    }
    return key;
}

// The element whose whole text is exactly this label, as in
// //p[normalize-space()='تاریخ خورشیدی'].
bool FindElementWithText(const wstring& html, const wchar_t* name, const wstring& label,
                         size_t& afterEnd) {
    const wstring key = ComparisonKey(label);
    const wstring open = wstring(L"<") + name;
    size_t position = 0;
    while ((position = html.find(open, position)) != wstring::npos) {
        const size_t nameEnd = position + open.size();
        TagInfo tag;
        if (nameEnd < html.size() && IsNameBoundary(html[nameEnd]) &&
            ReadTagAt(html, position, tag) && !tag.closing) {
            size_t elementEnd = 0;
            if (FindElementEnd(html, tag, elementEnd) &&
                elementEnd >= tag.tagEnd + 1 + tag.name.size() + 3) {
                const size_t contentLength = elementEnd - (tag.name.size() + 3) - (tag.tagEnd + 1);
                const wstring text =
                    TextOf(std::wstring_view(html).substr(tag.tagEnd + 1, contentLength));
                if (ComparisonKey(text) == key) {
                    afterEnd = elementEnd;
                    return true;
                }
            }
        }
        position = nameEnd;
    }
    return false;
}

// Reads the first three number runs of a date, so "1405/09/04", "2026-11-25"
// and the Arabic-Indic "١٤٤٨/٠٦/١٥" all parse the same way.
bool ParseThreeNumbers(std::wstring_view text, int& first, int& second, int& third) {
    int values[3] = {0, 0, 0};
    int count = 0;
    int current = -1;
    for (const wchar_t character : text) {
        int digit = 0;
        if (DigitValue(character, digit)) {
            current = ((current < 0 ? 0 : current) * 10) + digit;
            if (current > 99999) {
                return false;
            }
            continue;
        }
        if (current >= 0) {
            if (count >= 3) {
                return false;
            }
            values[count++] = current;
            current = -1;
        }
    }
    if (current >= 0 && count < 3) {
        values[count++] = current;
    }
    if (count != 3) {
        return false;
    }
    first = values[0];
    second = values[1];
    third = values[2];
    return true;
}

// "چهارشنبه - 04 آذر 1405" keeps only the words that are not numbers, which
// is the month name written by the site itself.
wstring MonthNameFromLine(const wstring& line) {
    const size_t dash = line.rfind(L'-');
    const wstring tail = dash == wstring::npos ? line : line.substr(dash + 1);
    wstring name;
    wstring token;
    const auto flush = [&name, &token] {
        if (token.empty()) {
            return;
        }
        bool numeric = false;
        for (const wchar_t character : token) {
            int digit = 0;
            if (DigitValue(character, digit)) {
                numeric = true;
                break;
            }
        }
        if (!numeric) {
            if (!name.empty()) {
                name.push_back(L' ');
            }
            name += token;
        }
        token.clear();
    };
    for (const wchar_t character : tail) {
        if (IsHtmlSpace(character) || IsBidiMark(character)) {
            flush();
            continue;
        }
        token.push_back(character);
    }
    flush();
    return name;
}

constexpr wchar_t kSiteBase[] = L"https://www.time.ir";

// time.ir writes the event's own date in a trailing <span>[ ... ]</span> that
// sits right after the title, so the text reads
// "...انیشتین[ November 25 1915 ]". The popover shows only the event itself, so
// the trailing bracket is dropped whatever it contains and the rest is trimmed
// from both ends. Only a bracket that closes the text counts, so a bracket in
// the middle of an occasion stays as written.
wstring StripTrailingBracket(const wstring& text) {
    wstring result = Trim(text);
    if (result.size() < 2 || result.back() != L']') {
        return result;
    }
    // Walk back to the opening bracket that belongs to this closing one, so a
    // nested "[ ... [ ... ] ... ]" is removed as a whole.
    int depth = 0;
    size_t open = wstring::npos;
    for (size_t index = result.size(); index-- > 0;) {
        if (result[index] == L']') {
            ++depth;
        } else if (result[index] == L'[') {
            --depth;
            if (depth == 0) {
                open = index;
                break;
            }
        }
    }
    if (open == wstring::npos) {
        return result;
    }
    result.erase(open);
    return Trim(result);
}

// ./@href of an item that links to its own page.
wstring HrefOf(const wstring& tag) {
    const size_t href = tag.find(L"href=\"");
    if (href == wstring::npos) {
        return {};
    }
    const size_t end = tag.find(L'"', href + 6);
    if (end == wstring::npos) {
        return {};
    }
    wstring path = DecodeEntities(tag.substr(href + 6, end - href - 6));
    if (path.empty()) {
        return {};
    }
    if (path.size() >= 8 && path.compare(0, 8, L"https://") == 0) {
        return path;
    }
    if (path.size() >= 7 && path.compare(0, 7, L"http://") == 0) {
        return path;
    }
    return wstring(kSiteBase) + path;
}

// ./div[1]/text()[1]: the first text node of the item's first div. Stopping at
// the first child element is what drops the trailing "[ ۵ آذر ]" date span.
wstring TitleOf(const wstring& html, size_t position, size_t limit) {
    SkipIgnorable(html, position, limit);
    TagInfo tag;
    if (position >= limit || !ReadTagAt(html, position, tag) || tag.closing || tag.name != L"div") {
        return {};
    }
    size_t elementEnd = 0;
    if (tag.selfClosing || !FindElementEnd(html, tag, elementEnd)) {
        return {};
    }
    const size_t contentStart = tag.tagEnd + 1;
    const size_t contentEnd = elementEnd - (tag.name.size() + 3);
    size_t textEnd = html.find(L'<', contentStart);
    if (textEnd == wstring::npos || textEnd > contentEnd) {
        textEnd = contentEnd;
    }
    wstring text = TextOf(std::wstring_view(html).substr(contentStart, textEnd - contentStart));
    if (!text.empty()) {
        return text;
    }
    // A title that begins with markup still shows all of its text, minus the
    // trailing bracket.
    return StripTrailingBracket(
        TextOf(std::wstring_view(html).substr(contentStart, contentEnd - contentStart)));
}

void ParseOccasions(const wstring& html, std::vector<Occasion>& occasions) {
    size_t afterHeading = 0;
    if (!FindElementWithText(html, L"h2", L"مناسبت\u200Cهای امروز", afterHeading)) {
        return;
    }
    // //h2[...]/following-sibling::div[1], then each child that is a div or an
    // a: the site's own structure instead of its generated class names.
    ElementRange list;
    if (!NextSiblingElement(html, afterHeading, L"div", html.size(), list)) {
        return;
    }

    size_t position = list.contentStart;
    while (position < list.contentEnd) {
        SkipIgnorable(html, position, list.contentEnd);
        if (position >= list.contentEnd) {
            break;
        }
        if (html[position] != L'<') {
            ++position;
            continue;
        }
        TagInfo tag;
        if (!ReadTagAt(html, position, tag)) {
            ++position;
            continue;
        }
        if (tag.closing) {
            break;
        }
        size_t elementEnd = tag.tagEnd + 1;
        if (!tag.selfClosing && !IsVoidTag(tag.name) &&
            (!FindElementEnd(html, tag, elementEnd) || elementEnd > list.contentEnd)) {
            break;
        }
        if (tag.name == L"div" || tag.name == L"a") {
            Occasion occasion;
            // The site's holiday marker is a "__holiday" class on the item's
            // own root element (self::*[contains(@class,'__holiday')]).
            const std::wstring_view openingTag(html.data() + position, tag.tagEnd - position + 1);
            occasion.holiday = openingTag.find(L"__holiday") != std::wstring_view::npos;
            if (tag.name == L"a") {
                occasion.url = HrefOf(html.substr(position, tag.tagEnd - position + 1));
            }
            occasion.text = TitleOf(html, tag.tagEnd + 1, elementEnd);
            if (!occasion.text.empty()) {
                occasions.push_back(std::move(occasion));
            }
        }
        position = elementEnd;
    }
    // Holiday occasions lead the list; the rest keep the site's order.
    std::stable_partition(occasions.begin(), occasions.end(),
                          [](const Occasion& occasion) { return occasion.holiday; });
}

void ParseThreeDates(const wstring& html, const wchar_t* label, Date& date, wstring& monthName) {
    // //p[normalize-space()='...']/following-sibling::p[1] holds the date.
    size_t afterLabel = 0;
    if (!FindElementWithText(html, L"p", label, afterLabel)) {
        return;
    }
    ElementRange numbers;
    if (!NextSiblingElement(html, afterLabel, L"p", html.size(), numbers)) {
        return;
    }
    const wstring dateText = TextOf(std::wstring_view(html).substr(
        numbers.contentStart, numbers.contentEnd - numbers.contentStart));
    int first = 0;
    int second = 0;
    int third = 0;
    if (ParseThreeNumbers(dateText, first, second, third) && first > 0 && second >= 1 &&
        second <= 12 && third >= 1 && third <= 31) {
        date = Date{first, second, third};
    }
    // The line after the numbers ("پنج شنبه - 05 آذر 1405") is where the site
    // writes the month's name. It is optional: when it is missing the app keeps
    // its own month name.
    ElementRange longLine;
    if (NextSiblingElement(html, numbers.afterEnd, L"p", html.size(), longLine)) {
        monthName = MonthNameFromLine(TextOf(std::wstring_view(html).substr(
            longLine.contentStart, longLine.contentEnd - longLine.contentStart)));
    }
}

bool ParseTodayPage(const wstring& html, const Date& requested, CalendarSnapshot& out) {
    CalendarSnapshot snapshot;
    ParseThreeDates(html, L"تاریخ خورشیدی", snapshot.jalali, snapshot.jalaliMonthName);
    // The Gregorian month name is always written in Persian by the app, so the
    // site's own wording for it is not needed.
    wstring gregorianMonthName;
    ParseThreeDates(html, L"تاریخ میلادی", snapshot.gregorian, gregorianMonthName);
    ParseThreeDates(html, L"تاریخ قمری", snapshot.hijri, snapshot.hijriMonthName);

    if (snapshot.jalali.year == 0) {
        snapshot.jalali = requested;
    }
    if (snapshot.gregorian.year == 0) {
        return false;
    }
    ParseOccasions(html, snapshot.occasions);
    snapshot.holiday = html.find(L"__holiday") != wstring::npos;
    snapshot.valid = true;
    out = std::move(snapshot);
    return true;
}

struct HandleCloser {
    void operator()(HINTERNET handle) const {
        if (handle != nullptr) {
            WinHttpCloseHandle(handle);
        }
    }
};

using WinHttpHandle = std::unique_ptr<void, HandleCloser>;

// time.ir renders the whole day (date boxes and events) into the HTML, so the
// page is fetched instead of the JSON API the app used before.
bool HttpGetToday(std::string& body) {
    WinHttpHandle const session(WinHttpOpen(
        L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) "
        L"Chrome/131.0.0.0 Safari/537.36",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) {
        return false;
    }
    WinHttpSetTimeouts(session.get(), 4000, 4000, 6000, 10000);

    WinHttpHandle const connection(
        WinHttpConnect(session.get(), L"www.time.ir", INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!connection) {
        return false;
    }
    WinHttpHandle const request(WinHttpOpenRequest(connection.get(), L"GET", L"/today", nullptr,
                                                   WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                   WINHTTP_FLAG_SECURE));
    if (!request) {
        return false;
    }

    const wchar_t headers[] =
        L"Accept: text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8\r\n"
        L"Accept-Encoding: identity\r\n"
        L"Accept-Language: fa-IR,fa;q=0.9,en;q=0.8\r\n";
    if ((WinHttpSendRequest(request.get(), headers, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA,
                            0, 0, 0) == 0) ||
        (WinHttpReceiveResponse(request.get(), nullptr) == 0)) {
        return false;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if ((WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                             WINHTTP_NO_HEADER_INDEX) == 0) ||
        status != 200) {
        return false;
    }

    body.clear();
    for (;;) {
        DWORD available = 0;
        if ((WinHttpQueryDataAvailable(request.get(), &available) == 0) || available == 0) {
            break;
        }
        if (body.size() + available > 4ULL * 1024 * 1024) {
            return false;
        }
        std::string chunk(available, '\0');
        DWORD read = 0;
        if (WinHttpReadData(request.get(), chunk.data(), available, &read) == 0) {
            return false;
        }
        body.append(chunk.data(), read);
        if (read == 0) {
            break;
        }
    }
    return !body.empty();
}

bool FetchToday(const Date& requested, CalendarSnapshot& out, std::string& body) {
    if (!HttpGetToday(body)) {
        return false;
    }
    wstring html;
    if (!Utf8ToWide(body, html)) {
        return false;
    }
    return ParseTodayPage(html, requested, out);
}

// The day's data never changes while the date stays the same, so the parsed
// values are kept as JSON and re-used after a restart. The page itself is only
// downloaded and parsed on a day that has no cache file yet.
wstring CacheFilePath() {
    wchar_t buffer[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        return {};
    }
    wstring path(buffer, length);
    path += L"\\UmiCalendar";
    CreateDirectoryW(path.c_str(), nullptr);
    path += L"\\today.json";
    return path;
}

bool ReadCacheFile(std::string& body) {
    const wstring path = CacheFilePath();
    if (path.empty()) {
        return false;
    }
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER size{};
    if ((GetFileSizeEx(file, &size) == 0) || size.QuadPart <= 0 ||
        size.QuadPart > 4LL * 1024 * 1024) {
        CloseHandle(file);
        return false;
    }
    body.resize(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    const bool ok =
        ReadFile(file, body.data(), static_cast<DWORD>(body.size()), &read, nullptr) != 0;
    CloseHandle(file);
    if (!ok) {
        return false;
    }
    body.resize(read);
    return !body.empty();
}

bool WriteCacheFile(const std::string& body) {
    const wstring path = CacheFilePath();
    if (path.empty() || body.empty()) {
        return false;
    }
    const wstring temporary = path + L".tmp";
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    const bool ok =
        WriteFile(file, body.data(), static_cast<DWORD>(body.size()), &written, nullptr) != 0 &&
        written == body.size();
    CloseHandle(file);
    if (ok && (MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0)) {
        return true;
    }
    DeleteFileW(temporary.c_str());
    return false;
}

// A tiny JSON tree and reader: the cache file is written by this app itself, so
// it only has to read the shapes that writer produces.
struct JsonValue {
    enum class Kind : std::uint8_t { Null, Boolean, Number, String, Array, Object };

    Kind kind = Kind::Null;
    bool boolean = false;
    long long number = 0;
    std::wstring string;
    std::vector<JsonValue> array;
    std::vector<std::pair<std::wstring, JsonValue>> object;

    const JsonValue* Find(const wchar_t* key) const {
        const std::wstring_view wanted(key);
        for (const auto& entry : object) {
            if (entry.first.size() == wanted.size() &&
                std::equal(wanted.begin(), wanted.end(), entry.first.begin())) {
                return &entry.second;
            }
        }
        return nullptr;
    }

    bool AsDate(Date& date) const {
        if (kind != Kind::Object) {
            return false;
        }
        const JsonValue* year = Find(L"year");
        const JsonValue* month = Find(L"month");
        const JsonValue* day = Find(L"day");
        if (year == nullptr || month == nullptr || day == nullptr || year->kind != Kind::Number ||
            month->kind != Kind::Number || day->kind != Kind::Number) {
            return false;
        }
        date = Date{
            static_cast<int>(year->number),
            static_cast<int>(month->number),
            static_cast<int>(day->number),
        };
        return true;
    }
};

class JsonReader {
public:
    explicit JsonReader(std::string_view text) : text_(text) {}

    bool Read(JsonValue& value) {
        SkipSpace();
        if (!ReadValue(value, 0)) {
            return false;
        }
        SkipSpace();
        return index_ >= text_.size();
    }

private:
    void SkipSpace() {
        while (index_ < text_.size()) {
            const char character = text_[index_];
            if (character != ' ' && character != '\t' && character != '\r' && character != '\n') {
                break;
            }
            ++index_;
        }
    }

    bool ReadValue(JsonValue& value, int depth) {
        if (depth > 8 || index_ >= text_.size()) {
            return false;
        }
        switch (text_[index_]) {
            case '{':
                return ReadObject(value, depth);
            case '[':
                return ReadArray(value, depth);
            case '"':
                value.kind = JsonValue::Kind::String;
                return ReadString(value.string);
            case 't':
                return ReadKeyword("true", JsonValue::Kind::Boolean, true, value);
            case 'f':
                return ReadKeyword("false", JsonValue::Kind::Boolean, false, value);
            case 'n':
                return ReadKeyword("null", JsonValue::Kind::Null, false, value);
            default:
                return ReadNumber(value);
        }
    }

    bool ReadKeyword(const char* keyword, JsonValue::Kind kind, bool boolean, JsonValue& value) {
        const std::string_view text(keyword);
        if (text_.size() - index_ < text.size() || text_.compare(index_, text.size(), text) != 0) {
            return false;
        }
        index_ += text.size();
        value.kind = kind;
        value.boolean = boolean;
        return true;
    }

    bool ReadNumber(JsonValue& value) {
        const bool negative = text_[index_] == '-';
        if (negative) {
            ++index_;
        }
        const size_t digitStart = index_;
        long long number = 0;
        while (index_ < text_.size() && text_[index_] >= '0' && text_[index_] <= '9') {
            number = (number * 10) + (text_[index_] - '0');
            if (number > 100000000) {
                return false;
            }
            ++index_;
        }
        if (index_ == digitStart) {
            return false;
        }
        value.kind = JsonValue::Kind::Number;
        value.number = negative ? -number : number;
        return true;
    }

    bool ReadHex4(uint32_t& value) {
        if (text_.size() - index_ < 4) {
            return false;
        }
        uint32_t result = 0;
        for (int i = 0; i < 4; ++i) {
            const char digit = text_[index_++];
            int nibble = 0;
            if (digit >= '0' && digit <= '9') {
                nibble = digit - '0';
            } else if (digit >= 'a' && digit <= 'f') {
                nibble = digit - 'a' + 10;
            } else if (digit >= 'A' && digit <= 'F') {
                nibble = digit - 'A' + 10;
            } else {
                return false;
            }
            result = (result * 16) + static_cast<uint32_t>(nibble);
        }
        value = result;
        return true;
    }

    bool ReadString(std::wstring& out) {
        if (index_ >= text_.size() || text_[index_] != '"') {
            return false;
        }
        ++index_;
        out.clear();
        while (index_ < text_.size()) {
            const unsigned char byte = static_cast<unsigned char>(text_[index_]);
            if (byte == '"') {
                ++index_;
                return true;
            }
            if (byte == '\\') {
                ++index_;
                if (index_ >= text_.size()) {
                    return false;
                }
                const char escape = text_[index_++];
                switch (escape) {
                    case '"':
                        out.push_back(L'"');
                        break;
                    case '\\':
                        out.push_back(L'\\');
                        break;
                    case '/':
                        out.push_back(L'/');
                        break;
                    case 'b':
                        out.push_back(L'\b');
                        break;
                    case 'f':
                        out.push_back(L'\f');
                        break;
                    case 'n':
                        out.push_back(L'\n');
                        break;
                    case 'r':
                        out.push_back(L'\r');
                        break;
                    case 't':
                        out.push_back(L'\t');
                        break;
                    case 'u': {
                        uint32_t codePoint = 0;
                        if (!ReadHex4(codePoint)) {
                            return false;
                        }
                        if (codePoint >= 0xD800 && codePoint <= 0xDBFF &&
                            text_.size() - index_ >= 2 && text_[index_] == '\\' &&
                            text_[index_ + 1] == 'u') {
                            index_ += 2;
                            uint32_t low = 0;
                            if (!ReadHex4(low)) {
                                return false;
                            }
                            if (low >= 0xDC00 && low <= 0xDFFF) {
                                codePoint =
                                    0x10000U + ((codePoint - 0xD800U) << 10U) + (low - 0xDC00U);
                            }
                        }
                        AppendCodePoint(out, codePoint);
                        break;
                    }
                    default:
                        return false;
                }
                continue;
            }
            if (byte < 0x20) {
                return false;
            }
            uint32_t codePoint = 0;
            if (!DecodeUtf8(text_, index_, codePoint)) {
                return false;
            }
            AppendCodePoint(out, codePoint);
        }
        return false;
    }

    bool ReadArray(JsonValue& value, int depth) {
        ++index_;  // '['
        value.kind = JsonValue::Kind::Array;
        value.array.clear();
        SkipSpace();
        if (index_ < text_.size() && text_[index_] == ']') {
            ++index_;
            return true;
        }
        for (;;) {
            SkipSpace();
            JsonValue child;
            if (!ReadValue(child, depth + 1)) {
                return false;
            }
            value.array.push_back(std::move(child));
            SkipSpace();
            if (index_ >= text_.size()) {
                return false;
            }
            if (text_[index_] == ',') {
                ++index_;
                continue;
            }
            if (text_[index_] == ']') {
                ++index_;
                return true;
            }
            return false;
        }
    }

    bool ReadObject(JsonValue& value, int depth) {
        ++index_;  // '{'
        value.kind = JsonValue::Kind::Object;
        value.object.clear();
        SkipSpace();
        if (index_ < text_.size() && text_[index_] == '}') {
            ++index_;
            return true;
        }
        for (;;) {
            SkipSpace();
            std::wstring key;
            if (!ReadString(key)) {
                return false;
            }
            SkipSpace();
            if (index_ >= text_.size() || text_[index_] != ':') {
                return false;
            }
            ++index_;
            SkipSpace();
            JsonValue child;
            if (!ReadValue(child, depth + 1)) {
                return false;
            }
            value.object.emplace_back(std::move(key), std::move(child));
            SkipSpace();
            if (index_ >= text_.size()) {
                return false;
            }
            if (text_[index_] == ',') {
                ++index_;
                continue;
            }
            if (text_[index_] == '}') {
                ++index_;
                return true;
            }
            return false;
        }
    }

    std::string_view text_;
    size_t index_ = 0;
};

void AppendJsonString(std::string& out, const std::wstring& text) {
    std::string utf8;
    WideToUtf8(text, utf8);
    out.push_back('"');
    for (const char character : utf8) {
        const uint32_t byte = static_cast<uint32_t>(static_cast<unsigned char>(character));
        switch (byte) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\b':
                out += "\\b";
                break;
            case '\f':
                out += "\\f";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (byte < 0x20) {
                    static const char kHex[] = "0123456789abcdef";
                    out += "\\u00";
                    out.push_back(kHex[byte / 16U]);
                    out.push_back(kHex[byte % 16U]);
                } else {
                    out.push_back(character);
                }
                break;
        }
    }
    out.push_back('"');
}

void AppendJsonDate(std::string& out, const Date& date) {
    out += "{\"year\": ";
    out += std::to_string(date.year);
    out += ", \"month\": ";
    out += std::to_string(date.month);
    out += ", \"day\": ";
    out += std::to_string(date.day);
    out += '}';
}

std::string EncodeSnapshotJson(const CalendarSnapshot& snapshot) {
    std::string json;
    json.reserve(512 + (snapshot.occasions.size() * 160));
    json += "{\n  \"version\": 1,\n  \"jalali\": ";
    AppendJsonDate(json, snapshot.jalali);
    json += ",\n  \"gregorian\": ";
    AppendJsonDate(json, snapshot.gregorian);
    json += ",\n  \"hijri\": ";
    AppendJsonDate(json, snapshot.hijri);
    json += ",\n  \"jalaliMonthName\": ";
    AppendJsonString(json, snapshot.jalaliMonthName);
    json += ",\n  \"hijriMonthName\": ";
    AppendJsonString(json, snapshot.hijriMonthName);
    json += ",\n  \"holiday\": ";
    json += snapshot.holiday ? "true" : "false";
    json += ",\n  \"occasions\": [";
    for (size_t index = 0; index < snapshot.occasions.size(); ++index) {
        if (index > 0) {
            json += ',';
        }
        json += "\n    {\"text\": ";
        AppendJsonString(json, snapshot.occasions[index].text);
        json += ", \"url\": ";
        AppendJsonString(json, snapshot.occasions[index].url);
        json += '}';
    }
    if (!snapshot.occasions.empty()) {
        json += "\n  ";
    }
    json += "]\n}\n";
    return json;
}

bool PlausibleDate(const Date& date) {
    return date.year > 0 && date.month >= 1 && date.month <= 12 && date.day >= 1 && date.day <= 31;
}

bool DecodeSnapshotJson(const JsonValue& root, CalendarSnapshot& out) {
    if (root.kind != JsonValue::Kind::Object) {
        return false;
    }
    const JsonValue* jalali = root.Find(L"jalali");
    const JsonValue* gregorian = root.Find(L"gregorian");
    const JsonValue* hijri = root.Find(L"hijri");
    const JsonValue* jalaliMonthName = root.Find(L"jalaliMonthName");
    const JsonValue* hijriMonthName = root.Find(L"hijriMonthName");
    const JsonValue* holiday = root.Find(L"holiday");
    const JsonValue* occasions = root.Find(L"occasions");
    if (jalali == nullptr || gregorian == nullptr || hijri == nullptr ||
        jalaliMonthName == nullptr || hijriMonthName == nullptr || holiday == nullptr ||
        occasions == nullptr) {
        return false;
    }
    if (jalaliMonthName->kind != JsonValue::Kind::String ||
        hijriMonthName->kind != JsonValue::Kind::String ||
        holiday->kind != JsonValue::Kind::Boolean || occasions->kind != JsonValue::Kind::Array) {
        return false;
    }

    CalendarSnapshot snapshot;
    if (!jalali->AsDate(snapshot.jalali) || !gregorian->AsDate(snapshot.gregorian) ||
        !hijri->AsDate(snapshot.hijri) || !PlausibleDate(snapshot.gregorian)) {
        return false;
    }
    snapshot.jalaliMonthName = jalaliMonthName->string;
    snapshot.hijriMonthName = hijriMonthName->string;
    snapshot.holiday = holiday->boolean;
    for (const JsonValue& item : occasions->array) {
        const JsonValue* text = item.Find(L"text");
        const JsonValue* url = item.Find(L"url");
        if (text == nullptr || url == nullptr || text->kind != JsonValue::Kind::String ||
            url->kind != JsonValue::Kind::String) {
            return false;
        }
        snapshot.occasions.push_back(Occasion{text->string, url->string});
    }
    snapshot.valid = true;
    out = std::move(snapshot);
    return true;
}

void WriteCachedSnapshot(const CalendarSnapshot& snapshot) {
    if (!snapshot.valid) {
        return;
    }
    WriteCacheFile(EncodeSnapshotJson(snapshot));
}

bool SameDate(const Date& a, const Date& b) {
    return a.year == b.year && a.month == b.month && a.day == b.day;
}

}  // namespace

struct CalendarService::Impl {
    std::thread worker;
    std::mutex mutex;
    std::condition_variable condition;
    bool started = false;
    bool stop = false;
    bool pending = false;
    bool busy = false;
    int failures = 0;
    Date pendingDate{};
    ULONGLONG lastAttempt = 0;
    CalendarSnapshot snapshot;

    // Restores the cached data when it belongs to today, so a restart on the
    // same day neither downloads nor parses the page again.
    void LoadCachedDay() {
        SYSTEMTIME localTime{};
        GetLocalTime(&localTime);
        const Date gregorian{localTime.wYear, localTime.wMonth, localTime.wDay};
        const Date today = GregorianToJalali(gregorian.year, gregorian.month, gregorian.day);
        if (today.year == 0) {
            return;
        }
        std::string body;
        if (!ReadCacheFile(body)) {
            return;
        }
        JsonValue root;
        CalendarSnapshot result;
        if (!JsonReader(body).Read(root) || !DecodeSnapshotJson(root, result)) {
            return;
        }
        if (!SameDate(result.gregorian, gregorian) || !SameDate(result.jalali, today)) {
            return;
        }
        snapshot = std::move(result);
    }

    void Run() {
        for (;;) {
            Date date{};
            {
                std::unique_lock<std::mutex> lock(mutex);
                condition.wait(lock, [this] { return stop || pending; });
                if (stop) {
                    return;
                }
                date = pendingDate;
                pending = false;
                busy = true;
                lastAttempt = GetTickCount64();
            }

            CalendarSnapshot result;
            std::string body;
            const bool success = FetchToday(date, result, body);
            if (success) {
                WriteCachedSnapshot(result);
            }

            std::lock_guard<std::mutex> const lock(mutex);
            busy = false;
            if (stop) {
                return;
            }
            if (success) {
                snapshot = std::move(result);
                failures = 0;
            } else {
                ++failures;
            }
        }
    }
};

CalendarService::CalendarService() : impl_(std::make_unique<Impl>()) {}

CalendarService::~CalendarService() {
    Stop();
}

void CalendarService::Start() {
    std::lock_guard<std::mutex> const lock(impl_->mutex);
    if (impl_->started) {
        return;
    }
    impl_->started = true;
    impl_->stop = false;
    impl_->LoadCachedDay();
    impl_->worker = std::thread([impl = impl_.get()] { impl->Run(); });
}

void CalendarService::Stop() {
    if (!impl_) {
        return;
    }
    {
        std::lock_guard<std::mutex> const lock(impl_->mutex);
        if (!impl_->started || impl_->stop) {
            return;
        }
        impl_->stop = true;
        impl_->condition.notify_all();
    }
    if (impl_->worker.joinable()) {
        impl_->worker.join();
    }
    std::lock_guard<std::mutex> const lock(impl_->mutex);
    impl_->started = false;
}

void CalendarService::RequestToday() {
    SYSTEMTIME localTime{};
    GetLocalTime(&localTime);
    const Date gregorian{localTime.wYear, localTime.wMonth, localTime.wDay};
    const Date today = GregorianToJalali(gregorian.year, gregorian.month, gregorian.day);
    if (today.year == 0) {
        return;
    }

    std::lock_guard<std::mutex> const lock(impl_->mutex);
    if (!impl_->started || impl_->stop) {
        return;
    }
    if (impl_->snapshot.valid && SameDate(impl_->snapshot.jalali, today)) {
        return;
    }
    if ((impl_->pending || impl_->busy) && SameDate(impl_->pendingDate, today)) {
        return;
    }
    const ULONGLONG now = GetTickCount64();
    ULONGLONG retryDelayMs = 60ULL * 1000;
    if (impl_->failures > 0) {
        // Retry a failed request quickly at first (2s, 4s, ...) so a network
        // that comes up after login is picked up while the user is hovering,
        // then back off to the regular minute.
        const unsigned int shift = static_cast<unsigned int>(std::min(impl_->failures - 1, 5));
        retryDelayMs = std::min<ULONGLONG>(60ULL * 1000, 2000ULL << shift);
    }
    if (impl_->lastAttempt != 0 && now - impl_->lastAttempt < retryDelayMs) {
        return;
    }
    impl_->pendingDate = today;
    impl_->pending = true;
    impl_->condition.notify_one();
}

CalendarSnapshot CalendarService::Snapshot() const {
    std::lock_guard<std::mutex> const lock(impl_->mutex);
    return impl_->snapshot;
}

bool CalendarService::IsPending() const {
    std::lock_guard<std::mutex> const lock(impl_->mutex);
    return impl_->pending || impl_->busy;
}

}  // namespace segah
