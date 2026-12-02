using System.Globalization;
using System.Text.Json;

namespace NgramTrie.UI;

internal sealed partial class GeneratorForm
{
    private sealed record RecipeChoice(string Id, string Name)
    {
        public override string ToString() => Name;
    }

    private readonly ComboBox recipeSelector = new()
    {
        Name = "recipeSelector", AccessibleName = "Recipe", DropDownStyle = ComboBoxStyle.DropDownList,
        Width = 240,
    };
    private readonly DataGridView recipeEntries = new()
    {
        Name = "recipeEntries", AccessibleName = "Recipe models", Dock = DockStyle.Fill,
        AllowUserToAddRows = false, AllowUserToDeleteRows = false, AllowUserToOrderColumns = false,
        AutoGenerateColumns = false, MultiSelect = false, SelectionMode = DataGridViewSelectionMode.FullRowSelect,
        RowHeadersVisible = false, BackgroundColor = SystemColors.Window, BorderStyle = BorderStyle.FixedSingle,
        AutoSizeRowsMode = DataGridViewAutoSizeRowsMode.None, MinimumSize = new Size(0, 200),
    };
    private readonly Button newRecipe = new() { Name = "newRecipe", Text = "New…", AutoSize = true };
    private readonly Button renameRecipe = new() { Name = "renameRecipe", Text = "Rename…", AutoSize = true };
    private readonly Button deleteRecipe = new() { Name = "deleteRecipe", Text = "Delete", AutoSize = true };
    private readonly Button importRecipe = new() { Name = "importRecipe", Text = "Import…", AutoSize = true };
    private readonly Button exportRecipe = new() { Name = "exportRecipe", Text = "Export…", AutoSize = true };
    private readonly Button addRecipeEntry = new() { Name = "addRecipeEntry", Text = "Add current settings", AutoSize = true };
    private readonly Button updateRecipeEntry = new() { Name = "updateRecipeEntry", Text = "Update from settings", AutoSize = true };
    private readonly Button editRecipeEntry = new() { Name = "editRecipeEntry", Text = "Edit settings", AutoSize = true };
    private readonly Button duplicateRecipeEntry = new() { Name = "duplicateRecipeEntry", Text = "Duplicate", AutoSize = true };
    private readonly Button removeRecipeEntry = new() { Name = "removeRecipeEntry", Text = "Remove", AutoSize = true };
    private readonly Button recipeEntryUp = new() { Name = "recipeEntryUp", Text = "Move up", AutoSize = true };
    private readonly Button recipeEntryDown = new() { Name = "recipeEntryDown", Text = "Move down", AutoSize = true };
    private readonly CheckBox continueRecipeErrors = new()
    {
        Name = "continueRecipeErrors", Text = "Continue after errors", Checked = true, AutoSize = true,
    };
    private readonly Button runRecipe = new() { Name = "runRecipe", Text = "Run recipe", AutoSize = true };
    private RecipeCollection recipeCollection = new(1, []);
    private readonly Dictionary<string, (RecipeEntryStatus Status, string Stage, int Percent)> recipeRunStates = new();
    private bool refreshingRecipes;

    private TrieRecipe? SelectedRecipe => recipeSelector.SelectedItem is RecipeChoice choice
        ? recipeCollection.Recipes.FirstOrDefault(recipe => recipe.Id == choice.Id) : null;

    private RecipeEntry? SelectedRecipeEntry => recipeEntries.SelectedRows.Count != 0 &&
        recipeEntries.SelectedRows[0].Tag is string id
            ? SelectedRecipe?.Entries.FirstOrDefault(entry => entry.Id == id) : null;

