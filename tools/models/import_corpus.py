"""Validate and bundle user-provided NGTR models and canonical NGIX indexes.

Run without --write first to inspect a complete plan. Existing NGTR v4 models
are retained byte-for-byte, including trained scores. Older models require the
optional lossless radix converter. Corpus text and recipe files are never copied.
"""
from __future__ import annotations

import argparse
import importlib.util
import json
from pathlib import Path
import re
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SIZES = (16, 64, 256, 4096)
PROFILES = [
    ("enUS", "en-US", "en-US", "English (US)"),
    ("esMX", "es-MX", "es-ES", "Spanish"),
    ("esMS", "es-MX", "es-ES", "Spanish"),  # Historical source-name alias.
    ("frFR", "fr-FR", "fr-FR", "French"),
    ("deDE", "de-DE", "de-DE", "German"),
    ("elEL", "el-EL", "el-GR", "Greek"),
    ("arAR", "ar-AR", "ar-SA", "Arabic"),
    ("hiHI", "hi-HI", "hi-IN", "Hindi"),
    ("zhZH", "zh-ZH", "zh-CN", "Mandarin Chinese"),
    ("ptPT", "pt-PT", "pt-PT", "Portuguese"),
]
_PROFILES = {row[0].casefold(): row for row in PROFILES}


