using System.Security.Cryptography;
using Companion.Launcher.Core;

/// <summary>
/// The launcher's cursor, confirm, back and page sounds: the game's own, read from the player's disc and written as WAV
/// files in the launcher's data folder. Nothing of the game's sound ships with the launcher; without a disc that can be
/// read (or with a .chd) the launcher library's own sounds play.
/// </summary>
internal static class MenuSounds
{
    /// <summary>Where the pieces are on the disc, in bytes of its data, and how many blocks of 28 samples each has: on the American disc, and how much further on on the French, the Japanese, the German and the British one.</summary>
    private static readonly (long At, int Blocks)[] Pieces = { (127633232, 187), (127635200, 64), (127652720, 42), (127661184, 348), (127681536, 49) };
    private static readonly long[] Moved = { 0, 100352, -184320, 190464, 192512 };
    private const string PiecesHash = "d7e5aa365a3974c1a882afb148d418e2bc8adc629b31661fb6288aa750fc31e8";

    /// <summary>Two voices each, as the game plays them: the piece and its speed (0x1000 is as recorded).</summary>
    private static readonly (string Name, (int Piece, int Speed)[] Voices)[] Sounds =
    {
        ("move.wav", new[] { (0, 0x1000), (4, 0x100E) }), ("accept.wav", new[] { (2, 0x0BFC), (2, 0x0BFC) }),
        ("back.wav", new[] { (3, 0x08FA), (4, 0x08FA) }), ("page.wav", new[] { (1, 0x0800), (4, 0x0800) }),
    };

    public static UiSoundFiles? Ensure(string dataRoot, string? disc)
    {
        var folder = Path.Combine(dataRoot, GameAdapter.GameId, "sfx");
        string At(int i) => Path.Combine(folder, Sounds[i].Name);
        var files = new UiSoundFiles { Move = At(0), Accept = At(1), Back = At(2), Page = At(3) };
        try
        {
            if (Enumerable.Range(0, Sounds.Length).All(i => File.Exists(At(i)))) return files;
            if (string.IsNullOrEmpty(disc) || !Path.IsPathFullyQualified(disc) || !File.Exists(disc)) return null;
            if (DiscImage.Open(disc) is not { Chd: null, DataTrack: { } track }) return null;
            var pieces = Moved.Select(moved => Read(track, moved)).FirstOrDefault(found => found is not null);
            if (pieces is null) return null;
            Directory.CreateDirectory(folder);
            for (var i = 0; i < Sounds.Length; i++) File.WriteAllBytes(At(i), Wave(Mix(pieces, Sounds[i].Voices)));
            return files;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException) { return null; }
    }

    private static short[][]? Read(DiscTrack track, long moved)
    {
        using var file = File.OpenRead(track.FilePath);
        using var hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        var all = new List<short[]>();
        foreach (var (american, blocks) in Pieces)
        {
            var at = american + moved;
            if (track.Length < (at / 2048 + 8) * 2352) return null;
            var data = new byte[blocks * 16];
            for (var done = 0; done < data.Length;)
            {
                var from = at + done;
                var take = (int)Math.Min(data.Length - done, 2048 - from % 2048);
                file.Position = track.Offset + from / 2048 * 2352 + 24 + from % 2048;
                file.ReadExactly(data, done, take);
                done += take;
            }
            hash.AppendData(data);
            all.Add(Decode(data));
        }
        return Convert.ToHexString(hash.GetHashAndReset()).Equals(PiecesHash, StringComparison.OrdinalIgnoreCase) ? all.ToArray() : null;
    }

    /// <summary>The PlayStation's sound format: 28 samples in 16 bytes, each a small step from what the two before it predict.</summary>
    internal static short[] Decode(byte[] data)
    {
        int[] first = { 0, 60, 115, 98, 122 }, second = { 0, 0, -52, -55, -60 };
        var samples = new short[data.Length / 16 * 28];
        int one = 0, two = 0, n = 0;
        for (var block = 0; block + 16 <= data.Length; block += 16)
        {
            int shift = data[block] & 15, filter = Math.Min(data[block] >> 4, 4);
            for (var i = 0; i < 28; i++)
            {
                var nibble = data[block + 2 + i / 2] >> (i & 1) * 4 & 15;
                var value = ((short)(nibble << 12) >> shift) + (one * first[filter] + two * second[filter] + 32 >> 6);
                (two, one) = (one, Math.Clamp(value, short.MinValue, short.MaxValue));
                samples[n++] = (short)one;
            }
        }
        return samples;
    }

    private static short[] Mix(short[][] pieces, (int Piece, int Speed)[] voices)
    {
        var length = voices.Max(voice => (int)((long)pieces[voice.Piece].Length * 0x1000 / voice.Speed));
        var mixed = new short[length];
        for (var i = 0; i < length; i++)
        {
            var sum = 0.0;
            foreach (var (piece, speed) in voices)
            {
                var at = i * (double)speed / 0x1000;
                var (n, part) = ((int)at, at - Math.Floor(at));
                if (n + 1 < pieces[piece].Length) sum += pieces[piece][n] * (1 - part) + pieces[piece][n + 1] * part;
            }
            mixed[i] = (short)Math.Clamp(sum * 0.375, short.MinValue, short.MaxValue);
        }
        return mixed;
    }

    private static byte[] Wave(short[] samples)
    {
        using var stream = new MemoryStream();
        using var writer = new BinaryWriter(stream);
        writer.Write("RIFF"u8); writer.Write(36 + samples.Length * 2); writer.Write("WAVEfmt "u8); writer.Write(16);
        writer.Write((short)1); writer.Write((short)1); writer.Write(44100); writer.Write(88200); writer.Write((short)2); writer.Write((short)16);
        writer.Write("data"u8); writer.Write(samples.Length * 2);
        foreach (var sample in samples) writer.Write(sample);
        writer.Flush();
        return stream.ToArray();
    }
}
