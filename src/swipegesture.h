#pragma once

// Swipe typing, before and after the decoder: telling a swipe from a click or a held key, and putting spaces
// between the words. No Windows dependencies, so it can be unit tested.

#include <string>
#include <string_view>
#include <vector>

#include "swipedecoder.h"

namespace pd {

// One hand's trigger pull that started on a letter key. The letter isn't typed yet: that waits until it's clear
// what this is.
class SwipeGesture {
public:
    enum class Result { Click, Swipe };

    void begin(int key, SwipePoint p, double now);
    // The laser moved. Returns true once the key has been held long enough to be a real key press.
    bool move(SwipePoint p, double now);
    // The trigger was let go.
    Result finish(double now);
    void cancel() { m_key = -1; }

    bool active() const { return m_key >= 0; }
    bool swiping() const { return active() && m_swiping; }
    int key() const { return m_key; }
    const std::vector<SwipePoint>& path() const { return m_path; }

private:
    int m_key = -1;
    bool m_swiping = false;
    double m_start = 0;
    float m_reach = 0;  // farthest from the start
    std::vector<SwipePoint> m_path;
};

// Remembers the end of what was typed on the virtual keyboard, to know where a space is missing. It can't see
// the text itself: after anything that may have moved the caret it knows nothing and adds no space.
class AutoSpace {
public:
    // A swiped word is about to be typed: true if a space goes before it.
    bool word(std::wstring_view text);
    // A key is about to type `c`: true if a space goes before it (a letter right after a swiped word).
    bool character(wchar_t c);
    void backspace();
    void reset();
    // The swiped word at the end was replaced by another, or deleted (the space before it stays).
    void replaceWord(size_t length, std::wstring_view text);
    // The word at the end, also with spaces after it; empty when there's none or it's unknown.
    std::wstring lastWord() const;

private:
    void append(std::wstring_view text);

    std::wstring m_tail;
    bool m_afterWord = false;  // nothing typed since a swiped word
};

}  // namespace pd
