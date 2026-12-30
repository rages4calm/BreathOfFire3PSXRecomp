using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Companion.Launcher.Core;

/// <summary>
/// The hacks and translations the player added. A copy of each patch is kept with the launcher's own files, so that the
/// download can be deleted; what the game reads is made from it and the player's disc (DiscChanges).
/// </summary>
public sealed class Hacks(string folder)
{
    /// <param name="Id">The name of its package in the game folder.</param>
    /// <param name="Kind">"hack", "translation", or "unknown" when the launcher does not know the file.</param>
    /// <param name="Disc">For an already patched disc: where it is. Otherwise the patch is in the launcher's folder.</param>
    public sealed record Entry(string Id, string Name, string Author, string Kind, string Note, string? Disc = null)
    {
        /// <summary>The folder for its saves: readable, and never the same for two hacks.</summary>
        public string SaveFolder => string.Concat(Name.Select(c => char.IsAsciiLetterOrDigit(c) || c is '.' or '-' ? char.ToLowerInvariant(c) : '-')).Trim('-', '.') + "-" + Id[^6..];
    }

    private sealed record Known(string Sha256, string Name, string Author, string Kind, string Note);
    private static readonly Known[] Table =
    {
        new("9ddb6cb1318586a0f58d6d529aeb399d3397e65ddb23afb6c4c3e82c0192e9f3", "Definitive Edition 1.5", "TheGreatBen, with Faster Learning by RoSoDude", "hack", "Its changes are also on the Definitive page, each with its own switch."),
        new("a0fb802568dcc765a1b8597a6a943537a98c75b2eb610679b28604ae7a72d83b", "Path of a Goddess 2.0", "Rashama Izouki", "hack", "A hard mode with new enemies, masters and bosses."),
    };

    private const int Most = 256 << 20;
    private string ListFile => Path.Combine(folder, "hacks.json");
    private string PatchFileOf(string id) => Path.Combine(folder, id + ".patch");
    private List<Entry>? entries;

