using System.Buffers.Binary;
using System.Text.RegularExpressions;

/// <summary>Finds the pictures in the game's files, and cuts the enlarged ones into the pieces the game loads, under the names the toolkit looks for.</summary>
internal static class HdSource
{
    private const string Faces = "BIN/ETC/STATUS.EMI";

    /// <summary>What there is to do, faces and party first: a run that is stopped early then has what is seen most.</summary>
    public static IEnumerable<string> Units(HdDisc disc) => disc.Names
        .Where(name => name == Faces || Regex.IsMatch(name, @"^BIN/(PLCHAR|BPLCHAR|WORLD\d\d)/[A-Z0-9_]+\.EMI$"))
        .Where(name => !Regex.IsMatch(name, @"/DRG\d\d_0[1-9]"))                  // the same dragons again, for another place in memory
        .OrderBy(name => name == Faces ? 0 : name.StartsWith("BIN/PLCHAR", StringComparison.Ordinal) ? 1 : name.StartsWith("BIN/BPLCHAR", StringComparison.Ordinal) ? 2 : 3).ThenBy(name => name, StringComparer.Ordinal)
        .SelectMany(name => name.StartsWith("BIN/BPLCHAR/DRG", StringComparison.Ordinal) ? Enumerable.Range(0, 8).Select(set => $"{name}#{set}") : new[] { name });

    public static HdPictures.Unit Read(HdDisc disc, string name, HdPictures pack)
    {
        var unit = new HdPictures.Unit(name, new(), new());
        var (file, set) = name.IndexOf('#') is var at and > 0 ? (name[..at], name[at + 1] - '0') : (name, -1);
        var parts = HdDisc.Parts(disc.Get(file)!);
        if (name == Faces) Portraits(parts, unit, pack);
        else if (name.Contains("CHAR/", StringComparison.Ordinal)) Party(parts, set, unit, pack);
        else { var area = new Area(parts); People(area, unit, pack); Ground(area, unit, pack); }
        return unit;
    }

    private static ushort U16(byte[] data, int at) => BinaryPrimitives.ReadUInt16LittleEndian(data.AsSpan(at));
    private static int I32(byte[] data, int at) => BinaryPrimitives.ReadInt32LittleEndian(data.AsSpan(at));
    private static byte[] Bytes(ushort[] words) { var bytes = new byte[words.Length * 2]; Buffer.BlockCopy(words, 0, bytes, 0, bytes.Length); return bytes; }
    private static void Colour(ushort c, byte[] to, int at) { for (var k = 0; k < 3; k++) { var v = (c >> (5 * k)) & 31; to[at + k] = (byte)((v << 3) | (v >> 2)); } }

    /// <summary>What an area puts into the console's picture memory, and its colours.</summary>
    private sealed class Area
    {
        public readonly ushort[] Memory = new ushort[1024 * 512], Colours = new ushort[32 * 256];
        public readonly byte[]? Map, Figures, Cast;

        public Area(List<HdDisc.Part> parts)
        {
            foreach (var (type, address, data) in parts)
                if (type == 3) Load(Memory, address, data);
                else if (type != 0) continue;
                else if (ColoursAt(address) is var at and >= 0) Buffer.BlockCopy(data, 0, Colours, at, Math.Min(data.Length & ~1, Colours.Length * 2 - at));
                else if (address == 0x80104000) Map = data;
                else if (address == 0x800d3800) Figures = data;
                else if (address == 0x800e3800) Cast = data;
        }

        /// <summary>Where in the colours a part belongs, or -1. The Japanese game keeps them 0x8000 lower.</summary>
        public static int ColoursAt(uint address) => address switch { >= 0x80033800 and < 0x80037800 => (int)(address - 0x80033800), >= 0x8002b800 and < 0x8002f800 => (int)(address - 0x8002b800), _ => -1 };

        /// <summary>Pictures come in squares of 32 words by 32 rows.</summary>
        public static void Load(ushort[] memory, uint address, byte[] data)
        {
            int left = (int)(address >> 24 & 63) * 32, top = (int)(address >> 16 & 31) * 32, across = Math.Max(1, (int)(address >> 8 & 63));
            for (var i = 0; i < data.Length / 2048; i++)
            {
                int x = left + i % across * 32, y = top + i / across * 32;
                if (x + 32 <= 1024 && y + 32 <= 512) for (var row = 0; row < 32; row++) Buffer.BlockCopy(data, i * 2048 + row * 64, memory, ((y + row) * 1024 + x) * 2, 64);
            }
        }

