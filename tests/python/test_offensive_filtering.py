"""End-to-end counting and publication checks, with explicit token oracles.

Run with --native PATH and/or --managed PATH_TO_DLL. Tests use harmless synthetic
blocked terms, except for short dictionary-covered examples in four languages.
"""
from collections import Counter
from pathlib import Path
import argparse
import json
import os
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
ENGINES = []


class OffensiveFilteringTests(unittest.TestCase):
    def setUp(self):
        scratch = ROOT / "build" / "offensive-filter-tests"
        scratch.mkdir(parents=True, exist_ok=True)
        self.temporary = tempfile.TemporaryDirectory(prefix="run-", dir=scratch)
        self.addCleanup(self.temporary.cleanup)
        self.work = Path(self.temporary.name)
        self.lists = self.work / "offensive"
        self.lists.mkdir()
        for code in ("en", "es", "pt", "fr", "de", "el", "ar", "hi", "zh", "bn", "id", "ur", "ru"):
            (self.lists / f"{code}.txt").write_text("unused\n", encoding="utf-8")
        self.sequence = 0

    def generate(self, engine, text, language="en", extra=(), input_directory=False, output=None, success=True):
        self.sequence += 1
        corpus = self.work / "corpus.txt"
        corpus.write_text(text, encoding="utf-8")
        stem = self.work / f"output-{self.sequence}"
        trie = output or stem.with_suffix(".ngtr")
        counts = stem.with_suffix(".json")
        # Original European profiles retain their dictionary requirement.
        args = ["--language", language, "--compact", "--no-cache", "--workers", "2",
                "--offensive-wordlists", str(self.lists), "--trie-output", str(trie), "--output", str(counts)]
        if language not in {"es", "pt", "fr", "de", "el"}:
            args.append("--no-wordlist")
        # --no-cache and an explicit cache-dir are exclusive in the managed CLI.
        if "--cache-dir" in extra:
            args.remove("--no-cache")
        args.extend(map(str, extra))
        args.extend(["--", str(self.work)] if input_directory else ["--file", str(corpus)])
        environment = dict(os.environ, TEMP=str(self.work), TMP=str(self.work), TMPDIR=str(self.work))
        result = subprocess.run([*engine[1], *args], capture_output=True, text=True, encoding="utf-8", timeout=90, env=environment)
        if success:
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            return json.loads(counts.read_text(encoding="utf-8")), trie.read_bytes()
        self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
        return result

    def counts(self, model, segments):
        for order, name in enumerate(("unigrams", "bigrams", "trigrams"), start=1):
            expected = Counter(tuple(tokens[start:start + order]) for tokens in segments
                               for start in range(len(tokens) - order + 1))
            actual = {tuple(entry["tokens"]): entry["count"] for entry in model[name]}
            self.assertEqual(actual, expected, name)

    def test_terms_overlapping_phrases_boundaries_and_whole_tokens(self):
        (self.lists / "en.txt").write_text("bad\nred blue\nblue green\n", encoding="utf-8")
        text = "one BAD two. badger red blue green three.\nred. blue good.\none blue nice."
        expected = [["one"], ["two"], ["badger"], ["three"], ["red"], ["blue", "good"], ["one", "blue", "nice"]]
        binaries = []
        for engine in ENGINES:
            with self.subTest(engine=engine[0]):
                memory, model = self.generate(engine, text)
                self.counts(memory, expected)
                disk, disk_model = self.generate(engine, text, extra=["--low-memory"])
                self.counts(disk, expected)
                self.assertEqual(model, disk_model)
                binaries.append(model)
                empty, _ = self.generate(engine, "BAD bad.")
                self.counts(empty, [])
        if len(binaries) == 2:
            self.assertEqual(*binaries, "Managed and native filtered compact bytes differ")

    def test_all_generator_languages_and_selected_list_only(self):
        cases = [
            ("en", "blocked", "safe BLOCKED friendly buruk.", [["safe"], ["friendly", "buruk"]]),
            ("es", "mierda", "hola MIERDA mundo.", [["hola"], ["mundo"]]),
            ("pt", "coração", "ação CORAÇÃO você.", [["ação"], ["você"]]),
            ("fr", "merde", "bonjour MERDE monde.", [["bonjour"], ["monde"]]),
            ("de", "scheiße", "haus SCHEIẞE straße.", [["haus"], ["straße"]]),
            ("el", "μαλάκας", "καλημέρα ΜΑΛΆΚΑΣ κόσμος.", [["καλημέρα"], ["κόσμος"]]),
            ("ar", "سيئ", "مرحبا سيئ العالم.", [["مرحبا"], ["العالم"]]),
            ("hi", "गलत", "नमस्ते गलत दुनिया।", [["नमस्ते"], ["दुनिया"]]),
            ("bn", "খারাপ", "হ্যালো খারাপ পৃথিবী।", [["হ্যালো"], ["পৃথিবী"]]),
            ("id", "buruk", "halo BURUK dunia.", [["halo"], ["dunia"]]),
            ("ur", "خراب", "سلام خراب دنیا۔", [["سلام"], ["دنیا"]]),
            ("ru", "плохой", "привет ПЛОХОЙ мир.", [["привет"], ["мир"]]),
            ("zh", "坏人", "好人坏人坏天气。", [["好", "人"], ["坏", "天", "气"]]),
        ]
        for code, blocked, _, _ in cases:
            (self.lists / f"{code}.txt").write_text(blocked + "\n", encoding="utf-8")
        for engine in ENGINES:
            for language, _, text, expected in cases:
                with self.subTest(engine=engine[0], language=language):
                    model, _ = self.generate(engine, text, language)
                    self.counts(model, expected)

    def test_cache_toggle_content_edit_and_disabled_list_is_optional(self):
        data = self.lists / "en.txt"
        data.write_text("bad\n", encoding="utf-8")
        text = "one bad two."
        for engine in ENGINES:
            for mode in ([], ["--low-memory"]):
                with self.subTest(engine=engine[0], mode=mode):
                    data.write_text("bad\n", encoding="utf-8")
                    cache = self.work / f"cache-{engine[0]}-{len(mode)}"
                    args = [*mode, "--cache-dir", cache]
                    filtered, binary = self.generate(engine, text, extra=args)
                    self.counts(filtered, [["one"], ["two"]])
                    warm, warm_binary = self.generate(engine, text, extra=args)
                    self.counts(warm, [["one"], ["two"]])
                    self.assertEqual(binary, warm_binary)
                    unfiltered, _ = self.generate(engine, text, extra=[*args, "--keep-offensive-words"])
                    self.counts(unfiltered, [["one", "bad", "two"]])
                    old = data.stat()
                    data.write_text("sad\n", encoding="utf-8")
                    os.utime(data, ns=(old.st_atime_ns, old.st_mtime_ns))
                    changed, _ = self.generate(engine, text, extra=args)
                    self.counts(changed, [["one", "bad", "two"]])
            model, _ = self.generate(engine, text, extra=["--keep-offensive-words", "--offensive-wordlists", self.work / "missing"])
            self.counts(model, [["one", "bad", "two"]])

    def test_missing_list_and_output_protection(self):
        for engine in ENGINES:
            with self.subTest(engine=engine[0]):
                destination = self.work / "existing.ngtr"
                destination.write_bytes(b"preserve previous model")
                self.generate(engine, "hello world.", extra=["--offensive-wordlists", self.work / "missing"], output=destination, success=False)
                self.assertEqual(destination.read_bytes(), b"preserve previous model")
                original = (self.lists / "en.txt").read_bytes()
                self.generate(engine, "hello world.", output=self.lists / "en.txt", success=False)
                self.assertEqual((self.lists / "en.txt").read_bytes(), original)
                self.generate(engine, "hello world.", output=self.lists / "en.txt", extra=["--keep-offensive-words"], success=False)
                self.assertEqual((self.lists / "en.txt").read_bytes(), original)

    def test_recursive_input_excludes_every_language_list(self):
        for engine in ENGINES:
            with self.subTest(engine=engine[0]):
                model, _ = self.generate(engine, "hello world.", input_directory=True)
                self.counts(model, [["hello", "world"]])
                model, _ = self.generate(engine, "hello world.", input_directory=True, extra=["--keep-offensive-words"])
                self.counts(model, [["hello", "world"]])

    def test_native_radix_smoothing_and_profiles(self):
        for engine in ENGINES:
            if engine[0] != "native":
                continue
            (self.lists / "en.txt").write_text("bad\n", encoding="utf-8")
            model, binary = self.generate(engine, "the bad cat sat. the good dog ran.\n" * 4,
                                          extra=["--format", "radix", "--smoothing", "modified-kn", "--trie-size", "4096", "--profile-sizes", "2048"])
            self.counts(model, [["the"], ["cat", "sat"], ["the", "good", "dog", "ran"]] * 4)
            self.assertEqual(int.from_bytes(binary[4:8], "little"), 4)
            self.assertTrue(list(self.work.glob("*-2048.ngtr")))
            self.assertTrue(list(self.work.glob("*.ngix")))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--native", type=Path)
    parser.add_argument("--managed", type=Path)
    args, remainder = parser.parse_known_args()
    if args.native:
        ENGINES.append(("native", [str(args.native.resolve())]))
    if args.managed:
        ENGINES.append(("managed", ["dotnet", str(args.managed.resolve())]))
    if not ENGINES:
        parser.error("Supply --native and/or --managed")
    unittest.main(argv=[__file__, *remainder], verbosity=2)
