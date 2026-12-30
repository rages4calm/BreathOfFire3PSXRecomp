using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text;

/// <summary>Tiny made-up discs: an ISO 9660 track in raw MODE2/2352 sectors that holds only a SYSTEM.CNF, and a cue sheet.</summary>
static class MadeUpDisc
{
    public const int Bytes = 22 * 2352;

    public static byte[] Track(string bootFile, string system = "PLAYSTATION")
    {
        var data = new byte[22][];
        for (var i = 0; i < data.Length; i++) data[i] = new byte[2048];
        var boot = Encoding.ASCII.GetBytes(system == "PLAYSTATION" ? $"BOOT = cdrom:\\{bootFile};1\r\n" : "nothing");
        boot.CopyTo(data[19], 0);
        data[16][0] = 1;
        "CD001"u8.CopyTo(data[16].AsSpan(1));
        Encoding.ASCII.GetBytes(system.PadRight(32)).CopyTo(data[16], 8);
        var root = Record("\0", 18, 2048, 2);
        root.CopyTo(data[16], 156);
        root.CopyTo(data[18], 0);
        Record("SYSTEM.CNF;1", 19, boot.Length, 0).CopyTo(data[18], root.Length);
        var raw = new byte[Bytes];
        for (var i = 0; i < data.Length; i++)
        {
            raw.AsSpan(i * 2352 + 1, 10).Fill(0xff);
            raw[i * 2352 + 15] = 2;
            data[i].CopyTo(raw, i * 2352 + 24);
        }
        return raw;
    }

    /// <summary>A disc with a program and one data file, each sector raw. <paramref name="shift"/> puts the data file that many sectors
    /// further on, and the program's own list of places with it, as a disc builder does.</summary>
    public static byte[] Game(int shift = 0, Action<byte[]>? program = null, Action<byte[]>? file = null, string bootFile = "SLUS_004.22")
    {
        const int Sectors = 40, Exe = 20, Size = 3 * 2048;
        var data = new byte[Sectors][];
        for (var i = 0; i < Sectors; i++) data[i] = new byte[2048];
        var exe = new byte[Size];
        "PS-X EXE"u8.CopyTo(exe);
        BinaryPrimitives.WriteUInt32LittleEndian(exe.AsSpan(0x18), 0x80096800);
        for (var i = 2048; i < Size; i++) exe[i] = (byte)(i * 7);
        BinaryPrimitives.WriteInt32LittleEndian(exe.AsSpan(3000), 25 + shift);
        program?.Invoke(exe);
        var content = new byte[5 * 2048 - 100];
        for (var i = 0; i < content.Length; i++) content[i] = (byte)(i * 13 + i / 256);
        file?.Invoke(content);
        for (var i = 0; i < Size; i++) data[Exe + i / 2048][i % 2048] = exe[i];
        for (var i = 0; i < content.Length; i++) data[25 + shift + i / 2048][i % 2048] = content[i];
        var boot = Encoding.ASCII.GetBytes($"BOOT = cdrom:\\{bootFile};1\r\n");
        boot.CopyTo(data[19], 0);
        data[16][0] = 1;
        "CD001"u8.CopyTo(data[16].AsSpan(1));
        Encoding.ASCII.GetBytes("PLAYSTATION".PadRight(32)).CopyTo(data[16], 8);
        var root = Record("\0", 18, 2048, 2);
        root.CopyTo(data[16], 156);
        var at = 0;
        foreach (var record in new[] { root, Record("BIN", 17, 2048, 2), Record(bootFile + ";1", Exe, Size, 0), Record("SYSTEM.CNF;1", 19, boot.Length, 0) }) { record.CopyTo(data[18], at); at += record.Length; }
        root.CopyTo(data[17], 0);
        Record("AREA.EMI;1", 25 + shift, content.Length, 0).CopyTo(data[17], root.Length);
        var raw = new byte[Sectors * 2352];
        for (var i = 0; i < Sectors; i++)
        {
            raw.AsSpan(i * 2352 + 1, 10).Fill(0xff);
            raw[i * 2352 + 14] = (byte)i;              // every sector says where it is
            raw[i * 2352 + 15] = 2;
            data[i].CopyTo(raw, i * 2352 + 24);
        }
        return raw;
    }

    /// <summary>A PPF 3 with the bytes that differ, and what they were before.</summary>
    public static byte[] Ppf(byte[] from, byte[] to)
    {
        var file = new MemoryStream();
        file.Write("PPF30"u8);
        file.WriteByte(2);
        file.Write(new byte[50]);
        file.Write(new byte[] { 0, 0, 1, 0 });
        for (var i = 0; i < from.Length; i++)
        {
            if (from[i] == to[i]) continue;
            var n = 1;
            while (n < 200 && i + n < from.Length && from[i + n] != to[i + n]) n++;
            file.Write(BitConverter.GetBytes((long)i));
            file.WriteByte((byte)n);
            file.Write(to, i, n);
            file.Write(from, i, n);
            i += n;
        }
        file.Write("@BEGIN_FILE_ID.DIZmade up@END_FILE_ID.DIZ"u8);
        return file.ToArray();
    }

