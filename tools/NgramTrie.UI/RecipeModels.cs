using System.Text.Json;

namespace NgramTrie.UI;

internal sealed record RecipeEntry(string Id, string Name, UiSettings Settings, bool Enabled = true);

internal sealed record TrieRecipe(string Id, string Name, RecipeEntry[] Entries, bool ContinueOnError = true);

internal sealed record RecipeCollection(int Version, TrieRecipe[] Recipes, string? SelectedRecipeId = null);

/// <summary>Stores recipe definitions only. Loading or importing never creates folders or starts generation.</summary>
internal sealed class RecipeStore
{
    private const int CurrentVersion = 1;
    private const string ExportFormat = "CorpusWorkbench.TrieRecipe";
    private const long MaximumFileBytes = 16 * 1024 * 1024;
    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        WriteIndented = true,
        PropertyNameCaseInsensitive = true,
    };
    private sealed record RecipeFile(string Format, int Version, TrieRecipe Recipe);
    private readonly string file;
    internal string FilePath => file;

    internal RecipeStore(string? path = null)
    {
        file = Path.GetFullPath(path ?? Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
            "espos-ngram-dotnet", "recipes.json"));
    }

    internal RecipeCollection Load() => File.Exists(file)
        ? ReadCollection(file) : new(CurrentVersion, []);

    internal void Save(RecipeCollection collection)
    {
        Validate(collection);
        // A corrupt or newer local file may contain definitions this version
        // cannot read. Preserve it rather than replacing it with an empty list.
        if (File.Exists(file)) _ = ReadCollection(file);
        WriteAtomic(file, Snapshot(collection));
    }

    internal TrieRecipe Import(string path)
    {
        var document = Read<RecipeFile>(Path.GetFullPath(path));
        if (document.Format != ExportFormat || document.Version != CurrentVersion)
            throw new JsonException("This file is not a supported Corpus Workbench trie recipe (version 1).");
        Validate(document.Recipe);
        return Snapshot(document.Recipe);
    }

    internal void Export(string path, TrieRecipe recipe)
    {
        Validate(recipe);
        string destination = Path.GetFullPath(path);
        if ((OperatingSystem.IsWindows() ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal).Equals(destination, file))
            throw new ArgumentException("Export to a separate file so the saved recipe collection is preserved.", nameof(path));
        WriteAtomic(destination, new RecipeFile(ExportFormat, CurrentVersion, Snapshot(recipe)));
    }

    internal static UiSettings Snapshot(UiSettings settings)
    {
        ValidateSettings(settings);
        return settings with { Directories = settings.Directories.ToArray() };
    }

    internal static RecipeEntry Snapshot(RecipeEntry entry)
    {
        Validate(entry);
        return entry with { Settings = Snapshot(entry.Settings) };
    }

    internal static TrieRecipe Snapshot(TrieRecipe recipe)
    {
        Validate(recipe);
        return recipe with { Entries = recipe.Entries.Select(Snapshot).ToArray() };
    }

    internal static RecipeCollection Snapshot(RecipeCollection collection)
    {
        Validate(collection);
        return collection with { Recipes = collection.Recipes.Select(Snapshot).ToArray() };
    }

    private static RecipeCollection ReadCollection(string path)
    {
        var collection = Read<RecipeCollection>(path);
        Validate(collection);
        return Snapshot(collection);
    }

    private static T Read<T>(string path) where T : class
    {
        using var stream = File.OpenRead(path);
        if (stream.Length > MaximumFileBytes) throw new JsonException("The recipe file exceeds 16 MiB.");
        return JsonSerializer.Deserialize<T>(stream, JsonOptions)
            ?? throw new JsonException("The recipe file must contain an object.");
    }

    private static void WriteAtomic<T>(string path, T value)
    {
        byte[] bytes = JsonSerializer.SerializeToUtf8Bytes(value, JsonOptions);
        if (bytes.LongLength > MaximumFileBytes) throw new ArgumentException("The recipe file exceeds 16 MiB.");
        string directory = Path.GetDirectoryName(path)!;
        Directory.CreateDirectory(directory);
        string temporary = Path.Combine(directory, $".trie-recipes-{Guid.NewGuid():N}.tmp");
        try
        {
            File.WriteAllBytes(temporary, bytes);
            File.Move(temporary, path, overwrite: true);
        }
        finally { File.Delete(temporary); }
    }

    private static void Validate(RecipeCollection collection)
    {
        if (collection is null || collection.Version != CurrentVersion || collection.Recipes is null)
            throw new JsonException("The saved recipe collection must use version 1 and contain a Recipes array.");
        var ids = new HashSet<string>(StringComparer.Ordinal);
        foreach (var recipe in collection.Recipes)
        {
            Validate(recipe);
            if (!ids.Add(recipe.Id)) throw new JsonException("Recipe IDs must be unique in the collection.");
        }
    }

    private static void Validate(TrieRecipe recipe)
    {
        if (recipe is null || string.IsNullOrWhiteSpace(recipe.Id) || string.IsNullOrWhiteSpace(recipe.Name) || recipe.Entries is null)
            throw new JsonException("Each recipe needs an ID, a name and an Entries array.");
        var ids = new HashSet<string>(StringComparer.Ordinal);
        foreach (var entry in recipe.Entries)
        {
            Validate(entry);
            if (!ids.Add(entry.Id)) throw new JsonException("Model IDs must be unique within a recipe.");
        }
    }

    private static void Validate(RecipeEntry entry)
    {
        if (entry is null || string.IsNullOrWhiteSpace(entry.Id) || string.IsNullOrWhiteSpace(entry.Name))
            throw new JsonException("Each recipe model needs an ID and a name.");
        ValidateSettings(entry.Settings);
    }

    private static void ValidateSettings(UiSettings settings)
    {
        if (settings is null || settings.Directories is null || settings.Directories.Any(path => path is null) ||
            settings.Output is null || settings.MaximumBytes is null || settings.Unigrams is null ||
            settings.Bigrams is null || settings.Trigrams is null || settings.Language is null || settings.ProfileSizes is null)
            throw new JsonException("Each recipe model must contain a complete generation settings snapshot.");
    }
}
