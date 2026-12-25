#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "keyboardlayout.h"
#include "swipedecoder.h"
#include "swipegesture.h"
#include "swipelearning.h"

using namespace pd;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

// The letters on each row, from the row's first letter key.
struct Row {
    uint16_t firstVk;
    const wchar_t* letters;
};
static const std::vector<Row> kEnglish{{'Q', L"qwertyuiop"}, {'A', L"asdfghjkl"}, {'Z', L"zxcvbnm"}};
static const std::vector<Row> kUkrainian{{'Q', L"йцукенгшщзхї"}, {'A', L"фівапролджє"}, {'Z', L"ячсмитьбю"}};

static std::vector<SwipeKey> lettersOf(const std::vector<Row>& rows) {
    std::vector<SwipeKey> out;
    const auto& keys = keyboardKeys();
    for (const Row& row : rows) {
        size_t i = 0;
        while (keys[i].vk != row.firstVk) ++i;
        for (const wchar_t* c = row.letters; *c; ++c, ++i) {
            out.push_back({*c, {keys[i].x + keys[i].w / 2, keys[i].y + keys[i].h / 2}});
        }
    }
    return out;
}

static std::string readFile(const char* name) {
    std::ifstream f(std::string(PD_SWIPE_DATA) + "/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

// std::normal_distribution differs between standard libraries; this gives the same swipes everywhere.
struct Random {
    std::mt19937 engine{20261225};
    float uniform() { return static_cast<float>(engine() / 4294967296.0); }
    float normal() { return std::sqrt(-2 * std::log(1 - uniform())) * std::cos(6.2831853f * uniform()); }
};

static std::vector<SwipePoint> lettersPath(const std::vector<SwipeKey>& keys, const std::wstring& word) {
    std::vector<SwipePoint> out;
    for (const wchar_t c : word) {
        for (const SwipeKey& k : keys) {
            if (k.letter == c && (out.empty() || k.center.x != out.back().x || k.center.y != out.back().y)) out.push_back(k.center);
        }
    }
    return out;
}

// A made-up hand: misses every letter a bit, all of them by a common offset too, slows down at letters, cuts
// the corners between them, and trembles. `miss` is the typical error in key units.
static std::vector<SwipePoint> swipe(const std::vector<SwipePoint>& letters, float miss, Random& rnd) {
    const SwipePoint offset{rnd.normal() * miss * 0.5f, rnd.normal() * miss * 0.5f};
    std::vector<SwipePoint> aim;
    for (const SwipePoint& p : letters) {
        aim.push_back({p.x + offset.x + rnd.normal() * miss * 0.85f, p.y + offset.y + rnd.normal() * miss * 0.85f});
    }
    std::vector<SwipePoint> sharp;
    for (size_t i = 0; i + 1 < aim.size(); ++i) {
        const float d = std::hypot(aim[i + 1].x - aim[i].x, aim[i + 1].y - aim[i].y);
        const int frames = 8 + static_cast<int>(d * 4);  // at 90 Hz: 0.1 s and a bit per key of distance
        for (int f = 0; f < frames; ++f) {
            const float t = static_cast<float>(f) / static_cast<float>(frames);
            const float s = t * t * t * (10 - 15 * t + 6 * t * t);
            sharp.push_back({aim[i].x + (aim[i + 1].x - aim[i].x) * s, aim[i].y + (aim[i + 1].y - aim[i].y) * s});
        }
    }
    sharp.push_back(aim.back());
    std::vector<SwipePoint> out;
    SwipePoint tremor;
    const int n = static_cast<int>(sharp.size());
    for (int i = 0; i < n; ++i) {
        const int reach = std::min({5, i, n - 1 - i});
        SwipePoint p;
        for (int k = -reach; k <= reach; ++k) {
            p.x += sharp[i + k].x / static_cast<float>(2 * reach + 1);
            p.y += sharp[i + k].y / static_cast<float>(2 * reach + 1);
        }
        tremor.x = tremor.x * 0.9f + rnd.normal() * miss * 0.1f;
        tremor.y = tremor.y * 0.9f + rnd.normal() * miss * 0.1f;
        out.push_back({p.x + tremor.x, p.y + tremor.y});
    }
    return out;
}

struct Accuracy {
    float first = 0, listed = 0;  // share of swipes where the word came first / was among the four
};

// Swipes every word `repeats` times.
static Accuracy measure(const char* name, const SwipeDecoder& decoder, const std::vector<SwipeKey>& keys,
                        const std::vector<std::wstring>& words, float miss, int repeats) {
    Random rnd;
    int total = 0, first = 0, listed = 0;
    double slowest = 0, sum = 0;
    for (int r = 0; r < repeats; ++r) {
        for (const std::wstring& word : words) {
            const auto path = swipe(lettersPath(keys, word), miss, rnd);
            const auto start = std::chrono::steady_clock::now();
            const auto found = decoder.decode(path, 4);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            slowest = std::max(slowest, ms);
            sum += ms;
            ++total;
            for (size_t i = 0; i < found.size(); ++i) {
                if (found[i].text != word) continue;
                ++listed;
                if (i == 0) ++first;
            }
        }
    }
    const Accuracy a{static_cast<float>(first) / static_cast<float>(total), static_cast<float>(listed) / static_cast<float>(total)};
    std::printf("%-22s miss %.2f: first %5.1f%%  in the top 4 %5.1f%%  (%d swipes, %.2f ms, slowest %.2f ms)\n", name, miss,
                a.first * 100, a.listed * 100, total, sum / total, slowest);
    return a;
}

static std::vector<std::wstring> split(const std::wstring& text) {
    std::vector<std::wstring> out(1);
    for (const wchar_t c : text) {
        if (c != L' ') out.back() += c;
        else if (!out.back().empty()) out.emplace_back();
    }
    return out;
}

// Chat-like text rather than words drawn from the list by frequency, which would flatter the decoder.
static const wchar_t* const kEnglishText =
    L"hello everyone sorry for being late my headset was not charged can you hear me now the track looks great today "
    L"we should start the race in five minutes please check your fuel and tires before the first lap wait for me at the "
    L"next corner someone crashed behind us that was really close good job thanks for the help see you tomorrow evening "
    L"what do you think about the new update it runs much better than before but the menu still feels slow how much "
    L"memory does this game need maybe the driver is broken try to restart the computer and tell me what happens "
    L"where did you find that video could you send the link again this weekend would work better because work has been "
    L"crazy lately";
static const wchar_t* const kUkrainianText =
    L"привіт усім вибачте що запізнився мій шолом був розряджений ви мене чуєте зараз траса виглядає чудово сьогодні "
    L"почнемо гонку через п'ять хвилин перевірте будь ласка паливо та шини перед першим колом чекай мене на наступному "
    L"повороті хтось розбився позаду нас було дуже близько гарна робота дякую за допомогу побачимось завтра ввечері "
    L"що думаєш про нове оновлення воно працює набагато краще ніж раніше але меню досі повільне скільки пам'яті потрібно "
    L"цій грі можливо драйвер зламався спробуй перезавантажити комп'ютер і скажи мені що сталося де ти знайшов це відео "
    L"можеш надіслати посилання ще раз на вихідних було б зручніше бо останнім часом багато роботи";

static std::vector<std::wstring> swipeable(const wchar_t* text, const std::vector<SwipeKey>& keys) {
    std::vector<std::wstring> out;
    for (const std::wstring& w : split(text)) {
        if (lettersPath(keys, w).size() >= 2) out.push_back(w);
    }
    return out;
}

static void smallList() {
    SwipeDecoder d;
    CHECK(d.decode({{1, 1}, {5, 1}}).empty());  // nothing loaded
    CHECK(d.loadWords("=6.00\r\nhello\r\nI'm\r\n=3.50\nhelo\nJello\na\nna\xC3\xAFve\n") == 6);
    const auto keys = lettersOf(kEnglish);
    d.setKeys(keys);

    // Doubled letters draw the same line: the more common word comes first.
    auto found = d.decode(lettersPath(keys, L"hello"));
    CHECK(found.size() >= 2);
    if (found.size() >= 2) {
        CHECK(found[0].text == L"hello");
        CHECK(found[1].text == L"helo");
        CHECK(found[0].score > found[1].score);
    }
    // The apostrophe has no key of its own, and the list's capitals are kept.
    found = d.decode(lettersPath(keys, L"im"));
    CHECK(found.size() == 1 && found[0].text == L"I'm");
    CHECK(d.decode(lettersPath(keys, L"hello"), 1).size() == 1);

    CHECK(d.decode({}).empty());
    CHECK(d.decode({{5, 3}}).empty());
    CHECK(d.decode({{5, 3}, {5, 3}}).empty());
    CHECK(d.decode(lettersPath(keys, L"zap")).empty());  // no word near it
}

static void ukrainianLetters() {
    SwipeDecoder d;
    d.setKeys(lettersOf(kUkrainian));
    d.loadWords("=5.00\n\xD2\x91\xD0\xB0\xD0\xBD\xD0\xBE\xD0\xBA\n");  // ґанок, without a ґ key: over г
    const auto found = d.decode(lettersPath(lettersOf(kUkrainian), L"ганок"));
    CHECK(found.size() == 1 && found[0].text == L"ґанок");
}

static void contextAndUserWords() {
    SwipeDecoder d;
    const auto keys = lettersOf(kEnglish);
    d.setKeys(keys);
    d.loadWords("=6.00\nof\n=5.00\noff\nturn\nTom\n");
    d.loadPairs("turn =7.50 off nothere\nmissing =8.00 of\r\n\ntom\n");
    const auto path = lettersPath(keys, L"of");
    CHECK(d.decode(path)[0].text == L"of");
    CHECK(d.decode(path, 4, L"Turn")[0].text == L"off");
    CHECK(d.decode(path, 4, L"missing")[0].text == L"of");
    CHECK(d.decode(path, 4, L"tom")[0].text == L"of");
    CHECK(d.contains(L"TOM") && d.contains(L"off") && !d.contains(L"o") && !d.contains(L"offf") && !d.contains(L""));

    const std::vector<std::wstring> added{L"Pimax", L"off", L""};
    d.addWords(added);
    CHECK(d.contains(L"pimax"));
    const auto found = d.decode(lettersPath(keys, L"pimax"));
    CHECK(found.size() == 1 && found[0].text == L"Pimax");
    CHECK(d.decode(path).size() == 2);                          // "off" isn't there twice
    CHECK(d.decode(path, 4, L"turn")[0].text == L"off");       // the pairs still fit
}

static void learning() {
    const auto order = [](const SwipeLearning& l, float gap, std::wstring_view rejected = {}) {
        std::vector<SwipeWord> found{{L"Kit", 10.0f}, {L"kid", 10.0f - gap}, {L"lit", 2.0f}};
        l.rerank(found, rejected);
        return found[0].text;
    };
    SwipeLearning l;
    CHECK(order(l, 1.0f) == L"Kit");
    l.correct(L"kid", L"kit");
    CHECK(order(l, 1.0f) == L"kid");   // one correction decides a close call
    CHECK(order(l, 3.0f) == L"Kit");   // but not a clear one
    for (int i = 0; i < 10; ++i) l.correct(L"kid", L"kit");
    CHECK(order(l, 3.0f) == L"kid");
    CHECK(order(l, 5.0f) == L"Kit");   // however often
    l.correct(L"KID", L"kid");         // nothing to learn

    // It survives the file, also with lines someone broke.
    CHECK(l.addWord(L"розряджений") && !l.addWord(L"розряджений"));
    const std::string text = l.serialize();
    CHECK(text == "word\tрозряджений\nprefer\tkid\tkit\t3\n");
    SwipeLearning again;
    again.parse("junk\n\nword\nprefer\ta\nprefer\ta\tb\tx\ty\n" + text);
    CHECK(again.serialize() == text);

    // Choosing the other way round takes it back.
    for (int i = 0; i < 3; ++i) l.correct(L"kit", L"kid");
    CHECK(order(l, 1.0f) == L"Kit");
    CHECK(l.serialize() == "word\tрозряджений\n");

    // The word just deleted: another close one instead, but the same again if that's clearly what it is.
    CHECK(order(l, 1.0f, L"kit") == L"kid");
    CHECK(order(l, 4.0f, L"kit") == L"Kit");
}

static void realLists() {
    SwipeDecoder en, uk;
    CHECK(en.loadWords(readFile("en.txt")) > 50000);
    CHECK(uk.loadWords(readFile("uk.txt")) > 100000);
    const auto enKeys = lettersOf(kEnglish), ukKeys = lettersOf(kUkrainian);
    en.setKeys(enKeys);
    uk.setKeys(ukKeys);
    const auto enWords = swipeable(kEnglishText, enKeys), ukWords = swipeable(kUkrainianText, ukKeys);

    // Limits a little below what the decoder reaches, to catch changes that make it worse.
    struct Limit {
        float miss, first, listed;
    };
    const Limit enLimits[] = {Limit{0.15f, 0.97f, 0.98f}, Limit{0.25f, 0.92f, 0.97f}, Limit{0.4f, 0.73f, 0.88f}};
    const Limit ukLimits[] = {Limit{0.15f, 0.94f, 0.97f}, Limit{0.25f, 0.90f, 0.96f}, Limit{0.4f, 0.68f, 0.84f}};
    Accuracy enGot[3], ukGot[3];
    std::vector<std::thread> threads;
    for (int i = 0; i < 3; ++i) {
        threads.emplace_back([&, i] { enGot[i] = measure("English", en, enKeys, enWords, enLimits[i].miss, 10); });
        threads.emplace_back([&, i] { ukGot[i] = measure("Ukrainian", uk, ukKeys, ukWords, ukLimits[i].miss, 10); });
    }
    for (std::thread& t : threads) t.join();
    for (int i = 0; i < 3; ++i) {
        CHECK(enGot[i].first >= enLimits[i].first && enGot[i].listed >= enLimits[i].listed);
        CHECK(ukGot[i].first >= ukLimits[i].first && ukGot[i].listed >= ukLimits[i].listed);
    }

    // The word pairs load, and every line's words are in the list.
    en.loadPairs(readFile("en.pairs.txt"));
    uk.loadPairs(readFile("uk.pairs.txt"));
    const auto off = en.decode(lettersPath(enKeys, L"of"), 2, L"turn");  // "of" and "off" draw the same line
    CHECK(!off.empty() && off[0].text == L"off");
    const auto of = en.decode(lettersPath(enKeys, L"of"), 2, L"lot");
    CHECK(!of.empty() && of[0].text == L"of");
}

static void gestures() {
    using Result = SwipeGesture::Result;
    const auto keys = lettersOf(kEnglish);
    const SwipePoint h = lettersPath(keys, L"h")[0], j = lettersPath(keys, L"j")[0], l = lettersPath(keys, L"l")[0];
    const int key = keyAt(h.x, h.y);
    SwipeGesture g;
    CHECK(!g.active() && !g.move(h, 0));

    // A click, trembling a little inside the key.
    g.begin(key, h, 1.0);
    CHECK(g.active() && !g.swiping());
    CHECK(!g.move({h.x + 0.3f, h.y - 0.2f}, 1.1));
    CHECK(!g.swiping());
    CHECK(g.finish(1.3) == Result::Click);
    CHECK(!g.active());

    // Held on the key: a real key press after half a second.
    g.begin(key, h, 1.0);
    CHECK(!g.move(h, 1.4));
    CHECK(g.move(h, 1.51));

    // A quick pull that slips to the key next door is still a click; the same move done slowly is a swipe.
    g.begin(key, h, 1.0);
    g.move(j, 1.05);
    CHECK(g.finish(1.1) == Result::Click);
    g.begin(key, h, 1.0);
    g.move(j, 1.2);
    CHECK(g.swiping());
    CHECK(g.finish(1.3) == Result::Swipe);

    // Off the key it's a swipe for good, however long it takes, also when it comes back.
    g.begin(key, h, 1.0);
    CHECK(!g.move(l, 1.3));
    CHECK(!g.move(h, 3.0));
    CHECK(g.swiping());
    CHECK(g.path().size() == 3);
    CHECK(g.finish(3.1) == Result::Swipe);
    g.begin(key, h, 5.0);
    CHECK(g.path().size() == 1 && !g.swiping());
    g.cancel();
    CHECK(!g.active());
}

static void spaces() {
    AutoSpace s;
    CHECK(!s.word(L"hello"));       // nothing known before it
    CHECK(s.word(L"world"));        // hello world
    CHECK(!s.character(L','));      // hello world,
    CHECK(s.word(L"it's"));         // ... it's
    CHECK(s.character(L'a'));       // it's a: a one-letter word can only be clicked
    CHECK(s.word(L"test"));         // a test
    CHECK(!s.character(L' '));      // typed by hand: no second one
    CHECK(!s.word(L"of"));
    CHECK(s.character(L'\u044F'));  // я
    CHECK(!s.character(L'\u043A'));  // the rest of a word being typed letter by letter
    CHECK(!s.character(L'-'));
    CHECK(!s.word(L"word"));        // after a hyphen
    s.backspace();
    CHECK(!s.character(L'k'));      // fixing the swiped word's end
    CHECK(s.word(L"next"));
    CHECK(s.lastWord() == L"next");
    CHECK(!s.character(L' '));
    CHECK(s.lastWord() == L"next");  // done typing it
    CHECK(!s.word(L"wrong"));
    s.replaceWord(5, L"right");
    CHECK(s.lastWord() == L"right");
    CHECK(s.word(L"more"));
    s.replaceWord(4, {});            // deleted: its space stays
    CHECK(s.lastWord() == L"right");
    CHECK(!s.character(L'x'));
    CHECK(!s.character(L'4'));
    CHECK(s.lastWord().empty());     // x4
    CHECK(!s.character(L'.'));
    CHECK(s.lastWord().empty());     // a new sentence
    s.reset();
    CHECK(s.lastWord().empty());
    CHECK(!s.word(L"elsewhere"));
    s.reset();
    s.backspace();
    CHECK(!s.character(L'x'));
}

int main() {
    gestures();
    spaces();
    smallList();
    ukrainianLetters();
    contextAndUserWords();
    learning();
    realLists();
    if (g_failures == 0) std::printf("all swipe tests passed\n");
    return g_failures == 0 ? 0 : 1;
}
