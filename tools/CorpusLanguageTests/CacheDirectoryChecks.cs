using System.Reflection;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using NgramTrie;
using NgramTrie.UI;

internal static class CacheDirectoryChecks
{
    private static void Check(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }

    private static IEnumerable<Control> Controls(Control parent)
    {
        foreach (Control child in parent.Controls)
        {
            yield return child;
            foreach (var descendant in Controls(child)) yield return descendant;
        }
    }

    private static T Named<T>(Control form, string name) where T : Control =>
        Controls(form).OfType<T>().Single(value => value.Name == name);

    private static UiSettings Settings(string output, string? cacheDirectory = null) =>
        new([], output, "4096", "", "", "", 1, true, true, Format: "radix", Smoothing: "counts",
            MemoryMiB: 32, CacheDirectory: cacheDirectory);

    private static void Validate(Control field) => typeof(Control)
        .GetMethod("OnValidated", BindingFlags.Instance | BindingFlags.NonPublic)!
        .Invoke(field, [EventArgs.Empty]);

    private static void CloseSettings(GeneratorForm form)
    {
        var closing = new FormClosingEventArgs(CloseReason.UserClosing, false);
        typeof(Form).GetMethod("OnFormClosing", BindingFlags.Instance | BindingFlags.NonPublic)!
            .Invoke(form, [closing]);
        Check(!closing.Cancel, "Idle generator refused to save settings on close");
    }

    internal static async Task Run(string root, string work, string? native)
    {
        string directory = Path.Combine(work, "cache-picker");
        Directory.CreateDirectory(directory);
        string expectedDefault = Path.GetFullPath(Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "espos-ngram-dotnet", "cache"));
        Check(UiSettingsStore.DefaultCacheDirectory == expectedDefault,
            "Generator count-cache default is not in permanent local application data");
        foreach (string? empty in new string?[] { null, "", " \t\r\n" })
            Check(UiSettingsStore.ResolveCacheDirectory(empty) == expectedDefault,
                "A missing or blank cache location did not use the permanent default");

        string settingsPath = Path.Combine(directory, "settings.json");
        var store = new UiSettingsStore(settingsPath);
        using (var fresh = new GeneratorForm(store))
        {
            Check(Named<TextBox>(fresh, "cacheDirectory").Text == expectedDefault &&
                Named<CheckBox>(fresh, "reuseCache").Checked,
                "Fresh generator did not display the enabled permanent cache folder");
            Check(Named<Button>(fresh, "browseCacheDirectory").Enabled,
                "Fresh generator did not enable its cache folder picker");
        }

        // Old settings retain their generation choices while adopting a durable
        // cache location. All JSON and forms use this test's explicit settings file.
        foreach (string variant in new[] { "missing", "null", "empty", "blank" })
        {
            JsonObject legacy = JsonSerializer.SerializeToNode(Settings(Path.Combine(directory, "old.ngtr")))!.AsObject();
            if (variant == "missing") legacy.Remove("CacheDirectory");
            else legacy["CacheDirectory"] = variant == "null" ? null : variant == "empty" ? "" : "  ";
            File.WriteAllText(settingsPath, legacy.ToJsonString());
            using var old = new GeneratorForm(store);
            Check(Named<TextBox>(old, "cacheDirectory").Text == expectedDefault,
                "Legacy " + variant + " cache location did not use the permanent default");
        }

