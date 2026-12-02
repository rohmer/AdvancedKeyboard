"""Reproduce the bundled Portuguese vocabulary from pinned LibreOffice data.

Python 3.10+, standard library only. Raw downloads stay outside source control:
  python tools/wordlists/build_portuguese.py --source-directory build/portuguese-source

This is a deliberately scoped expansion of the two pinned dictionaries, not a
general Hunspell implementation. Unexpected morphology directives fail closed.
The pinned sources use one prefix and one suffix, cross products, and only
NOSUGGEST continuation markers. No frequency truncation is applied.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import re
import unicodedata
import urllib.request

REVISION = "79195b017e6d70151337856c59e7d13d311d6630"
SOURCES = {
    "pt_BR/pt_BR.aff": "21d8ad2a769a60e17e2b5ea4ef11d4d593a58b9e2a82d642ef82d6a4c5523865",
    "pt_BR/pt_BR.dic": "a38bfb26b68ece2834e79fe83e48d5792652970ace12db89d1b9674bf9933183",
    "pt_BR/README_en.txt": "bb064f3db7ba5f5536da7d079773f692c5f928822e8aebc3d78259ff6cceb9e5",
    "pt_PT/pt_PT.aff": "975a209fcc892cb382fa5f34a28c391a39668661ce373ae071287809c5fcae24",
    "pt_PT/pt_PT.dic": "e29ba2d7aa8a2ad43e9cb46ac6473064b661545c87002aea90e18899d98d3cc9",
    "pt_PT/README_pt_PT.txt": "36de7d88a406a4947bf646a64145f00827566808988632e3df969aa95776060c",
    "pt_PT/LICENSES.txt": "d2c1cfe2e2dd81c651aec3fda5d1b4b4e7679b9e04f8cdc37586e521837384d1",
}
LICENSES = {
    "Portuguese-LGPL-3.0.txt": ("https://www.gnu.org/licenses/lgpl-3.0.txt", "e3a994d82e644b03a792a930f574002658412f62407f5fee083f2555c5f23118"),
    "Portuguese-GPL-3.0.txt": ("https://www.gnu.org/licenses/gpl-3.0.txt", "3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986"),
    "Portuguese-MPL-1.1.txt": ("https://www.mozilla.org/media/MPL/1.1/index.txt", "f849fc26a7a99981611a3a370e83078deb617d12a45776d6c4cada4d338be469"),
}
IGNORED = {"SET", "FLAG", "LANG", "TRY", "KEY", "WORDCHARS", "MAP", "REP", "BREAK",
           "MAXNGRAMSUGS", "MAXDIFF", "ONLYMAXDIFF", "NOSUGGEST", "FORBIDDENWORD", "WARN"}


@dataclass(frozen=True)
class Rule:
    prefix: bool
    cross: bool
    strip: str
    append: str
    condition: re.Pattern[str]
    excluded: bool

    def apply(self, word: str) -> str | None:
        if self.excluded or not self.condition.search(word):
            return None
        if self.strip:
            if len(self.strip) >= len(word):
                return None  # These sources do not enable FULLSTRIP.
            if self.prefix:
                if not word.startswith(self.strip):
                    return None
                word = word[len(self.strip):]
            else:
                if not word.endswith(self.strip):
                    return None
                word = word[:-len(self.strip)]
        return self.append + word if self.prefix else word + self.append


def rules(path: Path) -> tuple[dict[str, list[Rule]], dict[str, list[Rule]], set[str]]:
    prefixes: dict[str, list[Rule]] = {}
    suffixes: dict[str, list[Rule]] = {}
    lines = [line.split() for line in path.read_text(encoding="utf-8-sig").splitlines()
             if line.strip() and not line.lstrip().startswith("#")]
    excluded = {fields[1] for fields in lines if fields[0] in {"FORBIDDENWORD", "NOSUGGEST", "WARN"}}
    cross: dict[tuple[str, str], bool] = {}
    expected: dict[tuple[str, str], int] = {}
    for fields in lines:
        if fields[0] not in {"PFX", "SFX"}:
            if fields[0] not in IGNORED:
                raise ValueError(f"Unsupported directive in pinned source: {fields[0]}")
            continue
        kind, flag = fields[:2]
        if len(flag) != 1:
            raise ValueError("Expected one Unicode code point per affix flag")
        if len(fields) == 4 and fields[2] in {"Y", "N"}:
            cross[kind, flag] = fields[2] == "Y"
            expected[kind, flag] = int(fields[3])
            continue
        _, _, strip, append, condition, *_ = fields
        append, separator, continuation = append.partition("/")
        if separator and not set(continuation).issubset(excluded):
            raise ValueError("Pinned source has unsupported affix continuation rules")
        prefix = kind == "PFX"
        rule = Rule(prefix, cross[kind, flag], "" if strip == "0" else strip,
                    "" if append == "0" else append,
                    re.compile("^" + condition if prefix else condition + "$"),
                    bool(set(continuation) & excluded))
        (prefixes if prefix else suffixes).setdefault(flag, []).append(rule)
    for (kind, flag), count in expected.items():
        if len((prefixes if kind == "PFX" else suffixes).get(flag, [])) != count:
            raise ValueError("Affix count differs from its header")
    return prefixes, suffixes, excluded


def expand(directory: Path, variety: str) -> set[str]:
    prefixes, suffixes, excluded = rules(directory / variety / f"{variety}.aff")
    entries = (directory / variety / f"{variety}.dic").read_text(encoding="utf-8-sig").splitlines()
    if int(entries[0]) != len(entries) - 1:
        raise ValueError(f"Unexpected dictionary entry count for {variety}")
    words: set[str] = set()

    def add(word: str) -> None:
        word = unicodedata.normalize("NFC", word.lower())
        # The generator tokenizes hyphens, punctuation, and numbers separately.
        # Preserve complete alphabetic forms; don't invent fragments of compounds.
        if word and word.isalpha():
            words.add(word)

    for entry in entries[1:]:
        token = entry.split()[0]  # Drop optional Hunspell morphological metadata.
        word, _, flags = token.partition("/")
        if set(flags) & excluded:
            continue
        add(word)
        proots = [rule for flag in flags for rule in prefixes.get(flag, [])]
        for rule in proots:
            if (derived := rule.apply(word)) is not None:
                add(derived)
        for flag in flags:
            for suffix in suffixes.get(flag, []):
                if (derived := suffix.apply(word)) is None:
                    continue
                add(derived)
                if suffix.cross:
                    for prefix in proots:
                        if prefix.cross and (combined := prefix.apply(derived)) is not None:
                            add(combined)
    return words


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-directory", type=Path, required=True)
    parser.add_argument("--check", action="store_true", help="Verify maintained outputs without changing them")
    args = parser.parse_args()
    repo = Path(__file__).resolve().parents[2]
    source = args.source_directory.resolve()
    downloads = {name: (f"https://raw.githubusercontent.com/LibreOffice/dictionaries/{REVISION}/{name}", checksum)
                 for name, checksum in SOURCES.items()} | LICENSES
    for name, (url, checksum) in downloads.items():
        path = source / name
        if not path.is_file():
            path.parent.mkdir(parents=True, exist_ok=True)
            with urllib.request.urlopen(url, timeout=60) as response:
                path.write_bytes(response.read())
        if hashlib.sha256(path.read_bytes()).hexdigest() != checksum:
            raise ValueError(f"Pinned source checksum mismatch: {name}")
    words: set[str] = set()
    counts = {}
    for variety in ("pt_BR", "pt_PT"):
        forms = expand(source, variety)
        counts[variety] = len(forms)
        words.update(forms)
        print(f"{variety}: {len(forms):,} alphabetic forms", flush=True)
    data = ("\n".join(sorted(words)) + "\n").encode("utf-8")
    outputs = [repo / "tools/NgramTrie/Wordlist", repo / "tools/NativeTrieGenerator/source/wordlists"]
    provenance = {
        "language": "pt", "varieties": ["pt-BR", "pt-PT"],
        "sourceRepository": "https://github.com/LibreOffice/dictionaries", "sourceRevision": REVISION,
        "sources": [{"path": name, "sha256": checksum} for name, checksum in SOURCES.items()],
        "licenses": {"pt_BR": "LGPL-3.0 (upstream additionally offers Mozilla Public License without a version)", "pt_PT": "GPL-2.0 OR LGPL-2.1 OR MPL-1.1"},
        "licenseTexts": [{"path": name, "url": url, "sha256": checksum} for name, (url, checksum) in LICENSES.items()],
        "transformation": "Expand pinned prefix/suffix rules and cross products; omit forbidden, no-suggest and warning entries; retain alphabetic forms; lowercase NFC; deduplicate and sort by Unicode code point. No frequency cap.",
        "scope": "Finite dictionary-derived vocabulary, including inflections and both dialects; not every possible Portuguese word or productive compound. Corpus counts determine frequencies, not this list.",
        "varietyCounts": counts, "words": len(words), "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(),
        "generator": "tools/wordlists/build_portuguese.py",
    }
    notices = {
        "Portuguese-BR-NOTICE.txt": (source / "pt_BR/README_en.txt").read_bytes(),
        "Portuguese-PT-NOTICE.txt": (source / "pt_PT/README_pt_PT.txt").read_text(encoding="latin-1").encode("utf-8"),
        "Portuguese-PT-LICENSES.txt": (source / "pt_PT/LICENSES.txt").read_text(encoding="latin-1").encode("utf-8"),
        "portuguese-provenance.json": (json.dumps(provenance, ensure_ascii=False, indent=2) + "\n").encode("utf-8"),
        "words_pt.txt": data,
    }
    notices.update({name: (source / name).read_bytes() for name in LICENSES})
    for output in outputs:
        for name, content in notices.items():
            path = output / name
            if args.check:
                if path.read_bytes() != content:
                    raise ValueError(f"Maintained output differs: {path}")
            else:
                path.write_bytes(content)
    print(json.dumps({"words": len(words), "bytes": len(data), "sha256": provenance["sha256"], "checked": args.check}))


if __name__ == "__main__":
    main()
