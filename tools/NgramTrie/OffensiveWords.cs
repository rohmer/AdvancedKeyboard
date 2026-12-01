using System.Security.Cryptography;
using System.Text;

namespace NgramTrie;

// Immutable after loading, so all counting workers share the same small trie.
// A bounded look-ahead keeps phrase components out of counts before publication.
internal sealed class OffensiveWords
{
    private sealed class Node
    {
        internal readonly Dictionary<string, Node> Children = new(StringComparer.Ordinal);
        internal bool Terminal;
    }

    private readonly Node root = new();
    private readonly string language;
    private int maximumLength;
    internal string DirectoryPath { get; }
    internal string CacheIdentity { get; }

    private OffensiveWords(string directory, string language, byte[] bytes)
    {
        DirectoryPath = directory;
        this.language = language;
        CacheIdentity = $"offensive-token-phrases-v1:{language}:{Convert.ToHexString(SHA256.HashData(bytes))}";
        using var stream = new MemoryStream(bytes, writable: false);
        using var reader = new StreamReader(stream, new UTF8Encoding(false, true), detectEncodingFromByteOrderMarks: true);
        while (reader.ReadLine() is { } line)
        {
            if (string.IsNullOrWhiteSpace(line) || line.TrimStart().StartsWith('#')) continue;
            var tokens = Corpus.TokenizeLine(line, null, language).ToArray();
            if (tokens.Length == 0 || tokens.Any(token => token is null))
                throw new IOException($"An offensive-word entry contains a sentence boundary or no tokens: {language}.txt");
            // A malformed or accidentally huge entry cannot make counting retain a corpus line.
            if (tokens.Length > 64) throw new IOException("An offensive-word phrase exceeds 64 tokens.");
            maximumLength = Math.Max(maximumLength, tokens.Length);
            var node = root;
            foreach (string? token in tokens)
            {
                string key = WordNormalization.NormalizeWord(token!, language);
                if (!node.Children.TryGetValue(key, out var next)) node.Children.Add(key, next = new Node());
                node = next;
            }
            node.Terminal = true;
        }
        if (maximumLength == 0) throw new IOException($"The offensive-word list for {language} is empty.");
    }

    internal static string? FindDirectory(Options options)
    {
        string? directory = options.OffensiveWordListDirectory;
        if (directory is null)
        {
            for (var parent = new DirectoryInfo(AppContext.BaseDirectory); parent is not null && directory is null; parent = parent.Parent)
                foreach (string candidate in new[] {
                    Path.Combine(parent.FullName, "language-models", "offensive"),
                    Path.Combine(parent.FullName, "tools", "wordlists", "offensive"),
                    Path.Combine(parent.FullName, "datasets", "offensive") })
                    if (System.IO.Directory.Exists(candidate)) { directory = candidate; break; }
        }
        return directory is null ? null : Path.GetFullPath(directory);
    }

    internal static OffensiveWords? For(Options options)
    {
        if (!options.RemoveOffensiveWords) return null;
        string directory = FindDirectory(options) ?? throw new IOException("Offensive-word lists are missing. Rebuild the tools or use --offensive-wordlists DIRECTORY.");
        string file = Path.Combine(directory, options.Language + ".txt");
        try { return new OffensiveWords(directory, options.Language, File.ReadAllBytes(file)); }
        catch (DecoderFallbackException error) { throw new IOException($"The offensive-word list is not valid UTF-8: {file}", error); }
        catch (FileNotFoundException error) { throw new IOException($"Offensive-word list missing for language {options.Language}: {file}", error); }
        catch (DirectoryNotFoundException error) { throw new IOException($"Offensive-word list directory not found: {directory}", error); }
    }

    internal static bool ContainsPath(string directory, string path)
    {
        string relative = Path.GetRelativePath(directory, path);
        return !Path.IsPathRooted(relative) && relative != ".." &&
            !relative.StartsWith(".." + Path.DirectorySeparatorChar, StringComparison.Ordinal);
    }

    // Null marks a context boundary. Every overlapping phrase is masked, while
    // tokens outside a matched span retain their original spelling and counts.
    internal IEnumerable<string?> Filter(IEnumerable<string?> tokens)
    {
        var pending = new List<(string Text, bool Blocked)>(maximumLength);
        var active = new List<(Node Node, int Length)>(maximumLength);
        foreach (string? token in tokens)
        {
            if (token is null)
            {
                foreach (var item in pending) yield return item.Blocked ? null : item.Text;
                pending.Clear(); active.Clear(); yield return null; continue;
            }
            pending.Add((token, false));
            string key = WordNormalization.NormalizeWord(token, language);
            for (int i = active.Count - 1; i >= 0; i--)
            {
                var state = active[i];
                if (!state.Node.Children.TryGetValue(key, out var next)) { active.RemoveAt(i); continue; }
                active[i] = (next, state.Length + 1);
                if (next.Terminal) Mask(state.Length + 1);
            }
            if (root.Children.TryGetValue(key, out var first))
            {
                active.Add((first, 1));
                if (first.Terminal) Mask(1);
            }
            if (pending.Count >= maximumLength)
            {
                yield return pending[0].Blocked ? null : pending[0].Text;
                pending.RemoveAt(0);
            }
        }
        foreach (var item in pending) yield return item.Blocked ? null : item.Text;

        void Mask(int length)
        {
            for (int i = pending.Count - length; i < pending.Count; i++)
                pending[i] = (pending[i].Text, true);
        }
    }
}
