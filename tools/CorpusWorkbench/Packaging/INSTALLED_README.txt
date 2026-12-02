Corpus Workbench for Windows x64

This application includes its .NET 8 Windows desktop runtime. You do not need
Visual Studio, a .NET SDK, or a separate .NET runtime to run it.

The Workbench includes the web crawler, Wikipedia XML extractor, native and
managed n-gram generation, sentence fuzzer, GBU tester/regression, and keyboard
simulator. Keyboard definitions, spelling data, native generator vocabulary and
all offensive-word lists are installed with their original source notices.

Java-dependent collection profiles
----------------------------------
English, Spanish, French, Portuguese, German and Greek collection use bundled
Apache OpenNLP models. Install a JDK 17 or newer and set JAVA_HOME to the JDK
directory, or make its java.exe available through PATH. A JDK with Java's
source-file launcher is required; a minimal JRE is insufficient. No developer's
java-home.txt or other private machine settings are included in this installer.
Arabic, Hindi, Mandarin Chinese, Bengali, Indonesian, Urdu and Russian use the
documented Unicode sentence fallback and do not require Java. Other Workbench
tools do not require Java.

The installer defaults to %LOCALAPPDATA%\Programs\CorpusWorkbench, adds Start
Menu shortcuts and registers a per-user uninstaller. Settings remain in the
tools' existing local application data directories. Choose corpus/output paths
outside the installation folder. Uninstall removes only the installed inventory
and leaves unknown files, corpora, output models and user settings intact.

In Build n-grams > Trie generator, Cache folder > Browse selects where reusable
counts and trained models are stored. The default is the permanent per-user
folder %LOCALAPPDATA%\espos-ngram-dotnet\cache. The selected location is saved
between runs. Leave Reuse counts and trained models checked to use it; changing
trie size can reuse the existing counts. The folder is created on first use.

The Trie generator's Recipes tab saves batches of models with their complete
settings. Create a recipe, use Add current settings for each model, then Run
recipe. Each model needs its own output file. Edit settings loads a model back
into the editor; Update from settings saves that edit into the recipe. Recipes
are remembered in %LOCALAPPDATA%\espos-ngram-dotnet\recipes.json and can be
imported/exported as JSON. Models run sequentially and reuse compatible caches.
Stop keeps completed outputs and skips the rest of the batch.

The offensive-word filter is checked by default and uses only the chosen
language's curated starter list. These lists are not exhaustive and require
context/language review; their README and original attribution remain under
language-models\offensive. Regenerate an existing model to apply filtering.

See LICENSE.txt and licenses\THIRD_PARTY_NOTICES.md for component notices.
