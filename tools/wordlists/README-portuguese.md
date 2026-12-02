# Portuguese vocabulary

`words_pt.txt` contains **2,735,326** unique alphabetic forms (36,610,971 UTF-8
bytes), one lowercase NFC word per line. It combines Brazilian Portuguese and
European Portuguese, including dictionary-derived plurals, feminine forms, verb
conjugations, prefixes and suffixes. There is no top-frequency cutoff. As with
any finite lexicon, it cannot include every possible new word or compound.

The list is a vocabulary filter, not a corpus or frequency ranking. Selecting
Portuguese in Trie Generator uses this list for all three n-gram orders. Rejected
words reset context, preventing a bigram or trigram from crossing a removed word.
The trie still gets its counts and probabilities from the selected corpora and
obeys the selected size budget. The default offensive-word filter is separate.

Both maintained copies have SHA-256
`2601eb710b505ccde69e8d956793d9d6e2d307a9e2d5dbcef0e039a7f71eb9ec`:

- `tools/NgramTrie/Wordlist/words_pt.txt`: embedded in the managed generator.
- `tools/NativeTrieGenerator/source/wordlists/words_pt.txt`: staged for the native helper and installers.

## Sources and reproduction

The sources are pinned to LibreOffice/dictionaries revision
[`79195b017e6d70151337856c59e7d13d311d6630`](https://github.com/LibreOffice/dictionaries/tree/79195b017e6d70151337856c59e7d13d311d6630),
using `pt_BR/pt_BR.dic`, `pt_BR/pt_BR.aff`, `pt_PT/pt_PT.dic` and `pt_PT/pt_PT.aff`.
Original source notices and applicable license texts accompany each copy.
`portuguese-provenance.json` records source hashes, transformations and counts.

Run from the AdvancedKeyboard repository root with Python 3.10 or newer:

```sh
python tools/wordlists/build_portuguese.py --source-directory build/portuguese-source
python tools/wordlists/build_portuguese.py --source-directory build/portuguese-source --check
```

The first invocation downloads checksum-pinned inputs if absent, then recreates
both copies and their provenance/notices. Raw downloaded dictionaries stay under
the chosen build folder and are not checked in. `--check` compares the regenerated
outputs without changing the maintained files. No third-party Python packages
are needed. Unexpected affix directives fail instead of silently changing the
expansion policy.

The builder expands the features used by these pinned sources: one prefix,
one suffix and their permitted cross products. Continuation markers that suppress
suggestions are excluded. Forbidden, warning and no-suggest entries are omitted;
only full alphabetic forms are retained, so punctuation, numbers, abbreviations
and hyphenated compounds do not become artificial single-word entries. Spelling
is preserved before NFC lowercase deduplication. Frequency information is not
invented or assigned by this process.

The Brazilian dictionary yields 2,724,352 forms; the European dictionary yields
412,797 before union/deduplication. A deterministic validation sample of 10,000
forms from each was accepted by the corresponding source dictionary using
Spylls 0.1.7 (seed 48219, accepting source case variants). The generation workflow
tests cover accented words and canonically equivalent input, vocabulary rejection,
sentence boundaries, UI/recipe persistence, native/C# byte parity and disk counts.
