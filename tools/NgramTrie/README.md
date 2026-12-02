# C# language-model generator

This C# generator was imported from ESPOS and is maintained in AdvancedKeyboard. Creator and ESPOS consume pinned repository revisions. The original English, Spanish, French, German and Greek output formats, normalization and bundled vocabulary filters remain compatible with the checked-in C# reference models.

The additional language codes are `ar` (Arabic), `hi` (Hindi), `zh` (Mandarin Chinese), `bn` (Bengali), `id` (Indonesian), `ur` (Urdu) and `ru` (Russian). These default to unfiltered Unicode words rather than applying an English vocabulary. They use Unicode folding and NFC normalization, retain combining marks after letters, and retain internal ZWJ/ZWNJ for Arabic, Hindi, Bengali and Urdu. Mandarin emits a token for each Han character, including supplementary-plane Han, and groups non-Han fragments into ordinary words. This is character segmentation, not a dictionary-based Chinese word segmenter.

Portuguese (`--language pt`) uses the comprehensive bundled `Wordlist/words_pt.txt` vocabulary as an allowlist for every n-gram order. It applies NFC normalization and invariant lowercasing, preserving accents and cedillas, and rejects unlisted words before counting. Rejected words reset context, so a bigram or trigram cannot bridge an excluded word. Portuguese uses its bundled vocabulary automatically; `--no-wordlist` and custom `--wordlist` overrides are rejected for this language. See [Wordlist/LICENSE.md](Wordlist/LICENSE.md) for vocabulary sources and licensing.

Pass `--wordlist FILE` to filter a new language using a custom UTF-8 vocabulary. Entries use the same folding/NFC normalization. Use one Han character per line for Mandarin, with ordinary Latin words as whole entries. A rejected token resets n-gram context. `--no-wordlist` is also accepted for the seven new languages. Spanish/Portuguese/French/German/Greek CLI profiles require their bundled dictionaries. Their license and attribution notices remain in [Wordlist/LICENSE.md](Wordlist/LICENSE.md).

Offensive-word removal is enabled by default and is independent of the vocabulary
allowlist. It loads only the selected language's `<code>.txt` from the bundled
`language-models/offensive` directory (authored and tracked in
`tools/wordlists/offensive`). Source builds validate that every list and source
notice is present, so clean checkouts produce the same complete release payload. Use
`--offensive-wordlists DIRECTORY` to select another directory, or
`--keep-offensive-words` to disable this filter. Corpus Workbench's generator has a
checked-by-default **Remove offensive words** checkbox and remembers its state.
An enabled filter with a missing language file fails before publishing output.

Literal entries use the same language normalization and token boundaries as the
corpus. Matching removes complete terms and every matched phrase span before
counting unigrams, bigrams or trigrams, including overlapping phrases. Each
removed span resets context; adjacent retained words are not joined across it.
Mandarin phrases match sequences of Han tokens without banning their individual
characters elsewhere. The data directory is excluded from corpus inputs and
protected from output overwrites. The filter state, language and list content
hash participate in cache identity, so toggling the checkbox or editing a list
cannot reuse stale unfiltered counts. Existing models are not changed in place;
regenerate them to apply the filter. The lists are contextual starter data; see
their README and source/attribution notes before extending them.

```powershell
dotnet build tools/NgramTrie/NgramTrie.csproj -c Release
dotnet run --project tools/NgramTrie/NgramTrie.csproj -c Release -- `
  --language hi --file corpus.txt --trie-output hindi.ngtr --compact `
  --trie-size 262144 --low-memory --workers 8
```

This managed CLI retains its original legacy v2/compact v3 formats and count-based selection. It does not implement `--format radix`, modified Kneser-Ney, global RAM budgets or batch profiles. Fresh GUI settings select radix + Counts and require the optimized native helper; see [NativeTrieGenerator](../NativeTrieGenerator/README.md). An unsupported/missing helper is reported without silently forwarding native-only flags into the managed generator. Existing saved compatibility choices are preserved.

The managed SQLite counting path stores temporary databases in local application data under `espos-ngram-dotnet/work`, rather than beside a potentially synchronized output file. New-language cache identities include the language and tokenizer semantic version; existing language cache identities are preserved. Use lowercase `tools/` for commands in ESPOS; this Creator mirror uses `Tools/`.
