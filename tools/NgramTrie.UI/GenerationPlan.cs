using System.Globalization;

namespace NgramTrie.UI;

internal sealed record GenerationPlan(UiSettings Settings, string[] Arguments, string[] OutputFiles);
internal sealed record RecipePlan(RecipeRunItem[] Items, GenerationPlan[] Plans);

/// <summary>Validates settings and all destinations before starting a single model or a recipe.</summary>
internal static class GenerationPlanBuilder
{
    private static readonly StringComparer Paths = OperatingSystem.IsWindows()
        ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal;
    private static readonly StringComparison PathComparison = OperatingSystem.IsWindows()
        ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal;
    private static readonly HashSet<string> Languages =
        ["en", "es", "pt", "fr", "de", "el", "ar", "hi", "zh", "bn", "id", "ur", "ru"];

    internal static GenerationPlan Build(UiSettings settings, Func<string, string?>? findOffensiveLists = null)
    {
        ArgumentNullException.ThrowIfNull(settings);
        var inputs = (settings.Directories ?? []).Where(path => !string.IsNullOrWhiteSpace(path))
            .Select(path => FullPath(path, "corpus input")).Distinct(Paths).ToArray();
        if (inputs.Length == 0) throw new ArgumentException("Add at least one corpus file or folder.");
        foreach (string input in inputs)
            if (!File.Exists(input) && !Directory.Exists(input)) throw new ArgumentException($"Corpus input not found: {input}");
        string destination = FullPath(settings.Output, "trie output file");
        string language = (settings.Language ?? "en").Trim().ToLowerInvariant();
        if (!Languages.Contains(language)) throw new ArgumentException($"Unsupported corpus language: {language}");
        string format = string.IsNullOrWhiteSpace(settings.Format) ? settings.Compact ? "compact" : "legacy" : settings.Format;
        if (format is not ("radix" or "compact" or "legacy")) throw new ArgumentException($"Unsupported model format: {format}");
        string scoring = string.IsNullOrWhiteSpace(settings.Smoothing) ? "counts" : settings.Smoothing;
        if (scoring is not ("counts" or "modified-kn") || format != "radix" && scoring != "counts")
            throw new ArgumentException("Modified Kneser-Ney scoring requires the radix format.");
        if (settings.Workers is < 1 or > 1024) throw new ArgumentException("Worker threads must be between 1 and 1024.");
        if (settings.MemoryMiB is < 16 or > 65536) throw new ArgumentException("RAM budget must be between 16 and 65536 MiB.");
        ulong minimum = format == "radix" ? 64UL : format == "compact" ? 20UL : 40UL;
        ulong? primary = OptionalNumber(settings.MaximumBytes, "Model size budget", minimum);
        var sizes = new List<ulong>();
        if (format == "radix" && !string.IsNullOrWhiteSpace(settings.ProfileSizes))
            foreach (string item in settings.ProfileSizes.Split(',', StringSplitOptions.TrimEntries))
            {
                ulong size = OptionalNumber(item, "Additional size", 64) ?? throw new ArgumentException("Enter comma-separated additional sizes of at least 64 bytes.");
                if (!sizes.Contains(size)) sizes.Add(size);
            }
        string? cache = null;
        if (settings.Cache)
        {
            cache = UiSettingsStore.ResolveCacheDirectory(settings.CacheDirectory);
            if (File.Exists(cache)) throw new ArgumentException("The cache folder names an existing file.");
            ValidateParents(cache);
        }
        string? offensive = null;
        if (settings.RemoveOffensiveWords)
        {
            offensive = (findOffensiveLists ?? GenerationBackend.FindOffensiveWordLists)(language);
            if (offensive is null) throw new ArgumentException($"The offensive-word list for {language} was not found. Restore the packaged language lists.");
        }
        var outputs = new List<string> { destination };
        outputs.AddRange(sizes.Where(size => size != primary).Select(size => Path.Combine(Path.GetDirectoryName(destination)!,
            Path.GetFileNameWithoutExtension(destination) + "-" + size.ToString(CultureInfo.InvariantCulture) + Path.GetExtension(destination))));
        if (format == "radix") outputs.AddRange(outputs.Select(path => Path.ChangeExtension(path, ".ngix")).ToArray());
        foreach (string path in outputs)
        {
            if (Directory.Exists(path)) throw new ArgumentException($"Choose a file for the trie output: {path}");
            ValidateParents(path);
        }
        var args = new List<string>
        {
            "--trie-output", destination, "--workers", settings.Workers.ToString(CultureInfo.InvariantCulture),
            "--language", language, "--format", format, "--smoothing", scoring,
            "--memory-mib", settings.MemoryMiB.ToString(CultureInfo.InvariantCulture),
        };
        if (primary is { } budget) args.AddRange(["--trie-size", budget.ToString(CultureInfo.InvariantCulture)]);
        AddLimit("--unigrams", settings.Unigrams);
        AddLimit("--bigrams", settings.Bigrams);
        AddLimit("--trigrams", settings.Trigrams);
        if (!settings.IncludeSubdirectories) args.Add("--no-subdirectories");
        if (cache is not null) args.AddRange(["--cache-dir", cache]);
        else args.Add("--no-cache");
        if (settings.LowMemory) args.Add("--low-memory");
        if (offensive is not null) args.AddRange(["--offensive-wordlists", offensive]);
        else args.Add("--keep-offensive-words");
        if (sizes.Count != 0) args.AddRange(["--profile-sizes", string.Join(",", sizes.Select(size => size.ToString(CultureInfo.InvariantCulture)))]);
        args.Add("--"); args.AddRange(inputs);
        var normalized = settings with { Directories = inputs, Output = destination, Language = language, Format = format,
            Smoothing = scoring, CacheDirectory = cache ?? settings.CacheDirectory };
        var plan = new GenerationPlan(normalized, args.ToArray(), outputs.ToArray());
        ValidateBatch([plan]);
        return plan;

        void AddLimit(string flag, string value)
        {
            if (OptionalNumber(value, flag, 0) is { } number) args.AddRange([flag, number.ToString(CultureInfo.InvariantCulture)]);
        }
    }

