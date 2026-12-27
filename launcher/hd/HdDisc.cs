using System.Buffers.Binary;
using System.IO.Compression;
using Companion.Launcher.Core;

/// <summary>Reads files from the player's own disc: ISO 9660 in the raw sectors of a .bin. Nothing on it is changed or copied.</summary>
internal sealed class HdDisc : IDisposable
{
    private readonly FileStream file;
    private readonly long start;
    private readonly Dictionary<string, (int Sector, int Size)> all = new(StringComparer.OrdinalIgnoreCase);

    public HdDisc(DiscTrack track)
    {
        file = File.OpenRead(track.FilePath);
        start = track.Offset;
        var volume = Read(16, 2048);
        Folder(BinaryPrimitives.ReadInt32LittleEndian(volume.AsSpan(158)), BinaryPrimitives.ReadInt32LittleEndian(volume.AsSpan(166)), "", 0);
    }

    private byte[] Read(int sector, int size)
    {
        if (size < 0 || size > 64 << 20) throw new InvalidDataException("The disc cannot be read.");
        var data = new byte[size];
        lock (file)
            for (var done = 0; done < size; done += 2048, sector++)
            {
                file.Position = start + (long)sector * DiscImage.RawSector + 24;
                file.ReadExactly(data, done, Math.Min(2048, size - done));
            }
        return data;
    }

    private void Folder(int sector, int size, string path, int depth)
    {
        if (depth > 8) return;
        var data = Read(sector, size);
        for (var at = 0; at + 33 < data.Length;)
        {
            int length = data[at];
            if (length == 0) { at = (at / 2048 + 1) * 2048; continue; }
            var name = System.Text.Encoding.Latin1.GetString(data, at + 33, data[at + 32]).Split(';')[0];
            var place = (Sector: BinaryPrimitives.ReadInt32LittleEndian(data.AsSpan(at + 2)), Size: BinaryPrimitives.ReadInt32LittleEndian(data.AsSpan(at + 10)));
            if (name is not ("\0" or "\u0001"))
                if ((data[at + 25] & 2) != 0) Folder(place.Sector, place.Size, path + name + "/", depth + 1);
                else all[path + name] = place;
            at += length;
        }
    }

    public IEnumerable<string> Names => all.Keys;
    public byte[]? Get(string path) => all.TryGetValue(path, out var place) ? Read(place.Sector, place.Size) : null;
    public void Dispose() => file.Dispose();

    public sealed record Part(int Type, uint Address, byte[] Data);

    /// <summary>The game's own archive: a table of parts, each on a sector of its own.</summary>
    public static List<Part> Parts(byte[] emi)
    {
        var parts = new List<Part>();
        var count = BinaryPrimitives.ReadInt32LittleEndian(emi);
        for (int i = 0, at = 0x800; i < count && 32 + 16 * i <= 0x800; i++)
        {
            var size = BinaryPrimitives.ReadInt32LittleEndian(emi.AsSpan(16 + 16 * i));
            if (size < 0 || at + size > emi.Length) break;
            parts.Add(new(BinaryPrimitives.ReadUInt16LittleEndian(emi.AsSpan(28 + 16 * i)), BinaryPrimitives.ReadUInt32LittleEndian(emi.AsSpan(20 + 16 * i)), emi[at..(at + size)]));
            at += (size + 2047) / 2048 * 2048;
        }
        return parts;
    }

    /// <summary>The game's packing for the party's pictures.</summary>
    public static byte[] Unpack(byte[] data, int at = 6)
    {
        var done = new List<byte>(data.Length * 3);
        while (at < data.Length)
        {
            int c = data[at++];
            if (c == 0xff) break;
            if ((c & 16) != 0)
            {
                var n = 32 - (c & 31);
                if (n == 16) n += data[at++];
                for (; n > 0; n--) done.Add(data[at++]);
            }
            else
            {
                var back = 2048 - (((c & 0xe0) << 3) | data[at++]);
                var n = c & 15;
                if (n == 15) n += data[at++];
                for (n += 3; n > 0; n--) done.Add(done[^back]);
            }
        }
        return done.ToArray();
    }
}

/// <summary>XXH3 with 64 bits and no seed, for 17 bytes and more: the toolkit names a picture by it. Written from the public description of the algorithm.</summary>
internal static class Xxh3
{
    private const ulong P32_1 = 0x9E3779B1, P32_2 = 0x85EBCA77, P32_3 = 0xC2B2AE3D, P64_1 = 0x9E3779B185EBCA87, P64_2 = 0xC2B2AE3D27D4EB4F, P64_3 = 0x165667B19E3779F9, P64_4 = 0x85EBCA77C2B2AE63, P64_5 = 0x27D4EB2F165667C5;
    private static readonly byte[] Secret = Convert.FromHexString("b8fe6c3923a44bbe7c01812cf721ad1cded46de9839097db7240a4a4b7b3671fcb79e64eccc0e578825ad07dccff7221b8084674f743248ee03590e6813a264c3c2852bb91c300cb88d0658b1b532ea371644897a20df94e3819ef46a9deacd8a8fa763fe39c343ff9dcbbc7c70b4f1d8a51e04bcdb45931c89f7ec9d9787364eac5ac8334d3ebc3c581a0fffa1363eb170ddd51b7f0da49d316552629d4689e2b16be587d47a1fc8ff8b8d17ad031ce45cb3a8f95160428afd7fbcabb4b407e");

