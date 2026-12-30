using System.Text.Json;
using Companion.Launcher.Core;
using static Companion.Launcher.Core.UiText;

/// <summary>The "Hacks &amp; languages" page: which version of the game to play, and adding one.</summary>
public sealed partial class GameAdapter
{
    public const string PlayId = "hack.play", AddId = "hack.file", Unchanged = "original";
    private const string HackPage = "Hacks & languages";

    private readonly Hacks hacks;
    private readonly Dictionary<string, string> hackProblems = new(StringComparer.Ordinal);
    private GameOptions.LiveChoices PlayChoices => (GameOptions.LiveChoices)Definition.Options.First(option => option.Id == PlayId).Choices!;

    private static IEnumerable<OptionDefinition> HackRows(Hacks hacks)
    {
        var choices = new GameOptions.LiveChoices(new[] { new ChoiceItem(Unchanged, "The original game") });
        foreach (var entry in hacks.All) choices.Add(entry.Id, entry.Name);
        yield return new(PlayId, HackPage, "Play", OptionKind.Choice, OptionValue.From(Unchanged), "Each one has its own saves. Your disc is never changed.", Choices: choices);
        yield return OptionDefinition.FilePath(AddId, HackPage, "Add a hack or translation", "",
            PathPicker.File("Patches and patched discs", "xdelta", "ppf", "zip", "7z", "xdelta3", "vcdiff", "cue", "bin"),
            "Your download: .xdelta, .ppf, .zip or .7z, or a disc you patched.");
    }

    private Hacks.Entry? Chosen(IReadOnlyDictionary<string, JsonElement> values) => Text(values, PlayId) is { } id && id != Unchanged ? hacks.Find(id) : null;
    /// <summary>The chosen one, unless it was made for the disc of another country: then the original game is played.</summary>
    private Hacks.Entry? Playing(IReadOnlyDictionary<string, JsonElement> values) =>
        Chosen(values) is { } entry && (Text(values, FolderId) is not { } folder || Hacks.MadeFor(folder, entry.Id) is not { } made || made == CountryOf(values).Serial) ? entry : null;

