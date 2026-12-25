#pragma once

// Runs the swipe decoder on its own thread: loading a word list takes a while and a long swipe can take longer
// than a frame. One word list per Windows input language that has one (built into the exe).

#include <windows.h>

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "swipedecoder.h"

namespace pd {

class SwipeTyper {
public:
    struct Request {
        std::vector<SwipePoint> path;
        HWND target = nullptr;  // the window the word is for
        bool shift = false, caps = false;
        std::wstring previous;  // the word before it, if known
        std::wstring rejected;  // the word just deleted, if any
    };
    struct Result {
        std::vector<std::wstring> words;  // best first, in the case asked for; empty = nothing fits
        std::wstring unknown;             // instead: a checked word that isn't in the list
        HWND target = nullptr;
    };

    ~SwipeTyper();

    // Where the user's words and corrections are kept. Call before the first setLayout.
    void setStore(std::wstring path) { m_store = std::move(path); }

    // The Windows layout (HKL) in use. Starts the thread and loads the language's words the first time.
    void setLayout(uintptr_t layout);
    // Whether this key (index into keyboardKeys) can start a swipe: a letter, in a language with a word list.
    bool isLetter(int key) const { return key >= 0 && key < static_cast<int>(m_letters.size()) && m_letters[key] != 0; }

    void submit(Request request);
    bool poll(Result& out);
    // Asks whether the word list has this word; a Result with `unknown` comes if not.
    void check(std::wstring word, HWND target);
    void addWord(std::wstring word);
    void correct(std::wstring chosen, std::wstring replaced);

private:
    struct Job {
        int language = -1;
        std::vector<SwipeKey> keys;  // set with a new layout
        enum class Kind { Layout, Swipe, Check, AddWord, Correct } kind = Kind::Layout;
        Request request;
        std::wstring word, replaced;
    };
    void push(Job job);
    void run();

    std::wstring m_store;
    uintptr_t m_layout = 0;
    int m_language = -1;             // index into the word lists
    std::vector<wchar_t> m_letters;  // per key; empty = no swiping in this language

    std::thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    bool m_quit = false;
    std::vector<Job> m_jobs;
    std::vector<Result> m_results;
};

}  // namespace pd