        public byte[] Words(int x, int y, int width, int height)
        {
            var bytes = new byte[width * height * 2];
            for (var row = 0; row < height; row++) Buffer.BlockCopy(Memory, ((y + row) * 1024 + x) * 2, bytes, row * width * 2, width * 2);
            return bytes;
        }
    }

    // ---- figures ----

    private static readonly int[] Side = { 8, 16, 24, 32 };
    /// <summary>The flat shadow on the floor: the last of a row of 32 colours, when that is a dark grey.</summary>
    private static bool IsShadow(ushort[] colours, int dot)
    {
        if (dot % 32 != 31) return false;
        int red = colours[dot] & 31, green = colours[dot] >> 5 & 31, blue = colours[dot] >> 10 & 31, most = Math.Max(red, Math.Max(green, blue));
        return most <= 6 && most - Math.Min(red, Math.Min(green, blue)) <= 1;
    }

    /// <summary>All frames that share a picture and its colours. A frame is put together, enlarged as one figure, and taken apart again.</summary>
    private sealed class Group
    {
        public required byte[] Dots;                                        // one byte a dot
        public required int Width, Height, PieceWidth, PieceHeight;
        public required ushort[] Colours;
        public required Func<int, int, byte[]> Source;                      // the words of a piece, as the game loads it
        public readonly List<(byte[] Rgba, int Width, int Height, int[] Body, int[] Edge)> Frames = new();
        public readonly Dictionary<(int, int), string[]> Names = new();
        public byte[]?[] Enlarged = Array.Empty<byte[]?>();

        public string[] NamesOf((int X, int Y) piece)
        {
            if (Names.TryGetValue(piece, out var names)) return names;
            var seen = Colours.Select(c => c > 0 ? (ushort)(c | 0x8000) : c).ToArray();
            string source = Xxh3.Name(Source(piece.X, piece.Y)), own = Xxh3.Name(Bytes(Colours)), see = Xxh3.Name(Bytes(seen));
            var end = $"-{PieceWidth / 2}x{PieceHeight}-0-0-{PieceWidth}x{PieceHeight}-P0-{Colours.Length - 1}.png";
            // Drawn solid, drawn see-through as a whole, and drawn with only the marked colours see-through.
            return Names[piece] = new[] { $"texupload-P8-{source}-{own}{end}", $"texupload-P8-{source}-{see}{end}", $"texupload-STP8-{source}-{see}{end}", $"texupload-STP8-{source}-{own}{end}" };
        }
    }

    private static void Frame(Group group, byte[] data, int at, int left, int top, HdPictures pack)
    {
        const int Size = 420, CentreX = 210, CentreY = 250;
        var picture = new byte[Size * Size];
        int[] body = new int[Size * Size], edge = new int[Size * Size];
        Array.Fill(body, -1); Array.Fill(edge, -1);
        int x0 = Size, y0 = Size, x1 = -1, y1 = -1, count = 0;
        for (int i = 0, cells = data[at++]; i < cells; i++, at += 5)
        {
            int z = data[at], w = Side[z & 3], h = Side[z >> 2 & 3], x = CentreX + (sbyte)data[at + 1], y = CentreY + (sbyte)data[at + 2], u = left + data[at + 3], v = top + data[at + 4];
            w = Math.Min(w, group.Width - u); h = Math.Min(h, group.Height - v);
            if (w <= 0 || h <= 0) continue;
            var turned = (z & 128) != 0;
            bool Solid(int cx, int cy) => cx >= 0 && cy >= 0 && cx < w && cy < h && group.Dots[(v + cy) * group.Width + u + (turned ? w - 1 - cx : cx)] is var dot && dot > 0 && dot < group.Colours.Length;
            for (var cy = 0; cy < h; cy++)
                for (var cx = 0; cx < w; cx++)
                {
                    int from = (v + cy) * group.Width + u + (turned ? w - 1 - cx : cx), to = (y + cy) * Size + x + cx, mark = from * 2 + (turned ? 1 : 0);
                    if (group.Dots[from] is var dot && dot > 0 && dot < group.Colours.Length)
                    {
                        if (picture[to] == 0) count++;
                        picture[to] = dot; body[to] = mark;
                        x0 = Math.Min(x0, x + cx); x1 = Math.Max(x1, x + cx); y0 = Math.Min(y0, y + cy); y1 = Math.Max(y1, y + cy);
                    }
                    else if (Solid(cx - 1, cy) || Solid(cx + 1, cy) || Solid(cx, cy - 1) || Solid(cx, cy + 1) || Solid(cx - 1, cy - 1) || Solid(cx + 1, cy - 1) || Solid(cx - 1, cy + 1) || Solid(cx + 1, cy + 1)) edge[to] = mark;
                }
        }
        if (count < 20) return;
        x0 = Math.Max(0, x0 - 2); y0 = Math.Max(0, y0 - 2); x1 = Math.Min(Size - 1, x1 + 2); y1 = Math.Min(Size - 1, y1 + 2);
        int width = x1 - x0 + 1, height = y1 - y0 + 1;
        var rgba = new byte[width * height * 4];
        int[] cutBody = new int[width * height], cutEdge = new int[width * height];
        var needed = false;
        for (var y = 0; y < height; y++)
            for (var x = 0; x < width; x++)
            {
                int from = (y0 + y) * Size + x0 + x, to = y * width + x, dot = picture[from];
                Colour(group.Colours[dot], rgba, to * 4);
                rgba[to * 4 + 3] = (byte)(dot > 0 && !IsShadow(group.Colours, dot) ? 255 : 0);
                cutBody[to] = body[from]; cutEdge[to] = dot > 0 ? -1 : edge[from];
                if (body[from] >= 0 && !needed) needed = !pack.Has(group.NamesOf(Piece(group, body[from] >> 1))[0]);
            }
        if (needed) group.Frames.Add((rgba, width, height, cutBody, cutEdge));
    }

