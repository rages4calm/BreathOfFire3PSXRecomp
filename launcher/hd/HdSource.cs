using System.Buffers.Binary;
using System.Text.RegularExpressions;

/// <summary>Finds the pictures in the game's files, and cuts the enlarged ones into the pieces the game loads, under the names the toolkit looks for.</summary>
internal static class HdSource
{
    private const string Faces = "BIN/ETC/STATUS.EMI", Screens = "Clear screen ", Things = "Things of ", Spells = "Effects of ", Fights = "BIN/BATTLE/BATTLE.EMI", Sparks = "BIN/BATTLE/BATL_SE.EMI";

    /// <summary>What there is to do, faces and party first: a run that is stopped early then has what is seen most.</summary>
    public static IEnumerable<string> Units(HdDisc disc) => disc.Names
        .Where(name => name == Faces || Regex.IsMatch(name, @"^BIN/(PLCHAR|BPLCHAR|WORLD\d\d)/[A-Z0-9_]+\.EMI$"))
        .Where(name => !Regex.IsMatch(name, @"/DRG\d\d_0[1-9]"))                  // the same dragons again, for another place in memory
        .OrderBy(name => name == Faces ? 0 : name.StartsWith("BIN/PLCHAR", StringComparison.Ordinal) ? 1 : name.StartsWith("BIN/BPLCHAR", StringComparison.Ordinal) ? 2 : 3).ThenBy(name => name, StringComparer.Ordinal)
        .SelectMany(name => name.StartsWith("BIN/BPLCHAR/DRG", StringComparison.Ordinal) ? Enumerable.Range(0, 8).Select(set => $"{name}#{set}") : new[] { name })
        .SelectMany(name => name == Faces ? new[] { name }.Concat(Sheets.Select((_, i) => $"{Screens}{i + 1}"))
            : name.Contains("/AREA", StringComparison.Ordinal) ? new[] { name, Things + name }.Concat(Enumerable.Range(0, Pulses.Where(each => each.Place == Place(name)).Sum(each => each.Steps.Length)).Select(step => $"{Things}{name}#{step}")) : new[] { name })
        .Concat(disc.Names.Where(name => name == Sparks || Regex.IsMatch(name, @"^BIN/BMAGIC/[A-Z0-9_]+\.EMI$")).OrderBy(name => name, StringComparer.Ordinal).Select(name => Spells + name));

    private static int Place(string name) => name.IndexOf("/AREA", StringComparison.Ordinal) is var at and > 0 ? int.Parse(name.AsSpan(at + 5, 3)) : -1;

