#include "swipegesture.h"

#include <algorithm>
#include <cmath>

#include "keyboardlayout.h"

namespace pd {

namespace {
constexpr float kLeaveMargin = 0.15f;   // key units past the key's edge before it's a swipe
constexpr double kHoldSeconds = 0.5;    // on the key this long: a held key, like in KeyInjector's repeat
// Pulling the trigger turns the controller. A quick pull that slips to the key next door is still a click.
constexpr double kSlipSeconds = 0.18;
constexpr float kSlipReach = 1.2f;
constexpr float kMinStep = 0.03f;       // the hand trembles more than this
constexpr size_t kMaxPoints = 4000;
constexpr size_t kMaxTail = 200;

bool leftKey(int key, SwipePoint p) {
    const KeyDef& k = keyboardKeys()[key];
    return p.x < k.x - kLeaveMargin || p.x > k.x + k.w + kLeaveMargin || p.y < k.y - kLeaveMargin || p.y > k.y + k.h + kLeaveMargin;
}

bool isDigit(wchar_t c) { return c >= L'0' && c <= L'9'; }

// Latin and Cyrillic letters, whatever the C locale is.
bool isLetter(wchar_t c) {
    return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= 0x00C0 && c <= 0x024F && c != 0x00D7 && c != 0x00F7) ||
           (c >= 0x0400 && c <= 0x052F);
}
}  // namespace

void SwipeGesture::begin(int key, SwipePoint p, double now) {
    m_key = key;
    m_swiping = false;
    m_start = now;
    m_reach = 0;
    m_path.assign(1, p);
}

bool SwipeGesture::move(SwipePoint p, double now) {
    if (!active()) return false;
    const float step = std::hypot(p.x - m_path.back().x, p.y - m_path.back().y);
    if (step >= kMinStep && m_path.size() < kMaxPoints) m_path.push_back(p);
    m_reach = std::max(m_reach, std::hypot(p.x - m_path.front().x, p.y - m_path.front().y));
    if (!m_swiping) m_swiping = leftKey(m_key, p);
    return !m_swiping && now - m_start >= kHoldSeconds;
}

SwipeGesture::Result SwipeGesture::finish(double now) {
    const bool slip = now - m_start < kSlipSeconds && m_reach < kSlipReach;
    const Result r = m_swiping && !slip ? Result::Swipe : Result::Click;
    m_key = -1;
    return r;
}

bool AutoSpace::word(std::wstring_view text) {
    const wchar_t last = m_tail.empty() ? L' ' : m_tail.back();
    const bool space = isLetter(last) || isDigit(last) || std::wstring_view(L".,!?;:)\u2026").find(last) != std::wstring_view::npos;
    if (space) append(L" ");
    append(text);
    m_afterWord = true;
    return space;
}

bool AutoSpace::character(wchar_t c) {
    const bool space = m_afterWord && (isLetter(c) || isDigit(c));
    if (space) append(L" ");
    append({&c, 1});
    m_afterWord = false;
    return space;
}

void AutoSpace::backspace() {
    if (!m_tail.empty()) m_tail.pop_back();
    m_afterWord = false;
}

void AutoSpace::reset() {
    m_tail.clear();
    m_afterWord = false;
}

void AutoSpace::replaceWord(size_t length, std::wstring_view text) {
    m_tail.resize(m_tail.size() - std::min(length, m_tail.size()));
    append(text);
    m_afterWord = !text.empty();
}

std::wstring AutoSpace::lastWord() const {
    const size_t end = m_tail.find_last_not_of(L' ') + 1;  // npos + 1 = 0
    size_t begin = end;
    while (begin > 0 && (isLetter(m_tail[begin - 1]) || m_tail[begin - 1] == L'\'')) --begin;
    // A word with digits or other signs in it is none of ours.
    if (begin > 0 && m_tail[begin - 1] != L' ' && std::wstring_view(L"(\"").find(m_tail[begin - 1]) == std::wstring_view::npos) return {};
    return m_tail.substr(begin, end - begin);
}

void AutoSpace::append(std::wstring_view text) {
    m_tail += text;
    if (m_tail.size() > kMaxTail) m_tail.erase(0, m_tail.size() - kMaxTail);
}

}  // namespace pd