    private static (int, int) Piece(Group group, int dot) => (dot % group.Width / group.PieceWidth, dot / group.Width / group.PieceHeight);

    private static void Hand(Group group, HdPictures.Unit unit, HdPictures pack)
    {
        if (group.Frames.Count == 0) return;
        group.Enlarged = new byte[]?[group.Frames.Count];
        for (var i = 0; i < group.Frames.Count; i++) { var at = i; var frame = group.Frames[i]; unit.Jobs.Add(new(frame.Rgba, frame.Width, frame.Height, big => group.Enlarged[at] = big)); }
        unit.Finish.Add(() => TakeApart(group, pack));
    }

    private static void TakeApart(Group group, HdPictures pack)
    {
        // A dot of the game's picture: its 4x4 new ones, from the frame where most of the dots around it are those of the picture
        // too. In the others something lies over it, or it is where two pieces meet.
        var dots = new Dictionary<int, (int Fit, byte[] Block)>();
        for (var i = 0; i < group.Frames.Count; i++)
        {
            var (rgba, w, h, bodyMarks, edgeMarks) = group.Frames[i];
            var big = group.Enlarged[i]!;
            bool[] figure = new bool[w * h], shadow = new bool[w * h], all = new bool[w * h];
            for (var p = 0; p < w * h; p++)
            {
                figure[p] = rgba[p * 4 + 3] > 0;
                shadow[p] = bodyMarks[p] >= 0 && !figure[p];
                all[p] = bodyMarks[p] >= 0;
            }
            var near = Wider(shadow, w, h); var beside = Wider(near, w, h);
            bool[] inside = HdArt.Outline(figure, w, h), whole = HdArt.Outline(all, w, h);
            var dark = new byte[3];
            for (var p = 0; p < w * h; p++) if (shadow[p]) { Colour(group.Colours[group.Dots[bodyMarks[p] >> 1]], dark, 0); break; }
            foreach (var marks in new[] { bodyMarks, edgeMarks })
                for (var p = 0; p < w * h; p++)
                {
                    if (marks[p] < 0) continue;
                    var turned = (marks[p] & 1) != 0;
                    int own = marks[p] >> 1, fit = 0;
                    var known = dots.TryGetValue(own, out var best);
                    if (known && best.Fit == 8) continue;
                    for (var y = -1; y <= 1; y++)
                        for (var x = -1; x <= 1; x++)
                        {
                            int column = p % w + x, line = p / w + y, wanted = own + y * group.Width + (turned ? -x : x);
                            if (x == 0 && y == 0 || column < 0 || line < 0 || column >= w || line >= h || wanted < 0 || wanted >= group.Dots.Length) continue;
                            var there = bodyMarks[line * w + column];
                            if (there >= 0 ? there >> 1 == wanted : group.Dots[wanted] == 0) fit++;
                        }
                    if (known && best.Fit >= fit) continue;
                    var block = new byte[64];
                    for (var y = 0; y < 4; y++)
                        for (var x = 0; x < 4; x++)
                        {
                            int from = (p / w * 4 + y) * w * 4 + p % w * 4 + x, to = (y * 4 + (turned ? 3 - x : x)) * 4;
                            var solid = inside[from];
                            if (!solid && beside[p]) dark.CopyTo(block, to); else Array.Copy(big, from * 3, block, to, 3);
                            block[to + 3] = (byte)(solid || (near[p] && whole[from]) ? 255 : 0);
                        }
                    dots[own] = (fit, block);
                }
            group.Enlarged[i] = null;
        }
        foreach (var piece in dots.GroupBy(each => Piece(group, each.Key)))
        {
            var names = group.NamesOf(piece.Key);
            var fresh = names.Select(pack.Claim).ToArray();
            if (!fresh[0]) continue;
            int w = group.PieceWidth * 4, left = piece.Key.Item1 * group.PieceWidth, top = piece.Key.Item2 * group.PieceHeight;
            var picture = Plain(group.PieceWidth, group.PieceHeight, (x, y) => group.Dots[(top + y) * group.Width + left + x], group.Colours);
            foreach (var (dot, (_, block)) in piece)
                for (var y = 0; y < 4; y++) block.AsSpan(y * 16, 16).CopyTo(picture.AsSpan((((dot / group.Width - top) * 4 + y) * w + (dot % group.Width - left) * 4) * 4));
            pack.Save(names[0], picture, w, group.PieceHeight * 4);
            if (fresh[1]) pack.Twin(names[1], names[0]);
            if (fresh[3] && names[3] != names[2] && group.Colours.Any(c => c >= 0x8000))
            {
                var some = (byte[])picture.Clone();
                SeeThrough(some, group.PieceWidth, group.PieceHeight, (x, y) => group.Dots[(top + y) * group.Width + left + x], group.Colours);
                pack.Save(names[3], some, w, group.PieceHeight * 4);
            }
            if (!fresh[2]) continue;
            for (var p = 3; p < picture.Length; p += 4) picture[p] = (byte)(picture[p] >= 128 ? 240 : 0);
            pack.Save(names[2], picture, w, group.PieceHeight * 4);
        }
        group.Frames.Clear();
    }

