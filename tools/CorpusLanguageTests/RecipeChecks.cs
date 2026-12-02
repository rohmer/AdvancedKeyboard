using System.Reflection;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using NgramTrie;
using NgramTrie.UI;

internal static class RecipeChecks
{
    private static void Check(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }

    private static void Reject<T>(Action action, string message) where T : Exception
    {
        try { action(); }
        catch (T) { return; }
        throw new InvalidOperationException(message);
    }

    private static UiSettings Settings(string input, string output, string cache, string budget = "4096") =>
        new([input], output, budget, "", "", "", 1, true, true, Language: "ru", Format: "radix",
            Smoothing: "counts", MemoryMiB: 32, RemoveOffensiveWords: false, CacheDirectory: cache);

    private static RecipeEntry Entry(string id, string input, string output, string cache, string budget = "4096", bool enabled = true) =>
        new(id, id, Settings(input, output, cache, budget), enabled);

    private static bool SameSettings(UiSettings first, UiSettings second) =>
        JsonSerializer.Serialize(first) == JsonSerializer.Serialize(second);

    private static IEnumerable<Control> Controls(Control parent)
    {
        foreach (Control child in parent.Controls)
        {
            yield return child;
            foreach (var descendant in Controls(child)) yield return descendant;
        }
    }

    private static T Named<T>(Control parent, string name) where T : Control =>
        Controls(parent).OfType<T>().Single(control => control.Name == name);

    private static object? Invoke(object target, string name, params object?[] arguments) =>
        target.GetType().GetMethod(name, BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic)!
            .Invoke(target, arguments);

    private static void Storage(string work)
    {
        string missing = Path.Combine(work, "uncreated", "recipes.json");
        var absent = new RecipeStore(missing);
        Check(absent.Load().Recipes.Length == 0 && !Directory.Exists(Path.GetDirectoryName(missing)),
            "Loading a missing recipe collection created directories");
        string path = Path.Combine(work, "recipes.json"), exported = Path.Combine(work, "bundle.json");
        var store = new RecipeStore(path);
        var settings = new UiSettings([Path.Combine(work, "one.txt"), Path.Combine(work, "two.txt")],
            Path.Combine(work, "large.ngtr"), "65536", "5000", "2000", "500", 3, false, true,
            Compact: true, Language: "fr", IncludeSubdirectories: false, Format: "compact", Smoothing: "counts",
            MemoryMiB: 256, ProfileSizes: "16384,32768", RemoveOffensiveWords: false,
            CacheDirectory: Path.Combine(work, "cache & café"));
        var recipe = new TrieRecipe("bundle", "French & Greek", [new("entry", "French 64 KiB", settings),
            new("disabled", "Draft", settings with { Output = Path.Combine(work, "draft.ngtr") }, false)], false);
        var collection = new RecipeCollection(1, [recipe], recipe.Id);
        var snapshot = RecipeStore.Snapshot(collection);
        settings.Directories[0] = Path.Combine(work, "changed-after-capture.txt");
        Check(snapshot.Recipes[0].Entries[0].Settings.Directories[0] != settings.Directories[0],
            "Recipe snapshots share the mutable editor corpus array");
        store.Save(snapshot);
        var loaded = store.Load();
        Check(loaded.Version == 1 && loaded.SelectedRecipeId == recipe.Id && loaded.Recipes[0].Name == recipe.Name &&
            !loaded.Recipes[0].ContinueOnError && !loaded.Recipes[0].Entries[1].Enabled &&
            SameSettings(loaded.Recipes[0].Entries[0].Settings, snapshot.Recipes[0].Entries[0].Settings),
            "Recipe storage lost settings, ordering, names, enable state or the selected recipe");
        store.Export(exported, loaded.Recipes[0]);
        var imported = store.Import(exported);
        Check(imported.Id == loaded.Recipes[0].Id && imported.Entries.Length == 2 &&
            SameSettings(imported.Entries[0].Settings, loaded.Recipes[0].Entries[0].Settings),
            "Export/import changed a complete recipe settings snapshot");
        imported.Entries[0].Settings.Directories[0] = "modified imported copy";
        Check(store.Load().Recipes[0].Entries[0].Settings.Directories[0] != "modified imported copy",
            "Editing imported settings changed stored recipes");
        byte[] original = File.ReadAllBytes(path);
        Reject<ArgumentException>(() => store.Export(path, recipe), "Export replaced the saved recipe collection");
        Check(File.ReadAllBytes(path).SequenceEqual(original), "Rejected export altered saved recipes");
        Reject<JsonException>(() => store.Save(loaded with { Recipes = [loaded.Recipes[0], loaded.Recipes[0]] }),
            "Duplicate recipe IDs were accepted");
        Reject<JsonException>(() => store.Save(loaded with { Recipes = [loaded.Recipes[0] with
            { Entries = [loaded.Recipes[0].Entries[0], loaded.Recipes[0].Entries[0]] }] }),
            "Duplicate model IDs were accepted");
        Reject<JsonException>(() => store.Save(loaded with { Version = 999 }), "Unsupported local recipe schema was accepted");
        Check(File.ReadAllBytes(path).SequenceEqual(original), "Invalid recipe definitions replaced the good collection");
        JsonObject exportDocument = JsonNode.Parse(File.ReadAllText(exported))!.AsObject();
        exportDocument["Version"] = 999;
        File.WriteAllText(exported, exportDocument.ToJsonString());
        Reject<JsonException>(() => store.Import(exported), "Unsupported exported recipe schema was accepted");
        File.WriteAllText(path, "{ damaged user recipes");
        byte[] damaged = File.ReadAllBytes(path);
        Reject<JsonException>(() => store.Load(), "Corrupt local recipes silently became an empty list");
        Reject<JsonException>(() => store.Save(loaded), "Saving replaced a corrupt user's recipe collection");
        Check(File.ReadAllBytes(path).SequenceEqual(damaged) && !Directory.EnumerateFiles(work, ".trie-recipes-*.tmp").Any(),
            "Failed recipe operations changed user data or left temporary files");
        Console.WriteLine("Recipe definitions: complete settings round trip, deep snapshots, import/export and corrupt/future schema preservation passed");
    }

