using System.Buffers.Binary;
using System.Globalization;
using System.Security.Cryptography;
using System.Text;

/// <summary>
/// Compares the player's disc with a changed one and writes the difference as a package the game lays over the disc while it
/// reads it. Only the changed sectors are kept. A hack made with a disc builder often moves every file by a sector or two;
/// the files are then compared by name and put back where the player's disc has them, and the list of places in the
/// program that only follows the move is left as it was.
/// </summary>
public static class DiscChanges
{
    private const int Raw = 2352, Data = 2048, Head = 0x800;

    /// <summary>Where the files are. A file inside a folder is "BIN/WORLD00/AREA000.EMI".</summary>
    private static SortedDictionary<string, (int Sector, int Size)> Files(IDiscBytes disc)
    {
        var files = new SortedDictionary<string, (int, int)>(StringComparer.Ordinal);
        var first = Sector(disc, 16);
        if (first[0] != 1 || !first.AsSpan(1, 5).SequenceEqual("CD001"u8)) throw new InvalidDataException("There is no PlayStation disc behind this patch.");
        void Folder(string path, int sector, int size, int depth)
        {
            if (depth > 6 || size is < 0 or > 1 << 20) throw new InvalidDataException("The list of files on the changed disc is damaged.");
            for (var part = 0; part < (size + Data - 1) / Data; part++)
            {
                var list = Sector(disc, sector + part);
                for (var at = 0; at + 33 < Data && list[at] >= 34; at += list[at])
                {
                    var length = list[at + 32];
                    if (at + 33 + length > Data) break;
                    if (length == 1 && list[at + 33] < 2) continue;                  // the folder itself and the one above
                    var name = path + Encoding.Latin1.GetString(list, at + 33, length).Split(';')[0];
                    int start = BinaryPrimitives.ReadInt32LittleEndian(list.AsSpan(at + 2)), bytes = BinaryPrimitives.ReadInt32LittleEndian(list.AsSpan(at + 10));
                    if ((list[at + 25] & 2) != 0) Folder(name + "/", start, bytes, depth + 1);
                    else files[name] = (start, bytes);
                }
            }
        }
        Folder("", BinaryPrimitives.ReadInt32LittleEndian(first.AsSpan(158)), BinaryPrimitives.ReadInt32LittleEndian(first.AsSpan(166)), 0);
        return files;
    }

    private static byte[] Sector(IDiscBytes disc, int number) { var data = new byte[Data]; disc.Read((long)number * Raw + 24, data); return data; }
    private static int Sectors(int bytes) => (int)(((long)bytes + Data - 1) / Data);

    private static byte[] ReadFile(IDiscBytes disc, (int Sector, int Size) file)
    {
        if (file.Size is < Head or > 8 << 20) throw new InvalidDataException("The program on the changed disc is damaged.");
        var data = new byte[Sectors(file.Size) * Data];
        for (var i = 0; i < data.Length / Data; i++) disc.Read((long)(file.Sector + i) * Raw + 24, data.AsSpan(i * Data, Data));
        return data[..file.Size];
    }

    /// <summary>The same content: without the sector's address, and without the check sums a patch may leave wrong.</summary>
    private static bool Same(ReadOnlySpan<byte> a, ReadOnlySpan<byte> b)
    {
        var end = (b[18] & 0x20) != 0 ? 2348 : 2072;
        return a[16..end].SequenceEqual(b[16..end]);
    }

    public sealed record Result(int Sectors, int ProgramPieces);

