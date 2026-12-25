#pragma once

// Swipe typing: finds the words whose letters a laser drawn across the virtual keyboard went through.
// Pure data and math, so it can be unit tested. The caller says which letter each key types (from the
// Windows layout), so any language with a word list works.

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pd {

struct SwipePoint {
    float x = 0, y = 0;  // in key units, like KeyDef
    bool operator==(const SwipePoint&) const = default;
};

struct SwipeKey {
    wchar_t letter = 0;  // lower case
    SwipePoint center;
};

struct SwipeWord {
    std::wstring text;
    float score = 0;  // log-likelihood: higher is better, only comparable within one swipe
};

class SwipeDecoder {
public:
    // A word list from data/swipe (UTF-8). Replaces the previous one. Returns the number of words.
    size_t loadWords(std::string_view utf8);
    // Which words often follow which, for the word list loaded (data/swipe/*.pairs.txt).
    void loadPairs(std::string_view utf8);
    // Adds the user's own words, about as likely as an everyday word. Known words are left as they are.
    void addWords(std::span<const std::wstring> words);
    bool contains(std::wstring_view word) const { return find(word) >= 0; }  // in any case
    // The letter keys. Words with a letter that has no key are left out; apostrophes and hyphens need none.
    void setKeys(std::vector<SwipeKey> keys);

    // The best words for a swipe, best first. Empty when nothing fits. `previous` is the word before it, if known.
    std::vector<SwipeWord> decode(const std::vector<SwipePoint>& path, size_t count = 4, std::wstring_view previous = {}) const;

private:
    struct Word {
        uint32_t text = 0, keys = 0;  // offsets into m_text and m_wordKeys
        uint8_t textLen = 0, keyLen = 0;
        float zipf = 0;    // log10 of uses per billion words
        float length = 0;  // of the line through its keys
    };

    // The words often following one, a slice of m_followers.
    struct Previous {
        uint32_t word = 0, begin = 0, end = 0;
    };
    struct Follower {
        uint32_t word = 0;
        float zipf = 0;  // how common it is right after that word, on the same scale as Word::zipf
    };

    void index();
    void sortWords();
    int find(std::wstring_view word) const;  // index into m_words, or -1
    // Cost of drawing `word` as `path`, or anything above `limit` once it can't get below that.
    float cost(const Word& word, const std::vector<SwipePoint>& path, float limit) const;

    std::wstring m_text;
    std::vector<uint8_t> m_wordKeys;  // key indices, doubled letters once
    std::vector<Word> m_words;
    std::vector<uint32_t> m_sorted;   // m_words by text in lower case
    std::vector<Previous> m_previous;  // by word
    std::vector<Follower> m_followers;
    std::vector<SwipeKey> m_keys;
    std::vector<std::vector<uint32_t>> m_buckets;  // words by first key * key count + last key
};

// Lower case for Latin and Cyrillic, whatever the C locale is.
std::wstring swipeLower(std::wstring_view text);
std::wstring swipeFromUtf8(std::string_view text);

}  // namespace pd