    private static void Plans(string work)
    {
        string input = Path.Combine(work, "input.txt"), cache = Path.Combine(work, "plan-cache");
        File.WriteAllText(input, "alpha beta gamma.\n", new UTF8Encoding(false));
        var first = Entry("first", input, Path.Combine(work, "first.ngtr"), cache);
        var second = Entry("second", input, Path.Combine(work, "second.ngtr"), cache, "2048");
        var recipe = new TrieRecipe("plans", "Plans", [first, second]);
        var plan = GenerationPlanBuilder.BuildRecipe(recipe);
        Check(plan.Items.Length == 2 && plan.Plans.Length == 2 && plan.Plans.SelectMany(value => value.OutputFiles).Distinct(StringComparer.OrdinalIgnoreCase).Count() == 4,
            "Recipe planning lost a primary model or radix index");
        foreach (var value in plan.Plans)
        {
            int flag = Array.IndexOf(value.Arguments, "--cache-dir");
            Check(flag >= 0 && value.Arguments[flag + 1] == cache && Array.IndexOf(value.Arguments, "--") >= 0,
                "Per-model generation plans lost cache or literal corpus arguments");
        }
        var disabled = Entry("draft", Path.Combine(work, "not-collected-yet.txt"), "", cache, enabled: false);
        var withDraft = GenerationPlanBuilder.BuildRecipe(recipe with { Entries = [first, disabled, second] });
        Check(withDraft.Items.Length == 3 && withDraft.Plans.Length == 2,
            "A disabled draft was validated or lost from recipe run results");
        Reject<ArgumentException>(() => GenerationPlanBuilder.BuildRecipe(recipe with
            { Entries = [first, second with { Settings = second.Settings with { Output = first.Settings.Output } }] }),
            "Two models were allowed to overwrite the same output");
        var profiled = first with { Settings = first.Settings with { ProfileSizes = "2048" } };
        Reject<ArgumentException>(() => GenerationPlanBuilder.BuildRecipe(recipe with
            { Entries = [profiled, second with { Settings = second.Settings with { Output = Path.Combine(work, "first-2048.ngtr") } }] }),
            "An additional size profile was allowed to overwrite another recipe model");
        File.WriteAllText(first.Settings.Output, "Existing model must survive failed preflight.");
        Reject<ArgumentException>(() => GenerationPlanBuilder.BuildRecipe(recipe with
            { Entries = [first, second with { Settings = second.Settings with { Directories = [Path.Combine(work, "missing.txt")] } }] }),
            "Missing later corpus was not rejected during batch preflight");
        Check(File.ReadAllText(first.Settings.Output) == "Existing model must survive failed preflight." &&
            !File.Exists(second.Settings.Output) && !Directory.Exists(cache),
            "Preflight failure wrote output files or created a cache");
        string otherCorpus = Path.Combine(work, "other-corpus.txt");
        File.WriteAllText(otherCorpus, "Existing corpus must survive.\n");
        Reject<ArgumentException>(() => GenerationPlanBuilder.BuildRecipe(recipe with { Entries = [first with
            { Settings = first.Settings with { Output = otherCorpus } }, second with
            { Settings = second.Settings with { Directories = [otherCorpus] } }] }),
            "One model could overwrite another model's source corpus");
        Check(File.ReadAllText(otherCorpus) == "Existing corpus must survive.\n", "Cross-model source validation changed the corpus");
        Console.WriteLine("Recipe preflight: distinct model/index/profile outputs, disabled drafts and no-write collision/input rejection passed");
    }