    /// <summary>Takes in the file on the Add row, and returns the values with it chosen and the row empty again.</summary>
    private IReadOnlyDictionary<string, JsonElement> TakeIn(IReadOnlyDictionary<string, JsonElement> values)
    {
        if (Text(values, AddId) is not { Length: > 0 } path) return values;
        IReadOnlyList<Hacks.Entry> added;
        try { added = hacks.Add(path); }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException) { throw new SettingsValidationException(new[] { error.Message }); }
        foreach (var entry in added) { PlayChoices.Add(entry.Id, entry.Name); hackProblems.Remove(entry.Id); }
        return new Dictionary<string, JsonElement>(values, StringComparer.Ordinal) { [AddId] = OptionValue.From(""), [PlayId] = OptionValue.From(added[0].Id) };
    }

    /// <summary>mods/state.toml with this hack switched on, or none; null when it already says so.</summary>
    private static FileEdit? SelectionEdit(string folder, string? id)
    {
        var path = Path.Combine(folder, "mods", "state.toml");
        var (bytes, revision) = new NativeFileStore(path).Read();
        if (id is null && (bytes is null || bytes.AsSpan().IndexOf("\"hack."u8) < 0)) return null;
        var updated = Hacks.Selected(bytes, id);
        if (bytes is not null && bytes.AsSpan().SequenceEqual(updated)) return null;
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        return new(path, bytes, revision, updated);
    }

    private string? PendingHack(IReadOnlyDictionary<string, JsonElement> values, DiscCheck.Verdict verdict) =>
        Playing(values) is { } entry && verdict.Kind == DiscCheck.Kind.Right && Text(values, FolderId) is { } folder && HoldsGame(folder) && !Hacks.Made(folder, entry.Id)
            ? $"hack|{entry.Id}|{folder}|{verdict.Mount}" : null;

    private void MakeHack(IReadOnlyDictionary<string, JsonElement> values, DiscCheck.Verdict verdict, IProgress<OperationProgress>? progress, CancellationToken cancel)
    {
        if (PendingHack(values, verdict) is null) return;
        var entry = Playing(values)!;
        try
        {
            hacks.Make(entry, DiscImage.Open(verdict.Mount!), Text(values, FolderId)!, verdict.Country, verdict.Country.American ? disc.Sha256 : null, progress is null ? null : new Forward(progress, TrF($"Preparing {entry.Name}…")), cancel);
            hackProblems.Remove(entry.Id);
        }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException) { hackProblems[entry.Id] = error.Message; throw; }
    }

    /// <summary>Why the chosen hack cannot be played yet, or null.</summary>
    private string? HackNotReady(IReadOnlyDictionary<string, JsonElement> values, DiscCheck.Verdict verdict)
    {
        if (Playing(values) is not { } entry || Hacks.Made(Text(values, FolderId)!, entry.Id)) return null;
        if (verdict.Kind == DiscCheck.Kind.LeftToGame) return TrF($"{entry.Name} needs your disc as a .cue with its .bin files. The launcher cannot look inside a CHD.");
        return hackProblems.TryGetValue(entry.Id, out var problem) ? TrF($"{entry.Name} cannot be used. {GameText(problem)}") : TrF($"{entry.Name} is being prepared from your disc. This is only needed once.");
    }

    private void CheckHackOptions(OptionAvailability answer, IReadOnlyDictionary<string, JsonElement> values)
    {
        if (Playing(values) is not { } entry)
        {
            if (Chosen(values) is { } other) answer.Note(PlayId, TrF($"{other.Name} was made for another disc, so the original game is played with this one."));
            return;
        }
        answer.Note(PlayId, string.Join(' ', new[] { entry.Author.Length > 0 ? TrF($"By {entry.Author}.") : "", GameText(entry.Note), GameText(hackProblems.GetValueOrDefault(entry.Id, "")) }.Where(part => part.Length > 0)));
        foreach (var option in options.All.Where(option => option.Clash == "any" || (option.Clash == "translation" && entry.Kind != "hack"))) answer.Disable(option.Id, TrF($"Only for the original English game. You are playing {entry.Name}."));
        var changes = options.All.Where(option => option.Clash == "hack").ToArray();
        if (entry.Kind == "hack") foreach (var option in changes) answer.Disable(option.Id, TrF($"{entry.Name} brings its own changes."));
        else if (entry.Kind == "unknown" && changes.Length > 0) answer.Note(changes[0].Id, TrF($"If {entry.Name} changes the same things, leave this page off."));
    }

    private IEnumerable<LauncherTool> HackTools()
    {
        if (hacks.All.Count == 0) yield break;
        yield return new("hack.remove", "Remove the hack or translation you chose", "Takes it out of the list and deletes what the launcher made for it. Its saves stay.", context =>
        {
            var values = ReadSettings(context.Profile);
            if (Chosen(values.Values) is not { } entry) return Task.FromResult(LauncherToolResult.Failure(Tr("Choose it under Play on the Hacks & languages page first.")));
            var folder = CurrentFolder(context.Profile);
            RequireWritable(folder);
            var next = new Dictionary<string, JsonElement>(values.Values, StringComparer.Ordinal) { [PlayId] = OptionValue.From(Unchanged) };
            ApplySettings(context.Profile, next, values.Revision);
            if (Path.GetDirectoryName(Hacks.PackageFolder(folder, entry.Id)) is { } package && Directory.Exists(package)) Directory.Delete(package, recursive: true);
            hacks.Remove(entry.Id);
            PlayChoices.Remove(entry.Id);
            return Task.FromResult(LauncherToolResult.Success(TrF($"{entry.Name} is removed. The original game is chosen again.")));
        });
    }
}
