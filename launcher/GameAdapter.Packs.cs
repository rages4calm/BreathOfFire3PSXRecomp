using System.Diagnostics;
using System.Text.Json;
using Companion.Launcher.Core;

/// <summary>The "Packs" page: pictures and music made by other players, and adding one.</summary>
public sealed partial class GameAdapter
{
    public const string PackId = "packs.file";

    private static OptionDefinition PackRow(GameOptions options)
    {
        var page = options.All.First(entry => entry.Folder.Length > 0).Row.Section;
        return OptionDefinition.FilePath(PackId, page, "Add a pack", "", PathPicker.File("Packs", "zip", "7z"),
            "The .zip or .7z you downloaded. The launcher sees by itself whether it holds pictures or music.");
    }

    /// <summary>The packs in the game folder become the choices of their rows.</summary>
    private void FindPacks(string folder)
    {
        foreach (var entry in options.All.Where(entry => entry.Folder.Length > 0))
            ((GameOptions.LiveChoices)entry.Row.Choices!).Follow(Usable(folder) ? Packs.In(folder, entry.Folder) : Array.Empty<string>());
    }

    /// <summary>Unpacks the file on the Add row, and returns the values with it chosen and the row empty again.</summary>
    private IReadOnlyDictionary<string, JsonElement> TakeInPack(IReadOnlyDictionary<string, JsonElement> values)
    {
        if (Text(values, PackId) is not { Length: > 0 } path) return values;
        var folder = Text(values, FolderId) ?? "";
        RequireWritable(folder);
        (string Kind, string Name) added;
        try { added = Packs.Add(folder, path); }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException) { throw new SettingsValidationException(new[] { error.Message }); }
        FindPacks(folder);
        return new Dictionary<string, JsonElement>(values, StringComparer.Ordinal)
        {
            [PackId] = OptionValue.From(""), [options.All.First(entry => entry.Folder == added.Kind).Id] = OptionValue.From(added.Name),
        };
    }

    private IEnumerable<LauncherTool> PackTools()
    {
        yield return new("packs.open", "Open the folder with your packs", "Every folder in \"pictures\" or \"music\" is one pack. Delete a pack's folder to remove it.", context =>
        {
            var folder = CurrentFolder(context.Profile);
            if (!HoldsGame(folder)) return Task.FromResult(LauncherToolResult.Failure("Set the Game folder on the Disc page first."));
            foreach (var kind in new[] { Packs.Pictures, Packs.Music }) Directory.CreateDirectory(Path.Combine(folder, kind));
            OpenFolder(folder);
            return Task.FromResult(LauncherToolResult.Success("The game folder is open. The packs are in \"pictures\" and \"music\"."));
        });
    }

    /// <summary>Replaced by the tests, so no window opens.</summary>
    internal static Action<string> OpenFolder = folder => Process.Start(new ProcessStartInfo { FileName = folder, UseShellExecute = true })?.Dispose();
}
