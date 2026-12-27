# Word lists for swipe typing

`en.txt` (60,000 words) and `uk.txt` (150,000 words, because Ukrainian words have many forms), most common
first. A line like `=4.35` gives the frequency of the words after it: log10 of uses per billion words. To
change the lists, edit and run `scripts/build_wordlists.py`.

`en.pairs.txt` and `uk.pairs.txt` say which words often follow which: the first word of a line, then the words
seen after it, with their frequency there on the same scale.

## Sources and licenses

- Word pairs: counted in the sentences of [Tatoeba](https://tatoeba.org) (December 2026), by its contributors,
  under [CC BY 2.0 FR](https://creativecommons.org/licenses/by/2.0/fr/). Only the counts are used, not the sentences.

- Words and frequencies: [wordfreq](https://github.com/rspeer/wordfreq) 3.1.1 by Robyn Speer, data under
  [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/). It includes data from Google Books Ngrams
  (<http://books.google.com/ngrams>), Wikipedia, OpenSubtitles (<http://www.opensubtitles.org/>), SUBTLEX and
  others; its README lists them all. Changed here: cut to the most common words, cleaned (Russian text in the
  Ukrainian data, typos in the English data), capitals added to English names. The lists are available under
  the same license, CC BY-SA 4.0.
- Which English words are spelled right, and which take a capital: the en_US Hunspell dictionary from
  [SCOWL](http://wordlist.aspell.net/), Copyright 2000-2018 by Kevin Atkinson:

  > Permission to use, copy, modify, distribute and sell these word lists, the associated scripts, the output
  > created from the scripts, and its documentation for any purpose is hereby granted without fee, provided
  > that the above copyright notice appears in all copies and that both that copyright notice and this
  > permission notice appear in supporting documentation. Kevin Atkinson makes no representations about the
  > suitability of this array for any purpose. It is provided "as is" without express or implied warranty.
