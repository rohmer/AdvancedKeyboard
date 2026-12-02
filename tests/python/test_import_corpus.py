"""Model import preflight/publication regressions using authored tiny models."""
from __future__ import annotations

import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("bundled_corpus_importer", ROOT / "tools/models/import_corpus.py")
IMPORTER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(IMPORTER)
BUILDER_SPEC = importlib.util.spec_from_file_location("import_test_index", ROOT / "tools/layout/build_ngtr_index.py")
INDEX = importlib.util.module_from_spec(BUILDER_SPEC)
BUILDER_SPEC.loader.exec_module(INDEX)


def authored_v4(count: int) -> bytes:
    # Two roots and two independent compressed 'cat' edges: eight logical nodes.
    return struct.pack("<4sIII", b"NGTR", 4, 4, 8) + b"\0\10\0\10" + (b"\3cat\1" + bytes([count])) * 2


class CorpusImportTests(unittest.TestCase):
    def setUp(self):
        parent = ROOT / "build/corpus-import-tests"
        parent.mkdir(parents=True, exist_ok=True)
        self.temporary = tempfile.TemporaryDirectory(prefix="case-", dir=parent)
        self.addCleanup(self.temporary.cleanup)
        self.folder = Path(self.temporary.name)
        self.corpus = self.folder / "source"
        self.corpus.mkdir()
        self.catalog = self.folder / "bundle/catalog.json"
        self.catalog.parent.mkdir()
        self.work = self.folder / "work"

    def pair(self, stem: str, count: int = 9, directory: Path | None = None):
        directory = directory or self.corpus
        directory.mkdir(parents=True, exist_ok=True)
        data = authored_v4(count)
        path = directory / (stem + ".ngtr")
        path.write_bytes(data)
        sidecar = path.with_suffix(".ngix")
        sidecar.write_bytes(INDEX.build_index(data))
        return path, sidecar

    def snapshot(self, directory: Path):
        return {str(path.relative_to(directory)): (path.read_bytes(), path.stat().st_mtime_ns)
                for path in directory.rglob("*") if path.is_file()}

    def run_import(self, corpus=None, write=True):
        return IMPORTER.import_models(corpus or self.corpus, work_dir=self.work,
                                      catalog_path=self.catalog, write=write)

    def test_v4_model_index_and_source_identity_are_preserved(self):
        path, sidecar = self.pair("ptPT64", 13)
        before = self.snapshot(self.corpus)
        result = self.run_import()
        self.assertEqual((result["status"], result["models"], result["catalogModels"]), ("imported", 1, 1))
        record = json.loads(self.catalog.read_text(encoding="utf-8"))["models"][0]
        self.assertEqual((record["language"], record["sourceLocale"], record["sizeKiB"]), ("pt-PT", "pt-PT", 64))
        self.assertEqual(record["id"], "corpus-pt-PT-64")
        self.assertEqual(record["sourceName"], path.name)
        self.assertEqual((record["sourceFormatVersion"], record["formatVersion"], record["indexVersion"]), (4, 4, 2))
        self.assertEqual(record["sourceIndexVersion"], 2)
        self.assertEqual(record["sha256"], hashlib.sha256(path.read_bytes()).hexdigest())
        self.assertEqual(record["sourceSHA256"], record["sha256"])
        self.assertEqual(record["indexSHA256"], hashlib.sha256(sidecar.read_bytes()).hexdigest())
        self.assertEqual(record["sourceIndexSHA256"], record["indexSHA256"])
        self.assertEqual(record["payloadBytes"], path.stat().st_size + sidecar.stat().st_size)
        self.assertEqual(record["budgetBytes"], 64 * 1024)
        self.assertEqual((self.catalog.parent / "models" / record["filename"]).read_bytes(), path.read_bytes())
        self.assertEqual((self.catalog.parent / "models" / record["indexFilename"]).read_bytes(), sidecar.read_bytes())
        self.assertEqual(self.snapshot(self.corpus), before)

    def test_all_language_aliases_and_four_profile_sizes(self):
        expected = {"enUS": "en-US", "esMX": "es-ES", "frFR": "fr-FR", "deDE": "de-DE",
                    "elEL": "el-GR", "arAR": "ar-SA", "hiHI": "hi-IN", "zhZH": "zh-CN", "ptPT": "pt-PT"}
        for prefix in expected:
            for size in (16, 64, 256, 4096):
                self.pair(prefix + str(size))
        result = self.run_import()
        self.assertEqual((result["models"], result["catalogModels"]), (36, 36))
        records = json.loads(self.catalog.read_text(encoding="utf-8"))["models"]
        self.assertEqual({(row["language"], row["sizeKiB"]) for row in records},
                         {(language, size) for language in expected.values() for size in (16, 64, 256, 4096)})
        self.assertEqual(next(row for row in records if row["language"] == "es-ES")["sourceLocale"], "es-MX")

    def test_dry_run_and_repeat_import_do_not_change_bytes_or_mtimes(self):
        self.pair("enUS16")
        before = self.snapshot(self.folder)
        planned = self.run_import(write=False)
        self.assertEqual(planned["status"], "planned")
        self.assertGreater(planned["changedFiles"], 0)
        self.assertFalse(self.catalog.exists())
        self.assertEqual({key: value for key, value in self.snapshot(self.folder).items() if not key.startswith("work/")}, before)
        self.assertFalse((self.work / "backups").exists())
        self.run_import()
        before = self.snapshot(self.catalog.parent)
        second = self.run_import()
        self.assertEqual((second["changedFiles"], second["backup"]), (0, None))
        self.assertEqual(self.snapshot(self.catalog.parent), before)

    def test_partial_import_preserves_other_models_and_custom_metadata(self):
        self.pair("frFR256", 7)
        self.run_import()
        catalog = json.loads(self.catalog.read_text(encoding="utf-8"))
        retained = dict(catalog["models"][0], customNotice="Preserve supplied source notice")
        catalog["models"][0] = retained
        catalog["customCatalogNotice"] = "Keep existing catalog metadata"
        self.catalog.write_text(json.dumps(catalog), encoding="utf-8")
        french_files = {name: (self.catalog.parent / "models" / retained[name]).read_bytes()
                        for name in ("filename", "indexFilename")}
        other = self.folder / "more-source"
        self.pair("enUS64", 11, other)
        result = self.run_import(corpus=other)
        self.assertEqual((result["models"], result["catalogModels"]), (1, 2))
        current = json.loads(self.catalog.read_text(encoding="utf-8"))
        self.assertEqual(next(row for row in current["models"] if row["language"] == "fr-FR"), retained)
        self.assertEqual(current["customCatalogNotice"], "Keep existing catalog metadata")
        for name, expected in french_files.items():
            self.assertEqual((self.catalog.parent / "models" / retained[name]).read_bytes(), expected)

    def test_bad_later_model_or_index_never_publishes_earlier_models(self):
        self.pair("enUS16")
        bad, index = self.pair("ptPT4096", 13)
        originals = (bad.read_bytes(), index.read_bytes())
        for failure in ("missing-index", "corrupt-index", "corrupt-model"):
            bad.write_bytes(originals[0])
            index.write_bytes(originals[1])
            if failure == "missing-index":
                index.unlink()
            elif failure == "corrupt-index":
                index.write_bytes(originals[1][:-1] + bytes([originals[1][-1] ^ 1]))
            else:
                bad.write_bytes(b"NGTR invalid source")
            before = self.snapshot(self.corpus)
            with self.subTest(failure=failure), self.assertRaises((ValueError, FileNotFoundError)):
                self.run_import()
            self.assertFalse(self.catalog.exists())
            self.assertFalse((self.catalog.parent / "models").exists())
            self.assertEqual(self.snapshot(self.corpus), before)
            self.assertFalse((self.work / "backups").exists())

    def test_unknown_unsupported_and_duplicate_aliases_are_rejected(self):
        for names in (("xxXX16",), ("enUS32",), ("esMX16", "esMS16")):
            source = self.folder / ("case-" + str(len(list(self.folder.glob("case-*")))))
            for name in names:
                self.pair(name, directory=source)
            before = self.snapshot(source)
            with self.subTest(names=names), self.assertRaises(ValueError):
                self.run_import(corpus=source)
            self.assertFalse(self.catalog.exists())
            self.assertEqual(self.snapshot(source), before)

    def test_unowned_output_and_edited_catalogued_assets_are_preserved(self):
        self.pair("enUS16")
        model = self.catalog.parent / "models/en-US-16.ngtr"
        model.parent.mkdir()
        model.write_bytes(b"Uncatalogued user asset")
        with self.assertRaises(ValueError):
            self.run_import()
        self.assertEqual(model.read_bytes(), b"Uncatalogued user asset")
        self.assertFalse(self.catalog.exists())
        model.unlink()
        self.run_import()
        before_catalog = self.catalog.read_bytes()
        model.write_bytes(b"Edited catalogued asset")
        with self.assertRaises(ValueError):
            self.run_import()
        self.assertEqual(model.read_bytes(), b"Edited catalogued asset")
        self.assertEqual(self.catalog.read_bytes(), before_catalog)

    def test_publication_failure_restores_old_and_removes_new_outputs(self):
        self.pair("enUS16")
        self.run_import()
        before = self.snapshot(self.catalog.parent)
        more = self.folder / "more-source"
        self.pair("enUS16", 11, more)
        self.pair("ptPT64", 13, more)
        source_before = self.snapshot(more)
        real_write = IMPORTER.REBUILD.atomic_write
        writes = []

        def fail_after_some_outputs(path, data):
            writes.append(path)
            if path == self.catalog:
                raise OSError("injected final catalog publication failure")
            real_write(path, data)

        with mock.patch.object(IMPORTER.REBUILD, "atomic_write", side_effect=fail_after_some_outputs):
            with self.assertRaisesRegex(OSError, "injected"):
                self.run_import(corpus=more)
        self.assertGreater(len(writes), 1)
        # Atomic rollback preserves original bytes; its own writes may update mtimes.
        self.assertEqual({key: value[0] for key, value in self.snapshot(self.catalog.parent).items()},
                         {key: value[0] for key, value in before.items()})
        self.assertEqual(self.snapshot(more), source_before)
        self.assertTrue(list((self.work / "backups").glob("*.zip")))


if __name__ == "__main__":
    unittest.main()