        string selected = Path.Combine(directory, "selected cache & café");
        store.Save(Settings(Path.Combine(directory, "model.ngtr"), selected));
        Check(store.Load()!.CacheDirectory == selected, "Selected cache folder did not round trip through JSON");
        string renamed = Path.Combine(directory, "edited cache & café");
        string final = Path.Combine(directory, "reopened cache & café");
        using (var form = new GeneratorForm(store))
        {
            var cache = Named<TextBox>(form, "cacheDirectory");
            var browse = Named<Button>(form, "browseCacheDirectory");
            var reuse = Named<CheckBox>(form, "reuseCache");
            Check(cache.Text == selected, "Saved cache folder was not restored to the UI");
            cache.Text = renamed;
            Validate(cache);
            Check(store.Load()!.CacheDirectory == renamed, "Validating an edited cache folder did not save it immediately");
            cache.Text = final;
            Check(form.BuildCacheArguments().SequenceEqual(new[] { "--cache-dir", Path.GetFullPath(final) }),
                "Selected cache folder was not emitted as one literal argument");

            string input = Path.Combine(directory, "tiny corpus.txt");
            File.WriteAllText(input, "alpha beta gamma.\n", new UTF8Encoding(false));
            var parsed = Options.Parse(["--file", input, "--no-wordlist", "--keep-offensive-words", .. form.BuildCacheArguments()]);
            Check(parsed.CacheDirectory == Path.GetFullPath(final), "Managed generator did not accept the selected cache folder");

            string occupied = Path.Combine(directory, "not-a-cache-directory");
            File.WriteAllText(occupied, "User data must be preserved.");
            cache.Text = occupied;
            bool rejected = false;
            try { form.BuildCacheArguments(); }
            catch (ArgumentException) { rejected = true; }
            Check(rejected && File.ReadAllText(occupied) == "User data must be preserved.",
                "A cache path naming an existing file was accepted or changed");
            reuse.Checked = false;
            Check(!cache.Enabled && !browse.Enabled && form.BuildCacheArguments().SequenceEqual(new[] { "--no-cache" }),
                "Disabling cache did not disable its picker or still validated/emitted the cache folder");
            parsed = Options.Parse(["--file", input, "--no-wordlist", "--keep-offensive-words", .. form.BuildCacheArguments()]);
            Check(parsed.CacheDirectory is null, "Disabled caching emitted incompatible managed CLI options");
            cache.Text = final;
            reuse.Checked = true;
            Check(cache.Enabled && browse.Enabled, "Re-enabling cache did not restore its folder controls");

            var runningField = typeof(GeneratorForm).GetField("current", BindingFlags.Instance | BindingFlags.NonPublic)!;
            var setRunning = typeof(GeneratorForm).GetMethod("SetRunning", BindingFlags.Instance | BindingFlags.NonPublic)!;
            using var cancellation = new CancellationTokenSource();
            try
            {
                runningField.SetValue(form, cancellation);
                setRunning.Invoke(form, [true]);
                Check(!cache.Enabled && !browse.Enabled && !reuse.Enabled,
                    "Generation allowed its active cache location to be edited");
            }
            finally
            {
                runningField.SetValue(form, null);
                setRunning.Invoke(form, [false]);
            }
            Check(cache.Enabled && browse.Enabled && reuse.Enabled,
                "Completing generation did not restore the cache folder controls");
            CloseSettings(form);
        }
        using (var reopened = new GeneratorForm(store))
            Check(Named<TextBox>(reopened, "cacheDirectory").Text == final && store.Load()!.CacheDirectory == final,
                "Closing and reopening the generator lost the selected cache location");

        Console.WriteLine("Cache folder defaults, legacy settings, persistence, CLI compatibility and UI state checks passed");
        if (native is null) return;

        string nativeInput = Path.Combine(directory, "native corpus.txt");
        File.WriteAllText(nativeInput, "alpha beta gamma delta. beta gamma delta alpha. gamma delta alpha beta.\n", new UTF8Encoding(false));
        string cachePath = Path.Combine(directory, "native cache & café");
        string[] cacheArguments;
        store.Save(Settings(Path.Combine(directory, "native.ngtr"), cachePath));
        using (var form = new GeneratorForm(store)) cacheArguments = form.BuildCacheArguments();
        string? previous = Environment.GetEnvironmentVariable("UICREATOR_MODELGEN");
        try
        {
            Environment.SetEnvironmentVariable("UICREATOR_MODELGEN", Path.GetFullPath(native));
            string[] Arguments(string output, string budget, string[] cacheOptions) =>
                ["--file", nativeInput, "--trie-output", output, "--language", "en", "--no-wordlist", "--keep-offensive-words",
                 "--format", "radix", "--smoothing", "counts", "--workers", "1", "--memory-mib", "32",
                 "--trie-size", budget, "--scratch-directory", Path.Combine(directory, "scratch"), .. cacheOptions];
            GenerationBackend.Metrics? cold = null, warm = null;
            string first = Path.Combine(directory, "first.ngtr"), second = Path.Combine(directory, "smaller.ngtr"), control = Path.Combine(directory, "control.ngtr");
            await GenerationBackend.GenerateAsync(Arguments(first, "4096", cacheArguments), null, CancellationToken.None, value => cold = value);
            Check(cold is { TrainingCacheHit: false } && Directory.EnumerateFiles(cachePath, "*.counts").Any(),
                "Cold run did not write counts into the selected cache directory");
            var countFiles = Directory.EnumerateFiles(cachePath, "*.counts")
                .ToDictionary(path => path, path => (File.ReadAllBytes(path), File.GetLastWriteTimeUtc(path)));
            await GenerationBackend.GenerateAsync(Arguments(second, "2048", cacheArguments), null, CancellationToken.None, value => warm = value);
            Check(warm is { TrainingCacheHit: true }, "Changing the output budget did not reuse the selected persistent count cache");
            foreach (var entry in countFiles)
                Check(File.ReadAllBytes(entry.Key).SequenceEqual(entry.Value.Item1) && File.GetLastWriteTimeUtc(entry.Key) == entry.Value.Item2,
                    "Warm generation rewrote unchanged per-file count data");
            await GenerationBackend.GenerateAsync(Arguments(control, "2048", ["--no-cache"]), null, CancellationToken.None);
            foreach (string extension in new[] { ".ngtr", ".ngix" })
                Check(File.ReadAllBytes(Path.ChangeExtension(second, extension)).SequenceEqual(File.ReadAllBytes(Path.ChangeExtension(control, extension))),
                    "Selected-cache generation changed trie/index bytes compared with a fresh count");
            Console.WriteLine("Selected cache folder: native warm reuse across size budgets and uncached NGTR/NGIX parity passed");
        }
        finally { Environment.SetEnvironmentVariable("UICREATOR_MODELGEN", previous); }
    }
}
