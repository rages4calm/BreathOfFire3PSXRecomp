using System.Text.RegularExpressions;
using Companion.Launcher.Core;

/// <summary>Whether the player's disc is one of the two this port was made from. The known values come from the repository's game.toml and game_japan.toml.</summary>
public sealed class DiscCheck
{
    public enum Kind { NotChosen, Wrong, NotChecked, Right, LeftToGame }

    /// <param name="Message">One or two sentences for the player.</param>
    /// <param name="Mount">What the game is given: the cue sheet or the CHD.</param>
    /// <param name="Track">The track that still needs its hash, when <see cref="Kind.NotChecked"/>.</param>
    public sealed record Verdict(Kind Kind, string Message, string? Mount = null, DiscTrack? Track = null)
    {
        /// <summary>The Japanese disc, which has a program of its own.</summary>
        public bool Japan { get; init; }
        public bool Playable => Kind is Kind.Right or Kind.LeftToGame;
    }

    public const string Wanted = "Breath of Fire III (USA)";
    /// <summary>Android's file window hands over one file at a time, as a copy without its neighbours.</summary>
    public const string PhoneHelp = "The game needs your own PlayStation disc as a file on this device: a .chd, or the big .bin (Track 1). The .cue is not needed.";

    /// <summary>The Japanese disc's serial.</summary>
    public const string JapanSerial = "SLPS-00990";
    private const string Either = Wanted + " or (Japan)";

    private sealed record Known(string Serial, string Sha256, string[] Sizes, string[] Sha1s)
    {
        public bool Japan => Serial == JapanSerial;
        public string Name => Japan ? "Breath of Fire III (Japan)" : Wanted;
        public bool RightLength(long bytes) => Sizes.Contains(bytes.ToString(System.Globalization.CultureInfo.InvariantCulture));
    }

    public string Serial => games[0].Serial;
    /// <summary>The SHA-256 of the American data track, which the packages made for hacks name.</summary>
    public string Sha256 => games[0].Sha256;
    private readonly Known[] games;
    private readonly FileHashCache cache;
    private readonly string? repaired;

    /// <param name="gameTomls">The text of game.toml, then of game_japan.toml.</param>
    /// <param name="workFolder">Where a new .cue is put for a disc whose own does not fit its files. Null: it is not repaired.</param>
    public DiscCheck(IEnumerable<string> gameTomls, FileHashCache cache, string? workFolder = null)
    {
        this.cache = cache;
        repaired = workFolder is null ? null : Path.Combine(workFolder, "disc.cue");
        games = gameTomls.Select(Read).ToArray();
    }

    private static Known Read(string gameToml)
    {
        var serial = Regex.Match(gameToml, @"^id\s*=\s*""([^""]+)""", RegexOptions.Multiline).Groups[1].Value;
        string[] List(string key) => Regex.Matches(Regex.Match(gameToml, $@"^{key}\s*=\s*\[([^\]]*)\]", RegexOptions.Multiline).Groups[1].Value, "[0-9A-Fa-f]+").Select(match => match.Value.ToLowerInvariant()).ToArray();
        var (sizes, sha1s) = (List("known_sizes"), List("known_sha1"));
        if (serial.Length == 0 || sizes.Length == 0 || sha1s.Length == 0) throw new InvalidDataException("game.toml does not say which disc the game needs.");
        return new(serial, List("known_sha256").FirstOrDefault() ?? "", sizes, sha1s);
    }