    /// <summary>An xdelta that copies what is the same at the same place and adds the rest, in one window with a check sum.</summary>
    public static byte[] Delta(byte[] from, byte[] to)
    {
        static void Number(Stream s, long n) { var parts = new Stack<byte>(); parts.Push((byte)(n & 127)); while ((n >>= 7) > 0) parts.Push((byte)(n & 127 | 128)); foreach (var b in parts) s.WriteByte(b); }
        MemoryStream data = new(), steps = new(), places = new(), body = new(), file = new();
        for (var i = 0; i < to.Length;)
        {
            var same = i < from.Length && from[i] == to[i];
            var n = 1;
            while (i + n < to.Length && (i + n < from.Length && from[i + n] == to[i + n]) == same) n++;
            steps.WriteByte(same ? (byte)19 : (byte)1);
            Number(steps, n);
            if (same) Number(places, i); else data.Write(to, i, n);
            i += n;
        }
        uint a = 1, b2 = 0;
        foreach (var x in to) { a = (a + x) % 65521; b2 = (b2 + a) % 65521; }
        Number(body, to.Length);
        body.WriteByte(0);
        foreach (var part in new[] { data, steps, places }) Number(body, part.Length);
        body.Write(new[] { (byte)(b2 >> 8), (byte)b2, (byte)(a >> 8), (byte)a });
        foreach (var part in new[] { data, steps, places }) part.WriteTo(body);
        file.Write(new byte[] { 0xD6, 0xC3, 0xC4, 0, 0, 5 });
        Number(file, from.Length);
        Number(file, 0);
        Number(file, body.Length);
        body.WriteTo(file);
        return file.ToArray();
    }

    private static byte[] Record(string name, int sector, int size, byte flags)
    {
        var record = new byte[(33 + name.Length + 1) & ~1];
        record[0] = (byte)record.Length;
        BinaryPrimitives.WriteInt32LittleEndian(record.AsSpan(2), sector);
        BinaryPrimitives.WriteInt32LittleEndian(record.AsSpan(10), size);
        record[25] = flags;
        record[32] = (byte)name.Length;
        Encoding.Latin1.GetBytes(name).CopyTo(record, 33);
        return record;
    }

    /// <summary>Two tracks and their cue sheet. Returns the cue sheet.</summary>
    public static string Write(string folder, byte[] track)
    {
        Directory.CreateDirectory(folder);
        File.WriteAllBytes(Path.Combine(folder, "one.bin"), track);
        File.WriteAllBytes(Path.Combine(folder, "two.bin"), new byte[4 * 2352]);
        var cue = Path.Combine(folder, "disc.cue");
        File.WriteAllText(cue, "FILE \"one.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\nFILE \"two.bin\" BINARY\n  TRACK 02 AUDIO\n    INDEX 01 00:00:00\n");
        return cue;
    }

    /// <summary>A game.toml that wants this track.</summary>
    public static string GameToml(byte[] track, string serial = "SLUS-00422") =>
        $"[game]\nid = \"{serial}\"\n[prepare_disc]\nknown_sizes = [{track.Length}]\nknown_sha1 = [\"{Convert.ToHexString(SHA1.HashData(track)).ToLowerInvariant()}\"]\nknown_sha256 = [\"{Convert.ToHexString(SHA256.HashData(track)).ToLowerInvariant()}\"]\n";

    /// <summary>A CHD's header and track list, with no data.</summary>
    public static byte[] Chd(int sectors)
    {
        var text = Encoding.ASCII.GetBytes($"TRACK:1 TYPE:MODE2_RAW SUBTYPE:NONE FRAMES:{sectors} PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0\0");
        var file = new byte[124 + 16 + text.Length];
        "MComprHD"u8.CopyTo(file);
        BinaryPrimitives.WriteUInt32BigEndian(file.AsSpan(8), 124);
        BinaryPrimitives.WriteUInt32BigEndian(file.AsSpan(12), 5);
        BinaryPrimitives.WriteUInt64BigEndian(file.AsSpan(48), 124);
        "CHT2"u8.CopyTo(file.AsSpan(124));
        BinaryPrimitives.WriteUInt32BigEndian(file.AsSpan(128), 0x01000000u | (uint)text.Length);
        text.CopyTo(file, 140);
        return file;
    }
}