    private static bool[] Wider(bool[] shape, int w, int h)
    {
        var wide = new bool[w * h];
        for (var y = 0; y < h; y++)
            for (var x = 0; x < w; x++)
                if (shape[y * w + x]) for (var j = Math.Max(0, y - 1); j <= Math.Min(h - 1, y + 1); j++) for (var i = Math.Max(0, x - 1); i <= Math.Min(w - 1, x + 1); i++) wide[j * w + i] = true;
        return wide;
    }

    /// <summary>For the drawing where only the marked colours are see-through.</summary>
    private static void SeeThrough(byte[] picture, int width, int height, Func<int, int, int> dot, ushort[] colours)
    {
        bool Marked(int x, int y) => colours[Math.Min(dot(x, y), colours.Length - 1)] >= 0x8000;
        for (var y = 0; y < height; y++)
            for (var x = 0; x < width; x++)
            {
                var see = Marked(x, y);
                if (colours[Math.Min(dot(x, y), colours.Length - 1)] == 0)          // the new rim belongs to the dot beside it
                    for (var j = Math.Max(0, y - 1); j <= Math.Min(height - 1, y + 1); j++) for (var i = Math.Max(0, x - 1); i <= Math.Min(width - 1, x + 1); i++) see |= Marked(i, j);
                if (!see) continue;
                for (var j = 0; j < 4; j++) for (var i = 0; i < 4; i++) { var at = ((y * 4 + j) * width * 4 + x * 4 + i) * 4 + 3; if (picture[at] >= 128) picture[at] = 240; }
            }
    }

    /// <summary>The game's own dots, only larger: for what no figure uses.</summary>
    private static byte[] Plain(int width, int height, Func<int, int, int> dot, ushort[] colours)
    {
        var picture = new byte[width * height * 64];
        var one = new byte[4];
        for (var y = 0; y < height; y++)
            for (var x = 0; x < width; x++)
            {
                var c = colours[Math.Min(dot(x, y), colours.Length - 1)];
                Colour(c, one, 0); one[3] = (byte)(c == 0 ? 0 : 255);
                for (var j = 0; j < 4; j++) for (var i = 0; i < 4; i++) one.CopyTo(picture, ((y * 4 + j) * width * 4 + x * 4 + i) * 4);
            }
        return picture;
    }