    /// <summary>Quick: a whole track is never read here, only looked up.</summary>
    public Verdict Look(string? path)
    {
        if (string.IsNullOrWhiteSpace(path)) return new(Kind.NotChosen, $"Choose your disc, {Either}: {(HostPlatform.Mobile ? "a .chd, or the big .bin (Track 1)" : "the .cue, .bin or .chd file")}.");
        if (HostPlatform.Mobile && Path.GetExtension(path).Equals(".cue", StringComparison.OrdinalIgnoreCase) && !Alone(path)) return Wrong("Choose the big .bin (Track 1) itself, or a .chd: the .cue only names the other files, and the app cannot open those through it.");
        try
        {
            var disc = Open(path);
            if (disc.Chd is { } chd) return Chd(disc, chd);
            if (disc.DataTrack is not { } track || PlayStationDisc.Read(track) is not { } game) return Wrong("This is not a PlayStation disc.");
            if (games.FirstOrDefault(each => each.Serial == game.Serial) is not { } known) return Wrong(Other(game));
            if (disc.Kind == DiscFileKind.Image && repaired is null) return Wrong("The .cue file that belongs to this .bin is missing. Put it in the same folder and choose it.");
            if (!known.RightLength(track.Length)) return Wrong("This copy is not the size it should be. It is incomplete, or it was changed with a patch. The game needs an unchanged copy.");
            if (cache.Find(track.FilePath, track.Offset, track.Length, FileHashKinds.Sha1) is not { } hashes)
                return new(Kind.NotChecked, "Your disc has not been checked yet. The first check takes a moment.", disc.Path, track) { Japan = known.Japan };
            if (known.Sha1s.Contains(hashes.Sha1))
                return new(Kind.Right, $"Your disc is right: {known.Name}{(known.Japan ? "" : ", version 1.0")}.", disc.Kind == DiscFileKind.Image ? Cue(track.FilePath) : disc.Path) { Japan = known.Japan };
            return Wrong($"This copy differs from the disc the game needs{(known.Japan ? "" : " (version 1.0)")}. It is another version, it was changed with a patch, or it was not copied correctly.");
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException)
        {
            return Wrong(error is DiscImageException ? error.Message : "Your disc cannot be read: " + error.Message);
        }
    }

    /// <summary>A .cue made by hand, or after the files were renamed, often names files that are not there. Then the disc is the .bin beside it that
    /// has the size of one of the known data tracks.</summary>
    private DiscImage Open(string path)
    {
        try { return DiscImage.Open(path); }
        catch (Exception error) when (repaired is not null && File.Exists(path) && error is DiscImageException or FileNotFoundException && Path.GetExtension(path).Equals(".cue", StringComparison.OrdinalIgnoreCase) && Path.GetDirectoryName(path) is { } folder && Directory.Exists(folder))
        {
            foreach (var file in new DirectoryInfo(folder).EnumerateFiles("*.bin").Where(file => games.Any(game => game.RightLength(file.Length))))
                if (DiscImage.Open(file.FullName) is { Kind: DiscFileKind.Image, DataTrack: { } track } found && games.Any(game => game.Serial == PlayStationDisc.Read(track)?.Serial)) return found;
            throw;
        }
    }

    /// <summary>A .cue for a .bin that has none that fits. The game never plays the disc's second track.</summary>
    private string Cue(string bin)
    {
        var text = $"FILE \"{bin}\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n";
        if (!File.Exists(repaired) || File.ReadAllText(repaired) != text)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(repaired)!);
            File.WriteAllText(repaired!, text);
        }
        return repaired!;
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
        if (games.FirstOrDefault(game => game.RightLength(chd.Tracks[0].Sectors * DiscImage.RawSector)) is not { } known) return Wrong($"This CHD is not {Wanted}, version 1.0, nor the Japanese disc: its first track has another size.");
        return new(Kind.LeftToGame, $"By its size this is {known.Name}. The launcher cannot look inside a CHD. The game checks it when it starts.", disc.Path) { Japan = known.Japan };
    }

    private string Other(PlayStationDisc disc)
    {
        var place = disc.Region switch { PlayStationRegion.Europe => "European ", PlayStationRegion.Japan => "Japanese ", PlayStationRegion.Asia => "Asian ", _ => "" };
        var article = place is "European " or "" ? "a" : place[0] is 'A' ? "an" : "a";
        return disc.Serial is null ? $"This PlayStation disc has no serial. The game needs {Wanted}, {Serial}, or the Japanese disc, {JapanSerial}."
            : $"This is {article} {place}PlayStation disc, {disc.Serial}. The game needs {Wanted}, {Serial}, or the Japanese disc, {JapanSerial}.";
    }

    /// <summary>Reads the whole track once and remembers the result.</summary>
    public Task CheckAsync(DiscTrack track, IProgress<double>? progress, CancellationToken cancellationToken) =>
        cache.GetAsync(track.FilePath, track.Offset, track.Length, progress, cancellationToken, FileHashKinds.Sha1);
}