    private static ulong U64(ReadOnlySpan<byte> data, int at) => BinaryPrimitives.ReadUInt64LittleEndian(data[at..]);
    private static ulong S(int at) => BinaryPrimitives.ReadUInt64LittleEndian(Secret.AsSpan(at));
    private static ulong Fold(ulong a, ulong b) { var high = Math.BigMul(a, b, out var low); return high ^ low; }
    private static ulong End(ulong h) { h ^= h >> 37; h *= 0x165667919E3779F9; return h ^ (h >> 32); }
    private static ulong Mix(ReadOnlySpan<byte> data, int at, int secret) => Fold(U64(data, at) ^ S(secret), U64(data, at + 8) ^ S(secret + 8));

    public static string Name(ReadOnlySpan<byte> data) => Hash(data).ToString("x16");

    public static ulong Hash(ReadOnlySpan<byte> data)
    {
        var n = data.Length;
        if (n <= 16) throw new ArgumentException("Too short.", nameof(data));
        var sum = (ulong)n * P64_1;
        if (n <= 128)
        {
            for (var i = (n - 1) / 32; i >= 0; i--) sum += Mix(data, 16 * i, 32 * i) + Mix(data, n - 16 * (i + 1), 32 * i + 16);
            return End(sum);
        }
        if (n <= 240)
        {
            for (var i = 0; i < 8; i++) sum += Mix(data, 16 * i, 16 * i);
            sum = End(sum);
            for (var i = 8; i < n / 16; i++) sum += Mix(data, 16 * i, 16 * (i - 8) + 3);
            return End(sum + Mix(data, n - 16, 136 - 17));
        }
        Span<ulong> lanes = stackalloc ulong[] { P32_3, P64_1, P64_2, P64_3, P64_4, P32_2, P64_5, P32_1 };
        const int Block = (192 - 64) / 8 * 64;
        var blocks = (n - 1) / Block;
        for (var block = 0; block < blocks; block++)
        {
            for (var i = 0; i < Block / 64; i++) Stripe(lanes, data[(block * Block + i * 64)..], 8 * i);
            for (var i = 0; i < 8; i++) lanes[i] = (lanes[i] ^ (lanes[i] >> 47) ^ S(128 + 8 * i)) * P32_1;
        }
        for (var i = 0; i < (n - 1 - Block * blocks) / 64; i++) Stripe(lanes, data[(blocks * Block + i * 64)..], 8 * i);
        Stripe(lanes, data[(n - 64)..], 192 - 64 - 7);
        for (var i = 0; i < 4; i++) sum += Fold(lanes[2 * i] ^ S(11 + 16 * i), lanes[2 * i + 1] ^ S(19 + 16 * i));
        return End(sum);
    }

    private static void Stripe(Span<ulong> lanes, ReadOnlySpan<byte> data, int secret)
    {
        for (var i = 0; i < 8; i++)
        {
            var value = U64(data, 8 * i);
            var key = value ^ S(secret + 8 * i);
            lanes[i ^ 1] += value;
            lanes[i] += (key & 0xffffffff) * (key >> 32);
        }
    }
}

/// <summary>Small .png files, written and read without a graphics library: the launcher runs on Windows and on Linux.</summary>
internal static class Png
{
    private static readonly uint[] Table = Enumerable.Range(0, 256).Select(n => { var c = (uint)n; for (var k = 0; k < 8; k++) c = (c & 1) != 0 ? 0xedb88320 ^ (c >> 1) : c >> 1; return c; }).ToArray();
    private static ReadOnlySpan<byte> Head => new byte[] { 0x89, 0x50, 0x4e, 0x47, 13, 10, 26, 10 };