    private void InitializeRecipes(TabPage page)
    {
        var layout = new TableLayoutPanel { Dock = DockStyle.Fill, Padding = new Padding(12), ColumnCount = 1, RowCount = 6 };
        layout.RowStyles.Add(new(SizeType.AutoSize));
        layout.RowStyles.Add(new(SizeType.AutoSize));
        layout.RowStyles.Add(new(SizeType.AutoSize));
        layout.RowStyles.Add(new(SizeType.Percent, 100));
        layout.RowStyles.Add(new(SizeType.AutoSize));
        layout.RowStyles.Add(new(SizeType.AutoSize));
        page.Controls.Add(layout);
        layout.Controls.Add(new Label
        {
            AutoSize = true, Dock = DockStyle.Fill, MaximumSize = new Size(850, 0), Margin = new Padding(3, 0, 3, 10),
            Text = "Bundle models with their own settings into a saved recipe. Models run in order and reuse compatible count caches.",
        }, 0, 0);
        var header = new FlowLayoutPanel { AutoSize = true, Dock = DockStyle.Fill, WrapContents = true };
        header.Controls.AddRange([new Label { Text = "Recipe", AutoSize = true, Margin = new Padding(3, 7, 6, 3) },
            recipeSelector, newRecipe, renameRecipe, deleteRecipe, importRecipe, exportRecipe]);
        layout.Controls.Add(header, 0, 1);
        var modelActions = new FlowLayoutPanel { AutoSize = true, Dock = DockStyle.Fill, WrapContents = true };
        modelActions.Controls.AddRange([addRecipeEntry, updateRecipeEntry, editRecipeEntry, duplicateRecipeEntry,
            removeRecipeEntry, recipeEntryUp, recipeEntryDown]);
        layout.Controls.Add(modelActions, 0, 2);
        recipeEntries.Columns.AddRange(
            new DataGridViewCheckBoxColumn { Name = "enabled", HeaderText = "Run", Width = 50, SortMode = DataGridViewColumnSortMode.NotSortable },
            new DataGridViewTextBoxColumn { Name = "modelName", HeaderText = "Model", Width = 140, SortMode = DataGridViewColumnSortMode.NotSortable },
            new DataGridViewTextBoxColumn { Name = "language", HeaderText = "Language", Width = 100, ReadOnly = true, SortMode = DataGridViewColumnSortMode.NotSortable },
            new DataGridViewTextBoxColumn { Name = "format", HeaderText = "Format", Width = 100, ReadOnly = true, SortMode = DataGridViewColumnSortMode.NotSortable },
            new DataGridViewTextBoxColumn { Name = "budget", HeaderText = "Bytes", Width = 82, ReadOnly = true, SortMode = DataGridViewColumnSortMode.NotSortable },
            new DataGridViewTextBoxColumn { Name = "output", HeaderText = "Output file", MinimumWidth = 170, AutoSizeMode = DataGridViewAutoSizeColumnMode.Fill,
                ReadOnly = true, SortMode = DataGridViewColumnSortMode.NotSortable },
            new DataGridViewTextBoxColumn { Name = "status", HeaderText = "Status", Width = 120, ReadOnly = true, SortMode = DataGridViewColumnSortMode.NotSortable });
        layout.Controls.Add(recipeEntries, 0, 3);
        layout.Controls.Add(new Label
        {
            AutoSize = true, Dock = DockStyle.Fill, MaximumSize = new Size(850, 0), Margin = new Padding(3, 8, 3, 8),
            Text = "Edit settings loads the selected model into the Model settings tab. Use Update from settings to save your changes back to that model. Give each model its own output file. Recipes are saved automatically.",
        }, 0, 4);
        var footer = new FlowLayoutPanel { AutoSize = true, Dock = DockStyle.Fill, WrapContents = true };
        footer.Controls.AddRange([runRecipe, continueRecipeErrors]);
        layout.Controls.Add(footer, 0, 5);

        recipeSelector.SelectedIndexChanged += (_, _) => SelectRecipe();
        newRecipe.Click += (_, _) =>
        {
            if (PromptRecipeName("New recipe", UniqueRecipeName("New recipe")) is { } name) CreateRecipe(name);
        };
        renameRecipe.Click += (_, _) => RenameSelectedRecipe();
        deleteRecipe.Click += (_, _) => DeleteSelectedRecipe();
        importRecipe.Click += (_, _) => ImportRecipeFile();
        exportRecipe.Click += (_, _) => ExportRecipeFile();
        addRecipeEntry.Click += (_, _) => AddCurrentRecipeEntry();
        updateRecipeEntry.Click += (_, _) => UpdateCurrentRecipeEntry();
        editRecipeEntry.Click += (_, _) => EditCurrentRecipeEntry();
        duplicateRecipeEntry.Click += (_, _) => DuplicateRecipeEntry();
        removeRecipeEntry.Click += (_, _) =>
        {
            if (SelectedRecipeEntry is { } entry && MessageBox.Show(this,
                $"Remove '{entry.Name}' from this recipe? Generated files stay on disk.", Text,
                MessageBoxButtons.YesNo, MessageBoxIcon.Question) == DialogResult.Yes) RemoveRecipeEntry(entry.Id);
        };
        recipeEntryUp.Click += (_, _) => MoveRecipeEntry(-1);
        recipeEntryDown.Click += (_, _) => MoveRecipeEntry(1);
        continueRecipeErrors.CheckedChanged += (_, _) =>
        {
            if (!refreshingRecipes && !IsRunning && SelectedRecipe is { } recipe)
                ReplaceRecipe(recipe with { ContinueOnError = continueRecipeErrors.Checked }, SelectedRecipeEntry?.Id);
        };
        recipeEntries.SelectionChanged += (_, _) => UpdateRecipeButtons();
        recipeEntries.CurrentCellDirtyStateChanged += (_, _) =>
        {
            if (recipeEntries.IsCurrentCellDirty && recipeEntries.CurrentCell is DataGridViewCheckBoxCell)
                recipeEntries.CommitEdit(DataGridViewDataErrorContexts.Commit);
        };
        recipeEntries.CellValidating += (_, e) =>
        {
            if (refreshingRecipes || e.RowIndex < 0 || e.ColumnIndex != recipeEntries.Columns["modelName"]!.Index) return;
            string name = Convert.ToString(e.FormattedValue, CultureInfo.InvariantCulture)?.Trim() ?? "";
            if (name.Length is > 0 and <= 256) { recipeEntries.Rows[e.RowIndex].ErrorText = ""; return; }
            recipeEntries.Rows[e.RowIndex].ErrorText = "Enter a model name of 1–256 characters.";
            e.Cancel = true;
        };
        recipeEntries.CellValueChanged += (_, e) => SaveRecipeCell(e.RowIndex, e.ColumnIndex);
        recipeEntries.CellDoubleClick += (_, e) =>
        {
            if (e.RowIndex >= 0 && e.ColumnIndex > 1) EditCurrentRecipeEntry();
        };
        recipeEntries.DataError += (_, e) =>
        {
            e.ThrowException = false;
            status.Text = "Enter a valid recipe model name or enabled state.";
        };
        runRecipe.Click += async (_, _) =>
        {
            if (IsRunning || !recipeEntries.EndEdit() || SelectedRecipe is not { } recipe) return;
            recipeRunStates.Clear();
            RefreshRecipeRows(recipe);
            try { await RunRecipeAsync(RecipeStore.Snapshot(recipe), UpdateRecipeProgress); }
            catch (Exception error) { status.Text = $"Could not run recipe: {error.Message}"; }
        };

        try { recipeCollection = recipeStore.Load(); }
        catch (Exception error) when (RecipeFileError(error))
        { status.Text = $"Could not load recipes: {error.Message}"; }
        RefreshRecipeChoices();
    }

