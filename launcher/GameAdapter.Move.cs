using System.Text.Json;
using Companion.Launcher.Core;
using static Companion.Launcher.Core.UiText;

/// <summary>Disc page: puts the game that the Linux AppImage unpacked on another drive (MoveGame does the work).</summary>
public sealed partial class GameAdapter
{
    internal const string MoveId = "folder.move";
    private const string MoveTitle = "Move the game";

    private LauncherTool[] MoveTools => MoveGame.Note is null ? Array.Empty<LauncherTool>() : new[]
    {
        new LauncherTool(MoveId, MoveTitle, "Moves the game, your saves and settings (about 510 MB) to a folder you choose, for example on an SD card. The Companion then starts again from there and removes the old folder.", MoveAsync, Section: DiscPage) { After = FolderId },
    };

    private async Task<LauncherToolResult> MoveAsync(LauncherToolContext context)
    {
        if (context.Owner is null) return LauncherToolResult.Failure("There is no window to choose a folder in.");
        if (await FileQuestions.Folder(context.Owner, "Choose where the game should be") is not { } chosen) throw new OperationCanceledException();
        var said = await Task.Run(() => MoveTo(context.Profile, chosen, context.Progress, context.CancellationToken));
        FileQuestions.StartAgain(CurrentFolder(context.Profile));
        return LauncherToolResult.Success(said);
    }

    /// <summary>Moves the game into the chosen folder; from here on the launcher's own settings name nothing in the old one.</summary>
    internal string MoveTo(ProfileDescriptor profile, string chosen, IProgress<OperationProgress>? progress, CancellationToken cancel, Func<string, bool>? starts = null)
    {
        var note = MoveGame.Note ?? throw new InvalidOperationException("Only the AppImage's own folder is moved from here. Move any other folder by hand, with everything in it.");
        var from = CurrentFolder(profile);
        var to = MoveGame.Target(chosen);
        MoveGame.Move(from, to, note, progress, cancel, starts);
        var stored = base.ReadSettings(profile);
        var json = stored.Values.ToDictionary(pair => pair.Key, pair => pair.Value.Clone(), StringComparer.Ordinal);
        json[FolderId] = OptionValue.From(to);
        if (Text(json, DiscId) is { } path && path.StartsWith(from + Path.DirectorySeparatorChar, StringComparison.Ordinal)) json[DiscId] = OptionValue.From(to + path[from.Length..]);
        Store(profile).Write(json, stored.Revision);
        return TrF($"The game is in {to} now.");
    }

    /// <summary>After a move: the old folder goes, and the launcher follows the folder it is in again, also after an update.</summary>
    internal void FinishMove(Func<string, bool>? busy = null)
    {
        if (MoveGame.Note is not { } note || MoveGame.Finish(note, StartupFolder, busy) is null) return;
        try
        {
            var stored = base.ReadSettings(Original);
            if (!SamePath(Text(stored.Values, FolderId), StartupFolder)) return;
            Store(Original).Write(stored.Values.Where(pair => pair.Key != FolderId).ToDictionary(pair => pair.Key, pair => pair.Value.Clone(), StringComparer.Ordinal), stored.Revision);
        }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or JsonException or SettingsConflictException) { }
    }
}
