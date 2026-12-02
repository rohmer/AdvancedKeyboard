# ESPOS Corpus Workbench

Release **0.9.6.3** includes saved batch recipes, a permanent count-cache picker,
the Workbench application icon and Portuguese generation with a comprehensive
bundled vocabulary. Windows x64 and x86 installers include the matching native
generator and preserve user settings, recipes, corpora and caches on update.

Corpus Workbench brings the corpus and n-gram tools into one Windows application. Use the navigation on the left to switch tools. Running work continues when you switch pages, and closing the application waits for active work to stop and save its progress.

The document-and-trie icon under `Resources/` is embedded in the executable and
window, and is also used by the Windows setup, uninstaller and Start menu
shortcut. `Resources/CorpusWorkbench.svg` is the editable source; regenerate its
PNG and multi-size Windows ICO from the repository root with
`python tools/CorpusWorkbench/Resources/BuildIcon.py` (CairoSVG and Pillow).

- **Collect corpora** contains the web crawler and Wikipedia XML extractor. The crawler accepts multiple URLs, saves one corpus per site, filters complete sentences, and supports stop and resume. The Wikipedia extractor reads compressed XML dumps.
- **Build n-grams** contains the trie generator, including language word lists, directory recursion, shared RAM budgets, count/training caches, radix or compatibility formats, scoring choices and batch size profiles.
- **Test corrections** contains the sentence fuzzer, GBU scorer and threshold regression, and keyboard simulator with its trie viewer.

After collecting text, open **Trie generator** and click **Use collected corpora** to select the exact collected files in the latest corpus's language. You can add more files or folders in the generator. Other languages are not included merely because their files share an output folder. It accepts English, Spanish, Portuguese, French, German, Greek, Arabic, Hindi, Mandarin Chinese, Bengali, Indonesian, Urdu and Russian. The original five vocabulary filters are preserved and Portuguese uses its comprehensive bundled word list; the seven new languages default to NFC Unicode text without a bundled filter. Mandarin uses Han character n-grams. A completed trie becomes available through **Use latest trie** in the fuzzer, tester, and keyboard simulator. Completed sentence pairs are available through **Use latest fuzzed file** in the tester. Hover over these buttons to see their file paths. The workbench remembers these completed files and the last selected tool between sessions. The generator also retains its own settings.

Fresh settings use **Compressed radix (NGTR v4) + Counts**, a 262,144-byte combined model/index budget and a 512 MiB RAM workspace shared by active workers. Saved explicit settings retain their behavior. Compatibility v3/v2 exports remain available with Counts scoring and historical NGTR-only byte caps. Radix budgets include the `.ngix` lookup index; keep it beside the `.ngtr` file when deploying. Additional sizes, such as `16384,262144`, reuse counting/training and create `<stem>-<bytes>.ngtr` siblings. Batch profiles are available only for radix, and disabled compatibility controls preserve their saved values.

In **Build n-grams → Trie generator**, leave **Reuse counts and trained models**
checked to reuse counts between runs. **Cache folder → Browse…** selects their
location; it defaults to `%LOCALAPPDATA%\espos-ngram-dotnet\cache`, outside Windows
temporary storage. The selected folder is remembered along with the other
generation settings. Existing settings without a cache folder use this permanent
default. The folder is created when generation first uses it. Changing trie size
reuses compatible counts; corpus contents, language and filtering changes are
checked before reuse. Unchecking reuse preserves the selected path but bypasses
the cache. Existing caches in the old temporary folder are left untouched; select
that folder to reuse them, or allow the first run to populate the permanent cache.

### Saved trie recipes

The generator's **Recipes** tab bundles multiple models with independent settings
into a batch. To create one:

1. Set the corpus, output file, language, budget and other options in **Model settings**.
2. Open **Recipes**, click **New…**, name the recipe, then **Add current settings**.
3. Return to **Model settings** to configure another model with its own output file,
   and add it to the recipe. Repeat for all required models.