    private static void Forms(string work)
    {
        string path = Path.Combine(work, "ui-recipes.json");
        var recipes = new RecipeStore(path);
        var ui = new UiSettingsStore(Path.Combine(work, "ui-settings.json"));
        string input = Path.Combine(work, "ui-input.txt"), cache = Path.Combine(work, "ui-cache");
        File.WriteAllText(input, "alpha beta gamma.\n");
        using (var blank = new GeneratorForm(ui, recipes))
            Check(!File.Exists(path), "Opening the recipe editor created or rewrote preferences");
        using (var form = new GeneratorForm(ui, recipes))
        {
            Check((bool)Invoke(form, "CreateRecipe", "Language sizes")!, "Could not create a saved recipe");
            var firstSettings = Settings(input, Path.Combine(work, "ui-first.ngtr"), cache);
            Invoke(form, "ApplySettings", firstSettings);
            Invoke(form, "AddCurrentRecipeEntry");
            var secondSettings = Settings(input, Path.Combine(work, "ui-second.ngtr"), cache, "2048");
            Invoke(form, "ApplySettings", secondSettings);
            Invoke(form, "AddCurrentRecipeEntry");
            var saved = recipes.Load();
            Check(saved.Recipes.Length == 1 && saved.Recipes[0].Entries.Length == 2 && saved.SelectedRecipeId == saved.Recipes[0].Id,
                "Recipe editor did not save added models and selected recipe");
            var grid = Named<DataGridView>(form, "recipeEntries");
            Check(grid.Rows.Count == 2, "Recipe models did not appear in the grid");
            grid.CurrentCell = grid.Rows[0].Cells["modelName"];
            Invoke(form, "ApplySettings", firstSettings with { MaximumBytes = "8192", Workers = 2 });
            Invoke(form, "UpdateCurrentRecipeEntry");
            saved = recipes.Load();
            Check(saved.Recipes[0].Entries[0].Settings.MaximumBytes == "8192" && saved.Recipes[0].Entries[0].Settings.Workers == 2,
                "Updating from model settings did not update the selected saved entry");
            Invoke(form, "EditCurrentRecipeEntry");
            var restored = (UiSettings)Invoke(form, "CaptureSettings")!;
            Check(restored.MaximumBytes == "8192" && restored.Output == firstSettings.Output,
                "Editing a recipe entry did not restore its model settings");
            string firstId = saved.Recipes[0].Entries[0].Id;
            Invoke(form, "MoveRecipeEntry", 1);
            Check(recipes.Load().Recipes[0].Entries[1].Id == firstId, "Reordering models was not saved");
            Invoke(form, "DuplicateRecipeEntry");
            saved = recipes.Load();
            Check(saved.Recipes[0].Entries.Length == 3 && saved.Recipes[0].Entries.Select(value => value.Id).Distinct().Count() == 3 &&
                saved.Recipes[0].Entries.Select(value => value.Settings.Output).Distinct(StringComparer.OrdinalIgnoreCase).Count() == 3,
                "Duplicating a model lost its identity or reused an output path");
            string duplicateId = saved.Recipes[0].Entries.Single(value => value.Id != firstId && value.Id != saved.Recipes[0].Entries[0].Id).Id;
            Invoke(form, "RemoveRecipeEntry", duplicateId);
            Check(recipes.Load().Recipes[0].Entries.Length == 2, "Removing a recipe model was not saved");
            var run = Named<Button>(form, "runRecipe");
            var runningField = typeof(GeneratorForm).GetField("current", BindingFlags.Instance | BindingFlags.NonPublic)!;
            using var cancellation = new CancellationTokenSource();
            try
            {
                runningField.SetValue(form, cancellation);
                Invoke(form, "SetRecipeRunning", true);
                Check(grid.ReadOnly && !run.Enabled && !Named<Button>(form, "addRecipeEntry").Enabled &&
                    !Named<Button>(form, "importRecipe").Enabled,
                    "Running a recipe left its definitions editable");
            }
            finally
            {
                runningField.SetValue(form, null);
                Invoke(form, "SetRecipeRunning", false);
            }
            Check(!grid.ReadOnly && run.Enabled && Named<Button>(form, "addRecipeEntry").Enabled,
                "Completing a recipe did not restore its editor controls");
        }
        byte[] persisted = File.ReadAllBytes(path);
        using (var reopened = new GeneratorForm(ui, recipes))
            Check(Named<DataGridView>(reopened, "recipeEntries").Rows.Count == 2,
                "Closing and reopening the recipe editor lost saved models");
        Check(File.ReadAllBytes(path).SequenceEqual(persisted), "Loading the saved recipe rewrote its file");
        Console.WriteLine("Recipe UI: create/add/update/edit/reorder/duplicate/remove, persistence and running-state controls passed");
    }

