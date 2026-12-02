# Bundled corpus models

`training-provenance.json` retains the supplied batch recipe's relevant settings
and source hashes for this import, matched by output filename. These settings
describe the supplied recipe; it is not a build log. Local corpus/cache paths
and the raw recipe are omitted.

The bundle contains **36 NGTR v4 radix/Patricia models with NGIX v2 indexes**,
imported from the user-provided files in `D:/Corpus`. Each of nine languages has
16, 64, 256 and 4096 KiB profiles. The 4096 KiB profile is 4 MiB. The input models
are retained byte-for-byte, including vocabulary, exact terminal counts and any
recorded trained scores; importing does not retrain, smooth or prune them.
Text corpora, Wikipedia dumps, machine-specific recipe paths and credentials are
not part of the bundle. No additional upstream corpus license or provenance is
claimed by importing user-provided models.

| Source prefix | Catalog language | Model label |
| --- | --- | --- |
| `enUS` | `en-US` | English (US) |
| `esMX` | `es-ES` | Spanish |
| `frFR` | `fr-FR` | French |
| `deDE` | `de-DE` | German |
| `elEL` | `el-GR` | Greek |
| `arAR` | `ar-SA` | Arabic |
| `hiHI` | `hi-IN` | Hindi |
| `zhZH` | `zh-CN` | Mandarin Chinese |
| `ptPT` | `pt-PT` | Portuguese |

The source aliases retain their original locale in `sourceLocale`. The Spanish
`es-MX` source uses the existing shared `es-ES` keyboard/model selector so previous
project selections keep their identifiers. `esMS` remains an accepted historical
input spelling; supplying both spellings for one profile is rejected. Other
historical source aliases map to the catalog locales shown above. Mandarin uses
Han character n-grams rather than claiming dictionary-based word segmentation.

`catalog.json` records both filenames, versions, SHA-256 hashes, byte lengths,
logical node counts, compressed physical edge counts and content-derived project
IDs. Source model and index hashes and lengths remain alongside them. For these
v4 source files, `budgetBytes` is the profile's combined model/index limit and
`payloadBytes` is the exact sum. Every imported pair fits its named size budget.
NGIX is the lookup index; it complements the NGTR model. Keep both files together.

Consumers stage this directory under `language-models/bundled` beside their
executables. LVGL UI Creator reads the small catalog and validates a model when
selected. Development builds can read the pinned AdvancedKeyboard checkout.
There is no runtime dependency on `D:/Corpus`. Choosing a model imports its exact
bytes through the normal project model catalog and deduplicates equal models.
Saved projects retain their embedded bytes and IDs until their selection changes.

Device generation includes only referenced models; the full catalog is not
automatically copied into firmware. Native builds select profiles explicitly,
for example `ADVKBD_BUNDLED_MODELS="en-US:64;pt-PT:256"`. Footprint reporting uses
the actual model plus index lengths. Selecting `all` includes the entire catalog
and should be a deliberate flash-capacity choice.

## Importing updated source profiles

From the standalone AdvancedKeyboard repository root:

```sh
python tools/models/import_corpus.py /path/to/corpus
python tools/models/import_corpus.py /path/to/corpus --write
```

The first invocation prepares and validates a plan without replacing model or
catalog files. The second publishes all prepared NGTR/NGIX pairs and catalog
changes in one backed-up transaction, rolling back a failed publication. Backups
are ZIP files under `build/keyboard-model-import/backups`; `--work-dir` can select
another staging/backup folder. Unchanged imports do not rewrite files. The
importer never changes the inputs and preserves other catalog profiles when a
directory supplies only a subset. It rejects unknown names, duplicate aliases,
missing or mismatched radix indexes, changed owned outputs and unowned files
that would otherwise be overwritten. Input names are discovered at the source
directory's top level; raw text and unrelated JSON files are ignored.

Existing v4 models do not need a converter. Older NGTR v2/v3 models can be
converted losslessly with `--converter /path/to/UICreatorRadixConvert`; their
nominal profile sizes are preserved without claiming a newly enforced combined
budget. To build that converter:

```sh
cmake -S tools -B build/native-tools -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/native-tools --parallel
```

On Windows use the `.exe` suffix. After validating an import, commit shared model
and catalog assets here, then advance the consumer dependency pins. Do not create
independent Creator or ESPOS source/model copies.

## Rebuilding an existing catalog

The separate radix tool can validate/re-encode a catalog while retaining its
vocabulary and scores. It defaults to a plan; `--write` publishes changes:

```sh
python tools/RadixModel/rebuild_bundled_models.py --catalog models/bundled/catalog.json --converter build/native-tools/RadixModel/UICreatorRadixConvert --index-builder tools/layout/build_ngtr_index.py --work-dir build/rebuild-models
```

The always-available built-in English model under `src/models` is independent of
this optional corpus catalog. Importing the catalog leaves that fallback and its
reserved `builtin-en-us` identifier unchanged.
