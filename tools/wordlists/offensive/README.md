# Offensive-word candidate lists

Curated starter data for offensive-word filtering in AdvancedKeyboard. There is
one file for every language supported by the keyboard layouts. The generator's
**Remove offensive words** option is checked by default and loads only the
selected language's list. Existing corpora and models remain unchanged until a
model is regenerated. These data files alone do not filter runtime typing.

| Language | File | Entries |
| --- | --- | ---: |
| Arabic | [ar.txt](ar.txt) | 26 |
| Bengali | [bn.txt](bn.txt) | 26 |
| German | [de.txt](de.txt) | 89 |
| Greek | [el.txt](el.txt) | 84 |
| English | [en.txt](en.txt) | 108 |
| Spanish | [es.txt](es.txt) | 93 |
| French | [fr.txt](fr.txt) | 91 |
| Hindi | [hi.txt](hi.txt) | 53 |
| Indonesian | [id.txt](id.txt) | 51 |
| Italian | [it.txt](it.txt) | 94 |
| Portuguese | [pt.txt](pt.txt) | 114 |
| Russian | [ru.txt](ru.txt) | 107 |
| Urdu | [ur.txt](ur.txt) | 28 |
| Mandarin Chinese | [zh.txt](zh.txt) | 87 |
| **Total** | **14 languages** | **1,051** |

## File format

- UTF-8 without BOM, NFC Unicode normalization, LF line endings and a final LF.
- One literal word or phrase per line; no headers, comments, regex or wildcards.
- Natural lowercase spelling, unique entries, sorted by Unicode codepoint.
- Native script and selected Romanized, regional or inflected variants are
  explicit entries; variants are not generated automatically.

[manifest.json](manifest.json) records the keyboard layout IDs, counts, byte
sizes, SHA-256 hashes and provenance file for each language. Layout support is
the scope of this dataset; individual corpus and n-gram tools support different
subsets of these languages.

## Review and matching

These are starter vocabularies, not exhaustive lists or context classifiers.
They have not been validated by native speakers. Offensive senses depend on
region and context; some entries can also have neutral meanings, appear in
quotations or be used as friendly banter. Review each language before enabling
filtering. Ordinary identity labels and clinical vocabulary should not be
treated as offensive simply because of their subject matter.

Consumers should apply the selected language's normalization consistently
to input and candidates, and use token or phrase matching rather than blindly
removing substrings. Keep accents, German sharp s (ß), Greek final sigma (ς),
and meaningful script joiners in the stored data. For Mandarin, match complete
listed terms or phrases: do not exclude every constituent Han character from
character-based models. Do not combine every language into a global substring
block list.

## Sources and attribution

The lists were selected manually. No dictionary definitions or usage examples
are reproduced. The source files describe references, selection scope, review
status and language-specific limitations:

- [sources-europe.json](sources-europe.json): English, Spanish, French, German,
  Italian and Portuguese; representative lexical references, not per-entry
  verification.
- [sources-zh-id-ru-el.json](sources-zh-id-ru-el.json): Mandarin Chinese,
  Indonesian, Russian and Greek.
- [sources-ar-hi-bn-ur.json](sources-ar-hi-bn-ur.json): Arabic, Hindi, Bengali
  and Urdu; includes attribution to Wiktionary contributors and the
  [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) terms for the
  source-derived selection, with recorded modifications.

Preserve these source and attribution notes when reusing the data. They do not
change the licenses of AdvancedKeyboard code, models or other assets.

This is the version-controlled, authored release snapshot at
`tools/wordlists/offensive`. Native and managed desktop builds copy all lists,
the manifest and source/attribution notes into `language-models/offensive` beside
the tool. A clean source build requires these files. They are host-side generation
assets and are not included in firmware automatically.

The original local drafts under ignored `datasets/offensive` are preserved and
are not release inputs. Downloaded corpora and other datasets remain untracked.
To update a release list, edit this reviewed snapshot and update its count,
byte size and SHA-256 record in `manifest.json`, retaining source attribution.
