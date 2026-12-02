namespace NgramTrie.UI;

internal enum RecipeEntryStatus { Pending, Running, Succeeded, Failed, Cancelled, Skipped }

/// <summary>Arguments have already passed generation and cross-model output validation.</summary>
internal sealed record RecipeRunItem(RecipeEntry Entry, string[] Arguments);

internal sealed record RecipeEntryResult(RecipeEntry Entry, RecipeEntryStatus Status,
    GenerationResult? Result = null, GenerationBackend.Metrics? Metrics = null, string? Error = null);

/// <param name="Index">One-based enabled-model ordinal; disabled models use zero.</param>
internal sealed record RecipeBatchProgress(RecipeEntry Entry, RecipeEntryStatus Status,
    int Index, int Total, int EntryPercent, int TotalPercent, string Stage);

internal sealed record RecipeBatchResult(IReadOnlyList<RecipeEntryResult> Entries,
    bool Cancelled, bool StoppedOnError = false);

internal delegate Task<GenerationResult> RecipeBatchExecutor(string[] arguments,
    Action<GenerationProgress>? progress, CancellationToken cancellation,
    Action<GenerationBackend.Metrics>? completed);

/// <summary>Runs one generator at a time so each model can use the configured RAM budget and shared disk cache.</summary>
internal static class RecipeBatch
{
    internal static async Task<RecipeBatchResult> RunAsync(IReadOnlyList<RecipeRunItem> items,
        RecipeBatchExecutor? executor = null, Action<RecipeBatchProgress>? report = null,
        CancellationToken cancellation = default, bool continueOnError = true)
    {
        ArgumentNullException.ThrowIfNull(items);
        // Edits to a recipe or its corpus list during a run cannot alter its
        // remaining work. The UI also disables editing until this task returns.
        var snapshot = items.Select(item =>
        {
            ArgumentNullException.ThrowIfNull(item);
            ArgumentNullException.ThrowIfNull(item.Arguments);
            return new RecipeRunItem(RecipeStore.Snapshot(item.Entry), item.Arguments.ToArray());
        }).ToArray();
        if (snapshot.Select(item => item.Entry.Id).Distinct(StringComparer.Ordinal).Count() != snapshot.Length)
            throw new ArgumentException("A batch cannot contain duplicate model IDs.", nameof(items));
        executor ??= GenerationBackend.GenerateAsync;
        int total = snapshot.Count(item => item.Entry.Enabled), completed = 0, ordinal = 0;
        var results = new List<RecipeEntryResult>(snapshot.Length);
        bool cancelled = false, stoppedOnError = false;
        int totalPercent = total == 0 ? 100 : 0;
        var progressLock = new object();

        void Emit(RecipeEntry entry, RecipeEntryStatus status, int index, int entryPercent, string stage, int? percent = null)
        {
            lock (progressLock)
            {
                int value = percent ?? (total == 0 ? 100 : (completed * 100 + Math.Clamp(entryPercent, 0, 100)) / total);
                totalPercent = Math.Max(totalPercent, Math.Clamp(value, 0, 100));
                report?.Invoke(new(entry, status, index, total, Math.Clamp(entryPercent, 0, 100), totalPercent, stage));
            }
        }

        foreach (var item in snapshot)
        {
            var entry = item.Entry;
            if (!entry.Enabled)
            {
                results.Add(new(entry, RecipeEntryStatus.Skipped));
                Emit(entry, RecipeEntryStatus.Skipped, 0, 0, "Disabled", totalPercent);
                continue;
            }
            ordinal++;
            if (cancellation.IsCancellationRequested || cancelled || stoppedOnError)
            {
                if (cancellation.IsCancellationRequested) cancelled = true;
                results.Add(new(entry, RecipeEntryStatus.Skipped));
                Emit(entry, RecipeEntryStatus.Skipped, ordinal, 0,
                    stoppedOnError ? "Not run after an error" : "Not run after cancellation", totalPercent);
                continue;
            }

            GenerationBackend.Metrics? metrics = null;
            int lastEntryPercent = 0;
            Emit(entry, RecipeEntryStatus.Running, ordinal, 0, "Starting");
            try
            {
                cancellation.ThrowIfCancellationRequested();
                var result = await executor(item.Arguments, progress =>
                {
                    lock (progressLock)
                    {
                        lastEntryPercent = Math.Max(lastEntryPercent, Math.Clamp(progress.Percent, 0, 100));
                        Emit(entry, RecipeEntryStatus.Running, ordinal, lastEntryPercent, progress.Stage);
                    }
                }, cancellation, value => metrics = value);
                // A completed output wins a late Stop, matching the generator.
                results.Add(new(entry, RecipeEntryStatus.Succeeded, result, metrics));
                completed++;
                Emit(entry, RecipeEntryStatus.Succeeded, ordinal, 100, "Completed", total == 0 ? 100 : completed * 100 / total);
            }
            catch (OperationCanceledException) when (cancellation.IsCancellationRequested)
            {
                cancelled = true;
                results.Add(new(entry, RecipeEntryStatus.Cancelled, Error: "Generation stopped."));
                Emit(entry, RecipeEntryStatus.Cancelled, ordinal, lastEntryPercent, "Generation stopped", totalPercent);
            }
            catch (Exception error)
            {
                results.Add(new(entry, RecipeEntryStatus.Failed, Metrics: metrics, Error: error.Message));
                completed++;
                Emit(entry, RecipeEntryStatus.Failed, ordinal, 100, error.Message, total == 0 ? 100 : completed * 100 / total);
                stoppedOnError = !continueOnError;
            }
        }
        return new(results.ToArray(), cancelled, stoppedOnError);
    }
}
