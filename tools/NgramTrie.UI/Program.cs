using System.Diagnostics;
using System.Globalization;
using System.Text.Json;

namespace NgramTrie.UI;

internal static class Program
{
    [STAThread]
    private static void Main()
    {
        ApplicationConfiguration.Initialize();
        Application.Run(new GeneratorForm());
    }
}

internal sealed partial class GeneratorForm : Form
{
    private sealed record LanguageOption(string Code, string Label)
    {
        public override string ToString() => Label;
    }

    private static readonly LanguageOption[] Languages =
        [new("en", "English"), new("es", "Spanish"), new("pt", "Portuguese"), new("fr", "French"), new("de", "German"), new("el", "Greek"),
         new("ar", "Arabic"), new("hi", "Hindi"), new("zh", "Mandarin Chinese"), new("bn", "Bengali"),
         new("id", "Indonesian"), new("ur", "Urdu"), new("ru", "Russian")];
    private readonly TextBox directories = new()
    {
        Multiline = true, AcceptsReturn = true, WordWrap = false, ScrollBars = ScrollBars.Vertical,
        MinimumSize = new Size(0, 140), Dock = DockStyle.Fill, PlaceholderText = @"D:\Corpus\foxnews",
    };
    private readonly CheckBox includeSubdirectories = new() { Checked = true, Text = "Include subdirectories", AutoSize = true };
    private readonly CheckBox removeOffensiveWords = new() { Checked = true, Text = "Remove offensive words", AutoSize = true };
    private readonly TextBox output = new() { Dock = DockStyle.Fill };
    private readonly ComboBox language = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 150 };
    private readonly TextBox bytes = new() { Text = "262144", PlaceholderText = "Unlimited" };
    private readonly TextBox unigrams = new() { PlaceholderText = "Automatic" };
    private readonly TextBox bigrams = new() { PlaceholderText = "Automatic" };
    private readonly TextBox trigrams = new() { PlaceholderText = "Automatic" };
    private readonly NumericUpDown workers = new() { Minimum = 1, Maximum = 1024, Value = Math.Min(Environment.ProcessorCount, 1024) };
    private readonly CheckBox useCache = new() { Name = "reuseCache", Checked = true, Text = "Reuse saved counts", AutoSize = true };
    private readonly TextBox cacheDirectory = new() { Name = "cacheDirectory", AccessibleName = "Cache folder", Dock = DockStyle.Fill };
    private readonly Button browseCacheDirectory = new() { Name = "browseCacheDirectory", Text = "Browse…", AutoSize = true };
    private readonly CheckBox lowMemory = new() { Checked = true, Text = "Keep counts on disk", AutoSize = true };
    private readonly ComboBox format = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 240 };
    private readonly ComboBox smoothing = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 220 };
    private readonly NumericUpDown memory = new() { Minimum = 16, Maximum = 65536, Value = 512, Width = 120 };
    private readonly TextBox profiles = new() { Dock = DockStyle.Fill, PlaceholderText = "16384, 262144 (optional)" };
    private readonly Button add = new() { Text = "Add folder…", AutoSize = true };
    private readonly Button browse = new() { Text = "Browse…", AutoSize = true };
    private readonly Button generate = new() { Text = "Generate trie", AutoSize = true };
    private readonly Button stop = new() { Text = "Stop", AutoSize = true, Enabled = false };
    private readonly ProgressBar bar = new() { Dock = DockStyle.Fill };
    private readonly Label timing = new() { Dock = DockStyle.Fill, AutoSize = true, Text = "Ready" };
    private readonly Label backend = new() { Dock = DockStyle.Fill, AutoSize = true };
    private readonly TextBox status = new()
    {
        Dock = DockStyle.Fill, Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical,
        BorderStyle = BorderStyle.None, BackColor = SystemColors.Control, TabStop = false,
    };
    private readonly Stopwatch clock = new();
    private readonly System.Windows.Forms.Timer timer = new() { Interval = 1000 };
    private GenerationProgress progress = new("Ready", 0);
    private CancellationTokenSource? current;
    private readonly UiSettingsStore settings;
    private readonly RecipeStore recipeStore;
    private readonly TabControl generationTabs = new() { Name = "generatorTabs", Dock = DockStyle.Fill };
    private readonly TabPage modelSettingsPage = new("Model settings") { Name = "modelSettings" };
    private readonly TabPage recipesPage = new("Recipes") { Name = "recipes" };

    internal bool IsRunning => current is not null;
    internal event Action<string, string>? TrieCreated;

    internal void CancelWork() => current?.Cancel();

    internal bool UseCorpora(IEnumerable<string> files, string languageCode)
    {
        var selectedLanguage = Languages.FirstOrDefault(option => option.Code == languageCode);
        if (IsRunning || selectedLanguage is null) return false;
        directories.Lines = files.Select(Path.GetFullPath)
            .Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
        language.SelectedItem = selectedLanguage;
        return true;
    }

    public GeneratorForm() : this(new UiSettingsStore()) { }

    internal GeneratorForm(UiSettingsStore settings, RecipeStore? recipeStore = null)
    {
        this.settings = settings;
        this.recipeStore = recipeStore ?? new RecipeStore(Path.Combine(settings.SettingsDirectory, "recipes.json"));
        Text = "NGramTrie Generator";
        ClientSize = new Size(900, 740);
        MinimumSize = new Size(700, 570);
        StartPosition = FormStartPosition.CenterScreen;
        AutoScaleMode = AutoScaleMode.Font;
        output.Text = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), "model.ngtr");
        cacheDirectory.Text = UiSettingsStore.DefaultCacheDirectory;
        language.Items.AddRange(Languages);
        language.SelectedItem = Languages[0];
        format.Items.AddRange(["Compressed radix (NGTR v4)", "Compact (NGTR v3)", "Legacy (NGTR v2)"]);
        smoothing.Items.AddRange(["Modified Kneser-Ney", "Counts"]);
        format.SelectedIndex = 0; smoothing.SelectedIndex = 1;
        format.SelectedIndexChanged += (_, _) => UpdateFormat(selectDefault: true);

        var shell = new TableLayoutPanel { Dock = DockStyle.Fill, Padding = new(20), ColumnCount = 1, RowCount = 2 };
        shell.RowStyles.Add(new(SizeType.Percent, 100)); shell.RowStyles.Add(new(SizeType.AutoSize));
        var settingsPanel = new Panel { Dock = DockStyle.Fill, AutoScroll = true };
        var layout = new TableLayoutPanel { Dock = DockStyle.Top, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, ColumnCount = 3, Padding = new(0, 0, 16, 8) };
        layout.ColumnStyles.Add(new(SizeType.AutoSize));
        layout.ColumnStyles.Add(new(SizeType.Percent, 100));
        layout.ColumnStyles.Add(new(SizeType.AutoSize));
        settingsPanel.Controls.Add(layout);
        modelSettingsPage.Controls.Add(settingsPanel);
        generationTabs.TabPages.AddRange([modelSettingsPage, recipesPage]);
        shell.Controls.Add(generationTabs, 0, 0);
        var footer = new TableLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, ColumnCount = 3 };
        footer.ColumnStyles.Add(new(SizeType.Percent, 100)); footer.ColumnStyles.Add(new(SizeType.AutoSize)); footer.ColumnStyles.Add(new(SizeType.AutoSize));
        shell.Controls.Add(footer, 0, 1); Controls.Add(shell);

        AddRow("Corpus files or folders (one per line)", directories, 0, add);
        AddRow("Corpus search", includeSubdirectories, 1);
        AddRow("Trie output file", output, 2, browse);
        var languageNotice = new Label { AutoSize = true, MaximumSize = new Size(420, 0), Margin = new Padding(3, 6, 3, 0) };
        var languageControls = new FlowLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, WrapContents = true };
        languageControls.Controls.AddRange([language, languageNotice]);
        void DescribeLanguage() => languageNotice.Text = SelectedLanguage is "ar" or "hi" or "zh" or "bn" or "id" or "ur" or "ru"
            ? SelectedLanguage == "zh" ? "NFC Han character n-grams; no bundled vocabulary filter." : "NFC Unicode words and combining marks; no bundled vocabulary filter."
            : "Uses this language's bundled vocabulary filter.";
        language.SelectedIndexChanged += (_, _) => DescribeLanguage(); DescribeLanguage();
        AddRow("Corpus language", languageControls, 3);
        AddRow("Language filtering", removeOffensiveWords, 4);
        AddRow("Worker threads", workers, 5);
        AddRow("RAM budget (MiB)", memory, 6);
        AddRow("Model format", format, 7);
        AddRow("Prediction scoring", smoothing, 8);
        AddRow("Model size budget (bytes)", bytes, 9);
        AddRow("Additional sizes (bytes)", profiles, 10);

        var limits = new FlowLayoutPanel { AutoSize = true, Dock = DockStyle.Fill };
        limits.Controls.AddRange([new Label { Text = "Unigrams", AutoSize = true }, unigrams,
            new Label { Text = "Bigrams", AutoSize = true }, bigrams, new Label { Text = "Trigrams", AutoSize = true }, trigrams]);
        AddRow("N-gram counts", limits, 11);
        useCache.Text = "Reuse counts and trained models";
        AddRow("Cache", useCache, 12);
        AddRow("Cache folder", cacheDirectory, 13, browseCacheDirectory);
        AddRow("Low-memory mode", lowMemory, 14);

        backend.Text = GenerationBackend.Describe();
        backend.MaximumSize = new Size(550, 0);
        AddRow("Generation engine", backend, 15);
        AddRow("Size budgets", new Label { AutoSize = true, MaximumSize = new Size(550, 0),
            Text = "Radix budgets include the lookup index. Compatibility formats keep their original trie-only budget. Additional sizes reuse the same training run." }, 16);
        AddRow("Scoring choices", new Label { AutoSize = true, MaximumSize = new Size(550, 0),
            Text = "Counts is the default. Modified Kneser-Ney can improve next-word context, but costs model space and training time. Benchmark your language and size profile." }, 17);
        var actions = new FlowLayoutPanel { AutoSize = true, Dock = DockStyle.Fill };
        actions.Controls.AddRange([generate, stop]);
        AddWide(actions, 0, SizeType.AutoSize);
        AddWide(bar, 1, SizeType.AutoSize);
        AddWide(timing, 2, SizeType.AutoSize);
        status.MinimumSize = new Size(0, 75);
        AddWide(status, 3, SizeType.AutoSize);

        add.Click += (_, _) => AddFolder();
        browse.Click += (_, _) => ChooseOutput();
        browseCacheDirectory.Click += (_, _) => ChooseCacheDirectory();
        cacheDirectory.Validated += (_, _) => SaveSettings();
        useCache.CheckedChanged += (_, _) => UpdateCacheControls();
        generate.Click += Generate;
        stop.Click += (_, _) => { stop.Enabled = false; current?.Cancel(); };
        timer.Tick += (_, _) => UpdateProgress();
        FormClosing += (_, e) =>
        {
            if (current is null) { SaveSettings(); return; }
            e.Cancel = true;
            current.Cancel();
        };
        FormClosed += (_, _) => timer.Dispose();
        AcceptButton = generate;
        LoadSettings();
        InitializeRecipes(recipesPage);
        generationTabs.SelectedIndexChanged += (_, _) =>
        {
            generate.Visible = generationTabs.SelectedTab == modelSettingsPage;
            AcceptButton = generate.Visible ? generate : null;
        };
        UpdateCacheControls();

        void AddRow(string label, Control field, int row, Control? button = null)
        {
            layout.RowStyles.Add(new(SizeType.AutoSize));
            layout.Controls.Add(new Label { Text = label, AutoSize = true, Anchor = AnchorStyles.Left }, 0, row);
            layout.Controls.Add(field, 1, row);
            if (button is not null) layout.Controls.Add(button, 2, row);
        }

        void AddWide(Control control, int row, SizeType size)
        {
            footer.RowStyles.Add(new(size, size == SizeType.Percent ? 100 : 0));
            footer.Controls.Add(control, 0, row);
            footer.SetColumnSpan(control, 3);
        }
    }

    private void AddFolder()
    {
        using var dialog = new FolderBrowserDialog { Description = "Add a corpus folder", UseDescriptionForTitle = true };
        if (dialog.ShowDialog(this) != DialogResult.OK) return;
        var lines = directories.Lines.Where(line => !string.IsNullOrWhiteSpace(line)).ToList();
        if (lines.Contains(dialog.SelectedPath, StringComparer.OrdinalIgnoreCase)) return;
        lines.Add(dialog.SelectedPath);
        directories.Lines = [.. lines];
    }

    private void ChooseOutput()
    {
        using var dialog = new SaveFileDialog { Filter = "N-gram trie (*.ngtr)|*.ngtr", FileName = output.Text, OverwritePrompt = false };
        if (dialog.ShowDialog(this) == DialogResult.OK) output.Text = dialog.FileName;
    }

    private void ChooseCacheDirectory()
    {
        using var dialog = new FolderBrowserDialog
        {
            Description = "Choose a folder for saved n-gram counts and trained models",
            UseDescriptionForTitle = true,
            SelectedPath = Directory.Exists(cacheDirectory.Text) ? cacheDirectory.Text :
                Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
        };
        if (dialog.ShowDialog(this) != DialogResult.OK) return;
        cacheDirectory.Text = dialog.SelectedPath;
        SaveSettings();
    }

    internal string[] BuildCacheArguments()
    {
        if (!useCache.Checked) return ["--no-cache"];
        string path = UiSettingsStore.ResolveCacheDirectory(cacheDirectory.Text);
        if (File.Exists(path)) throw new ArgumentException("The cache folder names an existing file.");
        cacheDirectory.Text = path;
        return ["--cache-dir", path];
    }

    private void ShowModelSettings() => generationTabs.SelectedTab = modelSettingsPage;

    private bool ConfirmOutputs(IEnumerable<string> paths)
    {
        var existing = paths.Distinct(OperatingSystem.IsWindows() ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal)
            .Where(File.Exists).ToArray();
        if (existing.Length == 0) return true;
        string listing = string.Join(Environment.NewLine, existing.Take(20));
        if (existing.Length > 20) listing += $"{Environment.NewLine}…and {existing.Length - 20:N0} more files.";
        return MessageBox.Show(this, "Replace these existing model files?" + Environment.NewLine + listing,
            Text, MessageBoxButtons.YesNo, MessageBoxIcon.Question) == DialogResult.Yes;
    }

    private async void Generate(object? sender, EventArgs e)
    {
        if (IsRunning) return;
        GenerationPlan plan;
        try { plan = GenerationPlanBuilder.Build(CaptureSettings()); ValidateSettingsOutputs([plan]); }
        catch (Exception error) when (error is ArgumentException or NotSupportedException or IOException or UnauthorizedAccessException)
        { status.Text = error.Message; return; }
        if (!ConfirmOutputs(plan.OutputFiles)) return;
        output.Text = plan.Settings.Output;
        if (plan.Settings.Cache) cacheDirectory.Text = plan.Settings.CacheDirectory;
        using var cancellation = new CancellationTokenSource();
        BeginGeneration(cancellation, "Finding corpus files");
        SaveSettings();
        var updates = new Progress<GenerationProgress>(update =>
        {
            if (current != cancellation) return;
            progress = update; UpdateProgress();
        });
        try
        {
            GenerationBackend.Metrics? details = null;
            var result = await GenerationBackend.GenerateAsync(plan.Arguments, ((IProgress<GenerationProgress>)updates).Report,
                cancellation.Token, value => details = value);
            progress = new("Complete", 100); UpdateProgress();
            status.Text = $"Saved {result.TrieBytes:N0} bytes to {plan.Settings.Output}{Environment.NewLine}" +
                $"{result.Unigrams:N0} unigrams · {result.Bigrams:N0} bigrams · {result.Trigrams:N0} trigrams";
            if (details is not null)
            {
                status.AppendText($"{Environment.NewLine}Lookup index: {details.IndexBytes:N0} bytes · Model + index: {result.TrieBytes + details.IndexBytes:N0} bytes");
                if (details.EffectiveWorkers > 0) status.AppendText($" · Workers used: {details.EffectiveWorkers}");
                if (details.TrainingCacheHit) status.AppendText(" · Reused trained model");
                if (details.ProfilePaths.Count > 0) status.AppendText($"{Environment.NewLine}Created {details.ProfilePaths.Count:N0} model files from the same training run.");
            }
            TrieCreated?.Invoke(plan.Settings.Output, plan.Settings.Language);
        }
        catch (OperationCanceledException) when (cancellation.IsCancellationRequested) { status.Text = "Generation stopped."; }
        catch (Exception error) { status.Text = ErrorMessage(error); }
        finally { EndGeneration(); }
    }

    private async Task RunRecipeAsync(TrieRecipe recipe, Action<RecipeBatchProgress>? report)
    {
        if (IsRunning) return;
        RecipePlan plan;
        try { plan = GenerationPlanBuilder.BuildRecipe(recipe); ValidateSettingsOutputs(plan.Plans); }
        catch (Exception error) when (error is ArgumentException or NotSupportedException or IOException or UnauthorizedAccessException or JsonException)
        { status.Text = error.Message; return; }
        if (!ConfirmOutputs(plan.Plans.SelectMany(item => item.OutputFiles))) return;
        using var cancellation = new CancellationTokenSource();
        BeginGeneration(cancellation, $"Starting recipe · {recipe.Name}");
        status.Text = $"Running recipe '{recipe.Name}' · {plan.Plans.Length:N0} models";
        SaveSettings();
        var updates = new Progress<RecipeBatchProgress>(update =>
        {
            if (current != cancellation) return;
            progress = new($"Model {update.Index}/{update.Total} · {update.Entry.Name} · {update.Stage}", update.TotalPercent);
            UpdateProgress(); report?.Invoke(update);
        });
        try
        {
            var result = await RecipeBatch.RunAsync(plan.Items, report: ((IProgress<RecipeBatchProgress>)updates).Report,
                cancellation: cancellation.Token, continueOnError: recipe.ContinueOnError);
            int ordinal = 0;
            int percent = result.Cancelled || result.StoppedOnError ? progress.Percent : 100;
            foreach (var entry in result.Entries)
            {
                if (entry.Entry.Enabled) ordinal++;
                report?.Invoke(new(entry.Entry, entry.Status, entry.Entry.Enabled ? ordinal : 0, plan.Plans.Length,
                    entry.Status == RecipeEntryStatus.Succeeded ? 100 : 0, percent, entry.Error ?? entry.Status.ToString()));
                if (entry.Status == RecipeEntryStatus.Succeeded)
                    TrieCreated?.Invoke(entry.Entry.Settings.Output, entry.Entry.Settings.Language);
            }
            int succeeded = result.Entries.Count(item => item.Status == RecipeEntryStatus.Succeeded);
            int failed = result.Entries.Count(item => item.Status == RecipeEntryStatus.Failed);
            int skipped = result.Entries.Count(item => item.Status == RecipeEntryStatus.Skipped);
            string state = result.Cancelled ? "Stopped" : result.StoppedOnError ? "Stopped after an error" : "Complete";
            progress = new($"{state} · {recipe.Name}", percent); UpdateProgress();
            status.Text = $"Recipe '{recipe.Name}' · {state}{Environment.NewLine}" +
                $"{succeeded:N0} succeeded · {failed:N0} failed · {skipped:N0} skipped";
            foreach (var failure in result.Entries.Where(item => item.Error is not null).Take(10))
                status.AppendText($"{Environment.NewLine}{failure.Entry.Name}: {failure.Error}");
        }
        catch (OperationCanceledException) when (cancellation.IsCancellationRequested) { status.Text = "Recipe stopped."; }
        catch (Exception error) { status.Text = ErrorMessage(error); }
        finally { EndGeneration(); }
    }

    private void BeginGeneration(CancellationTokenSource cancellation, string stage)
    {
        current = cancellation; SetRunning(true); status.Clear(); backend.Text = GenerationBackend.Describe();
        progress = new(stage, 0); clock.Restart(); timer.Start(); UpdateProgress();
    }

    private void ValidateSettingsOutputs(IEnumerable<GenerationPlan> plans)
    {
        var comparer = OperatingSystem.IsWindows() ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal;
        foreach (string path in plans.SelectMany(plan => plan.OutputFiles))
            if (comparer.Equals(path, settings.SettingsFilePath) || comparer.Equals(path, recipeStore.FilePath))
                throw new ArgumentException("Model outputs must not overwrite saved settings or recipe definitions.");
    }

    private void EndGeneration()
    {
        timer.Stop(); clock.Stop(); current = null; SetRunning(false);
    }

    private static string ErrorMessage(Exception error) => error is AggregateException aggregate
        ? aggregate.Flatten().InnerExceptions[0].Message : error.Message;

    private void UpdateProgress()
    {
        bar.Value = progress.Percent;
        string eta = progress.Percent == 0 ? "Calculating…" :
            FormatTime(TimeSpan.FromSeconds(clock.Elapsed.TotalSeconds * (100 - progress.Percent) / progress.Percent));
        timing.Text = $"{progress.Stage} · {progress.Percent}% · Estimated time remaining {eta}";
    }

    private static string FormatTime(TimeSpan time) => $"{(long)time.TotalHours:D2}:{time.Minutes:D2}:{time.Seconds:D2}";

    private string SelectedLanguage => ((LanguageOption)language.SelectedItem!).Code;

    private void LoadSettings()
    {
        try { if (settings.Load() is { } saved) ApplySettings(saved); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException)
        { status.Text = $"Could not load settings: {error.Message}"; }
    }

    internal UiSettings CaptureSettings() => new(
        directories.Lines.Select(CapturePath).ToArray(), CapturePath(output.Text), bytes.Text, unigrams.Text, bigrams.Text, trigrams.Text,
        (int)workers.Value, useCache.Checked, lowMemory.Checked, format.SelectedIndex != 2, SelectedLanguage,
        includeSubdirectories.Checked, format.SelectedIndex == 0 ? "radix" : format.SelectedIndex == 1 ? "compact" : "legacy",
        smoothing.SelectedIndex == 0 ? "modified-kn" : "counts", (int)memory.Value, profiles.Text,
        RemoveOffensiveWords: removeOffensiveWords.Checked,
        CacheDirectory: string.IsNullOrWhiteSpace(cacheDirectory.Text) ? UiSettingsStore.DefaultCacheDirectory : CapturePath(cacheDirectory.Text));

    private static string CapturePath(string path)
    {
        if (string.IsNullOrWhiteSpace(path)) return path;
        try { return Path.GetFullPath(path.Trim().Trim('"')); }
        catch (Exception error) when (error is ArgumentException or NotSupportedException or IOException) { return path; }
    }

    internal void ApplySettings(UiSettings saved)
    {
        if (IsRunning) return;
        directories.Lines = saved.Directories?.ToArray() ?? [];
        includeSubdirectories.Checked = saved.IncludeSubdirectories;
        removeOffensiveWords.Checked = saved.RemoveOffensiveWords;
        output.Text = saved.Output;
        language.SelectedItem = Languages.FirstOrDefault(option => option.Code == saved.Language) ?? Languages[0];
        bytes.Text = saved.MaximumBytes; unigrams.Text = saved.Unigrams; bigrams.Text = saved.Bigrams; trigrams.Text = saved.Trigrams;
        workers.Value = Math.Clamp(saved.Workers, workers.Minimum, workers.Maximum);
        useCache.Checked = saved.Cache;
        cacheDirectory.Text = string.IsNullOrWhiteSpace(saved.CacheDirectory) ? UiSettingsStore.DefaultCacheDirectory : saved.CacheDirectory;
        lowMemory.Checked = saved.LowMemory;
        format.SelectedIndex = saved.Format == "radix" ? 0 : saved.Format == "compact" ? 1 : saved.Format == "legacy" ? 2 : saved.Compact ? 1 : 2;
        smoothing.SelectedIndex = saved.Smoothing == "modified-kn" && format.SelectedIndex == 0 ? 0 : 1;
        memory.Value = Math.Clamp(saved.MemoryMiB, memory.Minimum, memory.Maximum);
        profiles.Text = saved.ProfileSizes; UpdateFormat(); UpdateCacheControls();
    }

    private void SaveSettings()
    {
        try
        {
            settings.Save(CaptureSettings());
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        { status.Text = $"Could not save settings: {error.Message}"; }
    }

    private void SetRunning(bool running)
    {
        foreach (var control in new Control[] { directories, includeSubdirectories, removeOffensiveWords, output, language, bytes, unigrams,
            bigrams, trigrams, workers, useCache, cacheDirectory, browseCacheDirectory, lowMemory, format, smoothing, memory, profiles, add, browse, generate })
            control.Enabled = !running;
        stop.Enabled = running;
        UpdateFormat();
        UpdateCacheControls();
        SetRecipeRunning(running);
    }

    private void UpdateCacheControls()
    {
        cacheDirectory.Enabled = browseCacheDirectory.Enabled = current is null && useCache.Checked;
    }

    private void UpdateFormat(bool selectDefault = false)
    {
        bool radix = format.SelectedIndex == 0;
        if (!radix) smoothing.SelectedIndex = 1;
        else if (selectDefault) smoothing.SelectedIndex = 1;
        smoothing.Enabled = current is null && radix;
        profiles.Enabled = current is null && radix;
    }
}
