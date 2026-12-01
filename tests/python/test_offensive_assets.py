"""Verify the authored release lexicons without relying on ignored local data."""
from pathlib import Path
import hashlib
import json
import unicodedata
import unittest


ROOT = Path(__file__).resolve().parents[2]
ASSETS = ROOT / "tools" / "wordlists" / "offensive"


class OffensiveReleaseAssetsTests(unittest.TestCase):
    def test_all_keyboard_languages_have_verified_release_data(self):
        manifest = json.loads((ASSETS / "manifest.json").read_text(encoding="utf-8"))
        expected = {
            json.loads(path.read_text(encoding="utf-8-sig"))["id"].split("-")[0]
            for path in (ROOT / "tools" / "layout").glob("*.json")
            if path.name != "keyboard.schema.json"
        }
        self.assertEqual(manifest["canonical_path"], "tools/wordlists/offensive")
        self.assertEqual({entry["code"] for entry in manifest["languages"]}, expected)
        self.assertEqual({path.stem for path in ASSETS.glob("*.txt")}, expected)
        self.assertEqual(manifest["total_languages"], len(expected))
        total = 0
        for entry in manifest["languages"]:
            with self.subTest(language=entry["code"]):
                raw = (ASSETS / entry["file"]).read_bytes()
                text = raw.decode("utf-8", errors="strict")
                words = text.splitlines()
                self.assertFalse(raw.startswith(b"\xef\xbb\xbf"))
                self.assertTrue(raw.endswith(b"\n"))
                self.assertNotIn(b"\r", raw)
                self.assertEqual(words, sorted(set(words)))
                self.assertTrue(words and all(word and word == word.strip() for word in words))
                self.assertEqual(text, unicodedata.normalize("NFC", text))
                self.assertEqual(hashlib.sha256(raw).hexdigest(), entry["sha256"])
                self.assertEqual(len(raw), entry["bytes"])
                self.assertEqual(len(words), entry["entries"])
                self.assertTrue((ASSETS / entry["provenance_file"]).is_file())
                total += len(words)
        self.assertEqual(total, manifest["total_entries"])

    def test_original_reference_attribution_is_preserved(self):
        manifest = json.loads((ASSETS / "manifest.json").read_text(encoding="utf-8"))
        for entry in manifest["provenance_files"]:
            self.assertEqual(hashlib.sha256((ASSETS / entry["file"]).read_bytes()).hexdigest(), entry["sha256"])
        notice = json.loads((ASSETS / "sources-ar-hi-bn-ur.json").read_text(encoding="utf-8"))
        self.assertEqual(notice["reference_attribution"]["license"], "CC-BY-SA-4.0")
        self.assertIn("Wiktionary contributors", notice["reference_attribution"]["attribution"])
        self.assertTrue(notice["reference_attribution"]["changes"])
        self.assertIn("not exhaustive", (ASSETS / "README.md").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main(verbosity=2)