    /// <summary>Everybody who stands in an area, and the monsters met there.</summary>
    private static void People(Area area, HdPictures.Unit unit, HdPictures pack)
    {
        if (area.Figures is not { } data || area.Cast is not { } cast) return;
        var dots = new byte[2048 * 512];
        Buffer.BlockCopy(area.Memory, 0, dots, 0, dots.Length);
        var groups = new Dictionary<string, Group>();
        for (var i = 0; i < I32(cast, 0) && 12 + 8 * i <= cast.Length; i++)
        {
            int at = 4 + 8 * i, colours = cast[at + 2], page = cast[at + 4], down = cast[at + 5], kind = cast[at + 6], bank = cast[at + 7];
            if (kind is < 1 or > 4) continue;                               // 1: 256 colours, 2: 32, 3: 64, 4: 128
            var size = kind == 1 ? 256 : 8 << kind;
            if (colours * size + size > area.Colours.Length) continue;
            var palette = area.Colours.AsSpan(colours * size, size).ToArray();
            if (palette.All(c => c == 0)) continue;
            var key = Xxh3.Name(Bytes(palette));
            if (!groups.TryGetValue(key, out var group))
                groups[key] = group = new() { Dots = dots, Width = 2048, Height = 512, PieceWidth = 64, PieceHeight = 32, Colours = palette, Source = (x, y) => area.Words(x * 32, y * 32, 32, 32) };
            try
            {
                var start = I32(data, 4 * bank);
                var seen = new HashSet<int>();
                for (int slot = 0, slots = U16(data, start) / 2; slot < slots; slot++)
                {
                    var list = start + U16(data, start + 2 * slot);
                    if (data[list + 1] <= 64 && seen.Add(list)) Frames(group, data, list, page % 16 * 128, page / 16 * 256 + down, seen, pack);
                }
            }
            catch (Exception error) when (error is IndexOutOfRangeException or ArgumentOutOfRangeException) { }     // a list that is no list: those figures stay as they are
        }
        foreach (var group in groups.Values) Hand(group, unit, pack);
    }

    private static void Frames(Group group, byte[] data, int list, int left, int top, HashSet<int> seen, HdPictures pack)
    {
        int count = data[list + 1], frames = list + 2 + 2 * count;
        for (var j = 0; j < count; j++)
        {
            if (data[list + 2 + 2 * j] >= 0x80) continue;
            var at = frames + U16(data, frames + 2 * data[list + 3 + 2 * j]);
            if (seen.Add(at)) Frame(group, data, at, left, top, pack);
        }
    }

    /// <summary>The party, on the map and in fights: three figures in a file, each with sheets of its own.</summary>
    private static void Party(List<HdDisc.Part> parts, int only, HdPictures.Unit unit, HdPictures pack)
    {
        // A dragon, or somebody who joins in the middle of a fight: one figure, not packed. The same one comes in up to five files.
        if (parts.FirstOrDefault(part => part.Type == 0 && (part.Address & 0xfff) == 0x80c) is { } single)
        {
            if (pack.First(Xxh3.Name(single.Data) + only)) Figure(single.Data, 0, single.Data.Length, only, unit, pack);
            return;
        }
        if (parts.Where(part => part.Type == 1).MaxBy(part => part.Data.Length) is not { } packed) return;
        byte[] data;
        try { data = HdDisc.Unpack(packed.Data); } catch (Exception error) when (error is IndexOutOfRangeException or ArgumentOutOfRangeException) { return; }
        for (var who = 0; who < 3; who++)
        {
            var start = I32(data, who * 4);
            if (start > 0 && start < data.Length) Figure(data, start, Enumerable.Range(0, 3).Select(i => I32(data, 4 * i)).Where(each => each > start).DefaultIfEmpty(data.Length).Min(), -1, unit, pack);
        }
    }

    /// <param name="only">One set of colours, or -1 for all.</param>
    private static void Figure(byte[] data, int start, int end, int only, HdPictures.Unit unit, HdPictures pack)
    {
        try
        {
            int sheets = start + I32(data, start), colours = start + I32(data, start + 4), moves = start + I32(data, start + 8), records = start + I32(data, start + 12);
            var before = new HashSet<string>();
            for (var set = 0; set < I32(data, colours) / 4; set++)          // the dragons have eight sets of colours
            {
                if (only >= 0 && set != only) continue;
                var palette = new ushort[32];
                Buffer.BlockCopy(data, colours + I32(data, colours + 4 * set), palette, 0, 64);
                if (!before.Add(Xxh3.Name(Bytes(palette)))) continue;
                var groups = new Dictionary<int, Group?>();
                var seen = new Dictionary<int, HashSet<int>>();
                for (var at = records; at + 3 <= end; at += 3)
                {
                    int sheet = data[at], move = data[at + 1];
                    try
                    {
                        if (!groups.TryGetValue(sheet, out var group)) groups[sheet] = group = Sheet(data, sheets + I32(data, sheets + 4 * sheet), palette);
                        if (group is null) continue;
                        if (!seen.TryGetValue(sheet, out var known)) seen[sheet] = known = new();
                        Frames(group, data, moves + U16(data, moves + 2 * move), 0, 0, known, pack);
                    }
                    catch (Exception error) when (error is IndexOutOfRangeException or ArgumentException) { groups.TryAdd(sheet, null); }
                }
                foreach (var group in groups.Values) if (group is not null) Hand(group, unit, pack);
            }
        }
        catch (Exception error) when (error is IndexOutOfRangeException or ArgumentException) { }
    }