    private static bool RecipeFileError(Exception error) =>
        error is IOException or UnauthorizedAccessException or JsonException or ArgumentException or NotSupportedException;

    private bool SaveRecipeCollection(RecipeCollection updated, string? entryId = null, bool refresh = true)
    {
        if (IsRunning) return false;
        try
        {
            recipeStore.Save(updated);
            recipeCollection = updated;
            if (refresh) RefreshRecipeChoices(entryId);
            else UpdateRecipeButtons();
            return true;
        }
        catch (Exception error) when (RecipeFileError(error))
        {
            status.Text = $"Could not save recipes: {error.Message}";
            if (refresh) RefreshRecipeChoices(entryId);
            return false;
        }
    }

    internal bool CreateRecipe(string name)
    {
        if (IsRunning) return false;
        name = name.Trim();
        if (name.Length is 0 or > 256 || recipeCollection.Recipes.Any(recipe => recipe.Name.Equals(name, StringComparison.OrdinalIgnoreCase)))
        { status.Text = "Choose a unique recipe name of 1–256 characters."; return false; }
        var recipe = new TrieRecipe(Guid.NewGuid().ToString("N"), name, []);
        return SaveRecipeCollection(recipeCollection with { Recipes = [.. recipeCollection.Recipes, recipe], SelectedRecipeId = recipe.Id });
    }