def _load_rebuild():
    spec = importlib.util.spec_from_file_location(
        "bundled_import_rebuild", ROOT / "tools/RadixModel/rebuild_bundled_models.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


# Exposed so fixture tests exercise the shared transaction/rollback implementation.
REBUILD = _load_rebuild()


def _name(value, suffix):
    if not isinstance(value, str) or Path(value).name != value or any(c in value for c in "/\\\0") or not value.endswith(suffix):
        raise ValueError("Catalog filenames must stay in the models directory")
    return value


def _catalog(path):
    if not path.exists():
        return {"version": 1, "source": "User-provided NGTR files", "models": []}, None
    if path.is_symlink() or not path.is_file():
        raise ValueError("Catalog must be a regular file")
    data = path.read_bytes()
    catalog = json.loads(data.decode("utf-8-sig"))
    if not isinstance(catalog, dict) or catalog.get("version") != 1 or not isinstance(catalog.get("models"), list):
        raise ValueError("Expected a version 1 bundled model catalog")
    ids, pairs, filenames = set(), set(), set()
    for record in catalog["models"]:
        if not isinstance(record, dict):
            raise ValueError("Invalid existing catalog record")
        identifier, language, size = record.get("id"), record.get("language"), record.get("sizeKiB")
        if not isinstance(identifier, str) or not identifier or not isinstance(language, str) or not re.fullmatch(r"[a-z]{2,3}-[A-Z]{2}", language) or type(size) is not int or size <= 0:
            raise ValueError("Invalid existing catalog model identity")
        filename = _name(record.get("filename"), ".ngtr")
        if not isinstance(record.get("name"), str) or not record["name"] or any(c in record["name"] for c in "\0\r\n"):
            raise ValueError("Invalid existing catalog model name")
        if identifier in ids or (language, size) in pairs or filename.casefold() in filenames:
            raise ValueError("Duplicate existing catalog model")
        ids.add(identifier)
        pairs.add((language, size))
        filenames.add(filename.casefold())
        if "indexFilename" in record:
            index = _name(record["indexFilename"], ".ngix")
            if index.casefold() in filenames:
                raise ValueError("Duplicate existing catalog index")
            filenames.add(index.casefold())
    return catalog, data


def _discover(corpus):
    if not corpus.is_dir() or corpus.is_symlink():
        raise ValueError("Corpus model source must be a real directory")
    files = {}
    for path in corpus.iterdir():
        if path.suffix.casefold() not in (".ngtr", ".ngix"):
            continue
        if path.is_symlink() or not path.is_file():
            raise ValueError("Source model/index must be a regular file: " + path.name)
        key = path.name.casefold()
        if key in files:
            raise ValueError("Ambiguous source filenames: " + path.name)
        files[key] = path
    profiles, pairs = [], set()
    for key, source in sorted(files.items()):
        match = re.fullmatch(r"([a-z]+)([0-9]+)\.(ngtr|ngix)", key)
        if not match or match[1] not in _PROFILES or int(match[2]) not in SIZES or match[2] != str(int(match[2])):
            raise ValueError("Unknown source model/index profile: " + source.name)
        if match[3] == "ngix":
            if source.with_suffix(".ngtr").name.casefold() not in files:
                raise ValueError("Source index has no matching model: " + source.name)
            continue
        _, locale, language, label = _PROFILES[match[1]]
        size = int(match[2])
        pair = language, size
        if pair in pairs:
            raise ValueError("Duplicate source language/size profile (including aliases): " + source.name)
        pairs.add(pair)
        profiles.append((source, files.get(source.with_suffix(".ngix").name.casefold()), locale, language, label, size))
    if not profiles:
        raise ValueError("No supported NGTR models were found")
    return profiles, frozenset(files)


def _check_expected(expected):
    for path, before in expected.items():
        if (path.read_bytes() if path.exists() else None) != before:
            raise ValueError("File changed during import; preserved: " + str(path))


def import_models(corpus: Path, *, converter: Path | None = None, work_dir: Path | None = None,
                  catalog_path: Path | None = None, write: bool = False) -> dict:
    """Prepare all models before publishing, preserving other catalog profiles.

    ``catalog_path`` and ``work_dir`` make isolated imports and tests possible.
    The default is a read-only plan; ``write=True`` uses the shared backed-up
    transaction and verifies source snapshots again before changing any output.
    """
    corpus = Path(corpus).absolute()
    catalog_path = Path(catalog_path or ROOT / "models/bundled/catalog.json").absolute()
    if catalog_path.is_symlink():
        raise ValueError("Catalog must not be a symbolic link")
    catalog_path = catalog_path.resolve()
    target = (catalog_path.parent / "models").resolve()
    profiles, source_names = _discover(corpus)
    catalog, catalog_data = _catalog(catalog_path)
    previous = {(record["language"], record["sizeKiB"]): record for record in catalog["models"]}
    builder = REBUILD.read_builder(ROOT / "tools/layout/build_ngtr_index.py")
    expected, outputs, records, summaries = {catalog_path: catalog_data}, {}, [], []
    work = Path(work_dir or ROOT / "build/keyboard-model-import").resolve()
    if converter is not None:
        converter = Path(converter).resolve()
    # Snapshot and validate every input before creating a staging folder or output.
    prepared = []
    for source, index_path, locale, language, label, size in profiles:
        original = source.read_bytes()
        expected[source.resolve()] = original
        version = REBUILD.format_version(original)
        canonical = bytes(builder.build_index(original))  # Also validates graph/encoding.
        supplied = index_path.read_bytes() if index_path is not None else None
        if index_path is not None:
            expected[index_path.resolve()] = supplied
            if supplied != canonical:
                raise ValueError("Source NGIX does not match its model/canonical index: " + index_path.name)
        elif version == 4:
            raise ValueError("Radix source is missing its NGIX index: " + source.name)
        if version != 4 and (converter is None or not converter.is_file()):
            raise ValueError("Legacy models require a built --converter executable")
        if version == 4 and len(original) + len(canonical) > size * 1024:
            raise ValueError("Radix model and index exceed the named KiB budget: " + source.name)
        prepared.append((source, original, supplied, version, locale, language, label, size))

    work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="import-", dir=work) as temporary:
        for source, original, supplied, version, locale, language, label, size in prepared:
            data, index = REBUILD.encode(original, builder, converter, Path(temporary) / f"{language}-{size}")
            filename, index_filename = f"{language}-{size}.ngtr", f"{language}-{size}.ngix"
            existing = previous.get((language, size))
            record = dict(id=existing["id"] if existing else f"corpus-{language}-{size}",
                          language=language, name=existing["name"] if existing else f"{label} - {size} KiB",
                          sourceName=source.name, sourceLocale=locale, sizeKiB=size,
                          filename=filename, indexFilename=index_filename)
            record = REBUILD.describe(record, original, data, index)
            record["payloadBytes"] = len(data) + len(index)
            if version == 4:
                record.update(budgetBytes=size * 1024, budgetScope="model-and-index")
            if supplied is not None:
                record.update(sourceIndexBytes=len(supplied), sourceIndexSHA256=REBUILD.digest(supplied),
                              sourceIndexVersion=struct.unpack_from("<I", supplied, 4)[0] if supplied else 0)
            records.append(record)
            summaries.append({key: record[key] for key in ("language", "sizeKiB", "sourceName", "filename", "indexFilename", "bytes", "indexBytes", "payloadBytes")})
            for name, content, byte_field, hash_field in (
                (filename, data, "bytes", "sha256"), (index_filename, index, "indexBytes", "indexSHA256")):
                output = target / name
                if output.is_symlink() or output.resolve() != output or not output.is_relative_to(target):
                    raise ValueError("Unsafe bundled output path: " + str(output))
                if output in expected:
                    raise ValueError("Import must not overwrite an input or catalog: " + str(output))
                before = output.read_bytes() if output.exists() else None
                if before is not None:
                    old_name = None if existing is None else existing.get("filename") if name.endswith(".ngtr") else existing.get("indexFilename", str(Path(existing["filename"]).with_suffix(".ngix")))
                    if old_name != name or len(before) != existing.get(byte_field) or REBUILD.digest(before) != existing.get(hash_field):
                        raise ValueError("Bundled output is unowned or differs from its catalog; preserved: " + name)
                expected[output] = before
                outputs[output] = content
    imported_pairs = {(record["language"], record["sizeKiB"]) for record in records}
    merged = [record for record in catalog["models"] if (record["language"], record["sizeKiB"]) not in imported_pairs] + records
    merged.sort(key=lambda record: (record["language"], record["sizeKiB"]))
    if len({record["id"] for record in merged}) != len(merged) or len({record["filename"].casefold() for record in merged}) != len(merged):
        raise ValueError("Imported model identity or filename collides with another catalog profile")
    result_catalog = dict(catalog)
    result_catalog["models"] = merged
    result_catalog["encoding"] = {"formatVersion": 4, "indexVersion": 2, "method": "verified-radix-import",
                                  "profiles": "source profiles; exact vocabulary, counts and recorded scores preserved"}
    outputs[catalog_path] = REBUILD.json_bytes(result_catalog)
    if _discover(corpus)[1] != source_names:
        raise ValueError("Source model directory changed during import; no outputs published")
    _check_expected(expected)
    changed = sum(expected[path] != data for path, data in outputs.items())
    backup = REBUILD.publish(outputs, expected, work / "backups") if write else None
    return {"status": "imported" if write else "planned", "models": len(records), "catalogModels": len(merged),
            "changedFiles": changed, "trieBytes": sum(record["bytes"] for record in records),
            "indexBytes": sum(record["indexBytes"] for record in records),
            "payloadBytes": sum(record["payloadBytes"] for record in records),
            "output": str(target), "backup": backup, "profiles": summaries}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("corpus", type=Path, help="directory of named NGTR/NGIX pairs (top level only)")
    parser.add_argument("--converter", type=Path, help="UICreatorRadixConvert executable; needed only for NGTR v2/v3")
    parser.add_argument("--work-dir", type=Path, help="staging/backups (default: build/keyboard-model-import)")
    parser.add_argument("--catalog", type=Path, help="destination catalog (default: models/bundled/catalog.json)")
    parser.add_argument("--write", action="store_true", help="publish the validated plan with backup/rollback")
    args = parser.parse_args()
    try:
        print(json.dumps(import_models(args.corpus, converter=args.converter, work_dir=args.work_dir,
                                      catalog_path=args.catalog, write=args.write), indent=2))
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        parser.exit(1, "Model import failed: " + str(error) + "\n")


if __name__ == "__main__":
    main()