    private static Group? Sheet(byte[] data, int at, ushort[] palette)
    {
        int width = U16(data, at) * 2, height = U16(data, at + 2), type = I32(data, at + 4), size = width * height, n = 0;
        at += 8;
        if (width != 256 || height is <= 0 or > 256) return null;
        var dots = new byte[size];
        if (type == 1)
            for (; n < size; at += 4) { var word = (uint)I32(data, at); foreach (var shift in new[] { 0, 5, 10, 16, 21, 26 }) if (n < size) dots[n++] = (byte)(word >> shift & 31); }
        else if (type == 2)
        {
            at += 4;
            var ring = new byte[512];
            int r = 494, flags = 0;
            while (n < size)
            {
                flags >>= 1;
                if ((flags & 0x100) == 0) flags = data[at++] | 0xff00;
                if ((flags & 1) != 0) { ring[r] = dots[n++] = data[at++]; r = (r + 1) & 511; continue; }
                int from = data[at] | (data[at + 1] & 0xf0) << 4, length = (data[at + 1] & 15) + 3;
                at += 2;
                for (var k = 0; k < length && n < size; k++) { ring[r] = dots[n++] = ring[(from + k) & 511]; r = (r + 1) & 511; }
            }
        }
        else Array.Copy(data, at, dots, 0, size);
        return new() { Dots = dots, Width = 256, Height = height, PieceWidth = 256, PieceHeight = height, Colours = palette, Source = (_, _) => dots };
    }

    // ---- places ----

    private static readonly int[] Tops = { 0, 63, 0, 63, 0, 31, 32, 63, 80, 143, 32, 63, 80, 143, 0, 63, 0, 31 }, Bottoms = { 31, 32, 31, 32, 15, 16, 47, 48, 111, 112, 47, 48, 111, 112, 31, 32, 15, 16 },
        Lefts = { 0, 0, 64, 80, 0, 64, 80, 0, 64 }, Rights = { 63, 63, 95, 95, 79, 95, 143, 63, 95 }, TreeColours = { 0, 0, 0, 0, 14, 0, 11, 0, 0 };