    /// <summary>Writes the package into <paramref name="folder"/>, which must be new. Throws when nothing differs or when it cannot be done.</summary>
    /// <param name="country">Whose disc the player has.</param>
    /// <param name="discSha256">The SHA-256 of the player's data track: the game refuses the package on any other disc.</param>
    public static Result Write(IDiscBytes own, IDiscBytes changed, string folder, string id, string name, string author, string kind, Country country, string discSha256, IProgress<double>? progress, CancellationToken cancel)
    {
        SortedDictionary<string, (int Sector, int Size)> before = Files(own), after = Files(changed);
        var boot = country.Boot;
        if (!before.ContainsKey(boot) || !after.ContainsKey(boot)) throw new InvalidDataException(OtherDisc);
        var byFile = before.Keys.ToHashSet().SetEquals(after.Keys) && before.All(file => Sectors(after[file.Key].Size) <= Sectors(file.Value.Size));
        // A file grew or was added: then it can only work if the changed disc is used as it lies.
        if (!byFile && before[boot].Sector != after[boot].Sector) throw new InvalidDataException("This hack rebuilds the disc in a way the game cannot follow yet.");

        var sectors = new SortedDictionary<int, byte[]>();
        byte[] a = new byte[Raw], b = new byte[Raw];
        void Compare(int here, int there)
        {
            cancel.ThrowIfCancellationRequested();
            own.Read((long)here * Raw, a);
            changed.Read((long)there * Raw, b);
            if (Same(a, b)) return;
            var kept = b.ToArray();
            a.AsSpan(0, 16).CopyTo(kept);
            sectors[here] = kept;
        }
        var program = before[boot];
        var moved = new Dictionary<uint, uint>();
        if (byFile)
        {
            long all = before.Values.Sum(file => (long)Sectors(file.Size)), done = 0;
            foreach (var (path, (sector, _)) in before)
            {
                var other = after[path];
                if (sector != other.Sector) moved[(uint)sector] = (uint)other.Sector;
                if (path == boot) continue;
                for (var i = 0; i < Sectors(other.Size); i++)
                {
                    Compare(sector + i, other.Sector + i);
                    if ((++done & 1023) == 0) progress?.Report((double)done / all);
                }
            }
        }
        else
        {
            var all = (int)(own.Length / Raw);
            if (changed.Length < own.Length) throw new InvalidDataException("This hack rebuilds the disc in a way the game cannot follow yet.");
            for (var i = 16; i < all; i++)
            {
                if (i < program.Sector || i >= program.Sector + Sectors(program.Size)) Compare(i, i);
                if ((i & 1023) == 0) progress?.Report((double)i / all);
            }
        }

        byte[] mine = ReadFile(own, program), theirs = ReadFile(changed, after[boot]);
        if (theirs.Length != mine.Length) throw new InvalidDataException("This hack changes the size of the game's program, which the game cannot follow yet.");
        var load = BinaryPrimitives.ReadUInt32LittleEndian(mine.AsSpan(0x18));
        var pieces = new List<(int At, int Length)>();
        for (var i = Head; i + 4 <= mine.Length; i += 4)
        {
            uint x = BinaryPrimitives.ReadUInt32LittleEndian(mine.AsSpan(i)), y = BinaryPrimitives.ReadUInt32LittleEndian(theirs.AsSpan(i));
            if (x == y || moved.TryGetValue(x, out var place) && place == y) continue;
            if (pieces.Count > 0 && pieces[^1].At + pieces[^1].Length == i && pieces[^1].Length < 4096) pieces[^1] = (pieces[^1].At, pieces[^1].Length + 4);
            else pieces.Add((i, 4));
        }
        if (sectors.Count == 0 && pieces.Count == 0) throw new InvalidDataException("This changes nothing on your disc.");

        Directory.CreateDirectory(folder);
        var text = new StringBuilder();
        void Line(FormattableString line) => text.Append(line.ToString(CultureInfo.InvariantCulture)).Append('\n');
        Line($"# Made by the launcher from the player's own patch and disc. It holds only what the patch changes.");
        Line($"format_version = 11\nid = \"{id}\"\nversion = \"{PackageVersion}\"\nname = {Quote(name)}\nauthor = {Quote(author)}\ndescription = \"{kind}\"\nlicense = \"See the hack's own notes\"\nresolver = \"declarative\"\n");
        Line($"[[target]]\ngame_id = \"{country.Serial}\"\ndisc_sha256 = \"{discSha256}\"\n");
        Line($"[[feature]]\nid = \"{Feature}\"\nname = {Quote(name)}\ndescription = \"{kind}\"\ndefault_enabled = false");
        foreach (var (at, length) in pieces)
            Line($"\n[[patch]]\nfeature = \"{Feature}\"\ntarget = \"main_exe\"\naddress = 0x{load + (uint)(at - Head):X8}\nexpected = \"{Hex(mine, at, length)}\"\nreplace = \"{Hex(theirs, at, length)}\"");
        var numbers = sectors.Keys.ToArray();
        for (int i = 0, run = 0; i < numbers.Length; run++)
        {
            var start = i;
            // Runs are limited so that no piece is large; each has a file of its own, as the format wants.
            using var piece = new MemoryStream();
            do piece.Write(sectors[numbers[i++]]); while (i < numbers.Length && numbers[i] == numbers[i - 1] + 1 && i - start < 2048);
            var bytes = piece.ToArray();
            var name4 = run.ToString("D4", CultureInfo.InvariantCulture) + ".bin";
            File.WriteAllBytes(Path.Combine(folder, name4), bytes);
            Line($"\n[[overlay]]\nfeature = \"{Feature}\"\ntarget = \"disc_raw\"\noffset = {(long)numbers[start] * Raw}\nfile = \"{name4}\"\nsha256 = \"{Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant()}\"");
        }
        File.WriteAllText(Path.Combine(folder, "manifest.toml"), text.ToString(), new UTF8Encoding(false));
        return new(sectors.Count, pieces.Count);
    }

    internal const string OtherDisc = "The changed disc is another version of the game than the disc you chose. Each patch is made for one of them.";
    public const string Feature = "hack", PackageVersion = "1.0.0";
    private static string Hex(byte[] data, int at, int length) => string.Join(' ', data.AsSpan(at, length).ToArray().Select(value => value.ToString("x2", CultureInfo.InvariantCulture)));
    private static string Quote(string text) => "\"" + string.Concat(text.Where(c => c >= ' ')).Replace("\\", "\\\\").Replace("\"", "\\\"") + "\"";
}
