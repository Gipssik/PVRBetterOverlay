"""Builds data/swipe/*.txt, the word lists and word pairs swipe typing uses. Only needed to change them.

    pip install wordfreq==3.1.1 spylls==0.1.7
    python scripts/build_wordlists.py <folder with the sources> data/swipe

The folder holds en_US.aff and en_US.dic (https://github.com/LibreOffice/dictionaries/tree/master/en) and
eng_sentences.tsv.bz2 and ukr_sentences.tsv.bz2 (https://tatoeba.org/downloads, sentences per language). Sources and licenses are in
data/swipe/README.md.
"""

import bz2
import math
import re
import sys
from collections import Counter
from pathlib import Path

import wordfreq
from spylls.hunspell import Dictionary

EN_WORDS = 60_000
UK_WORDS = 150_000
# Past this rank, English words the spelling dictionary doesn't know are mostly typos and usernames.
EN_TRUSTED = 20_000
# The Ukrainian corpora contain Russian text. Words that can only be Russian (with ы, э, ъ, ё) reach at most
# 0.066 of their Russian frequency there (99th percentile), so anything below this ratio is that text too.
UK_MIN_RATIO = 0.08

# Word pairs: seen this often, and this much more likely after that word than anywhere.
MIN_PAIR = 2
MIN_LIFT = 3
MAX_PAIRS = 60_000
# The names nearly every example sentence on Tatoeba is about.
TATOEBA_NAMES = {"tom", "tom's", "mary", "mary's", "том", "тома", "тому", "томом", "мері", "марія", "марії", "марію"}


def english(folder):
    spelling = Dictionary.from_files(str(folder / "en_US"))
    freq = wordfreq.get_frequency_dict("en", wordlist="large")
    out = []
    for word in sorted(freq, key=lambda w: (-freq[w], w)):
        if not re.fullmatch(r"[a-z]+(?:'[a-z]+)*", word) or (len(word) == 1 and word not in "ai"):
            continue
        text = word
        if not spelling.lookup(word):
            # Names and "I'm": the spelling dictionary knows them only with a capital.
            if spelling.lookup(word.capitalize()):
                text = word.capitalize()
            elif len(out) >= EN_TRUSTED:
                continue
        out.append((text, freq[word]))
        if len(out) == EN_WORDS:
            break
    return out


def ukrainian():
    freq = wordfreq.get_frequency_dict("uk", wordlist="large")
    russian = wordfreq.get_frequency_dict("ru", wordlist="large")
    letters = "абвгґдеєжзиіїйклмнопрстуфхцчшщьюя"
    pattern = re.compile(f"[{letters}]+(?:'[{letters}]+)*")
    words = [w for w in freq if pattern.fullmatch(w) and freq[w] >= UK_MIN_RATIO * russian.get(w, 0)]
    words.sort(key=lambda w: (-freq[w], w))
    return [(w, freq[w]) for w in words[:UK_WORDS]]


def write(path, words):
    # "=4.35" sets the frequency of the words after it: log10 of uses per billion words (the Zipf scale).
    lines, current = [], None
    for word, freq in words:
        zipf = f"={math.log10(freq) + 9:.2f}"
        if zipf != current:
            lines.append(zipf)
            current = zipf
        lines.append(word)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"{path}: {len(words)} words, {path.stat().st_size // 1024} KB")


def pairs(archive, words, max_pairs, skip=lambda number: False):
    known = {word.lower(): freq for word, freq in words}
    before, together = Counter(), Counter()
    with bz2.open(archive, "rt", encoding="utf-8") as lines:
        for number, line in enumerate(lines):
            if skip(number):
                continue
            sentence = line.rstrip("\n").split("\t")[2].lower().replace("\u2019", "'")
            # A comma or a dash between two words separates them.
            for part in re.split(r"[^\w' ]+", sentence):
                tokens = [t if t in known and t not in TATOEBA_NAMES else None for t in part.split()]
                for a, b in zip(tokens, tokens[1:]):
                    if a:
                        before[a] += 1
                        if b:
                            together[a, b] += 1
    kept = []
    for (a, b), count in together.items():
        share = (count - 0.5) / before[a]  # rare pairs look more likely than they are
        if count >= MIN_PAIR and share > MIN_LIFT * known[b]:
            kept.append((count, a, b, share))
    kept.sort(key=lambda p: (-p[0], p[1], p[2]))
    followers = {}
    for _, a, b, share in kept[:max_pairs]:
        followers.setdefault(a, []).append((round(math.log10(share) + 9, 1), b))
    return followers


def write_pairs(path, followers):
    # "previous =7.80 word word =7.60 word": the frequency of the words after it, right after `previous`.
    lines = []
    for a in sorted(followers):
        line, current = [a], None
        for zipf, b in sorted(followers[a], key=lambda f: (-f[0], f[1])):
            if zipf != current:
                line.append(f"={zipf:.2f}")
                current = zipf
            line.append(b)
        lines.append(" ".join(line))
    path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"{path}: {sum(map(len, followers.values()))} pairs, {path.stat().st_size // 1024} KB")


if __name__ == "__main__":
    source, target = Path(sys.argv[1]), Path(sys.argv[2])
    for name, words, archive in (("en", english(source), "eng"), ("uk", ukrainian(), "ukr")):
        write(target / f"{name}.txt", words)
        write_pairs(target / f"{name}.pairs.txt", pairs(source / f"{archive}_sentences.tsv.bz2", words, MAX_PAIRS))