4. Click **Run recipe** to generate the checked models in their listed order.

Select a model and choose **Edit settings** to load its snapshot into the editor.
After editing, return to **Recipes** and click **Update from settings**. Models can
be renamed, duplicated, reordered, removed or unchecked. Changes are saved
automatically in `%LOCALAPPDATA%\espos-ngram-dotnet\recipes.json`, and the selected
recipe is remembered. **Export…** writes a recipe JSON file; **Import…** creates a
separate copy. These files reference the corpus, output and cache locations.

Each model stores its corpus inputs and recursion choice, language and filtering,
output and extra profiles, format/scoring, unigram/bigram/trigram limits, worker
count, RAM budget, low-memory mode and cache choice/location. Compatible jobs
reuse the selected disk cache. Jobs run sequentially to keep one generation
workspace active at a time. The table shows each model's progress and result;
the footer shows overall progress and estimated remaining time.

All enabled models are validated before generation begins, including conflicting
primary, profile and index output paths. Existing outputs receive one overwrite
confirmation for the batch. **Continue after errors** controls whether later
models run after a failure. **Stop** cancels the active model and skips the
remaining models; already completed outputs remain available.

**Modified Kneser-Ney** is an explicit radix scoring option. It trains interpolated trigram probabilities and normalizes backoff after pruning. French validation showed some larger-profile next-word gains, alongside small-profile vocabulary/completion and correction costs. It adds training/metadata work and is not universally more accurate; benchmark the language and profile you intend to deploy. Counts stays the default. `tools/benchmarks/README.md` describes the evaluation method.

The generation-engine label reports the available backend and full helper path. Put `UICreatorModelGen.exe` beside the application, build it under an ancestor's `tools/NativeTrieGenerator/bin`, or set `UICREATOR_MODELGEN` to its executable. The new GUI format/scoring, RAM and batch controls require a current native helper, which is checked for supported capabilities. Missing or outdated helpers produce a clear error. The managed C# CLI remains available for its original options; failed native runs do not silently start a second full generation. Progress and Stop remain connected to the UI. Temporary counts use local storage, and completed output files are replaced atomically individually; a batch/model-index pair is not one filesystem transaction.

The crawler, Wikipedia extractor and trie generator offer the same thirteen languages, including Portuguese. Portuguese generation filters every n-gram against its bundled vocabulary. The seven new profiles clearly report a Unicode sentence-boundary fallback without OpenNLP/POS grammar classification. They work without Java. The original six collection profiles retain their OpenNLP models. See [Corpus Crawler](../CorpusCrawler/README.md) and [Wikipedia Corpus](../WikipediaCorpus/README.md).

The simulator selects the keyboard for a trie generated in the workbench. The fuzzer and GBU tester use their existing English spelling data and QWERTY neighbor model.

Open `CorpusWorkbench.csproj` in Visual Studio with the **.NET desktop development** workload and the **.NET 8 SDK** installed. Its relative project references include all supporting tools. Run **CorpusWorkbench** as the startup project with **F5**. NuGet restores the project dependencies, and the build copies the required keyboard definitions, spelling data, and any configured OpenNLP assets into the application output.

Build the solution from the workspace root on the command line with the .NET 8 Windows desktop SDK.

```powershell
dotnet build tools/CorpusWorkbench/CorpusWorkbench.csproj -c Release
```

Run `build/corpus-tools/bin/CorpusWorkbench/Release/net8.0-windows/CorpusWorkbench.exe` from this repository. Keep the output folder together so keyboard definitions, spelling data, any configured OpenNLP assets and runtime dependencies are available. The crawler and Wikipedia exporter use the existing [OpenNLP setup](../CorpusCrawler/README.md) only for their original six model-based profiles.

Build the native helper separately as described in the adjacent `NativeTrieGenerator/README.md`, or use the helper bundled by a desktop build.