    private bool ReplaceRecipe(TrieRecipe updated, string? entryId = null) => SaveRecipeCollection(recipeCollection with
    {
        Recipes = recipeCollection.Recipes.Select(recipe => recipe.Id == updated.Id ? updated : recipe).ToArray(),
        SelectedRecipeId = updated.Id,
    }, entryId);

    private void SelectRecipe()
    {
        if (refreshingRecipes || IsRunning) return;
        string? id = (recipeSelector.SelectedItem as RecipeChoice)?.Id;
        if (id == recipeCollection.SelectedRecipeId) { RefreshRecipeRows(SelectedRecipe); return; }
        SaveRecipeCollection(recipeCollection with { SelectedRecipeId = id });
    }

    private void RefreshRecipeChoices(string? entryId = null)
    {
        refreshingRecipes = true;
        try
        {
            recipeSelector.Items.Clear();
            recipeSelector.Items.AddRange(recipeCollection.Recipes.Select(recipe => new RecipeChoice(recipe.Id, recipe.Name)).ToArray());
            int selected = Array.FindIndex(recipeCollection.Recipes, recipe => recipe.Id == recipeCollection.SelectedRecipeId);
            recipeSelector.SelectedIndex = selected >= 0 ? selected : recipeSelector.Items.Count > 0 ? 0 : -1;
            RefreshRecipeRows(SelectedRecipe, entryId);
        }
        finally { refreshingRecipes = false; }
        UpdateRecipeButtons();
    }

    private void RefreshRecipeRows(TrieRecipe? recipe, string? selectedId = null)
    {
        bool previous = refreshingRecipes;
        refreshingRecipes = true;
        try
        {
            recipeEntries.Rows.Clear();
            continueRecipeErrors.Checked = recipe?.ContinueOnError ?? true;
            if (recipe is null) return;
            foreach (var entry in recipe.Entries)
            {
                string formatName = entry.Settings.Format ?? (entry.Settings.Compact ? "compact" : "legacy");
                int index = recipeEntries.Rows.Add(entry.Enabled, entry.Name, entry.Settings.Language,
                    formatName, string.IsNullOrWhiteSpace(entry.Settings.MaximumBytes) ? "Unlimited" : entry.Settings.MaximumBytes,
                    entry.Settings.Output, entry.Enabled ? "Not run" : "Skipped");
                var row = recipeEntries.Rows[index];
                row.Tag = entry.Id;
                row.Cells["output"].ToolTipText = entry.Settings.Output;
                row.Cells["modelName"].ToolTipText = string.Join(Environment.NewLine, entry.Settings.Directories);
                if (recipeRunStates.TryGetValue(entry.Id, out var state)) PaintRecipeState(row, state.Status, state.Stage, state.Percent);
                if (entry.Id == selectedId) recipeEntries.CurrentCell = row.Cells["modelName"];
            }
        }
        finally { refreshingRecipes = previous; }
        UpdateRecipeButtons();
    }

    private void SaveRecipeCell(int rowIndex, int columnIndex)
    {
        if (refreshingRecipes || IsRunning || rowIndex < 0 || columnIndex is < 0 or > 1 || SelectedRecipe is not { } recipe) return;
        var row = recipeEntries.Rows[rowIndex];
        if (row.Tag is not string id) return;
        var entry = recipe.Entries.FirstOrDefault(item => item.Id == id);
        if (entry is null) return;
        string name = Convert.ToString(row.Cells["modelName"].Value, CultureInfo.InvariantCulture)?.Trim() ?? "";
        if (name.Length is 0 or > 256) return;
        bool enabled = row.Cells["enabled"].Value is true;
        if (entry.Name == name && entry.Enabled == enabled) return;
        // Do not rebuild rows from inside DataGridView's value-commit event.
        // The edited cells already show the committed values.
        var updated = recipe with { Entries = recipe.Entries.Select(item => item.Id == id ? item with { Name = name, Enabled = enabled } : item).ToArray() };
        if (SaveRecipeCollection(recipeCollection with
        {
            Recipes = recipeCollection.Recipes.Select(item => item.Id == updated.Id ? updated : item).ToArray(),
            SelectedRecipeId = updated.Id,
        }, id, refresh: false)) return;
        bool previous = refreshingRecipes;
        refreshingRecipes = true;
        try
        {
            row.Cells["modelName"].Value = entry.Name;
            row.Cells["enabled"].Value = entry.Enabled;
        }
        finally { refreshingRecipes = previous; }
    }