    public IReadOnlyList<Entry> All
    {
        get
        {
            if (entries is not null) return entries;
            try { entries = JsonSerializer.Deserialize<List<Entry>>(File.ReadAllBytes(ListFile))?.Where(entry => entry is { Id.Length: > 0, Name.Length: > 0 }).ToList(); }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException) { }
            return entries ??= new();
        }
    }
    public Entry? Find(string? id) => All.FirstOrDefault(entry => entry.Id == id);

    /// <summary>Takes in a file the player chose. Returns what it holds; the first is the one to play.</summary>
    /// <exception cref="InvalidDataException">It is nothing the launcher can use, in words for the player.</exception>
    public IReadOnlyList<Entry> Add(string path)
    {
        var found = Path.GetExtension(path).ToLowerInvariant() is ".cue" or ".bin" or ".img" ? new List<(Entry, byte[]?)> { (Patched(path), null) }
            : Patches(path).Select(patch => (Describe(patch.Name, patch.Data), (byte[]?)patch.Data)).ToList();
        Directory.CreateDirectory(folder);
        var list = All.ToList();
        foreach (var (entry, data) in found)
        {
            if (data is not null && !File.Exists(PatchFileOf(entry.Id)))
            {
                File.WriteAllBytes(PatchFileOf(entry.Id) + ".new", data);
                File.Move(PatchFileOf(entry.Id) + ".new", PatchFileOf(entry.Id));
            }
            list.RemoveAll(old => old.Id == entry.Id);
            list.Add(entry);
        }
        Save(list);
        return found.Select(item => item.Item1).ToArray();
    }

    public void Remove(string id)
    {
        Save(All.Where(entry => entry.Id != id).ToList());
        File.Delete(PatchFileOf(id));
    }

    private void Save(List<Entry> list)
    {
        File.WriteAllBytes(ListFile + ".new", JsonSerializer.SerializeToUtf8Bytes(list, new JsonSerializerOptions { WriteIndented = true }));
        File.Move(ListFile + ".new", ListFile, overwrite: true);
        entries = list;
    }

    private static string Id(ReadOnlySpan<byte> hash) => "hack." + Convert.ToHexString(hash[..8]).ToLowerInvariant();

    private static Entry Describe(string name, byte[] patch)
    {
        var hash = SHA256.HashData(patch);
        var text = Convert.ToHexString(hash).ToLowerInvariant();
        return Table.FirstOrDefault(known => known.Sha256 == text) is { } known ? new(Id(hash), known.Name, known.Author, known.Kind, known.Note)
            : new(Id(hash), Title(name), "", "unknown", "");
    }

    /// <summary>"BoF3_PT-BR_v1.0.xdelta" becomes "BoF3 PT-BR v1.0".</summary>
    private static string Title(string name)
    {
        name = Path.GetFileName(name.Replace('\\', '/'));
        var dot = name.LastIndexOf('.');
        name = (dot > 0 ? name[..dot] : name).Replace('_', ' ').Trim();
        return name.Length == 0 ? "Patch" : name.Length > 60 ? name[..60] : name;
    }

    private static Entry Patched(string path)
    {
        DiscTrack? track;
        PlayStationDisc? game;
        try { (track, game) = DiscImage.Open(path).DataTrack is { } found ? (found, PlayStationDisc.Read(found)) : (null, null); }
        catch (DiscImageException error) { throw new InvalidDataException(error.Message, error); }
        if (track is null || game is null) throw new InvalidDataException("This is not a PlayStation disc.");
        if (Country.All.All(country => country.Serial != game.Serial)) throw new InvalidDataException("This is not a changed copy of a disc the game can play.");
        var file = new FileInfo(track.FilePath);
        return new(Id(SHA256.HashData(Encoding.UTF8.GetBytes($"{file.FullName}|{file.Length}|{file.LastWriteTimeUtc.Ticks}"))), Title(Path.GetFileName(path)), "", "unknown", "", track.FilePath);
    }

    private static List<(string Name, byte[] Data)> Patches(string path)
    {
        if (new FileInfo(path) is { Exists: true, Length: > Most }) throw new InvalidDataException("This file is too large to be a patch.");
        var file = File.ReadAllBytes(path);
        if (PatchFile.IsPatch(file)) return new() { (Path.GetFileName(path), file) };
        IEnumerable<(string Name, byte[] Data)> inside;
        if (file.AsSpan().StartsWith("PK\x3\x4"u8))
        {
            var list = new List<(string, byte[])>();
            using var zip = new ZipArchive(new MemoryStream(file));
            foreach (var entry in zip.Entries.Where(entry => entry.Length is > 0 and <= Most))
            {
                using var stream = entry.Open();
                var start = new byte[Math.Min(entry.Length, 64)];
                stream.ReadExactly(start);
                if (!PatchFile.IsPatch(start) && !SevenZip.Is(start)) continue;
                var data = new byte[entry.Length];
                start.CopyTo(data, 0);
                stream.ReadExactly(data.AsSpan(start.Length));
                list.Add((entry.FullName, data));
            }
            inside = list;
        }
        else if (SevenZip.Is(file)) inside = SevenZip.Read(file);
        else if (file.AsSpan().StartsWith("Rar!"u8)) throw new InvalidDataException("The launcher cannot open a .rar. Unpack it and add the patch file that is inside.");
        else throw new InvalidDataException("This is not a patch the launcher knows. It takes .xdelta and .ppf files, a .zip or .7z with one inside, or a disc that is already patched.");
        var patches = inside.Where(item => PatchFile.IsPatch(item.Data)).OrderBy(item => item.Name, StringComparer.OrdinalIgnoreCase).ToList();
        if (patches.Count == 0) throw new InvalidDataException("There is no .xdelta or .ppf patch in this file. If it holds a program that patches the disc, use that on a copy of your disc and add the changed copy here.");
        return patches;
    }

    // ---------------------------------------------------------------- what the game reads

    public static string PackageFolder(string game, string id) => Path.Combine(game, "mods", "installed", id, DiscChanges.PackageVersion);
    public static bool Made(string game, string id) => File.Exists(Path.Combine(PackageFolder(game, id), "manifest.toml"));

    /// <summary>The serial of the disc it was made for, which is the only one it works with; null as long as it is not made.</summary>
    public static string? MadeFor(string game, string id)
    {
        try { return File.ReadLines(Path.Combine(PackageFolder(game, id), "manifest.toml")).FirstOrDefault(line => line.StartsWith("game_id = \"", StringComparison.Ordinal))?.Split('"')[1]; }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return null; }
    }

    /// <summary>Makes the package from the player's disc. Reads both whole, so it takes a moment.</summary>
    /// <param name="discSha256">Of the data track, or null when it is not known: then it is read.</param>
    public void Make(Entry entry, DiscImage disc, string game, Country country, string? discSha256, IProgress<double>? progress, CancellationToken cancel)
    {
        var work = Path.Combine(game, "mods", "making");
        if (Directory.Exists(work)) Directory.Delete(work, recursive: true);
        Directory.CreateDirectory(work);
        try
        {
            var track = disc.DataTrack ?? throw new InvalidDataException("Your disc has no data track.");
            using var own = new DiscFiles(track.FilePath);
            using var changed = Changed(entry, disc, own, Path.Combine(work, "disc.tmp"), Part(progress, 0, 0.6), cancel);
            var package = Path.Combine(work, "package");
            DiscChanges.Write(own, changed, package, entry.Id, entry.Name, entry.Author, entry.Kind, country, discSha256 ?? Sha256(track.FilePath), Part(progress, 0.6, 1), cancel);
            var place = PackageFolder(game, entry.Id);
            Directory.CreateDirectory(Path.GetDirectoryName(place)!);
            if (Directory.Exists(place)) Directory.Delete(place, recursive: true);
            MoveFolder(package, place);
        }
        finally { try { Directory.Delete(work, recursive: true); } catch (Exception error) when (error is IOException or UnauthorizedAccessException) { } }
    }

    private static string Sha256(string path) { using var file = File.OpenRead(path); return Convert.ToHexString(SHA256.HashData(file)).ToLowerInvariant(); }

    /// <summary>Windows does not move a folder while a virus scanner looks through its new files.</summary>
    internal static void MoveFolder(string from, string to)
    {
        for (var left = 30; ; left--)
            try { Directory.Move(from, to); return; }
            catch (Exception error) when (left > 0 && error is IOException or UnauthorizedAccessException) { Thread.Sleep(200); }
    }

    private IDiscBytes Changed(Entry entry, DiscImage disc, IDiscBytes own, string temporary, IProgress<double>? progress, CancellationToken cancel)
    {
        if (entry.Disc is { } patched) return File.Exists(patched) ? new DiscFiles(patched) : throw new InvalidDataException($"The changed disc is no longer there: {patched}");
        var patch = File.ReadAllBytes(PatchFileOf(entry.Id));
        try { return PatchFile.Apply(patch, own, temporary, progress, cancel); }
        catch (InvalidDataException) when (disc.Tracks.Select(track => track.FilePath).Distinct().ToArray() is { Length: > 1 } files)
        {
            // Some patches are made for a copy with all tracks in one file.
            var all = new DiscFiles(files);
            try { return new Both(PatchFile.Apply(patch, all, temporary, progress, cancel), all); }
            catch { all.Dispose(); throw; }
        }
    }

    private sealed class Both(IDiscBytes top, IDiscBytes under) : IDiscBytes
    {
        public long Length => top.Length;
        public void Read(long at, Span<byte> into) => top.Read(at, into);
        public void Dispose() { top.Dispose(); under.Dispose(); }
    }

    private static IProgress<double>? Part(IProgress<double>? to, double from, double end) => to is null ? null : new Scaled(to, from, end);
    private sealed class Scaled(IProgress<double> to, double from, double end) : IProgress<double> { public void Report(double part) => to.Report(from + (end - from) * part); }

    /// <summary>mods/state.toml with exactly this hack on, or none. Everything about other packages stays as it is.</summary>
    public static byte[] Selected(byte[]? state, string? id)
    {
        var lines = (state is null ? "" : new UTF8Encoding(false).GetString(state).TrimStart('\uFEFF')).Replace("\r\n", "\n").Split('\n').ToList();
        var output = new List<string>();
        for (var i = 0; i < lines.Count;)
        {
            var end = i + 1;
            var main = lines[i].Trim().StartsWith("[[", StringComparison.Ordinal);
            // A [feature.values] table belongs to the [[feature]] above it.
            while (end < lines.Count && !(main ? lines[end].Trim().StartsWith("[[", StringComparison.Ordinal) || lines[end].Trim() is ['[', .. var rest] && !rest.StartsWith("feature.", StringComparison.Ordinal) && !rest.StartsWith("package.", StringComparison.Ordinal) : lines[end].TrimStart().StartsWith('['))) end++;
            if (!main || !lines.Skip(i).Take(end - i).Any(line => line.Replace(" ", "") is var bare && (bare.StartsWith("package_id=\"hack.", StringComparison.Ordinal) || bare.StartsWith("id=\"hack.", StringComparison.Ordinal))))
                output.AddRange(lines.Skip(i).Take(end - i));
            i = end;
        }
        var text = string.Join('\n', output).TrimEnd();
        if (text.Length == 0) text = "format_version = 2";
        if (id is not null) text += $"\n\n[[package]]\nid = \"{id}\"\nversion = \"{DiscChanges.PackageVersion}\"\n\n[[feature]]\npackage_id = \"{id}\"\nid = \"{DiscChanges.Feature}\"\nenabled = true";
        return new UTF8Encoding(false).GetBytes(text + "\n");
    }
}