    /// <summary>Which parts of the four pages with floors and walls a map uses, and in which colours. Also those only shown later in the story.</summary>
    private static Dictionary<(int Bank, int Colours, bool Few), bool[]> Used(byte[] m)
    {
        var used = new Dictionary<(int, int, bool), bool[]>();
        ushort Head(int i) => U16(m, 2 + 2 * i);
        int W = m[0], H = m[1], N = W * H, grid = Head(0) * 4, tiles = (grid + 2 * N + 3) & ~3, end = Math.Min(Head(1) * 4, m.Length);
        void Use((int, int, bool) key, params (int U, int V)[] q)
        {
            if (!used.TryGetValue(key, out var page)) used[key] = page = new bool[65536];
            for (var v = Math.Max(0, q.Min(p => p.V)); v <= Math.Min(255, q.Max(p => p.V)); v++) for (var u = Math.Max(0, q.Min(p => p.U)); u <= Math.Min(255, q.Max(p => p.U)); u++) page[v * 256 + u] = true;
        }
        void Tile(uint d)
        {
            if (d == 0) return;
            int bank = (int)(d >> 28 & 3), low = (int)(d & 255);
            var mode = d >> 8 & 15;
            var key = (bank, (int)(d >> 24 & 15), (d >> 31 & 1) != 0);
            if (mode == 0) { int u = (low & 15) * 16, v = low & 0xf0; Use(key, (u, v), (u + 15, v + 15)); }
            else if ((mode & 8) == 0) { var o = Head(1 + bank * 2) * 4 + low * 4; if (o + 4 <= m.Length) Use(key, (m[o + 3], m[o + 2]), (m[o + 3] + m[o + 1], m[o + 2] + m[o])); }
            else { var o = Head(2 + bank * 2) * 4 + (int)(d & 0x7ff) * 8; if (o + 8 <= m.Length) Use(key, (m[o + 3], m[o + 2]), (m[o + 1], m[o]), (m[o + 7], m[o + 6]), (m[o + 5], m[o + 4])); }
        }
        uint At(byte[] data, int at) => at >= 0 && at + 4 <= data.Length ? (uint)I32(data, at) : 0;
        int Corner(int x, int y, int k) => (sbyte)m[0x30 + (y * W + x) * 4 + k];
        for (var y = 0; y < H; y++)
            for (var x = 0; x < W; x++)
            {
                int g = U16(m, grid + 2 * (y * W + x)), next = g + 1;
                if (g == 0) continue;
                uint Of(int i) => tiles + 4 * i + 4 <= end ? At(m, tiles + 4 * i) : 0;
                Tile(Of(g));
                if (y + 1 < H && (Corner(x, y + 1, 0) < Corner(x, y, 2) || Corner(x, y + 1, 1) < Corner(x, y, 3))) Tile(Of(next++));
                if (x + 1 < W && (Corner(x + 1, y, 0) < Corner(x, y, 1) || Corner(x + 1, y, 2) < Corner(x, y, 3))) Tile(Of(next));
            }
        for (var o = Head(17) * 4; At(m, o) != 0;)
        {
            var stop = o + U16(m, o + 2) * 4;
            for (var p = o + 4; p + 4 <= stop;)
            {
                int kind = m[p + 3], e = p + m[p + 2] * 4;
                if (e <= p) break;
                if (kind == 0) for (var q = p + 4; q < e; q += 20) Tile(At(m, q + 16));
                else if (kind == 4) Tile(0xB1800110);
                else if (kind < 15)
                {
                    var i = kind - 1;
                    for (var j = 0; j < 2; j++) Use((3, TreeColours[i], true), (Lefts[i], Tops[2 * i + j]), (Rights[i], Bottoms[2 * i + j]));
                }
                else if (kind == 0x10) for (var q = p + 4; q + 18 <= e;) { q += 16; int extra = m[q + 1], s = (extra + 5) >> 2; Tile(At(m, q + s * 4)); q += (s + extra) * 4; }
                else if (kind == 0x22) for (var q = p + 12; q < e; q += 24) Tile(At(m, q + 20));
                else if (kind == 0x27) Tile(At(m, p + ((m[p + 9] + 5) >> 2) * 4 + 12));
                else if (kind >= 0x40) foreach (var side in new[] { 0xB1800007u, 0xB1810007u, 0xBD800006u, 0xBD810006u }) Tile(side);
                p = e;
            }
            if (stop <= o) break;
            o = stop;
        }
        return used;
    }

    private static void Ground(Area area, HdPictures.Unit unit, HdPictures pack)
    {
        if (area.Map is not { } map) return;
        Dictionary<(int Bank, int Colours, bool Few), bool[]> all;
        try { all = Used(map); } catch (Exception error) when (error is IndexOutOfRangeException or ArgumentException) { return; }
        foreach (var ((bank, colours, few), use) in all)
        {
            var palette = few ? area.Colours.AsSpan(3 * 256 + colours * 16, 16).ToArray() : area.Colours.AsSpan((3 + colours) * 256, 256).ToArray();
            if (palette.All(c => c == 0)) continue;
            int left = 320 + 128 * bank, each = few ? 4 : 2, wide = 32 * each;
            var dots = new byte[65536];
            for (var y = 0; y < 256; y++) for (var x = 0; x < 256; x++) dots[y * 256 + x] = (byte)(few ? area.Memory[(256 + y) * 1024 + left + x / 4] >> (4 * (x & 3)) & 15 : area.Memory[(256 + y) * 1024 + left + x / 2] >> (8 * (x & 1)) & 255);
            var own = Xxh3.Name(Bytes(palette));
            var pieces = (from y in Enumerable.Range(0, 8)
                          from x in Enumerable.Range(0, 256 / wide)
                          where Enumerable.Range(0, 32 * wide).Any(i => use[(y * 32 + i / wide) * 256 + x * wide + i % wide])
                          let name = $"P{(few ? 4 : 8)}-{Xxh3.Name(area.Words(left + x * 32, 256 + y * 32, 32, 32))}-{own}-32x32-0-0-{wide}x32-P0-{palette.Length - 1}.png"
                          where !pack.Has("texupload-" + name)
                          select (X: x, Y: y, Name: name)).ToArray();
            if (pieces.Length == 0) continue;
            var rgba = new byte[65536 * 4];
            var solid = new bool[65536];
            for (var i = 0; i < 65536; i++) { Colour(palette[dots[i]], rgba, i * 4); solid[i] = palette[dots[i]] != 0 && use[i]; rgba[i * 4 + 3] = (byte)(solid[i] ? 255 : 0); }
            byte[] big = Array.Empty<byte>();
            unit.Jobs.Add(new(rgba, 256, 256, done => big = done));
            unit.Finish.Add(() =>
            {
                var inside = HdArt.Outline(solid, 256, 256);
                foreach (var (px, py, name) in pieces)
                {
                    if (!pack.Claim("texupload-" + name)) continue;
                    var picture = Plain(wide, 32, (x, y) => dots[(py * 32 + y) * 256 + px * wide + x], palette);
                    for (var y = 0; y < 128; y++)
                        for (var x = 0; x < wide * 4; x++)
                        {
                            int from = (py * 128 + y) * 1024 + px * wide * 4 + x, to = (y * wide * 4 + x) * 4;
                            if (!use[(py * 32 + y / 4) * 256 + px * wide + x / 4]) continue;
                            Array.Copy(big, from * 3, picture, to, 3);
                            picture[to + 3] = (byte)(inside[from] ? 255 : 0);
                        }
                    pack.Save("texupload-" + name, picture, wide * 4, 128);
                    if (!palette.Any(c => c >= 0x8000)) continue;
                    SeeThrough(picture, wide, 32, (x, y) => dots[(py * 32 + y) * 256 + px * wide + x], palette);
                    if (pack.Claim("texupload-ST" + name)) pack.Save("texupload-ST" + name, picture, wide * 4, 128);
                }
            });
        }
    }