    private void AddCurrentRecipeEntry()
    {
        if (IsRunning || !recipeEntries.EndEdit() || SelectedRecipe is not { } recipe) return;
        var settings = RecipeStore.Snapshot(CaptureSettings());
        string baseName;
        try { baseName = Path.GetFileNameWithoutExtension(settings.Output); }
        catch (ArgumentException) { baseName = "Model"; }
        if (string.IsNullOrWhiteSpace(baseName)) baseName = settings.Language + " model";
        string name = UniqueEntryName(recipe, baseName);
        var entry = new RecipeEntry(Guid.NewGuid().ToString("N"), name, settings);
        if (ReplaceRecipe(recipe with { Entries = [.. recipe.Entries, entry] }, entry.Id))
            status.Text = $"Added '{name}' to recipe '{recipe.Name}'.";
    }

    private void UpdateCurrentRecipeEntry()
    {
        if (IsRunning || !recipeEntries.EndEdit() || SelectedRecipe is not { } recipe || SelectedRecipeEntry is not { } entry) return;
        var settings = RecipeStore.Snapshot(CaptureSettings());
        if (ReplaceRecipe(recipe with { Entries = recipe.Entries.Select(item => item.Id == entry.Id ? item with { Settings = settings } : item).ToArray() }, entry.Id))
        {
            recipeRunStates.Remove(entry.Id);
            RefreshRecipeRows(SelectedRecipe, entry.Id);
            status.Text = $"Updated settings for '{entry.Name}'.";
        }
    }

    private void EditCurrentRecipeEntry()
    {
        if (IsRunning || !recipeEntries.EndEdit() || SelectedRecipeEntry is not { } entry) return;
        ApplySettings(RecipeStore.Snapshot(entry.Settings));
        ShowModelSettings();
        status.Text = $"Editing '{entry.Name}'. Use Update from settings in Recipes to save these settings to the model.";
    }

    private void DuplicateRecipeEntry()
    {
        if (IsRunning || !recipeEntries.EndEdit() || SelectedRecipe is not { } recipe || SelectedRecipeEntry is not { } entry) return;
        var settings = RecipeStore.Snapshot(entry.Settings);
        settings = settings with { Output = DuplicateOutput(settings.Output, recipe.Entries) };
        var copy = entry with { Id = Guid.NewGuid().ToString("N"), Name = UniqueEntryName(recipe, entry.Name + " copy"), Settings = settings };
        int index = Array.FindIndex(recipe.Entries, value => value.Id == entry.Id);
        var entries = recipe.Entries.ToList(); entries.Insert(index + 1, copy);
        ReplaceRecipe(recipe with { Entries = [.. entries] }, copy.Id);
    }

    private bool RemoveRecipeEntry(string id)
    {
        if (IsRunning || SelectedRecipe is not { } recipe) return false;
        return ReplaceRecipe(recipe with { Entries = recipe.Entries.Where(entry => entry.Id != id).ToArray() });
    }

    private void MoveRecipeEntry(int delta)
    {
        if (IsRunning || !recipeEntries.EndEdit() || SelectedRecipe is not { } recipe || SelectedRecipeEntry is not { } entry) return;
        int from = Array.FindIndex(recipe.Entries, item => item.Id == entry.Id), to = from + delta;
        if (to < 0 || to >= recipe.Entries.Length) return;
        var entries = recipe.Entries.ToArray();
        (entries[from], entries[to]) = (entries[to], entries[from]);
        ReplaceRecipe(recipe with { Entries = entries }, entry.Id);
    }

    private void RenameSelectedRecipe()
    {
        if (IsRunning || SelectedRecipe is not { } recipe) return;
        if (PromptRecipeName("Rename recipe", recipe.Name) is not { } name) return;
        if (recipeCollection.Recipes.Any(item => item.Id != recipe.Id && item.Name.Equals(name, StringComparison.OrdinalIgnoreCase)))
        { status.Text = "Choose a unique recipe name."; return; }
        ReplaceRecipe(recipe with { Name = name }, SelectedRecipeEntry?.Id);
    }

