using System.Security.Cryptography;
using System.Text;
using System.Text.Json.Nodes;
using NgramTrie;
using NgramTrie.UI;

internal static class PortugueseChecks
{
    private static readonly UTF8Encoding Utf8 = new(false, true);
    private static readonly string[] AccentWords = ["ação", "coração", "português", "informação", "não", "mãe", "avó", "você"];

    private static void Check(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }

    private static void Reject(Action action, string message)
    {
        try { action(); }
        catch (ArgumentException) { return; }
        throw new InvalidOperationException(message);
    }

    private static IEnumerable<Control> Controls(Control parent)
    {
        foreach (Control child in parent.Controls)
        {
            yield return child;
            foreach (var descendant in Controls(child)) yield return descendant;
        }
    }

    private static string[] Arguments(string input, string prefix, params string[] extra) =>
        ["--file", input, "--language", "pt", "--trie-output", prefix + ".ngtr", "--output", prefix + ".json",
         "--compact", "--no-cache", "--keep-offensive-words", .. extra];

    private static int Vocabulary(string root)
    {
        string source = Path.Combine(root, "tools", "NgramTrie", "Wordlist", "words_pt.txt");
        string mirror = Path.Combine(root, "tools", "NativeTrieGenerator", "source", "wordlists", "words_pt.txt");
        using (var first = File.OpenRead(source))
        using (var second = File.OpenRead(mirror))
            Check(first.Length == second.Length && SHA256.HashData(first).SequenceEqual(SHA256.HashData(second)),
                "Portuguese managed/native vocabulary snapshots differ");
        var words = new HashSet<string>(StringComparer.Ordinal);
        using var reader = new StreamReader(source, Utf8, detectEncodingFromByteOrderMarks: false);
        while (reader.ReadLine() is { } word)
            Check(word.Length > 0 && !word.Any(char.IsWhiteSpace) && word.IsNormalized(NormalizationForm.FormC) &&
                  word == word.ToLowerInvariant() && words.Add(word),
                "Portuguese vocabulary has a blank, duplicate, non-lowercase/NFC or multiword row");
        Check(words.Count > AccentWords.Length, "Portuguese vocabulary is empty or incomplete");
        foreach (string word in AccentWords)
            Check(words.Contains(word), "Portuguese source vocabulary is missing " + word);
        return words.Count;
    }

    private static void Counts(string path, IReadOnlyList<string[]> sentences, string scenario)
    {
        var document = JsonNode.Parse(File.ReadAllText(path, Utf8))!.AsObject();
        string[] orders = ["unigrams", "bigrams", "trigrams"];
        for (int order = 0; order < orders.Length; order++)
        {
            var expected = new Dictionary<string, long>(StringComparer.Ordinal);
            foreach (string[] sentence in sentences)
                for (int end = order; end < sentence.Length; end++)
                {
                    string key = string.Join('\u001f', sentence[(end - order)..(end + 1)]);
                    expected[key] = expected.GetValueOrDefault(key) + 1;
                }
            var rows = document[orders[order]]!.AsArray();
            Check(rows.Count == expected.Count, scenario + ": wrong " + orders[order] + " count");
            foreach (var row in rows)
            {
                string[] tokens = row!["tokens"]!.AsArray().Select(token => token!.GetValue<string>()).ToArray();
                Check(expected.Remove(string.Join('\u001f', tokens), out long count) && row["count"]!.GetValue<long>() == count,
                    scenario + ": unknown word, broken accent or context crossed a rejected word/sentence");
            }
            Check(expected.Count == 0, scenario + ": expected Portuguese n-grams are missing");
        }
    }

