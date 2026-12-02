# Model build utilities

`generate_bundled_models.py` emits selected catalog registries for native builds.
Selections use `language:KiB` pairs, such as `en-US:64;pt-PT:256`. The catalog
includes 16, 64, 256 and 4096 KiB profiles; only selected assets enter a device
build. `all` is an explicit choice and can require much more flash.

`import_corpus.py` imports the named models and indexes from a local source
directory into `models/bundled`. It discovers all supported profiles in the
directory's top level, checks every source before publishing, and retains
catalog profiles that were not supplied. Existing NGTR v4 files and their scores
are copied exactly; each supplied NGIX must match the canonical index. Missing
radix indexes, unknown/ambiguous filenames, edited output assets and mismatched
pairs fail before any model/catalog replacement.

```sh
python tools/models/import_corpus.py /path/to/corpus
python tools/models/import_corpus.py /path/to/corpus --write
```

The first command prints a validated plan. `--write` publishes the models,
indexes and catalog as a backed-up transaction, rolling back on a write failure.
Repeating an unchanged import is a no-op. Raw corpus text and recipe JSON are
never copied or modified. A custom `--catalog` can target an isolated bundle;
`--work-dir` selects staging/backups (default `build/keyboard-model-import`).
For older NGTR v2/v3 input, also provide `--converter` pointing to the built
`UICreatorRadixConvert` executable. Source profiles and locale mappings are
documented in [the bundled catalog README](../../models/bundled/README.md).

`pack_ngram_partition.py` creates an ESPOS-compatible NGPK1 image containing an
NGTR v2/v3/v4 model, its canonical NGIX index and the SHA-256 of the model:

```sh
python tools/models/pack_ngram_partition.py model.ngtr ngram.bin 0x20000
```

The three positional arguments retain the old ESPOS command interface. The
original 64 KiB input-model cap remains; the model, index and 48-byte header
must also fit the requested partition size. The output is replaced only after
validation and a complete temporary write. The input and output must differ.
For index-only output, use `python tools/layout/build_ngtr_index.py model.ngtr model.ngix`.