    private void DeleteSelectedRecipe()
    {
        if (IsRunning || SelectedRecipe is not { } recipe) return;
        if (MessageBox.Show(this, $"Delete recipe '{recipe.Name}'? Generated files stay on disk.", Text,
            MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
        var remaining = recipeCollection.Recipes.Where(item => item.Id != recipe.Id).ToArray();
        SaveRecipeCollection(recipeCollection with { Recipes = remaining, SelectedRecipeId = remaining.FirstOrDefault()?.Id });
    }

    private void ImportRecipeFile()
    {
        if (IsRunning) return;
        using var dialog = new OpenFileDialog { Filter = "Trie recipe (*.json)|*.json|All files (*.*)|*.*", Title = "Import trie recipe" };
        if (dialog.ShowDialog(this) != DialogResult.OK) return;
        try
        {
            var imported = recipeStore.Import(dialog.FileName);
            var recipe = imported with
            {
                Id = Guid.NewGuid().ToString("N"), Name = UniqueRecipeName(imported.Name),
                Entries = imported.Entries.Select(entry => entry with { Id = Guid.NewGuid().ToString("N"), Settings = RecipeStore.Snapshot(entry.Settings) }).ToArray(),
            };
            if (SaveRecipeCollection(recipeCollection with { Recipes = [.. recipeCollection.Recipes, recipe], SelectedRecipeId = recipe.Id }))
                status.Text = $"Imported recipe '{recipe.Name}'.";
        }
        catch (Exception error) when (RecipeFileError(error)) { status.Text = $"Could not import recipe: {error.Message}"; }
    }

    private void ExportRecipeFile()
    {
        if (IsRunning || !recipeEntries.EndEdit() || SelectedRecipe is not { } recipe) return;
        string name = string.Concat(recipe.Name.Take(120).Select(character => Path.GetInvalidFileNameChars().Contains(character) ? '_' : character));
        using var dialog = new SaveFileDialog { Filter = "Trie recipe (*.json)|*.json", DefaultExt = "json", AddExtension = true,
            Title = "Export trie recipe", FileName = name + ".trie-recipe.json" };
        if (dialog.ShowDialog(this) != DialogResult.OK) return;
        try { recipeStore.Export(dialog.FileName, recipe); status.Text = $"Exported recipe '{recipe.Name}'."; }
        catch (Exception error) when (RecipeFileError(error)) { status.Text = $"Could not export recipe: {error.Message}"; }
    }

    private string UniqueRecipeName(string name)
    {
        string candidate = name;
        for (int suffix = 2; recipeCollection.Recipes.Any(item => item.Name.Equals(candidate, StringComparison.OrdinalIgnoreCase)); suffix++)
            candidate = name + " " + suffix.ToString(CultureInfo.InvariantCulture);
        return candidate;
    }

    private static string UniqueEntryName(TrieRecipe recipe, string name)
    {
        string candidate = name;
        for (int suffix = 2; recipe.Entries.Any(item => item.Name.Equals(candidate, StringComparison.OrdinalIgnoreCase)); suffix++)
            candidate = name + " " + suffix.ToString(CultureInfo.InvariantCulture);
        return candidate;
    }

    private static string DuplicateOutput(string path, IEnumerable<RecipeEntry> entries)
    {
        if (string.IsNullOrWhiteSpace(path)) return path;
        try
        {
            string? directory = Path.GetDirectoryName(path);
            string stem = Path.GetFileNameWithoutExtension(path), extension = Path.GetExtension(path);
            var used = entries.Select(entry => entry.Settings.Output).ToHashSet(StringComparer.OrdinalIgnoreCase);
            for (int suffix = 1; ; suffix++)
            {
                string candidate = Path.Combine(directory ?? "", stem + "-copy" + suffix.ToString(CultureInfo.InvariantCulture) + extension);
                if (!used.Contains(candidate)) return candidate;
            }
        }
        catch (ArgumentException) { return path; }
    }

    private string? PromptRecipeName(string title, string initial)
    {
        using var dialog = new Form { Text = title, ClientSize = new Size(430, 120), FormBorderStyle = FormBorderStyle.FixedDialog,
            StartPosition = FormStartPosition.CenterParent, MinimizeBox = false, MaximizeBox = false, AutoScaleMode = AutoScaleMode.Font };
        var field = new TextBox { Text = initial, MaxLength = 256, Dock = DockStyle.Fill };
        var ok = new Button { Text = "OK", AutoSize = true, DialogResult = DialogResult.OK };
        var cancel = new Button { Text = "Cancel", AutoSize = true, DialogResult = DialogResult.Cancel };
        var layout = new TableLayoutPanel { Dock = DockStyle.Fill, Padding = new Padding(12), RowCount = 2, ColumnCount = 1 };
        layout.RowStyles.Add(new(SizeType.AutoSize)); layout.RowStyles.Add(new(SizeType.AutoSize));
        var buttons = new FlowLayoutPanel { AutoSize = true, Dock = DockStyle.Fill, FlowDirection = FlowDirection.RightToLeft };
        buttons.Controls.AddRange([cancel, ok]); layout.Controls.Add(field, 0, 0); layout.Controls.Add(buttons, 0, 1); dialog.Controls.Add(layout);
        dialog.AcceptButton = ok; dialog.CancelButton = cancel;
        field.TextChanged += (_, _) => ok.Enabled = !string.IsNullOrWhiteSpace(field.Text);
        dialog.Shown += (_, _) => { field.Focus(); field.SelectAll(); };
        return dialog.ShowDialog(this) == DialogResult.OK && !string.IsNullOrWhiteSpace(field.Text) ? field.Text.Trim() : null;
    }

    private void SetRecipeRunning(bool running)
    {
        recipeEntries.ReadOnly = running;
        UpdateRecipeButtons();
    }

    private void UpdateRecipeButtons()
    {
        if (refreshingRecipes) return;
        bool idle = !IsRunning;
        var recipe = SelectedRecipe;
        var entry = SelectedRecipeEntry;
        recipeSelector.Enabled = idle;
        newRecipe.Enabled = importRecipe.Enabled = idle;
        renameRecipe.Enabled = deleteRecipe.Enabled = exportRecipe.Enabled = idle && recipe is not null;
        addRecipeEntry.Enabled = continueRecipeErrors.Enabled = idle && recipe is not null;
        updateRecipeEntry.Enabled = editRecipeEntry.Enabled = duplicateRecipeEntry.Enabled = removeRecipeEntry.Enabled = idle && entry is not null;
        int index = entry is null || recipe is null ? -1 : Array.FindIndex(recipe.Entries, value => value.Id == entry.Id);
        recipeEntryUp.Enabled = idle && index > 0;
        recipeEntryDown.Enabled = idle && recipe is not null && index >= 0 && index + 1 < recipe.Entries.Length;
        runRecipe.Enabled = idle && recipe is not null && recipe.Entries.Any(item => item.Enabled);
    }

    private void UpdateRecipeProgress(RecipeBatchProgress update)
    {
        if (IsDisposed) return;
        if (InvokeRequired) { BeginInvoke(new Action(() => UpdateRecipeProgress(update))); return; }
        recipeRunStates[update.Entry.Id] = (update.Status, update.Stage, update.EntryPercent);
        foreach (DataGridViewRow row in recipeEntries.Rows)
            if (row.Tag is string id && id == update.Entry.Id) PaintRecipeState(row, update.Status, update.Stage, update.EntryPercent);
    }

    private static void PaintRecipeState(DataGridViewRow row, RecipeEntryStatus state, string stage, int percent)
    {
        row.Cells["status"].Value = state switch
        {
            RecipeEntryStatus.Running => percent.ToString(CultureInfo.InvariantCulture) + "% · " + stage,
            RecipeEntryStatus.Succeeded => "Complete", RecipeEntryStatus.Failed => "Failed",
            RecipeEntryStatus.Cancelled => "Stopped", RecipeEntryStatus.Skipped => "Skipped", _ => "Not run",
        };
        row.Cells["status"].ToolTipText = stage;
        row.DefaultCellStyle.BackColor = state switch
        {
            RecipeEntryStatus.Succeeded => Color.FromArgb(231, 246, 234),
            RecipeEntryStatus.Failed => Color.FromArgb(255, 231, 231),
            RecipeEntryStatus.Cancelled => Color.FromArgb(255, 244, 218), _ => SystemColors.Window,
        };
    }
}