    /// <param name="note">Bytes kept with the picture, which programs that show it pass over.</param>
    public static byte[] Write(byte[] pixels, int width, int height, int colours, byte[]? note = null)
    {
        using var packed = new MemoryStream();
        using (var zip = new ZLibStream(packed, CompressionLevel.Fastest, leaveOpen: true))     // the best level saves a tenth and takes three times as long
        {
            var row = width * colours;
            var line = new byte[row + 1];
            line[0] = 2;                                                    // each row as the difference to the one above
            for (var y = 0; y < height; y++)
            {
                for (var x = 0; x < row; x++) line[x + 1] = (byte)(pixels[y * row + x] - (y > 0 ? pixels[(y - 1) * row + x] : 0));
                zip.Write(line);
            }
        }
        var file = new MemoryStream();
        file.Write(Head);
        var head = new byte[13];
        BinaryPrimitives.WriteInt32BigEndian(head, width);
        BinaryPrimitives.WriteInt32BigEndian(head.AsSpan(4), height);
        head[8] = 8; head[9] = (byte)(colours == 4 ? 6 : 2);
        Chunk("IHDR"u8, head); if (note is not null) Chunk(NoteName, note); Chunk("IDAT"u8, packed.ToArray()); Chunk("IEND"u8, Array.Empty<byte>());
        return file.ToArray();

        void Chunk(ReadOnlySpan<byte> kind, byte[] data)
        {
            Span<byte> four = stackalloc byte[4];
            BinaryPrimitives.WriteInt32BigEndian(four, data.Length); file.Write(four);
            file.Write(kind); file.Write(data);
            var crc = 0xffffffffu;
            foreach (var b in kind) crc = Table[(crc ^ b) & 255] ^ (crc >> 8);
            foreach (var b in data) crc = Table[(crc ^ b) & 255] ^ (crc >> 8);
            BinaryPrimitives.WriteUInt32BigEndian(four, ~crc); file.Write(four);
        }
    }

    private static ReadOnlySpan<byte> NoteName => "hdDt"u8;

    /// <summary>The note of a picture, or nothing. It comes right behind the head, so only the start of the file is read.</summary>
    public static byte[] Note(string path)
    {
        if (!File.Exists(path)) return Array.Empty<byte>();
        using var file = File.OpenRead(path);
        var start = new byte[41];
        if (file.ReadAtLeast(start, start.Length, throwOnEndOfStream: false) < start.Length || !start.AsSpan(37, 4).SequenceEqual(NoteName)) return Array.Empty<byte>();
        var size = BinaryPrimitives.ReadInt32BigEndian(start.AsSpan(33));
        if (size is < 0 or > 65536) return Array.Empty<byte>();
        var note = new byte[size];
        file.ReadExactly(note);
        return note;
    }

    /// <summary>Three bytes a pixel, or four. Reads what the upscaler writes: 8 bits, with or without alpha, not interlaced.</summary>
    public static (byte[] Pixels, int Width, int Height) Read(byte[] file, int wanted = 3)
    {
        if (!file.AsSpan().StartsWith(Head)) throw new InvalidDataException("The upscaler wrote no picture.");
        int width = 0, height = 0, colours = 0;
        var packed = new MemoryStream();
        for (var at = 8; at + 12 <= file.Length;)
        {
            var size = BinaryPrimitives.ReadInt32BigEndian(file.AsSpan(at));
            var kind = file.AsSpan(at + 4, 4);
            if (kind.SequenceEqual("IHDR"u8))
            {
                width = BinaryPrimitives.ReadInt32BigEndian(file.AsSpan(at + 8)); height = BinaryPrimitives.ReadInt32BigEndian(file.AsSpan(at + 12));
                colours = file[at + 17] switch { 2 => 3, 6 => 4, _ => 0 };
                if (file[at + 16] != 8 || colours == 0 || file[at + 20] != 0) throw new InvalidDataException("The upscaler wrote a picture the launcher cannot read.");
            }
            else if (kind.SequenceEqual("IDAT"u8)) packed.Write(file, at + 8, size);
            at += 12 + size;
        }
        packed.Position = 0;
        using var zip = new ZLibStream(packed, CompressionMode.Decompress);
        int row = width * colours;
        if (colours < wanted) throw new InvalidDataException("The upscaler wrote a picture the launcher cannot read.");
        var pixels = new byte[width * height * wanted];
        byte[] line = new byte[row], before = new byte[row];
        for (var y = 0; y < height; y++)
        {
            var filter = zip.ReadByte();
            zip.ReadExactly(line);
            for (var x = 0; x < row; x++)
            {
                int left = x >= colours ? line[x - colours] : 0, up = before[x], corner = x >= colours ? before[x - colours] : 0;
                line[x] += (byte)(filter switch { 0 => 0, 1 => left, 2 => up, 3 => (left + up) / 2, 4 => Paeth(left, up, corner), _ => throw new InvalidDataException("The upscaler wrote a damaged picture.") });
            }
            for (var x = 0; x < width; x++) line.AsSpan(x * colours, wanted).CopyTo(pixels.AsSpan((y * width + x) * wanted));
            (line, before) = (before, line);
        }
        return (pixels, width, height);
    }

    private static int Paeth(int a, int b, int c)
    {
        int p = a + b - c, pa = Math.Abs(p - a), pb = Math.Abs(p - b), pc = Math.Abs(p - c);
        return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
    }
}