    // ---- faces ----

    /// <summary>The faces of the menu: where each lies in its page, and its colours (x, y).</summary>
    private static readonly (int U, int V, int X, int Y)[] Heads = { (120, 0, 176, 2), (40, 48, 240, 2), (80, 0, 32, 2), (160, 0, 192, 2), (200, 0, 208, 2), (40, 0, 0, 2), (80, 48, 208, 1), (0, 0, 16, 2), (120, 48, 224, 1), (0, 48, 224, 2), (160, 48, 240, 1) };

    private static void Portraits(List<HdDisc.Part> parts, HdPictures.Unit unit, HdPictures pack)
    {
        var area = new Area(new());
        foreach (var (type, address, data) in parts)
            if (type == 3) Area.Load(area.Memory, address, data);
            else if (type == 0 && Area.ColoursAt(address) is var at and >= 0) Buffer.BlockCopy(data, 0, area.Colours, at / 512 * 512, Math.Min(data.Length & ~1, 512));
        foreach (var (u, v, px, py) in Heads)
        {
            var palette = area.Colours.AsSpan(py * 256 + px, 16).ToArray();
            var own = Xxh3.Name(Bytes(palette));
            var rgba = new byte[40 * 48 * 4];
            for (var y = 0; y < 48; y++) for (var x = 0; x < 40; x++) { Colour(palette[area.Memory[(256 + v + y) * 1024 + 896 + (u + x) / 4] >> (4 * ((u + x) & 3)) & 15], rgba, (y * 40 + x) * 4); rgba[(y * 40 + x) * 4 + 3] = 255; }
            byte[] big = Array.Empty<byte>();
            unit.Jobs.Add(new(rgba, 40, 48, done => big = done));
            unit.Finish.Add(() =>
            {
                for (var r = v / 32; r <= (v + 47) / 32; r++)
                    for (var c = u / 128; c <= (u + 39) / 128; c++)
                    {
                        int x0 = Math.Max(u, c * 128), x1 = Math.Min(u + 40, c * 128 + 128), y0 = Math.Max(v, r * 32), y1 = Math.Min(v + 48, r * 32 + 32), w = (x1 - x0) * 4, h = (y1 - y0) * 4;
                        var name = $"texupload-P4-{Xxh3.Name(area.Words(896 + c * 32, 256 + r * 32, 32, 32))}-{own}-32x32-{x0 - c * 128}-{y0 - r * 32}-{x1 - x0}x{y1 - y0}-P0-15.png";
                        if (!pack.Claim(name)) continue;
                        var picture = new byte[w * h * 4];
                        for (var y = 0; y < h; y++) for (var x = 0; x < w; x++) { Array.Copy(big, (((y0 - v) * 4 + y) * 160 + (x0 - u) * 4 + x) * 3, picture, (y * w + x) * 4, 3); picture[(y * w + x) * 4 + 3] = 255; }
                        pack.Save(name, picture, w, h);
                    }
            });
        }
    }
}
