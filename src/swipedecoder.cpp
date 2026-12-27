#include "swipedecoder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_map>

namespace pd {

namespace {
constexpr float kStep = 0.2f;           // the path is resampled to this spacing, in key units
constexpr float kEndRadius = 1.6f;      // the first and last letter are at most this far from the path's ends
constexpr float kLetterSigma = 0.4f;    // how far from a letter's center people pass
constexpr float kLineSigma = 0.55f;     // how far from the straight line between two letters
constexpr float kLineWeight = 0.25f;    // neighboring points repeat the same error, so each counts for less
constexpr float kLetterBonus = 1.0f;    // a letter that was passed is evidence for the word
constexpr float kFrequencyWeight = 1.6f;  // per factor of 10 in how common the word is
constexpr float kContextShare = 0.6f;    // how much the word before counts, against how common a word is anywhere
constexpr float kUserWordZipf = 4.8f;    // a word the user added
constexpr size_t kMaxLetters = 32;
constexpr float kInf = std::numeric_limits<float>::infinity();

float sq(float v) { return v * v; }
float dist2(SwipePoint a, SwipePoint b) { return sq(a.x - b.x) + sq(a.y - b.y); }
float dist(SwipePoint a, SwipePoint b) { return std::sqrt(dist2(a, b)); }

float segmentDist2(SwipePoint p, SwipePoint a, SwipePoint b) {
    const float len2 = dist2(a, b);
    if (len2 <= 0) return dist2(p, a);
    const float t = std::clamp(((p.x - a.x) * (b.x - a.x) + (p.y - a.y) * (b.y - a.y)) / len2, 0.0f, 1.0f);
    return dist2(p, {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
}

// Evenly spaced points, so dwelling on a letter weighs no more than passing it.
std::vector<SwipePoint> resample(const std::vector<SwipePoint>& path) {
    std::vector<SwipePoint> out;
    if (path.empty()) return out;
    out.push_back(path.front());
    for (const SwipePoint& p : path) {
        for (float d = dist(out.back(), p); d >= kStep; d = dist(out.back(), p)) {
            const SwipePoint a = out.back();
            out.push_back({a.x + (p.x - a.x) * kStep / d, a.y + (p.y - a.y) * kStep / d});
        }
    }
    if (dist2(out.back(), path.back()) > 0) out.push_back(path.back());
    return out;
}

float pathLength(const std::vector<SwipePoint>& path) {
    float sum = 0;
    for (size_t i = 1; i < path.size(); ++i) sum += dist(path[i - 1], path[i]);
    return sum;
}

// One UTF-8 character in the Basic Multilingual Plane (all the word lists need); 0 for anything else.
wchar_t nextChar(std::string_view s, size_t& i) {
    const auto byte = [&](size_t k) { return k < s.size() ? static_cast<unsigned char>(s[k]) : 0u; };
    const unsigned c = byte(i);
    if (c < 0x80) {
        ++i;
        return static_cast<wchar_t>(c);
    }
    if ((c & 0xE0) == 0xC0) {
        const unsigned v = (c & 0x1F) << 6 | (byte(i + 1) & 0x3F);
        i += 2;
        return static_cast<wchar_t>(v);
    }
    if ((c & 0xF0) == 0xE0) {
        const unsigned v = (c & 0x0F) << 12 | (byte(i + 1) & 0x3F) << 6 | (byte(i + 2) & 0x3F);
        i += 3;
        return static_cast<wchar_t>(v);
    }
    ++i;
    return 0;
}

// Lower case for the scripts the word lists use (Latin and Cyrillic), whatever the C locale is.
wchar_t lower(wchar_t c) {
    if ((c >= L'A' && c <= L'Z') || (c >= 0x00C0 && c <= 0x00DE && c != 0x00D7) || (c >= 0x0410 && c <= 0x042F)) {
        return static_cast<wchar_t>(c + 0x20);
    }
    if (c >= 0x0400 && c <= 0x040F) return static_cast<wchar_t>(c + 0x50);
    if (c == 0x0490) return 0x0491;
    return c;
}

// "=4.35", always two decimals. Not strtof: it follows the C locale's decimal separator.
float parseZipf(std::string_view text) {
    float value = 0;
    for (const char c : text) {
        if (c >= '0' && c <= '9') value = value * 10 + static_cast<float>(c - '0');
    }
    return value / 100;
}

void appendUtf8(std::wstring& out, std::string_view text) {
    for (size_t i = 0; i < text.size();) out.push_back(nextChar(text, i));
}
}  // namespace

std::wstring swipeLower(std::wstring_view text) {
    std::wstring out(text);
    for (wchar_t& c : out) c = lower(c);
    return out;
}

std::wstring swipeFromUtf8(std::string_view text) {
    std::wstring out;
    appendUtf8(out, text);
    return out;
}

size_t SwipeDecoder::loadWords(std::string_view utf8) {
    m_text.clear();
    m_words.clear();
    m_previous.clear();
    m_followers.clear();
    float zipf = 0;
    for (size_t pos = 0; pos < utf8.size();) {
        size_t end = utf8.find('\n', pos);
        if (end == std::string_view::npos) end = utf8.size();
        std::string_view line = utf8.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) continue;
        if (line[0] == '=') {
            zipf = parseZipf(line);
            continue;
        }
        Word w;
        w.text = static_cast<uint32_t>(m_text.size());
        w.zipf = zipf;
        appendUtf8(m_text, line);
        const size_t length = m_text.size() - w.text;
        if (length > kMaxLetters) {
            m_text.resize(w.text);
            continue;
        }
        w.textLen = static_cast<uint8_t>(length);
        m_words.push_back(w);
    }
    sortWords();
    index();
    return m_words.size();
}

void SwipeDecoder::loadPairs(std::string_view utf8) {
    // A line per previous word: "previous =4.35 word word =4.30 word".
    m_previous.clear();
    m_followers.clear();
    std::wstring text;
    for (size_t pos = 0; pos < utf8.size();) {
        size_t end = utf8.find('\n', pos);
        if (end == std::string_view::npos) end = utf8.size();
        std::string_view line = utf8.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        int previous = -1;
        float zipf = 0;
        const uint32_t begin = static_cast<uint32_t>(m_followers.size());
        for (bool first = true; !line.empty(); first = false) {
            const size_t space = std::min(line.find(' '), line.size());
            const std::string_view token = line.substr(0, space);
            line.remove_prefix(std::min(space + 1, line.size()));
            if (!first && token.starts_with('=')) {
                zipf = parseZipf(token);
                continue;
            }
            text.clear();
            appendUtf8(text, token);
            const int word = find(text);
            if (first) previous = word;
            if (previous < 0) break;
            if (!first && word >= 0) m_followers.push_back({static_cast<uint32_t>(word), zipf});
        }
        if (previous >= 0 && m_followers.size() > begin) {
            m_previous.push_back({static_cast<uint32_t>(previous), begin, static_cast<uint32_t>(m_followers.size())});
        }
    }
    std::sort(m_previous.begin(), m_previous.end(), [](const Previous& a, const Previous& b) { return a.word < b.word; });
}

void SwipeDecoder::addWords(std::span<const std::wstring> words) {
    bool added = false;
    for (const std::wstring& text : words) {
        if (text.empty() || text.size() > kMaxLetters || contains(text)) continue;
        Word w;
        w.text = static_cast<uint32_t>(m_text.size());
        w.textLen = static_cast<uint8_t>(text.size());
        w.zipf = kUserWordZipf;
        m_text += text;
        m_words.push_back(w);
        added = true;
    }
    if (!added) return;
    sortWords();
    index();
}

void SwipeDecoder::sortWords() {
    // The lists are lower case but for names, so comparing through lower() is cheap enough.
    m_sorted.resize(m_words.size());
    for (uint32_t i = 0; i < m_sorted.size(); ++i) m_sorted[i] = i;
    std::sort(m_sorted.begin(), m_sorted.end(), [this](uint32_t a, uint32_t b) {
        const Word &x = m_words[a], &y = m_words[b];
        const wchar_t *p = &m_text[x.text], *q = &m_text[y.text];
        return std::lexicographical_compare(p, p + x.textLen, q, q + y.textLen, [](wchar_t c, wchar_t d) { return lower(c) < lower(d); });
    });
}

int SwipeDecoder::find(std::wstring_view word) const {
    const auto less = [](wchar_t c, wchar_t d) { return lower(c) < lower(d); };
    const auto at = std::lower_bound(m_sorted.begin(), m_sorted.end(), word, [&](uint32_t n, std::wstring_view key) {
        const wchar_t* p = &m_text[m_words[n].text];
        return std::lexicographical_compare(p, p + m_words[n].textLen, key.begin(), key.end(), less);
    });
    if (at == m_sorted.end()) return -1;
    const Word& w = m_words[*at];
    const bool same = std::equal(word.begin(), word.end(), &m_text[w.text], &m_text[w.text] + w.textLen,
                                 [](wchar_t c, wchar_t d) { return lower(c) == lower(d); });
    return same ? static_cast<int>(*at) : -1;
}

void SwipeDecoder::setKeys(std::vector<SwipeKey> keys) {
    if (keys.size() > 255) keys.resize(255);
    m_keys = std::move(keys);
    index();
}

void SwipeDecoder::index() {
    m_wordKeys.clear();
    m_buckets.assign(m_keys.size() * m_keys.size(), {});
    const auto keyOf = [this](wchar_t c) {
        for (size_t i = 0; i < m_keys.size(); ++i) {
            if (m_keys[i].letter == c) return static_cast<int>(i);
        }
        return -1;
    };
    for (size_t n = 0; n < m_words.size(); ++n) {
        Word& w = m_words[n];
        w.keys = static_cast<uint32_t>(m_wordKeys.size());
        w.keyLen = 0;
        w.length = 0;
        bool typeable = true;
        for (size_t i = 0; i < w.textLen; ++i) {
            const wchar_t c = lower(m_text[w.text + i]);
            if (c == L'\'' || c == L'-') continue;
            int key = keyOf(c);
            if (key < 0 && c == 0x0491) key = keyOf(0x0433);  // the usual Ukrainian layout has ґ on AltGr+г
            if (key < 0) {
                typeable = false;
                break;
            }
            if (w.keyLen > 0) {
                if (m_wordKeys.back() == key) continue;
                w.length += dist(m_keys[m_wordKeys.back()].center, m_keys[key].center);
            }
            m_wordKeys.push_back(static_cast<uint8_t>(key));
            ++w.keyLen;
        }
        if (!typeable || w.keyLen < 2) {  // a single key is a click, not a swipe
            m_wordKeys.resize(w.keys);
            w.keyLen = 0;
            continue;
        }
        m_buckets[m_wordKeys[w.keys] * m_keys.size() + m_wordKeys.back()].push_back(static_cast<uint32_t>(n));
    }
}

float SwipeDecoder::cost(const Word& word, const std::vector<SwipePoint>& path, float limit) const {
    // The cheapest way to walk the path along the word's letters in order: each point belongs to one stretch
    // between two letters and pays for its distance from it, and moving on to the next stretch pays for the
    // point's distance from the letter between them.
    constexpr float kLetter = 1 / (2 * kLetterSigma * kLetterSigma);
    constexpr float kLine = kLineWeight / (2 * kLineSigma * kLineSigma);
    const uint8_t* keys = &m_wordKeys[word.keys];
    const size_t stretches = word.keyLen - 1u;
    std::array<SwipePoint, kMaxLetters> at;
    for (size_t i = 0; i <= stretches; ++i) at[i] = m_keys[keys[i]].center;

    std::array<float, kMaxLetters> best;
    best.fill(kInf);
    best[0] = dist2(path.front(), at[0]) * kLetter;
    const float last = dist2(path.back(), at[stretches]) * kLetter;
    for (const SwipePoint& p : path) {
        // Forward, so one point can pass several letters: short stretches fit between two points.
        float lowest = kInf;
        for (size_t s = 0; s < stretches; ++s) {
            if (s > 0) best[s] = std::min(best[s], best[s - 1] + dist2(p, at[s]) * kLetter);
            lowest = std::min(lowest, best[s]);
        }
        if (lowest + last > limit) return kInf;
        for (size_t s = 0; s < stretches; ++s) best[s] += segmentDist2(p, at[s], at[s + 1]) * kLine;
    }
    return best[stretches - 1] + last;
}

std::vector<SwipeWord> SwipeDecoder::decode(const std::vector<SwipePoint>& rawPath, size_t count, std::wstring_view previous) const {
    std::vector<SwipeWord> out;
    const std::vector<SwipePoint> path = resample(rawPath);
    if (path.size() < 2 || count == 0) return out;
    const float length = pathLength(path);

    // Words that often follow the previous one, with their frequency there.
    std::unordered_map<uint32_t, float> following;
    if (const int p = previous.empty() ? -1 : find(previous); p >= 0) {
        const auto at = std::lower_bound(m_previous.begin(), m_previous.end(), static_cast<uint32_t>(p),
                                         [](const Previous& a, uint32_t word) { return a.word < word; });
        if (at != m_previous.end() && at->word == static_cast<uint32_t>(p)) {
            for (uint32_t i = at->begin; i < at->end; ++i) following.emplace(m_followers[i].word, m_followers[i].zipf);
        }
    }

    std::vector<size_t> firsts, lasts;
    for (size_t k = 0; k < m_keys.size(); ++k) {
        if (dist(path.front(), m_keys[k].center) <= kEndRadius) firsts.push_back(k);
        if (dist(path.back(), m_keys[k].center) <= kEndRadius) lasts.push_back(k);
    }

    struct Found {
        float score;
        uint32_t word;
    };
    std::vector<Found> top;  // best first
    for (const size_t first : firsts) {
        for (const size_t last : lasts) {
            for (const uint32_t n : m_buckets[first * m_keys.size() + last]) {
                const Word& w = m_words[n];
                if (w.length < length * 0.6f - 1.5f || w.length > length * 1.5f + 1.5f) continue;
                float zipf = w.zipf;
                if (!following.empty()) {
                    if (const auto f = following.find(n); f != following.end()) {
                        zipf = std::log10((1 - kContextShare) * std::pow(10.0f, zipf) + kContextShare * std::pow(10.0f, f->second));
                    }
                }
                const float prior = zipf * kFrequencyWeight + static_cast<float>(w.keyLen) * kLetterBonus;
                const float limit = top.size() < count ? kInf : prior - top.back().score;
                const float c = cost(w, path, limit);
                if (c >= limit) continue;
                const Found f{prior - c, n};
                top.insert(std::upper_bound(top.begin(), top.end(), f, [](const Found& a, const Found& b) { return a.score > b.score; }), f);
                if (top.size() > count) top.pop_back();
            }
        }
    }
    for (const Found& f : top) out.push_back({m_text.substr(m_words[f.word].text, m_words[f.word].textLen), f.score});
    return out;
}

}  // namespace pd
