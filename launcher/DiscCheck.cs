using System.Text.RegularExpressions;
using Companion.Launcher.Core;

/// <summary>Whether the player's disc is the one this port was made from. The known values come from the repository's game.toml.</summary>
public sealed class DiscCheck
{
    public enum Kind { NotChosen, Wrong, NotChecked, Right, LeftToGame }

    /// <param name="Message">One or two sentences for the player.</param>
    /// <param name="Mount">What the game is given: the cue sheet or the CHD.</param>
    /// <param name="Track">The track that still needs its hash, when <see cref="Kind.NotChecked"/>.</param>
    public sealed record Verdict(Kind Kind, string Message, string? Mount = null, DiscTrack? Track = null)
    {
        public bool Playable => Kind is Kind.Right or Kind.LeftToGame;
    }

    public const string Wanted = "Breath of Fire III (USA)";
    /// <summary>Android's file window hands over one file at a time, as a copy without its neighbours.</summary>
    public const string PhoneHelp = "The game needs your own PlayStation disc as a file on this device: a .chd, or the big .bin (Track 1). The .cue is not needed.";

    public string Serial { get; }
    /// <summary>The SHA-256 of the data track, which the packages made for hacks name.</summary>
    public string Sha256 { get; }
    private readonly string[] sizes, sha1s;
    private readonly FileHashCache cache;

    /// <param name="gameToml">The text of game.toml.</param>
    public DiscCheck(string gameToml, FileHashCache cache)
    {
        this.cache = cache;
        Serial = Regex.Match(gameToml, @"^id\s*=\s*""([^""]+)""", RegexOptions.Multiline).Groups[1].Value;
        string[] List(string key) => Regex.Matches(Regex.Match(gameToml, $@"^{key}\s*=\s*\[([^\]]*)\]", RegexOptions.Multiline).Groups[1].Value, "[0-9A-Fa-f]+").Select(match => match.Value.ToLowerInvariant()).ToArray();
        (sizes, sha1s) = (List("known_sizes"), List("known_sha1"));
        Sha256 = List("known_sha256").FirstOrDefault() ?? "";
        if (Serial.Length == 0 || sizes.Length == 0 || sha1s.Length == 0) throw new InvalidDataException("game.toml does not say which disc the game needs.");
    }

    private bool RightLength(long bytes) => sizes.Contains(bytes.ToString(System.Globalization.CultureInfo.InvariantCulture));

    /// <summary>Quick: a whole track is never read here, only looked up.</summary>
    public Verdict Look(string? path)
    {
        if (string.IsNullOrWhiteSpace(path)) return new(Kind.NotChosen, $"Choose your {Wanted} disc: {(HostPlatform.Mobile ? "a .chd, or the big .bin (Track 1)" : "the .cue, .bin or .chd file")}.");
        if (HostPlatform.Mobile && Path.GetExtension(path).Equals(".cue", StringComparison.OrdinalIgnoreCase) && !Alone(path)) return Wrong("Choose the big .bin (Track 1) itself, or a .chd: the .cue only names the other files, and the app cannot open those through it.");
        try
        {
            var disc = DiscImage.Open(path);
            if (disc.Chd is { } chd) return Chd(disc, chd);
            if (disc.DataTrack is not { } track || PlayStationDisc.Read(track) is not { } game) return Wrong("This is not a PlayStation disc.");
            if (game.Serial != Serial) return Wrong(Other(game));
            if (disc.Kind == DiscFileKind.Image) return Wrong("The .cue file that belongs to this .bin is missing. Put it in the same folder and choose it.");
            if (!RightLength(track.Length)) return Wrong("This copy is not the size it should be. It is incomplete, or it was changed with a patch. The game needs an unchanged copy.");
            if (cache.Find(track.FilePath, track.Offset, track.Length, FileHashKinds.Sha1) is not { } hashes)
                return new(Kind.NotChecked, "Your disc has not been checked yet. The first check takes a moment.", disc.Path, track);
            if (sha1s.Contains(hashes.Sha1)) return new(Kind.Right, $"Your disc is right: {Wanted}, version 1.0.", disc.Path);
            return Wrong("This copy differs from the disc the game needs (version 1.0). It is another version, it was changed with a patch, or it was not copied correctly.");
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException)
        {
            return Wrong(error is DiscImageException ? error.Message : "Your disc cannot be read: " + error.Message);
        }
    }

    private const string OwnCue = "REM made by the Breath of Fire III app";
    private static bool Alone(string cue) { try { return File.ReadLines(cue).FirstOrDefault() == OwnCue; } catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return false; } }

    /// <summary>On a phone: a picked .bin gets the .cue the game wants, beside the app's own copy of it. The game never plays the disc's second track.</summary>
    public static IReadOnlyDictionary<string, System.Text.Json.JsonElement> TakeInDisc(IReadOnlyDictionary<string, System.Text.Json.JsonElement> values)
    {
        if (!values.TryGetValue(GameAdapter.DiscId, out var chosen) || chosen.GetString() is not { Length: > 0 } path || !Path.GetExtension(path).Equals(".bin", StringComparison.OrdinalIgnoreCase)) return values;
        try
        {
            if (DiscImage.Open(path) is not { Kind: DiscFileKind.Image, DataTrack: { } track } || PlayStationDisc.Read(track) is null) return values;
            var cue = Path.ChangeExtension(path, ".cue");
            File.WriteAllText(cue, $"{OwnCue}\nFILE \"{Path.GetFileName(path)}\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n");
            return new Dictionary<string, System.Text.Json.JsonElement>(values, StringComparer.Ordinal) { [GameAdapter.DiscId] = OptionValue.From(cue) };
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException) { return values; }   // Look says what is wrong
    }

    private static Verdict Wrong(string message) => new(Kind.Wrong, message);

    private Verdict Chd(DiscImage disc, ChdInfo chd)
    {
        if (chd.NeedsParent) return Wrong("This CHD only holds the differences from another CHD. Choose a complete one.");
        if (chd.Tracks.Count == 0) return Wrong("This CHD is not a CD image.");
        if (!RightLength(chd.Tracks[0].Sectors * DiscImage.RawSector)) return Wrong($"This CHD is not {Wanted}, version 1.0: its first track has another size.");
        return new(Kind.LeftToGame, "The launcher cannot look inside a CHD. The game checks it when it starts.", disc.Path);
    }

    private string Other(PlayStationDisc disc)
    {
        var place = disc.Region switch { PlayStationRegion.Europe => "European ", PlayStationRegion.Japan => "Japanese ", PlayStationRegion.Asia => "Asian ", _ => "" };
        var article = place is "European " or "" ? "a" : place[0] is 'A' ? "an" : "a";
        return disc.Serial is null ? $"This PlayStation disc has no serial. The game needs {Wanted}, {Serial}."
            : $"This is {article} {place}PlayStation disc, {disc.Serial}. The game needs {Wanted}, {Serial}.";
    }

    /// <summary>Reads the whole track once and remembers the result.</summary>
    public Task CheckAsync(DiscTrack track, IProgress<double>? progress, CancellationToken cancellationToken) =>
        cache.GetAsync(track.FilePath, track.Offset, track.Length, progress, cancellationToken, FileHashKinds.Sha1);
}