    private static void ProtectedSettings(string work)
    {
        string directory = Path.Combine(work, "p");
        Directory.CreateDirectory(directory);
        string input = Path.Combine(directory, "c.txt"), cache = Path.Combine(directory, "cache");
        File.WriteAllText(input, "alpha beta gamma.\n", new UTF8Encoding(false));
        var ui = new UiSettingsStore(Path.Combine(directory, "ui.json"));
        var recipes = new RecipeStore(Path.Combine(directory, "recipes.json"));
        var safe = Settings(input, Path.Combine(directory, "safe.ngtr"), cache);
        ui.Save(safe);
        recipes.Save(new(1, [new("saved", "Saved definitions", [new("safe", "Safe model", safe)])], "saved"));
        var original = new[] { ui.SettingsFilePath, recipes.FilePath }
            .ToDictionary(path => path, File.ReadAllBytes);
        using var form = new GeneratorForm(ui, recipes);
        int publications = 0, updates = 0;
        form.TrieCreated += (_, _) => publications++;
        var status = (TextBox)typeof(GeneratorForm).GetField("status", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(form)!;
        foreach (string target in original.Keys)
        {
            var recipe = new TrieRecipe("protected", "Protect preferences",
                [new("attack", "Reserved output", safe with { Output = target })]);
            var run = (Task)Invoke(form, "RunRecipeAsync", recipe,
                new Action<RecipeBatchProgress>(_ => updates++))!;
            Check(run.IsCompletedSuccessfully && !form.IsRunning && publications == 0 && updates == 0,
                "A recipe targeting saved preferences reached generation or progress callbacks");
            Check(status.Text.Contains("saved settings", StringComparison.OrdinalIgnoreCase) &&
                status.Text.Contains("recipe definitions", StringComparison.OrdinalIgnoreCase),
                "Reserved output protection did not explain the preflight refusal");
            foreach (var file in original)
                Check(File.ReadAllBytes(file.Key).SequenceEqual(file.Value),
                    "Rejected recipe overwrote saved UI settings or recipe definitions");
            Check(!File.Exists(Path.ChangeExtension(target, ".ngix")) && !Directory.Exists(cache) && !File.Exists(safe.Output),
                "Reserved output preflight created generated files or cache folders");
        }
        Console.WriteLine("Recipe UI preflight protects UI-settings and recipe JSON before confirmation or generation");
    }

    private static async Task Runner(string work)
    {
        string input = Path.Combine(work, "fake.txt"), cache = Path.Combine(work, "fake-cache");
        var a = Entry("a", input, "a.ngtr", cache);
        var disabled = Entry("disabled", input, "unused.ngtr", cache, enabled: false);
        var b = Entry("b", input, "b.ngtr", cache);
        var argumentsA = new[] { "a" }; var argumentsB = new[] { "b" };
        RecipeRunItem[] items = [new(a, argumentsA), new(disabled, []), new(b, argumentsB)];
        var updates = new List<RecipeBatchProgress>();
        var calls = new List<string>();
        int active = 0, maximum = 0;
        var result = await RecipeBatch.RunAsync(items, async (arguments, report, token, completed) =>
        {
            int count = Interlocked.Increment(ref active); maximum = Math.Max(maximum, count);
            try
            {
                calls.Add(arguments[0]);
                if (arguments[0] == "a") { argumentsB[0] = "mutated"; b.Settings.Directories[0] = "mutated"; }
                report?.Invoke(new("Reading", 40));
                await Task.Delay(5, token);
                report?.Invoke(new("Delayed older update", 20));
                completed?.Invoke(new(1, arguments[0] == "b", 10, 20, 12, []));
                return new GenerationResult(4, 3, 2, 128);
            }
            finally { Interlocked.Decrement(ref active); }
        }, updates.Add);
        Check(maximum == 1 && calls.SequenceEqual(new[] { "a", "b" }), "Recipe models overlapped or editor mutations altered pending arguments");
        Check(result.Entries.Select(value => value.Status).SequenceEqual(new[] { RecipeEntryStatus.Succeeded, RecipeEntryStatus.Skipped, RecipeEntryStatus.Succeeded }) &&
            result.Entries[2].Entry.Settings.Directories[0] != "mutated" && result.Entries[2].Metrics!.TrainingCacheHit,
            "Runner lost enabled state, settings snapshot, result metrics or ordering");
        Check(updates.Count > 0 && updates[^1].TotalPercent == 100 && updates.Select(value => value.TotalPercent).SequenceEqual(updates.Select(value => value.TotalPercent).Order()),
            "Aggregate progress regressed or failed to reach completion");

        RecipeRunItem[] errors = [new(a, ["fail"]), new(b, ["ok"])];
        Task<GenerationResult> FailFirst(string[] args, Action<GenerationProgress>? report, CancellationToken token, Action<GenerationBackend.Metrics>? completed) =>
            args[0] == "fail" ? Task.FromException<GenerationResult>(new IOException("Intentional entry failure")) : Task.FromResult(new GenerationResult(1, 0, 0, 64));
        var continued = await RecipeBatch.RunAsync(errors, FailFirst);
        Check(continued.Entries[0].Status == RecipeEntryStatus.Failed && continued.Entries[0].Error == "Intentional entry failure" &&
            continued.Entries[1].Status == RecipeEntryStatus.Succeeded && !continued.StoppedOnError,
            "Continue-after-error lost the failure or skipped the next model");
        var stopped = await RecipeBatch.RunAsync(errors, FailFirst, continueOnError: false);
        Check(stopped.StoppedOnError && !stopped.Cancelled && stopped.Entries[1].Status == RecipeEntryStatus.Skipped,
            "Stop-after-error started a remaining model");
        using var cancellation = new CancellationTokenSource();
        int cancelledCalls = 0;
        var cancelled = await RecipeBatch.RunAsync(errors, (args, report, token, completed) =>
        {
            cancelledCalls++; cancellation.Cancel(); token.ThrowIfCancellationRequested();
            return Task.FromResult(new GenerationResult(1, 0, 0, 64));
        }, cancellation: cancellation.Token);
        Check(cancelled.Cancelled && cancelledCalls == 1 && cancelled.Entries[0].Status == RecipeEntryStatus.Cancelled &&
            cancelled.Entries[1].Status == RecipeEntryStatus.Skipped, "Stop did not cancel the active model and prevent remaining work");
        using var late = new CancellationTokenSource();
        var lateResult = await RecipeBatch.RunAsync(errors, (args, report, token, completed) =>
        {
            late.Cancel(); return Task.FromResult(new GenerationResult(1, 0, 0, 64));
        }, cancellation: late.Token);
        Check(lateResult.Entries[0].Status == RecipeEntryStatus.Succeeded && lateResult.Entries[1].Status == RecipeEntryStatus.Skipped,
            "A late Stop discarded an already completed output or started another model");
        Console.WriteLine("Recipe batch: sequential execution, snapshots, monotonic progress, failure policy, cancellation and late-success checks passed");
    }

    private static async Task Native(string work, string native)
    {
        string directory = Path.Combine(work, "n"); Directory.CreateDirectory(directory);
        string input = Path.Combine(directory, "c.txt"), cache = Path.Combine(directory, "c");
        File.WriteAllText(input, "alpha beta gamma delta. beta gamma delta alpha. gamma delta alpha beta.\n", new UTF8Encoding(false));
        var recipe = new TrieRecipe("native", "Two sizes", [Entry("large", input, Path.Combine(directory, "a.ngtr"), cache),
            Entry("small", input, Path.Combine(directory, "b.ngtr"), cache, "2048")]);
        string? previous = Environment.GetEnvironmentVariable("UICREATOR_MODELGEN");
        try
        {
            Environment.SetEnvironmentVariable("UICREATOR_MODELGEN", Path.GetFullPath(native));
            var plan = GenerationPlanBuilder.BuildRecipe(recipe);
            var result = await RecipeBatch.RunAsync(plan.Items);
            Check(result.Entries.All(value => value.Status == RecipeEntryStatus.Succeeded) && result.Entries[0].Metrics is { TrainingCacheHit: false } &&
                result.Entries[1].Metrics is { TrainingCacheHit: true }, "Real native batch failed to generate both models and reuse training counts");
            Check(Directory.EnumerateFiles(cache, "*.counts").Any(), "Recipe generation did not use its selected permanent cache");
            var control = GenerationPlanBuilder.Build(recipe.Entries[1].Settings with { Output = Path.Combine(directory, "control.ngtr"), Cache = false });
            await GenerationBackend.GenerateAsync(control.Arguments, null, CancellationToken.None);
            foreach (string extension in new[] { ".ngtr", ".ngix" })
                Check(File.ReadAllBytes(Path.ChangeExtension(recipe.Entries[1].Settings.Output, extension)).SequenceEqual(
                    File.ReadAllBytes(Path.ChangeExtension(control.Settings.Output, extension))),
                    "Recipe batch changed generated " + extension + " bytes compared with a fresh standalone run");
            Console.WriteLine("Real native recipe: two independent model settings/outputs, shared cache reuse and exact standalone NGTR/NGIX parity passed");
        }
        finally { Environment.SetEnvironmentVariable("UICREATOR_MODELGEN", previous); }
    }

    internal static async Task Run(string root, string work, string? native)
    {
        string directory = Path.Combine(work, "r"); Directory.CreateDirectory(directory);
        Storage(directory); Plans(directory); Forms(directory); ProtectedSettings(directory);
        await Runner(directory);
        if (native is not null) await Native(directory, native);
    }
}