    internal static async Task Run(string root, string work, string? native)
    {
        string directory = Path.Combine(work, "portuguese");
        Directory.CreateDirectory(directory);
        int vocabularyCount = Vocabulary(root);

        string input = Path.Combine(directory, "corpus.txt");
        File.WriteAllText(input, "AÇÃO coração PORTUGUÊS informação. não mãe avó você.\n" +
            "AÇÃO zzzznotaportuguesewordzzzz coração. ac\u0327a\u0303o coração. avó. você.\n", Utf8);
        var options = Options.Parse(Arguments(input, Path.Combine(directory, "options")));
        Check(WordNormalization.SupportsLanguage("pt") && WordList.HasBundledLanguage("pt"),
            "Portuguese is not supported with a bundled vocabulary");
        var list = WordList.For(options);
        Check(list is not null, "Portuguese defaults to unfiltered vocabulary");
        foreach (string word in AccentWords)
        {
            Check(list!.TryGetWord(WordNormalization.NormalizeWord(word.ToUpperInvariant(), "pt"), out string? accepted) && accepted == word,
                "Portuguese uppercase normalization changed or lost " + word);
        }
        Check(!list!.TryGetWord("zzzznotaportuguesewordzzzz", out _), "Portuguese accepted a word outside the bundled vocabulary");
        Check(WordNormalization.NormalizeWord("ac\u0327a\u0303o", "pt") == "ação", "Portuguese decomposed accents are not NFC-normalized");
        Reject(() => Options.Parse(Arguments(input, Path.Combine(directory, "unfiltered"), "--no-wordlist")),
            "Portuguese allowed disabling its mandatory bundled vocabulary");
        Reject(() => Options.Parse(Arguments(input, Path.Combine(directory, "custom"), "--wordlist", input)),
            "Portuguese allowed replacing its mandatory bundled vocabulary");
        Check(Corpus.CacheKey(input, list, "pt") != Corpus.CacheKey(input, WordList.For(Options.Parse(
            ["--file", input, "--language", "fr", "--no-cache", "--keep-offensive-words"])), "fr"),
            "Portuguese and French share a vocabulary cache identity");

        string[][] sentences =
        [
            ["ação", "coração", "português", "informação"], ["não", "mãe", "avó", "você"],
            ["ação"], ["coração"], ["ação", "coração"], ["avó"], ["você"],
        ];
        string memory = Path.Combine(directory, "memory"), disk = Path.Combine(directory, "disk");
        Generator.Generate(Arguments(input, memory));
        Counts(memory + ".json", sentences, "Portuguese managed");
        Generator.Generate(Arguments(input, disk, "--low-memory", "--workers", "4"));
        Counts(disk + ".json", sentences, "Portuguese low-memory");
        Check(File.ReadAllBytes(memory + ".ngtr").SequenceEqual(File.ReadAllBytes(disk + ".ngtr")),
            "Portuguese managed RAM/disk trie output differs");
        string defaultFilter = Path.Combine(directory, "default-filter");
        Generator.Generate(Arguments(input, defaultFilter).Where(argument => argument != "--keep-offensive-words").ToArray());
        Check(File.ReadAllBytes(memory + ".ngtr").SequenceEqual(File.ReadAllBytes(defaultFilter + ".ngtr")),
            "Portuguese default offensive-word filtering rejected ordinary vocabulary or failed to load");

        var settings = new UiSettings([input], Path.Combine(directory, "recipe.ngtr"), "4096", "", "", "", 1, false, true,
            Language: "pt", Format: "radix", Smoothing: "counts", MemoryMiB: 32);
        var settingsStore = new UiSettingsStore(Path.Combine(directory, "settings.json"));
        using (var form = new GeneratorForm(settingsStore))
        {
            Check(Controls(form).OfType<ComboBox>().Any(combo => combo.Items.Cast<object>().Any(item => item.ToString() == "Portuguese")),
                "Portuguese is missing from the generator dropdown");
            Check(form.UseCorpora([input], "pt") && form.CaptureSettings().Language == "pt",
                "Portuguese corpus handoff was rejected or changed language");
            form.ApplySettings(settings);
            Check(form.CaptureSettings().Language == "pt", "Portuguese saved model settings are not restored");
        }
        settingsStore.Save(settings);
        using (var reopened = new GeneratorForm(settingsStore))
            Check(reopened.CaptureSettings().Language == "pt", "Portuguese selection did not persist across reopening");
        var recipe = new TrieRecipe("pt", "Portuguese", [new("pt-model", "Portuguese model", settings)]);
        var plan = GenerationPlanBuilder.BuildRecipe(recipe);
        int languageFlag = Array.IndexOf(plan.Items.Single().Arguments, "--language");
        Check(plan.Plans.Single().Settings.Language == "pt" && languageFlag >= 0 &&
              plan.Items[0].Arguments[languageFlag + 1] == "pt" && !plan.Items[0].Arguments.Contains("--no-wordlist") &&
              !plan.Items[0].Arguments.Contains("--keep-offensive-words"),
            "Portuguese recipe planning lost the language or default vocabulary/offensive filtering");
        var recipeStore = new RecipeStore(Path.Combine(directory, "recipes.json"));
        recipeStore.Save(new(1, [recipe], recipe.Id));
        Check(GenerationPlanBuilder.BuildRecipe(recipeStore.Load().Recipes.Single()).Plans.Single().Settings.Language == "pt",
            "Portuguese recipe did not retain its language after loading");
        Console.WriteLine("Portuguese vocabulary, accent normalization, context filtering, RAM/disk parity, UI and recipes passed (" + vocabularyCount + " words)");

        if (native is null) return;
        string? previous = Environment.GetEnvironmentVariable("UICREATOR_MODELGEN");
        try
        {
            string stale = Path.Combine(AppContext.BaseDirectory, "CorpusLanguageTests.exe");
            Check(File.Exists(stale), "Missing stale Portuguese native-capability test helper");
            Environment.SetEnvironmentVariable("UICREATOR_MODELGEN", stale);
            bool rejectedStale = false;
            string staleOutput = Path.Combine(directory, "stale-native");
            try { await GenerationBackend.GenerateAsync(Arguments(input, staleOutput), null, CancellationToken.None); }
            catch (IOException error) when (error.Message.Contains("does not support the selected settings")) { rejectedStale = true; }
            Check(rejectedStale && !File.Exists(staleOutput + ".ngtr") && !File.Exists(staleOutput + ".json"),
                "Portuguese accepted a native helper that does not advertise Portuguese support");
            Environment.SetEnvironmentVariable("UICREATOR_MODELGEN", Path.GetFullPath(native));
            string output = Path.Combine(directory, "native");
            int last = 0;
            await GenerationBackend.GenerateAsync(Arguments(input, output).Where(argument => argument != "--keep-offensive-words").ToArray(), progress =>
            {
                Check(progress.Percent >= last, "Portuguese native progress moved backwards");
                last = progress.Percent;
            }, CancellationToken.None);
            Check(last == 100, "Portuguese native generation did not report completion");
            Counts(output + ".json", sentences, "Portuguese native");
            Check(File.ReadAllBytes(output + ".ngtr").SequenceEqual(File.ReadAllBytes(memory + ".ngtr")),
                "Portuguese native/managed trie output differs");
            Console.WriteLine("Portuguese native helper: bundled vocabulary and exact C#/C++ trie parity passed");
        }
        finally { Environment.SetEnvironmentVariable("UICREATOR_MODELGEN", previous); }
    }
}