    internal static RecipePlan BuildRecipe(TrieRecipe recipe)
    {
        var snapshot = RecipeStore.Snapshot(recipe);
        var plans = new List<GenerationPlan>();
        var items = new List<RecipeRunItem>();
        foreach (var entry in snapshot.Entries)
        {
            if (!entry.Enabled) { items.Add(new(entry, [])); continue; }
            try
            {
                var plan = Build(entry.Settings);
                plans.Add(plan);
                items.Add(new(entry with { Settings = plan.Settings }, plan.Arguments));
            }
            catch (Exception error) when (error is ArgumentException or IOException or UnauthorizedAccessException)
            { throw new ArgumentException($"Model '{entry.Name}': {error.Message}", error); }
        }
        if (plans.Count == 0) throw new ArgumentException("Enable at least one model in the recipe.");
        ValidateBatch(plans);
        return new(items.ToArray(), plans.ToArray());
    }

    internal static void ValidateBatch(IReadOnlyList<GenerationPlan> plans)
    {
        var outputs = new HashSet<string>(Paths);
        foreach (var plan in plans)
            foreach (string path in plan.OutputFiles)
                if (!outputs.Add(path)) throw new ArgumentException($"Two model outputs use the same path: {path}");
        foreach (string path in outputs)
        {
            foreach (string other in outputs)
                if (!Paths.Equals(path, other) && Within(other, path))
                    throw new ArgumentException($"An output file is also used as an output folder: {path}");
            foreach (var plan in plans)
            {
                if (plan.Settings.Cache && plan.Settings.CacheDirectory is { } cache && (Paths.Equals(path, cache) || Within(cache, path)))
                    throw new ArgumentException($"An output file is also used as a cache folder: {path}");
                foreach (string input in plan.Settings.Directories)
                {
                    if (Paths.Equals(path, input)) throw new ArgumentException($"A model output would overwrite a corpus input: {path}");
                    if (Directory.Exists(input) && Path.GetExtension(path).Equals(".txt", StringComparison.OrdinalIgnoreCase) &&
                        (plan.Settings.IncludeSubdirectories ? Within(path, input) : Paths.Equals(Path.GetDirectoryName(path), input)))
                        throw new ArgumentException($"A text-named model output would become corpus input for this batch: {path}");
                }
            }
        }
    }

    private static bool Within(string path, string directory)
    {
        string prefix = Path.TrimEndingDirectorySeparator(directory);
        if (!Path.EndsInDirectorySeparator(prefix)) prefix += Path.DirectorySeparatorChar;
        return path.StartsWith(prefix, PathComparison);
    }

    private static string FullPath(string? value, string label)
    {
        if (string.IsNullOrWhiteSpace(value)) throw new ArgumentException($"Enter a valid {label}.");
        try { return Path.GetFullPath(value.Trim().Trim('"')); }
        catch (Exception error) when (error is ArgumentException or NotSupportedException or IOException)
        { throw new ArgumentException($"Enter a valid {label}: {error.Message}", error); }
    }

    private static ulong? OptionalNumber(string? text, string label, ulong minimum)
    {
        if (string.IsNullOrWhiteSpace(text)) return null;
        if (!ulong.TryParse(text.Trim(), NumberStyles.None, CultureInfo.InvariantCulture, out ulong value) || value < minimum)
            throw new ArgumentException($"{label} must be a whole number of at least {minimum}, or blank for automatic.");
        return value;
    }

    private static void ValidateParents(string path)
    {
        for (string? parent = Path.GetDirectoryName(path); parent is not null; parent = Path.GetDirectoryName(parent))
            if (File.Exists(parent)) throw new ArgumentException($"An output or cache folder names an existing file: {parent}");
    }
}
