# Standalone tests

No Creator or ESPOS checkout is needed. The native suites use this repository's
`src`, `include`, model codec and native trainer. The tiny files in
`fixtures/language-models` are authored reference corpora and C#-generated golden
outputs; `reference.json` preserves their source/reference assembly hashes.
No external corpus, personal settings or generated build output is included.
`native/radix/LegacyV3.inc` preserves the former built-in English arrays so
legacy decoding/conversion remains covered after the production model migrates
to radix. The original model provenance/notices remain under `src/models`.

From the repository root, use a C/C++17 compiler, CMake 3.24+ and Python 3.10+:

```sh
cmake -S . -B build/host-tests -DCMAKE_BUILD_TYPE=Release -DADVKBD_BUILD_WIDGET=OFF -DADVKBD_BUILD_PREDICTION=ON -DADVKBD_BUILD_TOOLS=ON -DADVKBD_BUILD_TESTS=ON
cmake --build build/host-tests --config Release --parallel
ctest --test-dir build/host-tests -C Release --output-on-failure
```

On Windows run these commands from a Visual Studio C++ developer prompt. On
Linux use GCC or Clang. A direct `cmake -S tests -B build/tests` build is also
supported. Tests use host-only LVGL type declarations to compile the real C
prediction facade; they do not link a fake widget or pretend to verify rendering.

With a real LVGL target and `ADVKBD_BUILD_WIDGET=ON`, the suite also builds
`AdvancedKeyboardSuggestionText`. It checks complete-word replacement at Unicode
cursor positions, punctuation and surrounding text, non-mutating fit checks,
maximum lengths and accepted-character restrictions. Optional trailing spaces
must never prevent a word that fits or cause neighboring text to be truncated.
This test uses real LVGL textareas; it is omitted from headless builds. See
the widget configuration examples in [BUILD.md](../BUILD.md).

The same configuration builds `AdvancedKeyboardLanguageSelectorPublicC`, which
exercises model-free language switching and safe target deletion through the C
API, including with prediction disabled. It verifies the ordinary bottom-row
globe key across all languages, case/numeric modes and symbol pages at 320/640
pixels: square geometry, Space adjacency, ordinary styles, key bounds, no overlaps, numeric
actions, stable hidden numeric key ownership and unchanged suggestion-bar children.
Numeric mode restores the original 12-key geometry, suppresses synthetic menu
clicks and closes any open menu on target/mode changes. A tall,
narrow custom size checks safe square clamping and practical neighboring targets.
Prediction-enabled builds with the
built-in model also provide `AdvancedKeyboardLanguageProfiles`: repeated real
language-menu changes between separate English/French dictionaries, allocation
balance, atomic failure handling, Unicode caret preservation, RTL/numeric and
Mandarin bar layouts, and screen/keyboard deletion cleanup.

The suites cover legacy and radix decoding, codec/index byte parity, cached
node/count/score metadata, Unicode prediction, autocorrect decisions, per-query
C++ allocations, a real C consumer, modified Kneser–Ney normalization/external
merges, generator goldens/cache/publication/cancellation, and ESP32/Arduino PSRAM
placement/sharing/fallback through a fake host allocator. Host allocator tests
are not device execution or latency tests.
The shared bundled-model Python suite checks every exported language/profile's
NGTR v4 headers, logical/physical counts, source provenance, content identity,
SHA-256 and canonical NGIX v2 hash, plus selected-only deterministic C++ arrays.
It also compares the built-in English binary assets, metadata and embedded C++
arrays, and rejects forged format, node-count or index-hash declarations.

`ADVKBD_TEST_GENERATOR=OFF` omits trainer/generator checks.
`ADVKBD_TEST_PSRAM=OFF` omits fake-allocator platform variants.
`AdvancedKeyboardOffensiveReleaseAssets` verifies all authored lists, layout
language coverage, counts, Unicode format, hashes and original attribution under
the tracked `tools/wordlists/offensive` path. Ignored local dataset drafts are
not required for source or release builds.
`AdvancedKeyboardOffensiveFiltering` uses temporary synthetic per-language lists
to check whole-token/overlapping phrase removal, all 12 generator languages,
context resets, cache toggles/content edits, data-directory protection and radix
profiles. It does not require the local offensive dataset. To compare both
backends after building the managed generator, run:

```sh
python tests/python/test_offensive_filtering.py --native tools/NativeTrieGenerator/bin/UICreatorModelGen.exe --managed build/corpus-tools/bin/NgramTrie/Release/net8.0/NgramTrie.dll
```

The existing byte-for-byte golden cases explicitly disable the new default
offensive filter. CorpusLanguageTests and Creator's language-model editor test
also verify the checkbox's default and saved/older settings behavior.

Managed simulator and corpus/workbench checks live under `tools`; their project
references and fixtures remain inside this repository. See `tools/README.md`.
Benchmark helpers and historical reports are under `tools/benchmarks`; a full
French corpus benchmark is explicit opt-in and is not part of CTest.