    public static HdPictures.Unit Read(HdDisc disc, string name, HdPictures pack)
    {
        var unit = new HdPictures.Unit(name, new(), new());
        if (name.StartsWith(Screens, StringComparison.Ordinal)) { Screen(disc, Sheets[int.Parse(name[Screens.Length..]) - 1], unit, pack); return unit; }
        if (name.StartsWith(Spells, StringComparison.Ordinal)) { Effects(disc, name[Spells.Length..], unit, pack); return unit; }
        // Added after 0.9.0, and a part of their own: who has the pictures already then only waits for these.
        var things = name.StartsWith(Things, StringComparison.Ordinal);
        if (things) name = name[Things.Length..];
        var (file, set) = name.IndexOf('#') is var at and > 0 ? (name[..at], name[at + 1] - '0') : (name, -1);
        var parts = HdDisc.Parts(disc.Get(file)!);
        if (name == Faces) Portraits(parts, unit, pack);
        else if (name.Contains("CHAR/", StringComparison.Ordinal)) Party(parts, set, unit, pack);
        else { var area = new Area(parts); if (!things || set >= 0) People(area, unit, pack, things ? Place(name) : -1, set); if (set < 0) Ground(area, unit, pack, Place(name), things); }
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
        public readonly byte[]? Map, Figures, Cast, Program;
        public readonly uint ProgramAt;

        public Area(List<HdDisc.Part> parts)
        {
            foreach (var (type, address, data) in parts)
                if (type == 3) Load(Memory, address, data);
                else if (type != 0) continue;
                else if (ColoursAt(address) is var at and >= 0) Buffer.BlockCopy(data, 0, Colours, at, Math.Min(data.Length & ~1, Colours.Length * 2 - at));
                else if (address == 0x80104000) Map = data;
                else if (address == 0x800d3800) Figures = data;
                else if (address == 0x800e3800) Cast = data;
                else if (address is >= 0x801e0000 and < 0x80200000) (Program, ProgramAt) = (data, address);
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
        public int Bits = 8;
        public required Func<int, int, byte[]> Source;                      // the words of a piece, as the game loads it
        public readonly List<(byte[] Rgba, int Width, int Height, int[] Body, int[] Edge)> Frames = new();
        public readonly Dictionary<(int, int), string[]> Names = new();
        public byte[]?[] Enlarged = Array.Empty<byte[]?>();
        private readonly Dictionary<(int, int), byte[]> done = new();

        /// <summary>Not enlarged yet, here or in a place before.</summary>
        public bool Lacks(int dot, HdPictures pack)
        {
            var piece = Piece(this, dot);
            if (!done.TryGetValue(piece, out var dots)) done[piece] = dots = pack.Enlarged(NamesOf(piece)[0]);
            return !HdPictures.Has(dots, InPiece(dot));
        }

        public int InPiece(int dot) => dot / Width % PieceHeight * PieceWidth + dot % Width % PieceWidth;

        public string[] NamesOf((int X, int Y) piece)
        {
            if (Names.TryGetValue(piece, out var names)) return names;
            var seen = Colours.Select(c => c > 0 ? (ushort)(c | 0x8000) : c).ToArray();
            string source = Xxh3.Name(Source(piece.X, piece.Y)), own = Xxh3.Name(Bytes(Colours)), see = Xxh3.Name(Bytes(seen));
            var end = $"-{PieceWidth * Bits / 16}x{PieceHeight}-0-0-{PieceWidth}x{PieceHeight}-P0-{Colours.Length - 1}.png";
            // Drawn solid, drawn see-through as a whole, and drawn with only the marked colours see-through.
            return Names[piece] = new[] { $"texupload-P{Bits}-{source}-{own}{end}", $"texupload-P{Bits}-{source}-{see}{end}", $"texupload-STP{Bits}-{source}-{see}{end}", $"texupload-STP{Bits}-{source}-{own}{end}" };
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
                if (body[from] >= 0 && !needed) needed = group.Lacks(body[from] >> 1, pack);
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
            var done = pack.Enlarged(names[0]);
            if (piece.All(each => HdPictures.Has(done, group.InPiece(each.Key)))) continue;
            var own = new byte[group.PieceWidth * group.PieceHeight / 8];
            foreach (var each in piece) own[group.InPiece(each.Key) >> 3] |= (byte)(1 << (group.InPiece(each.Key) & 7));
            int w = group.PieceWidth * 4, left = piece.Key.Item1 * group.PieceWidth, top = piece.Key.Item2 * group.PieceHeight;
            var picture = Plain(group.PieceWidth, group.PieceHeight, (x, y) => group.Dots[(top + y) * group.Width + left + x], group.Colours);
            foreach (var (dot, (_, block)) in piece)
                for (var y = 0; y < 4; y++) block.AsSpan(y * 16, 16).CopyTo(picture.AsSpan((((dot / group.Width - top) * 4 + y) * w + (dot % group.Width - left) * 4) * 4));
            if (names[3] != names[2] && group.Colours.Any(c => c >= 0x8000))
            {
                var some = (byte[])picture.Clone();
                SeeThrough(some, group.PieceWidth, group.PieceHeight, (x, y) => group.Dots[(top + y) * group.Width + left + x], group.Colours);
                pack.Save(names[3], some, w, group.PieceHeight * 4, own);
            }
            var through = (byte[])picture.Clone();
            for (var p = 3; p < through.Length; p += 4) through[p] = (byte)(through[p] >= 128 ? 240 : 0);
            pack.Save(names[2], through, w, group.PieceHeight * 4, own);
            pack.Save(names[0], picture, w, group.PieceHeight * 4, own, twin: names[1]);         // last: a run that is stopped looks at this one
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
    /// <param name="pulse">A place's number: then only the figures there whose colours keep moving, after so many <paramref name="step"/>s.</param>
    private static void People(Area area, HdPictures.Unit unit, HdPictures pack, int pulse, int step)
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
            foreach (var now in pulse < 0 ? new[] { palette } : Pulse(palette, pulse, kind, colours, step))
            {
                var key = Xxh3.Name(Bytes(now));
                if (!groups.TryGetValue(key, out var group))
                    groups[key] = group = new() { Dots = dots, Width = 2048, Height = 512, PieceWidth = 64, PieceHeight = 32, Colours = now, Source = (x, y) => area.Words(x * 32, y * 32, 32, 32) };
                Lists(group, data, bank, page % 16 * 128, page / 16 * 256 + down, pack);
            }
        }
        foreach (var group in groups.Values) Hand(group, unit, pack);
    }

    /// <summary>
    /// Five figures glow: every few frames the game copies other colours of theirs over some of them. Each row: the place, the kind
    /// and number of the figure's colours, and the copies in their order (to, from, how many). Together they are Amalgam, Garr with
    /// his power let go, Myria in her room and before the last fight, and Myria in that fight.
    /// </summary>
    private static readonly (int Place, int Kind, int Colours, (int To, int From, int Count)[] Steps)[] Pulses =
    {
        (28, 1, 17, Glow(24, 32, 7, 12).Prepend((1, 132, 30)).Append((1, 102, 30)).ToArray()),
        (85, 4, 33, Glow(33, 42, 9, 9)), (174, 4, 34, Glow(8, 32, 7, 9)), (198, 4, 35, Glow(8, 32, 7, 9)), (198, 4, 35, Glow(8, 33, 7, 7)),
        (198, 1, 16, new[] { (120, 208, 8), (120, 168, 8), (120, 216, 8), (120, 160, 8) }),
    };
    private static (int To, int From, int Count)[] Glow(int to, int from, int count, int steps) => Enumerable.Range(0, steps).Select(i => (to, from + i * count, count)).ToArray();

    private static IEnumerable<ushort[]> Pulse(ushort[] palette, int place, int kind, int colours, int wanted)
    {
        foreach (var each in Pulses.Where(each => each.Place == place))
        {
            var now = (ushort[])palette.Clone();
            foreach (var (to, from, count) in each.Steps)
            {
                if (each.Kind == kind && each.Colours == colours) { Array.Copy(now, from, now, to, count); if (wanted == 0) yield return now; }
                if (--wanted < 0) yield break;
            }
        }
    }

    private static void Lists(Group group, byte[] data, int bank, int left, int top, HdPictures pack)
    {
        try
        {
            var start = I32(data, 4 * bank);
            var seen = new HashSet<int>();
            for (int slot = 0, slots = U16(data, start) / 2; slot < slots; slot++)
            {
                var list = start + U16(data, start + 2 * slot);
                if (data[list + 1] <= 64 && seen.Add(list)) Frames(group, data, list, left, top, seen, pack);
            }
        }
        catch (Exception error) when (error is IndexOutOfRangeException or ArgumentOutOfRangeException) { }     // a list that is no list: those figures stay as they are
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

    // ---- spells and blows ----

    /// <summary>
    /// A spell's colours as they are, and as most spells change them before they use them: all marked as see-through,
    /// the first one too, left as it was, or emptied.
    /// </summary>
    private static IEnumerable<ushort[]> Forms(ushort[] own)
    {
        ushort[] marked = own.Select(c => (ushort)(c | 0x8000)).ToArray();
        ushort[] With(ushort first, ushort[] rest) { var all = (ushort[])rest.Clone(); all[0] = first; return all; }
        return new[] { own, With(0, own), With(0, marked), With(own[0], marked), marked }.DistinctBy(all => Xxh3.Name(Bytes(all)));
    }

    /// <summary>
    /// A spell brings one or two sheets and their colours: whole pictures such as water and fire, and often a list of frames put
    /// together from pieces, like a figure. A sheet 128 words wide has 256 colours, a narrower one 16, of which the first three rows are used.
    /// </summary>
    private static void Effects(HdDisc disc, string file, HdPictures.Unit unit, HdPictures pack)
    {
        if (disc.Get("BIN/ETC/FIRST.EMI") is not { } first || disc.Get(file) is not { } own) return;
        List<HdDisc.Part> common = HdDisc.Parts(first), parts = HdDisc.Parts(own);
        var sheets = parts.Where(part => part.Type == 3).ToArray();
        if (sheets.Length == 0) return;
        var blows = file == Sparks;
        // The sparks of a blow: their sheet is in one file, their frames and colours in another.
        if (blows && disc.Get(Fights) is { } fights) parts = HdDisc.Parts(fights).Where(part => part.Type == 0).Concat(parts).ToList();
        var area = new Area(common.Where(part => blows || part.Type == 0).Concat(parts).ToList());
        var frames = parts.FirstOrDefault(part => part.Type == 0 && part.Address == (blows ? 0x800f0800 : 0x800c3800))?.Data;
        Group Pieces(bool few, ushort[] colours)
        {
            int each = few ? 4 : 2, wide = 1024 * each;
            var dots = new byte[wide * 512];
            for (var i = 0; i < dots.Length; i++) dots[i] = (byte)(area.Memory[i / each] >> (16 / each * (i % each)) & (few ? 15 : 255));
            return new() { Dots = dots, Width = wide, Height = 512, PieceWidth = 32 * each, PieceHeight = 32, Bits = few ? 4 : 8, Colours = colours, Source = (x, y) => area.Words(x * 32, y * 32, 32, 32) };
        }
        if (blows)
        {
            if (frames is null) return;
            foreach (var row in Rows(432, 8)) { var blow = Pieces(true, area.Colours.AsSpan(row * 16, 16).ToArray()); Lists(blow, frames, 0, 832 * 4, 256, pack); Hand(blow, unit, pack); }
            var state = Pieces(true, area.Colours.AsSpan(255 * 16, 16).ToArray());                                  // what shows that somebody is poisoned, asleep...
            Lists(state, frames, 1, 320 * 4, 240, pack);
            Hand(state, unit, pack);
            return;
        }
        var rows = parts.Where(part => part.Type == 0).Select(part => Area.ColoursAt(part.Address)).Where(at => at >= 0).Select(at => at / 32).Distinct().ToArray();
        if (rows.Length == 0) return;
        static (int X, int Y, int Wide, int High) Lies(HdDisc.Part part)
        {
            int across = Math.Max(1, (int)(part.Address >> 8 & 63)), count = part.Data.Length / 2048;
            return ((int)(part.Address >> 24 & 63) * 32, (int)(part.Address >> 16 & 31) * 32, Math.Min(across, count) * 32, (count + across - 1) / across * 32);
        }
        int[] Sets(bool few) => few ? rows.SelectMany(row => Rows(row, 3)).ToArray() : rows;
        if (frames is not null)
        {
            var main = sheets.Select(Lies).OrderBy(each => each.X == 832 ? 0 : 1).First();
            var few = main.Wide < 128;
            foreach (var row in Sets(few))
            {
                var plain = area.Colours.AsSpan(row * 16, few ? 16 : 256).ToArray();
                if (plain.Distinct().Count() < 3) continue;
                var known = new HashSet<string>();
                foreach (var colours in Forms(plain))
                {
                    if (colours[0] != 0 && plain[0] == 0 || !known.Add(Xxh3.Name(Bytes(colours)))) continue;
                    known.Add(Xxh3.Name(Bytes(colours.Select(c => c > 0 ? (ushort)(c | 0x8000) : c).ToArray())));     // comes with it
                    var group = Pieces(few, colours);
                    for (var bank = 0; bank < I32(frames, 0) / 4; bank++) Lists(group, frames, bank, main.X * (few ? 4 : 2), 256, pack);
                    Hand(group, unit, pack);
                }
            }
        }
        // The rest of the sheets, once the frames are in place: what those have made stays.
        for (var i = 0; i < sheets.Length; i++)
        {
            var (x, y, wide, high) = Lies(sheets[i]);
            var few = wide < 128;
            var later = sheets.Skip(i + 1).Select(Lies).ToArray();
            Sheet(area, new(file, x, y, wide, high, few, few && x == 896 ? Windows.Concat(Sets(few)).ToArray() : Sets(few)), unit, pack,
                (bx, by) => !later.Any(over => x + bx >= over.X && x + bx < over.X + over.Wide && y + by >= over.Y && y + by < over.Y + over.High), forms: true);
        }
        var steps = unit.Finish.ToArray();                                  // one after the other: the frames first
        unit.Finish.Clear();
        unit.Finish.Add(() => { foreach (var step in steps) step(); });
    }

    // ---- places ----

    private static readonly int[] Tops = { 0, 63, 0, 63, 0, 31, 32, 63, 80, 143, 32, 63, 80, 143, 0, 63, 0, 31 }, Bottoms = { 31, 32, 31, 32, 15, 16, 47, 48, 111, 112, 47, 48, 111, 112, 31, 32, 15, 16 },
        Lefts = { 0, 0, 64, 80, 0, 64, 80, 0, 64 }, Rights = { 63, 63, 95, 95, 79, 95, 143, 63, 95 }, TreeColours = { 0, 0, 0, 0, 14, 0, 11, 0, 0 };

    /// <summary>Which parts of the four pages with floors and walls a map uses, and in which colours. Also those only shown later in the story.</summary>
    private static void Mark(Dictionary<(int, int, bool), Page> used, (int, int, bool) key, int left, int top, int right, int bottom)
    {
        if (!used.TryGetValue(key, out var page)) used[key] = page = new(new bool[65536], new byte[65536]);
        for (var v = top; v <= bottom; v++)
            for (var u = left; u <= right; u++)
            {
                page.Used[v * 256 + u] = true;
                page.Rims[v * 256 + u] |= (byte)((u == left ? 1 : 0) | (u == right ? 2 : 0) | (v == top ? 4 : 0) | (v == bottom ? 8 : 0));
            }
    }

    private static Dictionary<(int Bank, int Colours, bool Few), Page> Used(byte[] m)
    {
        var used = new Dictionary<(int, int, bool), Page>();
        ushort Head(int i) => U16(m, 2 + 2 * i);
        int W = m[0], H = m[1], N = W * H, grid = Head(0) * 4, tiles = (grid + 2 * N + 3) & ~3, end = Math.Min(Head(1) * 4, m.Length);
        void Use((int, int, bool) key, params (int U, int V)[] q)
        {
            Mark(used, key, Math.Max(0, q.Min(p => p.U)), Math.Max(0, q.Min(p => p.V)), Math.Min(255, q.Max(p => p.U)), Math.Min(255, q.Max(p => p.V)));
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
                else if (kind == 0x10) for (var q = p + 4; q + 18 <= e;) { q += 16; int extra = m[q + 1], s = (extra + 5) >> 2; for (var i = 0; i < Math.Max(1, extra); i++) Tile(At(m, q + (s + i) * 4)); q += (s + extra) * 4; }
                else if (kind == 0x22) for (var q = p + 12; q < e; q += 24) Tile(At(m, q + 20));
                else if (kind == 0x27) for (var i = 0; i < Math.Max(1, (int)m[p + 9]); i++) Tile(At(m, p + ((m[p + 9] + 5) >> 2) * 4 + 12 + 8 * i));
                else if (kind >= 0x40) foreach (var side in new[] { 0xB1800007u, 0xB1810007u, 0xBD800006u, 0xBD810006u }) Tile(side);
                p = e;
            }
            if (stop <= o) break;
            o = stop;
        }
        // Tiles that take the place of others as the story goes on.
        foreach (var (kind, at, size) in Records(m, 15)) if ((kind & 63) == 2 && size >= 3) { Tile(At(m, at + 4)); Tile(At(m, at + 8)); }
        for (var o = Head(19) * 4; At(m, o) != 0; o += U16(m, o + 2) * 4 + 4)
            for (int i = 0, words = U16(m, o + 2), w = o + 4; i < words;)
            {
                var kind = m[Math.Min(m.Length - 1, w + i * 4 + 3)];
                if (kind == 0) i++;
                if (kind is 0 or 1) { Tile(At(m, w + i * 4 + (kind == 0 ? 0 : 4))); Tile(At(m, w + i * 4 + (kind == 0 ? 4 : 8))); }
                i += kind == 2 ? 3 : 2;
            }
        return used;
    }

    private static byte[] Bits(int wide, Func<int, int, bool> dot)
    {
        var bits = new byte[wide * 32 / 8];
        for (var y = 0; y < 32; y++) for (var x = 0; x < wide; x++) if (dot(x, y)) bits[(y * wide + x) >> 3] |= (byte)(1 << (x & 7));
        return bits;
    }

    /// <summary>A tile's straight side stays straight, whatever lies beside it on the page: a rounded corner would be a hole in the floor.</summary>
    private static void StraightRims(bool[] inside, bool[] solid, bool[] use, byte[] rims)
    {
        for (var y = 0; y < 256; y++)
            for (var x = 0; x < 256; x++)
            {
                var at = y * 256 + x;
                var rim = rims[at];
                if (!use[at] || rim == 0) continue;
                int left = (rim & 1) != 0 ? x : Math.Max(0, x - 1), right = (rim & 2) != 0 ? x : Math.Min(255, x + 1), top = (rim & 4) != 0 ? y : Math.Max(0, y - 1), bottom = (rim & 8) != 0 ? y : Math.Min(255, y + 1);
                var same = true;
                for (var j = top; j <= bottom; j++) for (var i = left; i <= right; i++) same &= solid[j * 256 + i] == solid[at];
                if (same) for (var j = 0; j < 4; j++) for (var i = 0; i < 4; i++) inside[(y * 4 + j) * 1024 + x * 4 + i] = solid[at];
            }
    }

    /// <summary>What a map uses of one page of pictures, and the rims of the tiles in it: 1 left, 2 right, 4 top, 8 bottom.</summary>
    private sealed record Page(bool[] Used, byte[] Rims);

    /// <summary>
    /// Tiles that lie side by side on the page lie elsewhere on the map. The upscaler draws the edge between them, which would be a
    /// dark line across a floor. So near a rim only colours count that are there inside the same tile.
    /// </summary>
    private static byte[] InsideRims(byte[] big, byte[] rgba, bool[] solid, byte[] rims)
    {
        for (var y = 0; y < 256; y++)
            for (var x = 0; x < 256; x++)
            {
                var at = y * 256 + x;
                var rim = rims[at];
                if (!solid[at] || rim == 0 && (x == 0 || (rims[at - 1] & 1) == 0) && (x == 255 || (rims[at + 1] & 2) == 0) && (y == 0 || (rims[at - 256] & 4) == 0) && (y == 255 || (rims[at + 256] & 8) == 0)) continue;
                int left = (rim & 1) != 0 ? x : Math.Max(0, x - 1), right = (rim & 2) != 0 ? x : Math.Min(255, x + 1), top = (rim & 4) != 0 ? y : Math.Max(0, y - 1), bottom = (rim & 8) != 0 ? y : Math.Min(255, y + 1);
                for (var k = 0; k < 3; k++)
                {
                    int least = 255, most = 0;
                    for (var j = top; j <= bottom; j++) for (var i = left; i <= right; i++) if (solid[j * 256 + i]) { int c = rgba[(j * 256 + i) * 4 + k]; least = Math.Min(least, c); most = Math.Max(most, c); }
                    for (var j = 0; j < 4; j++) for (var i = 0; i < 4; i++) { ref var c = ref big[((y * 4 + j) * 1024 + x * 4 + i) * 3 + k]; c = (byte)Math.Clamp((int)c, least, most); }
                }
            }
        return big;
    }

    private static void Ground(Area area, HdPictures.Unit unit, HdPictures pack, int number, bool things)
    {
        if (area.Map is not { } map) return;
        Dictionary<(int Bank, int Colours, bool Few), Page> all;
        try { all = things ? Objects(area) : Used(map); } catch (Exception error) when (error is IndexOutOfRangeException or ArgumentException) { return; }
        var seen = new HashSet<string>();
        var planned = new Dictionary<string, byte[]>();
        foreach (var (now, moved) in Moments(area, map, number))
            foreach (var ((bank, colours, few), page) in all)
            {
                var palette = few ? now.Colours.AsSpan(3 * 256 + colours * 16, 16).ToArray() : now.Colours.AsSpan((3 + colours) * 256, 256).ToArray();
                if (palette.All(c => c == 0)) continue;
                var own = Xxh3.Name(Bytes(palette));
                if (!seen.Add($"{bank} {colours} {few} {moved} {own}")) continue;
                int left = 320 + 128 * bank, each = few ? 4 : 2, wide = 32 * each;
                var pieces = new List<(int X, int Y, string Name, byte[] Dots)>();
                for (var y = 0; y < 8; y++)
                    for (var x = 0; x < 256 / wide; x++)
                    {
                        var mine = Bits(wide, (i, j) => page.Used[(y * 32 + j) * 256 + x * wide + i]);
                        if (mine.All(bits => bits == 0)) continue;
                        var name = $"P{(few ? 4 : 8)}-{Xxh3.Name(now.Words(left + x * 32, 256 + y * 32, 32, 32))}-{own}-32x32-0-0-{wide}x32-P0-{palette.Length - 1}.png";
                        if (!planned.TryGetValue(name, out var done)) done = pack.Enlarged("texupload-" + name);
                        if (!mine.Where((bits, at) => (bits & ~(at < done.Length ? done[at] : 0)) != 0).Any()) continue;
                        planned[name] = mine.Select((bits, at) => (byte)(bits | (at < done.Length ? done[at] : 0))).ToArray();
                        pieces.Add((x, y, name, mine));
                    }
                if (pieces.Count == 0) continue;
                var dots = new byte[65536];
                for (var y = 0; y < 256; y++) for (var x = 0; x < 256; x++) dots[y * 256 + x] = (byte)(few ? now.Memory[(256 + y) * 1024 + left + x / 4] >> (4 * (x & 3)) & 15 : now.Memory[(256 + y) * 1024 + left + x / 2] >> (8 * (x & 1)) & 255);
                // Only the part with something new goes to the upscaler, and a little around it.
                int x0 = Math.Max(0, pieces.Min(piece => piece.X) * wide - 8), x1 = Math.Min(256, (pieces.Max(piece => piece.X) + 1) * wide + 8), y0 = Math.Max(0, pieces.Min(piece => piece.Y) * 32 - 8), y1 = Math.Min(256, (pieces.Max(piece => piece.Y) + 1) * 32 + 8);
                var cut = new byte[(x1 - x0) * (y1 - y0) * 4];
                for (var y = y0; y < y1; y++)
                    for (var x = x0; x < x1; x++)
                    {
                        int from = y * 256 + x, to = ((y - y0) * (x1 - x0) + x - x0) * 4;
                        Colour(palette[dots[from]], cut, to);
                        cut[to + 3] = (byte)(palette[dots[from]] != 0 && page.Used[from] ? 255 : 0);
                    }
                byte[] enlarged = Array.Empty<byte>();
                unit.Jobs.Add(new(cut, x1 - x0, y1 - y0, done => enlarged = done));
                unit.Finish.Add(() => { Tiles(pack, page, dots, palette, enlarged, x0, y0, x1 - x0, y1 - y0, wide, pieces); enlarged = Array.Empty<byte>(); });
            }
    }

    /// <summary>Cuts an enlarged part of a page into the pieces the game loads.</summary>
    private static void Tiles(HdPictures pack, Page page, byte[] dots, ushort[] palette, byte[] enlarged, int left, int top, int width, int height, int wide, List<(int X, int Y, string Name, byte[] Dots)> pieces)
    {
        var (use, rims) = page;
        var rgba = new byte[65536 * 4];
        var solid = new bool[65536];
        for (var i = 0; i < 65536; i++) { Colour(palette[dots[i]], rgba, i * 4); solid[i] = palette[dots[i]] != 0 && use[i]; }
        var big = new byte[1024 * 1024 * 3];
        for (var y = 0; y < height * 4; y++) enlarged.AsSpan(y * width * 12, width * 12).CopyTo(big.AsSpan(((top * 4 + y) * 1024 + left * 4) * 3));
        InsideRims(big, rgba, solid, rims);
        var inside = HdArt.Outline(solid, 256, 256);
        StraightRims(inside, solid, use, rims);
        foreach (var (px, py, name, dotsHere) in pieces)
        {
            var picture = Plain(wide, 32, (x, y) => dots[(py * 32 + y) * 256 + px * wide + x], palette);
            for (var y = 0; y < 128; y++)
                for (var x = 0; x < wide * 4; x++)
                {
                    int from = (py * 128 + y) * 1024 + px * wide * 4 + x, to = (y * wide * 4 + x) * 4;
                    if (!use[(py * 32 + y / 4) * 256 + px * wide + x / 4]) continue;
                    Array.Copy(big, from * 3, picture, to, 3);
                    picture[to + 3] = (byte)(inside[from] ? 255 : 0);
                }
            if (palette.Any(c => c >= 0x8000))
            {
                var some = (byte[])picture.Clone();
                SeeThrough(some, wide, 32, (x, y) => dots[(py * 32 + y) * 256 + px * wide + x], palette);
                pack.Save("texupload-ST" + name, some, wide * 4, 128, dotsHere);
            }
            pack.Save("texupload-" + name, picture, wide * 4, 128, dotsHere);
        }
    }

    /// <summary>
    /// What stands about in a place and is no part of its map: carts, wheels, machines. The place's program has a list of them. Each is a
    /// row of flat pieces of 40 bytes: colours, four corners, a direction, and where on the sheet it lies.
    /// </summary>
    private static Dictionary<(int Bank, int Colours, bool Few), Page> Objects(Area area)
    {
        var used = new Dictionary<(int, int, bool), Page>();
        void Use(int colours, int left, int top, int right, int bottom) => Mark(used, (3, colours, true), left, top, right, bottom);
        Use(10, 224, 48, 255, 79);                                          // the dust when something breaks
        Mark(used, (0, 0, false), 0, 0, 15, 15);                            // the first tile: its number is 0, which elsewhere means none
        if (area.Program is not { } d) return used;
        for (var o = 0; o + 8 <= d.Length; o += 4)
        {
            long count = d[o], at = (uint)I32(d, o + 4) - (long)area.ProgramAt;
            if (count == 0 || at < 0 || (at & 1) != 0 || at + count * 40 > d.Length) continue;
            var rows = Enumerable.Range(0, (int)count).Select(i => (int)at + i * 40).ToArray();
            if (rows.Any(row => U16(d, row) > 15) || rows.All(row => d.AsSpan(row + 32, 8).IndexOfAnyExcept((byte)0) < 0)) continue;
            foreach (var row in rows)
            {
                int[] u = { d[row + 32], d[row + 34], d[row + 36], d[row + 38] }, v = { d[row + 33], d[row + 35], d[row + 37], d[row + 39] };
                Use(U16(d, row), u.Min(), v.Min(), u.Max(), v.Max());
            }
        }
        return used;
    }

    /// <summary>Stands for "when the place's own program says so".</summary>
    private const int Own = 0x10000;

    /// <summary>
    /// The states a map goes through while it is on the screen. Water, lava and lamps move because the game puts other colours or
    /// another piece of picture in their place every few frames, and some places get other colours as the story goes on. All of that
    /// is written down in the map. The second value says which pieces of picture are in place.
    /// </summary>
    private static IEnumerable<(Area Now, string Moved)> Moments(Area area, byte[] m, int number)
    {
        var tints = new List<(int When, uint Rows, int[] By)>();
        // Three places get other colours from their own program: the fight in the tower, a switched room, and the desert's night.
        if (number == 85) tints.Add((Own, 8u << 16, new[] { -8, -8, -8 }));
        if (number == 148) tints.Add((Own, 0x380u << 16, new[] { -6, -4, -4 }));
        if (number == 189) tints.AddRange(new[] { (Own, 6u << 16, new[] { -6, -2, 0 }), (Own + 1, 6u << 16, new[] { 0, -1, 0 }) });
        var shows = new List<(int When, int Period, uint[] Steps, bool Pictures)>();
        foreach (var (kind, at, size) in Records(m, 15))
            if ((kind & 63) == 0 && size >= 3) tints.Add((U16(m, at), (uint)I32(m, at + 4), new int[] { (sbyte)m[at + 8], (sbyte)m[at + 9], (sbyte)m[at + 10] }));
        foreach (var (kind, at, size) in Records(m, 16))
            if ((kind & 127) is 0 or 2 && size >= 3)
            {
                var pictures = (kind & 127) == 2;
                shows.Add((U16(m, at + 4), pictures ? m[at] + 1 : Math.Max(1, (int)m[at]), Enumerable.Range(2, size - 2).Select(i => (uint)I32(m, at + 4 * i)).ToArray(), pictures));
            }
        // What hangs on the story: none of it, each alone, all of it.
        var story = tints.Select(tint => tint.When).Concat(shows.Select(show => show.When)).Where(when => (when & 0xff00) != 0x4000).Distinct().ToArray();
        var cases = new List<int[]> { Array.Empty<int>() };
        cases.AddRange(story.Select(when => new[] { when }));
        if (story.Length > 1) cases.Add(story);
        foreach (var on in cases)
        {
            bool Is(int when) => (when & 0xff00) == 0x4000 ? (when & 1) != 0 : on.Contains(when);
            var now = new Area(new());
            area.Memory.CopyTo(now.Memory, 0); area.Colours.CopyTo(now.Colours, 0);
            foreach (var (when, rows, by) in tints) if (when < Own || Is(when)) Tint(area.Colours, now.Colours, rows, Is(when) ? by : new int[3], number == 85 ? 0 : 1);
            var running = shows.Where(show => Is(show.When)).ToArray();
            long frames = 1;
            foreach (var show in running) { long a = frames, b = show.Period; while (b != 0) (a, b) = (b, a % b); frames = Math.Min(4096, frames / a * show.Period); }
            var last = "";
            for (var frame = 0; frame < frames; frame++)
            {
                var steps = running.Select(show => Step(show.Steps, show.Pictures, frame % show.Period)).ToArray();
                var which = string.Join(' ', steps);
                if (frame > 0 && which == last) continue;
                last = which;
                for (var i = 0; i < running.Length; i++)
                {
                    if (steps[i] < 0) continue;
                    var step = running[i].Steps[steps[i]];
                    if (running[i].Pictures) MovePicture(now.Memory, step, running[i].Steps[steps[i] + 1]);
                    else
                    {
                        int to = (int)(step >> 4 & 255) * 256 + (int)(step & 15) * 16, from = (int)(step >> 16 & 255) * 256 + (int)(step >> 12 & 15) * 16;
                        if (to + 16 <= now.Colours.Length && from + 16 <= now.Colours.Length) Array.Copy(now.Colours, from, now.Colours, to, 16);
                    }
                }
                yield return (now, string.Join(' ', steps.Where((_, i) => running[i].Pictures)));
            }
        }
    }

    /// <summary>The records of one list of a map: kind, place, size in words.</summary>
    private static IEnumerable<(int Kind, int At, int Size)> Records(byte[] m, int list)
    {
        for (var at = U16(m, 2 + 2 * list) * 4; at + 4 <= m.Length && I32(m, at) != 0; at += m[at + 2] * 4)
        {
            if (m[at + 2] == 0 || at + m[at + 2] * 4 > m.Length) yield break;
            yield return (m[at + 3], at, m[at + 2]);
        }
    }

    /// <summary>Each step holds the frame up to which it counts in its highest byte. A picture's step is two words long.</summary>
    private static int Step(uint[] steps, bool pictures, int frame)
    {
        for (var i = 0; i + (pictures ? 1 : 0) < steps.Length; i += pictures ? 2 : 1) if (steps[i] >> 24 >= (pictures ? frame : frame + 1)) return i;
        return -1;
    }

    private static void MovePicture(ushort[] memory, uint step, uint size)
    {
        int fromX = 320 + (int)(step >> 16 & 15) * 128 + (int)(size >> 8 & 255) / 2, fromY = 256 + (int)(size & 255), wide = (int)(size >> 24), high = (int)(size >> 16 & 255) + 1;
        int toX = 320 + (int)(step >> 20 & 15) * 128 + (int)(step >> 9 & 127), toY = 256 + (int)(step & 255);
        if (Math.Max(fromX, toX) + wide > 1024 || Math.Max(fromY, toY) + high > 512) return;
        for (var y = 0; y < high; y++) Array.Copy(memory, (fromY + y) * 1024 + fromX, memory, (toY + y) * 1024 + toX, wide);
    }

    private static void Tint(ushort[] from, ushort[] to, uint masks, int[] by, int least)
    {
        for (var row = 3; row < 15; row++)
        {
            if ((masks >> (16 + row - 3) & 1) == 0) continue;
            for (var i = 0; i < 256; i++)
            {
                if (row == 3 && (masks >> (i / 16) & 1) == 0) continue;
                var c = from[row * 256 + i];
                var mixed = c & 0x8000;
                for (var k = 0; k < 3; k++) if ((c >> (5 * k) & 31) is var part and > 0) mixed |= Math.Clamp(part + by[k], least, 31) << (5 * k);
                to[row * 256 + i] = (ushort)mixed;
            }
        }
    }

    // ---- menus, letters, the title ----

    /// <summary>
    /// A sheet of the menus: its file, where the game puts it, its size in words and rows, and the rows of 16 colours it is drawn
    /// with. In a sheet of 256 colours each is the first row of 16. Several of those with <c>Beside</c> belong to parts that lie side by side.
    /// </summary>
    private sealed record ScreenSheet(string File, int X, int Y, int Wide, int High, bool Few, int[] Colours, bool Beside = false, string? Also = null);

    private static int[] Rows(int from, int count) => Enumerable.Range(from, count).ToArray();
    /// <summary>The colours of windows, icons and wood; without those of the faces, which are done on their own.</summary>
    private static int[] Windows => Rows(8, 4).Concat(Rows(16, 32).Where(row => !Heads.Any(head => head.Y * 16 + head.X / 16 == row))).ToArray();
    private static ScreenSheet[] Sheets => new ScreenSheet[]
    {
        new("BIN/ETC/FIRST.EMI", 960, 0, 64, 256, true, Rows(0, 18)),                       // the letters
        new("BIN/ETC/FIRST.EMI", 960, 256, 64, 256, true, Rows(0, 8)),                      // the Japanese ones
        new("BIN/ETC/FIRST.EMI", 256, 480, 64, 32, true, Rows(0, 48)),
        new("BIN/ETC/FIRST.EMI", 320, 0, 64, 256, true, Rows(0, 48)),
        new("BIN/ETC/BATE.EMI", 896, 256, 64, 256, true, Windows),
        new("BIN/BATTLE/BATTLE.EMI", 832, 256, 64, 256, true, Windows),
        new("BIN/ETC/COMMU02.EMI", 896, 256, 64, 256, true, Windows.Concat(Rows(248, 2)).ToArray()),
        new("BIN/BATTLE/BATL_DRA.EMI", 832, 256, 64, 96, true, Rows(416, 16)),
        new("BIN/BATTLE/BATL_DRA.EMI", 896, 256, 64, 256, false, new[] { 416, 432 }),
        new("BIN/BATTLE/BATL_OVR.EMI", 832, 256, 128, 256, false, new[] { 416 }),
        new("BIN/ETC/START.EMI", 896, 0, 64, 256, true, Rows(48, 16).Concat(Rows(176, 16)).ToArray(), Also: "BIN/ETC/DEMO.EMI"),
        new("BIN/ETC/FIRST.EMI", 832, 256, 128, 256, false, new[] { 416 }),
        new("BIN/ETC/DEMO.EMI", 576, 256, 128, 256, false, new[] { 64, 176 }),
        new("BIN/ETC/DEMO.EMI", 704, 256, 128, 256, false, new[] { 80 }),
        new("BIN/ETC/DEMO.EMI", 832, 256, 128, 256, false, new[] { 96 }),
        new("BIN/ETC/DEMO.EMI", 320, 0, 512, 192, false, new[] { 112, 128, 144, 160 }, Beside: true),
        new("BIN/SCENARIO/SCENA17.EMI", 832, 256, 128, 256, false, new[] { 208, 224 }),
        new("BIN/SCENARIO/SCENA17.EMI", 960, 256, 64, 256, true, Rows(208, 32)),
    };

    private enum Lie { Close, Alone, Endless }

    /// <summary>A part of a sheet cut into pieces of one size. Close: enlarged with what lies beside it. Alone: each as if nothing did. Endless: laid side by side without end.</summary>
    private sealed record Zone(int X, int Y, int Wide, int High, int CellWide, int CellHigh, Lie How);

    /// <summary>The parts of windows as the game draws them (left, top, width, height), of the two sheets that hold them.</summary>
    private static readonly (int, int, int, int)[] MenuParts = { (248, 112, 8, 56), (120, 144, 24, 16), (144, 144, 8, 16), (152, 144, 8, 56), (160, 144, 8, 8), (160, 152, 8, 8), (168, 152, 8, 8), (120, 160, 24, 40), (144, 160, 8, 8), (160, 160, 8, 8), (144, 168, 8, 16), (160, 168, 8, 8), (160, 176, 8, 8), (168, 176, 8, 8), (144, 184, 8, 8), (160, 184, 8, 16), (168, 184, 8, 16), (0, 192, 8, 8), (8, 192, 8, 8), (16, 192, 8, 8), (24, 192, 32, 16), (56, 192, 48, 16), (112, 192, 8, 16), (144, 192, 8, 8), (0, 200, 8, 8), (16, 200, 8, 8), (0, 208, 8, 8), (8, 208, 8, 8), (16, 208, 8, 8), (24, 208, 8, 8), (32, 208, 8, 8), (40, 208, 8, 8), (48, 208, 48, 16), (96, 208, 8, 8), (104, 208, 8, 8), (112, 208, 8, 8) };
    private static readonly (int, int, int, int)[] BattleParts = { (32, 128, 8, 24), (56, 128, 8, 24), (64, 128, 16, 24), (80, 128, 8, 24), (88, 128, 8, 24), (96, 128, 24, 24), (136, 128, 8, 24), (144, 128, 16, 24), (160, 128, 16, 16), (176, 128, 16, 24), (160, 144, 16, 8), (0, 152, 8, 8), (16, 152, 8, 8), (48, 152, 8, 16), (56, 152, 8, 16), (64, 152, 8, 16), (72, 152, 8, 16), (80, 152, 8, 16), (88, 152, 8, 7), (0, 160, 8, 8), (8, 160, 8, 8), (16, 160, 8, 8) };

    private static IEnumerable<Zone> Single((int X, int Y, int Wide, int High)[] pieces) => pieces.Select(at => new Zone(at.X, at.Y, at.Wide, at.High, at.Wide, at.High, Lie.Alone));

    /// <summary>Letters and the parts of windows lie on a sheet without a gap. The first zone that fits counts; elsewhere there are single pictures with room around them.</summary>
    private static Zone[] Grid(ScreenSheet sheet) => (sheet.X, sheet.Y) switch
    {
        (960, 0) => new Zone[]
        {
            new(0, 240, 16, 16, 16, 16, Lie.Endless), new(240, 48, 16, 16, 16, 16, Lie.Close),
            new(0, 0, 256, 24, 8, 8, Lie.Alone), new(0, 24, 252, 48, 12, 12, Lie.Alone), new(0, 72, 248, 48, 8, 12, Lie.Alone), new(0, 120, 256, 32, 8, 8, Lie.Alone), new(0, 156, 252, 12, 12, 12, Lie.Alone),
            new(0, 168, 256, 40, 8, 8, Lie.Alone), new(120, 208, 136, 8, 8, 8, Lie.Alone), new(56, 232, 192, 16, 16, 16, Lie.Alone), new(56, 248, 200, 8, 8, 8, Lie.Alone),
        },
        (896, 256) when sheet.File.Contains("BATE", StringComparison.Ordinal) => Single(MenuParts).Concat(new Zone[] { new(240, 0, 16, 208, 8, 8, Lie.Close), new(120, 144, 120, 64, 8, 8, Lie.Close), new(0, 192, 120, 24, 8, 8, Lie.Close), new(120, 208, 128, 48, 16, 16, Lie.Close), new(0, 0, 240, 192, 40, 48, Lie.Close) }).ToArray(),
        (832, 256) when sheet is { Few: true, High: 256, File: Fights } => Single(BattleParts).Concat(new Zone[] { new(0, 0, 256, 128, 32, 16, Lie.Close), new(0, 128, 256, 40, 8, 8, Lie.Close) }).ToArray(),
        _ => Array.Empty<Zone>(),
    };

    /// <summary>Dots around a piece that is enlarged alone, the same as those at its rim: what is straight stays straight.</summary>
    private const int Room = 4;

    /// <summary>The zone with its pieces moved apart, or laid three by three when it goes on without end.</summary>
    private static HdJob Apart(Zone zone, byte[] rgba, int width, Action<byte[]> done)
    {
        var room = zone.How == Lie.Endless ? zone.CellWide : Room;
        int w = zone.CellWide + 2 * room, h = zone.CellHigh + 2 * room, wide = zone.Wide / zone.CellWide * w, high = zone.High / zone.CellHigh * h;
        int From(int at, int size) => zone.How == Lie.Endless ? (at - room + size) % size : Math.Clamp(at - room, 0, size - 1);
        var many = new byte[wide * high * 4];
        for (var y = 0; y < high; y++)
            for (var x = 0; x < wide; x++)
                Array.Copy(rgba, ((zone.Y + y / h * zone.CellHigh + From(y % h, zone.CellHigh)) * width + zone.X + x / w * zone.CellWide + From(x % w, zone.CellWide)) * 4, many, (y * wide + x) * 4, 4);
        return new(many, wide, high, done);
    }

    /// <summary>Puts each piece back in its place, with an outline of its own. Those enlarged beside others get only colours at their rim that are there inside them.</summary>
    private static void ByPiece(Zone[] grid, byte[][] apart, byte[] big, byte[] rgba, bool[] solid, bool[] inside, int width, int high)
    {
        var done = new bool[width * high];
        for (var n = 0; n < grid.Length; n++)
        {
            var zone = grid[n];
            int w = zone.CellWide, h = zone.CellHigh, room = zone.How == Lie.Endless ? w : Room, wide = zone.Wide / w * (w + 2 * room) * 4;
            for (var row = 0; row < zone.High / h; row++)
                for (var column = 0; column < zone.Wide / w; column++)
                {
                    int cx = zone.X + column * w, cy = zone.Y + row * h;
                    if (done[cy * width + cx]) continue;
                    var shape = new bool[(w + 4) * (h + 4)];
                    for (var y = 0; y < h + 4; y++) for (var x = 0; x < w + 4; x++) shape[y * (w + 4) + x] = solid[(cy + Math.Clamp(y - 2, 0, h - 1)) * width + cx + Math.Clamp(x - 2, 0, w - 1)];
                    var outline = HdArt.Outline(shape, w + 4, h + 4);
                    for (var y = 0; y < h; y++)
                        for (var x = 0; x < w; x++)
                        {
                            if (done[(cy + y) * width + cx + x]) continue;
                            done[(cy + y) * width + cx + x] = true;
                            var rim = zone.How == Lie.Close && (x == 0 || y == 0 || x == w - 1 || y == h - 1);
                            for (var k = 0; k < 3; k++)
                            {
                                int least = 255, most = 0;
                                if (rim) for (var j = Math.Max(0, y - 1); j <= Math.Min(h - 1, y + 1); j++) for (var i = Math.Max(0, x - 1); i <= Math.Min(w - 1, x + 1); i++) if ((cy + j) * width + cx + i is var at && solid[at]) { int c = rgba[at * 4 + k]; least = Math.Min(least, c); most = Math.Max(most, c); }
                                for (var j = 0; j < 4; j++)
                                    for (var i = 0; i < 4; i++)
                                    {
                                        var to = ((cy + y) * 4 + j) * width * 4 + (cx + x) * 4 + i;
                                        if (k == 0) inside[to] = outline[((y + 2) * 4 + j) * (w + 4) * 4 + (x + 2) * 4 + i];
                                        if (zone.How != Lie.Close) big[to * 3 + k] = apart[n][(((row * (h + 2 * room) + room + y) * 4 + j) * wide + (column * (w + 2 * room) + room + x) * 4 + i) * 3 + k];
                                        else if (least <= most) big[to * 3 + k] = (byte)Math.Clamp((int)big[to * 3 + k], least, most);
                                    }
                            }
                        }
                }
        }
    }

    private static void Screen(HdDisc disc, ScreenSheet sheet, HdPictures.Unit unit, HdPictures pack)
    {
        // The colours of the first file stay in place while the others are loaded.
        if (disc.Get("BIN/ETC/FIRST.EMI") is not { } first || disc.Get(sheet.File) is not { } own) return;
        var common = HdDisc.Parts(first);
        if (sheet is { X: 960, Y: 256, File: "BIN/ETC/FIRST.EMI" } && !common.Any(part => part.Type == 0 && part.Address == 0x8002b800)) return;
        var area = new Area(common.Where(part => part.Type == 0).Concat(sheet.Also is not null && disc.Get(sheet.Also) is { } also ? HdDisc.Parts(also).Where(part => part.Type == 0) : Array.Empty<HdDisc.Part>()).Concat(HdDisc.Parts(own)).ToList());
        Sheet(area, sheet, unit, pack, (_, _) => true, lines: sheet.Few);
    }

    private static bool Whole(byte[] dots) => dots.Length > 0 && dots.AsSpan().IndexOfAnyExcept((byte)255) < 0;

    /// <param name="mine">Whether the piece there (in words and rows of the sheet) still is this sheet's.</param>
    private static void Sheet(Area area, ScreenSheet sheet, HdPictures.Unit unit, HdPictures pack, Func<int, int, bool> mine, bool forms = false, bool lines = false)
    {
        int each = sheet.Few ? 4 : 2, width = sheet.Wide * each, high = sheet.High, size = sheet.Few ? 16 : 256;
        var dots = new byte[width * high];
        for (var y = 0; y < high; y++) for (var x = 0; x < width; x++) dots[y * width + x] = (byte)(area.Memory[(sheet.Y + y) * 1024 + sheet.X + x / each] >> (16 / each * (x % each)) & (size - 1));
        var seen = new HashSet<string>();
        // Colours that only differ in being see-through need to be enlarged once.
        var looks = sheet.Beside ? new[] { (Beside: sheet.Colours.Select(row => area.Colours.AsSpan(row * 16, size).ToArray()).ToArray(), Forms: Array.Empty<ushort[]>()) }
            : sheet.Colours.SelectMany(row => (forms ? Forms(area.Colours.AsSpan(row * 16, size).ToArray()) : new[] { area.Colours.AsSpan(row * 16, size).ToArray() }).GroupBy(all => string.Join(' ', all.Select(c => c == 0 ? 0 : c | 0x8000)))
                .Select(same => (Beside: new[] { same.First() }, Forms: same.Skip(1).ToArray())));
        foreach (var (palettes, others) in looks)
        {
            var part = width / palettes.Length;
            if (palettes.All(palette => palette.Distinct().Count() < 3) || !seen.Add(string.Concat(palettes.Select(palette => Xxh3.Name(Bytes(palette)))))) continue;
            ushort Of(int x, int y) => palettes[x / part][dots[y * width + x]];
            var pieces = new List<(int X, int Y, (string Name, ushort[] Colours)[] Pictures)>();
            for (var y = 0; y < high; y += 32)
                for (var x = 0; x < width; x += 32 * each)
                {
                    if (!mine(x / each, y)) continue;
                    var some = false;
                    for (var j = 0; j < 32 && !some; j++) for (var i = 0; i < 32 * each && !some; i++) some = Of(x + i, y + j) != 0;
                    if (!some) continue;
                    var source = Xxh3.Name(area.Words(sheet.X + x / each, sheet.Y + y, 32, 32));
                    var pictures = others.Prepend(palettes[x / part]).Select(colours => (Name: $"P{(sheet.Few ? 4 : 8)}-{source}-{Xxh3.Name(Bytes(colours))}-32x32-0-0-{32 * each}x32-P0-{size - 1}.png", Colours: colours))
                        .Where(picture => lines || !Whole(pack.Enlarged("texupload-" + picture.Name))).ToArray();
                    if (pictures.Length > 0) pieces.Add((x, y, pictures));
                }
            if (pieces.Count == 0) continue;
            var rgba = new byte[width * high * 4];
            var solid = new bool[width * high];
            for (var y = 0; y < high; y++) for (var x = 0; x < width; x++) { var at = y * width + x; Colour(Of(x, y), rgba, at * 4); solid[at] = Of(x, y) != 0; rgba[at * 4 + 3] = (byte)(solid[at] ? 255 : 0); }
            byte[] big = Array.Empty<byte>();
            unit.Jobs.Add(new(rgba, width, high, done => big = done, lines));
            var grid = Grid(sheet);
            var apart = new byte[grid.Length][];
            // The cloth in the windows, the only part without end, is a picture and not lines.
            for (var n = 0; n < grid.Length; n++) if (grid[n].How != Lie.Close) { var at = n; unit.Jobs.Add(Apart(grid[n], rgba, width, done => apart[at] = done) with { Lines = lines && grid[n].How != Lie.Endless }); }
            unit.Finish.Add(() =>
            {
                var inside = HdArt.Outline(solid, width, high);
                ByPiece(grid, apart, big, rgba, solid, inside, width, high);
                foreach (var (px, py, pictures) in pieces)
                {
                    int w = 32 * each * 4;
                    var picture = new byte[w * 128 * 4];
                    for (var y = 0; y < 128; y++)
                        for (var x = 0; x < w; x++)
                        {
                            int from = (py * 4 + y) * width * 4 + px * 4 + x, to = (y * w + x) * 4;
                            Array.Copy(big, from * 3, picture, to, 3);
                            picture[to + 3] = (byte)(inside[from] ? 255 : 0);
                        }
                    foreach (var (name, palette) in pictures)
                        if (palette.Any(c => c >= 0x8000))
                        {
                            var some = (byte[])picture.Clone();
                            SeeThrough(some, 32 * each, 32, (x, y) => dots[(py + y) * width + px + x], palette);
                            pack.Save("texupload-ST" + name, some, w, 128, instead: lines);
                            pack.Save("texupload-" + name, picture, w, 128, instead: lines);
                        }
                        else pack.Save("texupload-ST" + name, picture, w, 128, twin: "texupload-" + name, instead: lines);
                }
                big = Array.Empty<byte>();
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
                        if (pack.Enlarged(name).Length > 0) continue;
                        var picture = new byte[w * h * 4];
                        for (var y = 0; y < h; y++) for (var x = 0; x < w; x++) { Array.Copy(big, (((y0 - v) * 4 + y) * 160 + (x0 - u) * 4 + x) * 3, picture, (y * w + x) * 4, 3); picture[(y * w + x) * 4 + 3] = 255; }
                        pack.Save(name, picture, w, h);
                    }
            });
        }
    }
}
