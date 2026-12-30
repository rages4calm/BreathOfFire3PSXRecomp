using System.Text.RegularExpressions;
using Companion.Launcher.Core;
using static Companion.Launcher.Core.UiText;

/// <summary>Whether the player's disc is one of those this port was made from. The known values come from the repository's game.toml, and the game_….toml of the other countries.</summary>
public sealed class DiscCheck
{
    public enum Kind { NotChosen, Wrong, NotChecked, Right, LeftToGame }

    /// <param name="Message">One or two sentences for the player.</param>
    /// <param name="Mount">What the game is given: the cue sheet or the CHD.</param>
    /// <param name="Track">The track that still needs its hash, when <see cref="Kind.NotChecked"/>.</param>
    public sealed record Verdict(Kind Kind, string Message, string? Mount = null, DiscTrack? Track = null)
    {
        /// <summary>Whose disc it is; each has a program of its own.</summary>
        public Country Country { get; init; } = Country.America;
        public bool Playable => Kind is Kind.Right or Kind.LeftToGame;
    }

    public const string Wanted = "Breath of Fire III (USA)";
    /// <summary>Android's file window hands over one file at a time, as a copy without its neighbours.</summary>
    public const string PhoneHelp = "The game needs your own PlayStation disc as a file on this device: a .chd, or the big .bin (Track 1). The .cue is not needed.";

    public const string Any = Wanted + ", (Japan), (France), (Germany) or (Europe)";
    private static string Serials => TrF($"{Wanted}, {Country.America.Serial}, the Japanese disc, {Country.Japan.Serial}, the French one, {Country.France.Serial}, the German one, {Country.Germany.Serial}, or the British one, {Country.Britain.Serial}");

    private sealed record Known(string Serial, string Sha256, string[] Sizes, string[] Sha1s)
    {
        public Country Country => Country.All.First(country => country.Serial == Serial);
        public bool RightLength(long bytes) => Sizes.Contains(bytes.ToString(System.Globalization.CultureInfo.InvariantCulture));
        /// <summary>The data track at the start of a longer file: some copies hold the whole disc in one .bin, and nothing says so when its .cue is gone.</summary>
        public DiscTrack Cut(DiscTrack track) => track.Offset == 0 && !RightLength(track.Length) && Sizes.Select(long.Parse).Where(size => size < track.Length).DefaultIfEmpty(0).Max() is > 0 and var size ? track with { Length = size } : track;
    }

    public string Serial => games[0].Serial;
    /// <summary>The SHA-256 of the American data track, which the packages made for hacks name.</summary>
    public string Sha256 => games[0].Sha256;
    private readonly Known[] games;
    private readonly FileHashCache cache;
    private readonly string? repaired;

    /// <param name="gameTomls">The text of game.toml, then those of the other countries.</param>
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
        if (string.IsNullOrWhiteSpace(path)) return new(Kind.NotChosen, HostPlatform.Mobile ? TrF($"Choose your disc, {Tr(Any)}: a .chd, or the big .bin (Track 1).") : TrF($"Choose your disc, {Tr(Any)}: the .cue, .bin or .chd file."));
        if (HostPlatform.Mobile && Path.GetExtension(path).Equals(".cue", StringComparison.OrdinalIgnoreCase) && !Alone(path)) return Wrong("Choose the big .bin (Track 1) itself, or a .chd: the .cue only names the other files, and the app cannot open those through it.");
        try
        {
            var disc = Open(path);
            if (disc.Chd is { } chd) return Chd(disc, chd);
            if (disc.DataTrack is not { } track || PlayStationDisc.Read(track) is not { } game) return Wrong("This is not a PlayStation disc.");
            if (games.FirstOrDefault(each => each.Serial == game.Serial) is not { } known) return Wrong(Other(game));
            track = known.Cut(track);
            if (disc.Kind == DiscFileKind.Image && repaired is null) return Wrong("The .cue file that belongs to this .bin is missing. Put it in the same folder and choose it.");
            if (!known.RightLength(track.Length)) return Wrong("This copy is not the size it should be. It is incomplete, or it was changed with a patch. The game needs an unchanged copy.");
            if (cache.Find(track.FilePath, track.Offset, track.Length, FileHashKinds.Sha1) is not { } hashes)
                return new(Kind.NotChecked, "Your disc has not been checked yet. The first check takes a moment.", disc.Path, track) { Country = known.Country };
            if (known.Sha1s.Contains(hashes.Sha1))
                return new(Kind.Right, TrF($"Your disc is right: {known.Country.Disc}."), disc.Kind == DiscFileKind.Image ? Cue(track.FilePath) : disc.Path) { Country = known.Country };
            return Wrong("This is the right game, but the copy on this device is not the same as the original disc. It went wrong while copying, or it was changed with a patch. Nothing is wrong with the disc itself: copy it again. A patched copy goes on the page Hacks & languages.");
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException)
        {
            return Wrong(error is DiscImageException ? error.Message : TrF($"Your disc cannot be read: {error.Message}"));
        }
    }

    /// <summary>A .cue made by hand, or after the files were renamed, often names files that are not there. Then the disc is the .bin beside it that
    /// is as long as one of the known data tracks, or longer with the whole disc in it.</summary>
    private DiscImage Open(string path)
    {
        try { return DiscImage.Open(path); }
        catch (Exception error) when (repaired is not null && File.Exists(path) && error is DiscImageException or FileNotFoundException && Path.GetExtension(path).Equals(".cue", StringComparison.OrdinalIgnoreCase) && Path.GetDirectoryName(path) is { } folder && Directory.Exists(folder))
        {
            foreach (var file in new DirectoryInfo(folder).EnumerateFiles("*.bin").Where(file => games.Any(game => game.RightLength(game.Cut(new(1, "", "", 0, file.Length)).Length))))
                if (DiscImage.Open(file.FullName) is { DataTrack: { } track } found && games.Any(game => game.Serial == PlayStationDisc.Read(track)?.Serial)) return found;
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
        if (games.FirstOrDefault(game => game.RightLength(chd.Tracks[0].Sectors * DiscImage.RawSector)) is not { } known) return Wrong(TrF($"This CHD is not {Wanted}, version 1.0, nor the Japanese, French, German or British disc: its first track has another size."));
        return new(Kind.LeftToGame, TrF($"By its size this is {known.Country.Disc}. The launcher cannot look inside a CHD. The game checks it when it starts."), disc.Path) { Country = known.Country };
    }

    private string Other(PlayStationDisc disc)
    {
        var place = disc.Region switch { PlayStationRegion.Europe => "European ", PlayStationRegion.Japan => "Japanese ", PlayStationRegion.Asia => "Asian ", _ => "" };
        return disc.Serial is null ? TrF($"This PlayStation disc has no serial. The game needs {Serials}.")
            : place switch
            {
                "European " => TrF($"This is a European PlayStation disc, {disc.Serial}. The game needs {Serials}."),
                "Japanese " => TrF($"This is a Japanese PlayStation disc, {disc.Serial}. The game needs {Serials}."),
                "Asian " => TrF($"This is an Asian PlayStation disc, {disc.Serial}. The game needs {Serials}."),
                _ => TrF($"This is a PlayStation disc, {disc.Serial}. The game needs {Serials}."),
            };
    }

    /// <summary>Reads the whole track once and remembers the result.</summary>
    public Task CheckAsync(DiscTrack track, IProgress<double>? progress, CancellationToken cancellationToken) =>
        cache.GetAsync(track.FilePath, track.Offset, track.Length, progress, cancellationToken, FileHashKinds.Sha1);
}
