#pragma once

// What swipe typing learned from the user: words they added, and which word they chose over which when the
// first guess was wrong. Nothing else of what is typed is kept. No Windows dependencies.

#include <string>
#include <string_view>
#include <vector>

#include "swipedecoder.h"

namespace pd {

class SwipeLearning {
public:
    // The file's text (UTF-8). Lines that make no sense are skipped.
    void parse(std::string_view utf8);
    std::string serialize() const;

    // The user replaced one word by another. Choosing the other way round later takes it back.
    void correct(std::wstring_view chosen, std::wstring_view replaced);
    bool addWord(std::wstring_view word);
    const std::vector<std::wstring>& words() const { return m_words; }

    // Moves words up that were chosen over others in the list. `rejected`: the word just deleted, so it's
    // unlikely to be what this swipe means (may be empty).
    void rerank(std::vector<SwipeWord>& found, std::wstring_view rejected) const;

private:
    struct Preference {
        std::wstring chosen, replaced;  // lower case
        int count = 1;
    };
    std::vector<std::wstring> m_words;
    std::vector<Preference> m_preferences;  // oldest first
};

}  // namespace pd
