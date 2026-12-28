using Companion.Launcher.Core;
using static Companion.Launcher.Core.UiText;

/// <summary>Picture page: makes the HD pictures from the player's own disc, and removes them again (hd/ does the work).</summary>
public sealed partial class GameAdapter
{
    internal const string HdId = "picture.hd";
    /// <summary>What the whole game takes, with some to spare.</summary>
    private const long HdRoom = 4L << 30;
    /// <summary>The tests put their own here.</summary>
    internal Func<string, long?> FreeRoom { get; set; } = DriveRoom.Free;

    private IEnumerable<LauncherTool> HdTools()
    {
        var page = options.Find(HdId)!.Row.Section;
        yield return new("hd.make", "Make the HD pictures", "Reads your disc and enlarges its pictures on your graphics card. Do this once. It keeps the graphics card busy, for about 16 minutes on a fast one and longer on others, and takes about 3.5 GB. You can stop it and go on another time. After an update that brings more HD pictures, press it once more: only the new ones are made.", MakeHd, Section: page) { After = HdId };
        yield return new("hd.remove", "Delete the HD pictures", "Frees the room they take. You can make them again at any time.", context =>
        {
            var pictures = new HdPictures(CurrentFolder(context.Profile));
            if (!pictures.Exists) return Task.FromResult(LauncherToolResult.Failure("There are no HD pictures."));
            RequireWritable(CurrentFolder(context.Profile));
            return Task.Run(() => { pictures.Delete(); return LauncherToolResult.Success("The HD pictures are deleted."); });
        }, Section: page) { After = HdId };
    }

    private async Task<LauncherToolResult> MakeHd(LauncherToolContext context)
    {
        var folder = CurrentFolder(context.Profile);
        if (!HoldsGame(folder)) return LauncherToolResult.Failure("Set the Game folder on the Disc page first.");
        var pictures = new HdPictures(folder);
        if (!pictures.Available) return LauncherToolResult.Failure("The folder \"hd\" is missing from the game folder. Unpack the download again.");
        RequireWritable(folder);
        var disc = this.disc.Look(Text(context.Values, DiscId));
        if (disc.Kind == DiscCheck.Kind.LeftToGame) return LauncherToolResult.Failure("The launcher cannot look inside a .chd. For the HD pictures, choose your disc as .cue with its .bin files on the Disc page.");
        if (disc.Kind != DiscCheck.Kind.Right || DiscImage.Open(disc.Mount!).DataTrack is not { } track) return LauncherToolResult.Failure(disc.Message);
        if (!pictures.Exists && FreeRoom(pictures.Folder) < HdRoom) return LauncherToolResult.Failure("There is not enough room on this drive. The HD pictures need about 4 GB while they are made.");
        await Task.Run(() => pictures.Make(track, disc.Country.Serial, context.Progress, context.CancellationToken));
        return LauncherToolResult.Success("The HD pictures are ready. Switch HD pictures on to see them.");
    }
}
