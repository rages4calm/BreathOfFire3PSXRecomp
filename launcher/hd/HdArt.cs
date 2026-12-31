/// <summary>A picture of the game that is to be enlarged: colour and what is see-through, and who takes the result.</summary>
/// <param name="Lines">Letters, icons and frames: strokes of one dot. The upscaler makes smears of them, so they get <see cref="HdArt.Crisp"/> instead.</param>
internal sealed record HdJob(byte[] Rgba, int Width, int Height, Action<byte[]> Done, bool Lines = false);

/// <summary>What happens to a picture before and after the upscaler, so that it stays the drawing it was.</summary>
internal static class HdArt
{
    public const int Scale = 4;

    /// <summary>Colour is spread into the see-through parts, so edges do not go dark, and the size becomes a multiple of four. Three bytes a pixel.</summary>
    public static (byte[] Rgb, int Width, int Height) Prepare(HdJob job)
    {
        int w = job.Width, h = job.Height;
        var colour = new float[w * h * 3];
        var known = new bool[w * h];
        var open = new List<int>();
        for (var i = 0; i < w * h; i++)
            if (known[i] = job.Rgba[i * 4 + 3] > 0) for (var k = 0; k < 3; k++) colour[i * 3 + k] = job.Rgba[i * 4 + k];
            else open.Add(i);
        var round = new List<(int At, float R, float G, float B)>();
        for (var step = 0; step < 60 && open.Count > 0; step++)
        {
            round.Clear();
            foreach (var i in open)
            {
                int x = i % w, y = i / w, n = 0;
                float r = 0, g = 0, b = 0;
                void Add(int j) { if (!known[j]) return; n++; r += colour[j * 3]; g += colour[j * 3 + 1]; b += colour[j * 3 + 2]; }
                if (x > 0) Add(i - 1); if (x < w - 1) Add(i + 1); if (y > 0) Add(i - w); if (y < h - 1) Add(i + w);
                if (n > 0) round.Add((i, r / n, g / n, b / n));
            }
            if (round.Count == 0) break;
            foreach (var (i, r, g, b) in round) { colour[i * 3] = r; colour[i * 3 + 1] = g; colour[i * 3 + 2] = b; known[i] = true; }
            open.RemoveAll(i => known[i]);
        }
        int wide = (w + 3) & ~3, high = (h + 3) & ~3;
        var rgb = new byte[wide * high * 3];
        for (var y = 0; y < high; y++)
            for (var x = 0; x < wide; x++)
                for (int k = 0, from = (Math.Min(y, h - 1) * w + Math.Min(x, w - 1)) * 3; k < 3; k++) rgb[(y * wide + x) * 3 + k] = (byte)colour[from + k];
        return (rgb, wide, high);
    }

    /// <summary>Scale2x: rounds stair steps and invents no colour.</summary>
    private static byte[] Double(byte[] a, int w, int h, int colours)
    {
        var to = new byte[w * h * 4 * colours];
        bool Same(int i, int j) { for (var k = 0; k < colours; k++) if (a[i * colours + k] != a[j * colours + k]) return false; return true; }
        for (var y = 0; y < h; y++)
            for (var x = 0; x < w; x++)
            {
                int e = y * w + x, b = y > 0 ? e - w : e, d = x > 0 ? e - 1 : e, f = x < w - 1 ? e + 1 : e, u = y < h - 1 ? e + w : e;
                int one = e, two = e, three = e, four = e;
                if (!Same(b, u) && !Same(d, f))
                {
                    if (Same(d, b)) one = d;
                    if (Same(b, f)) two = f;
                    if (Same(d, u)) three = d;
                    if (Same(u, f)) four = f;
                }
                var at = (y * 2 * w * 2 + x * 2) * colours;
                for (var k = 0; k < colours; k++)
                {
                    to[at + k] = a[one * colours + k]; to[at + colours + k] = a[two * colours + k];
                    to[at + w * 2 * colours + k] = a[three * colours + k]; to[at + (w * 2 + 1) * colours + k] = a[four * colours + k];
                }
            }
        return to;
    }

    /// <summary>The outline of a shape at four times the size, smooth. True: inside.</summary>
    public static bool[] Outline(bool[] shape, int w, int h)
    {
        var big = Double(Double(shape.Select(inside => inside ? (byte)255 : (byte)0).ToArray(), w, h, 1), w * 2, h * 2, 1);
        int W = w * 4, H = h * 4;
        float[] weights = Enumerable.Range(-5, 11).Select(i => MathF.Exp(-i * i / (2 * 1.6f * 1.6f))).ToArray(), across = new float[W * H];
        var sum = weights.Sum();
        var inside = new bool[W * H];
        for (var y = 0; y < H; y++)
            for (var x = 0; x < W; x++) { float v = 0; for (var i = -5; i <= 5; i++) v += weights[i + 5] * big[y * W + Math.Clamp(x + i, 0, W - 1)]; across[y * W + x] = v / sum; }
        for (var y = 0; y < H; y++)
            for (var x = 0; x < W; x++) { float v = 0; for (var i = -5; i <= 5; i++) v += weights[i + 5] * across[Math.Clamp(y + i, 0, H - 1) * W + x]; inside[y * W + x] = v / sum >= 128; }
        return inside;
    }

    /// <summary>The upscaler's picture, held to the original: every block of 4x4 keeps the colour of the dot it came from. Small figures take more of the plain enlargement.</summary>
    public static byte[] Keep(HdJob job, byte[] enlarged, byte[] original, int w, int h)
    {
        var solid = 0;
        for (var i = 3; i < job.Rgba.Length; i += 4) if (job.Rgba[i] > 0) solid++;
        var plain = Double(Double(original, w, h, 3), w * 2, h * 2, 3);
        var share = solid < 1700 ? .6f : .2f;
        int W = w * 4, H = h * 4;
        var x = new float[W * H * 3];
        for (var i = 0; i < x.Length; i++) x[i] = (1 - share) * enlarged[i] + share * plain[i];
        var (columns, rows) = (Bicubic(w), Bicubic(h));
        float[] off = new float[w * h * 3], wide = new float[W * h * 3];
        // The upscaler likes to draw light outlines around dark stones. Nothing gets much lighter than the lightest dot next to it.
        var most = new float[w * h * 3];
        for (var y = 0; y < h; y++)
            for (var i = 0; i < w * 3; i++)
            {
                var light = 0;
                for (var up = Math.Max(0, y - 1); up <= Math.Min(h - 1, y + 1); up++)
                    for (var side = i % 3 + Math.Max(0, i / 3 - 1) * 3; side <= Math.Min(w - 1, i / 3 + 1) * 3 + 2; side += 3) light = Math.Max(light, original[up * w * 3 + side]);
                most[y * w * 3 + i] = Math.Min(255, light * 1.15f + 6);
            }
        for (var round = 0; round < 3; round++)
        {
            Array.Clear(off);
            for (var py = 0; py < H; py++)
                for (var px = 0; px < W; px++)
                    for (int k = 0, i = (py * W + px) * 3, o = (py / 4 * w + px / 4) * 3; k < 3; k++) off[o + k] -= x[i + k] / 16;
            for (var i = 0; i < off.Length; i++) off[i] += original[i];
            for (var py = 0; py < h; py++)
                for (var px = 0; px < W; px++)
                {
                    var (from, part) = columns[px];
                    float r = 0, g = 0, b = 0;
                    for (int n = 0, i = (py * w + from) * 3; n < part.Length; n++, i += 3) { r += part[n] * off[i]; g += part[n] * off[i + 1]; b += part[n] * off[i + 2]; }
                    var to = (py * W + px) * 3;
                    wide[to] = r; wide[to + 1] = g; wide[to + 2] = b;
                }
            for (var py = 0; py < H; py++)
            {
                var (from, part) = rows[py];
                for (var i = 0; i < W * 3; i++)
                {
                    float v = 0;
                    for (int n = 0, j = from * W * 3 + i; n < part.Length; n++, j += W * 3) v += part[n] * wide[j];
                    ref var pixel = ref x[py * W * 3 + i];
                    pixel = Math.Clamp(pixel + v, 0, most[(py / 4 * w + i / 12) * 3 + i % 3]);
                }
            }
        }
        var done = new byte[job.Width * 4 * job.Height * 4 * 3];
        for (var y = 0; y < job.Height * 4; y++)
            for (var i = 0; i < job.Width * 4 * 3; i++) done[y * job.Width * 4 * 3 + i] = (byte)MathF.Round(x[y * W * 3 + i]);
        return done;
    }

    /// <summary>Four times the size, for strokes of one dot. Between dots the colour runs evenly, which makes round shapes round; then it is
    /// drawn towards the lightest or the darkest dot near it, which makes the edges sharp again.</summary>
    public static byte[] Crisp(HdJob job, byte[] original, int w, int h)
    {
        const float Pull = 3.5f;
        int W = job.Width * 4, H = job.Height * 4;
        var full = MathF.Tanh(Pull);
        var done = new byte[W * H * 3];
        float[] soft = new float[3], sharp = new float[3];
        var (columns, rows) = (Bicubic(w), Bicubic(h));
        float[] least = new float[w * h * 3], most = new float[w * h * 3];
        for (var y = 0; y < h; y++)
            for (var i = 0; i < w * 3; i++)
            {
                int low = 255, high = 0;
                for (var up = Math.Max(0, y - 1); up <= Math.Min(h - 1, y + 1); up++)
                    for (var side = i % 3 + Math.Max(0, i / 3 - 1) * 3; side <= Math.Min(w - 1, i / 3 + 1) * 3 + 2; side += 3) { int c = original[up * w * 3 + side]; low = Math.Min(low, c); high = Math.Max(high, c); }
                least[y * w * 3 + i] = low; most[y * w * 3 + i] = high;
            }
        // The two limits run evenly from dot to dot as well, or the dots would show again.
        static (int A, int B, float Part) Between(int at, int size) { var middle = (at + .5f) / 4 - .5f; var a = (int)MathF.Floor(middle); return (Math.Clamp(a, 0, size - 1), Math.Clamp(a + 1, 0, size - 1), middle - a); }
        for (var y = 0; y < H; y++)
        {
            var (down, share) = rows[y];
            var (top, bottom, lower) = Between(y, h);
            for (var x = 0; x < W; x++)
            {
                var (across, part) = columns[x];
                var (left, right, further) = Between(x, w);
                float clear = 0;                                            // weak differences are shading, not an edge, and stay even
                for (var k = 0; k < 3; k++)
                {
                    float even = 0;
                    for (var j = 0; j < share.Length; j++) { float line = 0; for (var i = 0; i < part.Length; i++) line += part[i] * original[((down + j) * w + across + i) * 3 + k]; even += share[j] * line; }
                    float Limit(float[] of) => (of[(top * w + left) * 3 + k] * (1 - further) + of[(top * w + right) * 3 + k] * further) * (1 - lower) + (of[(bottom * w + left) * 3 + k] * (1 - further) + of[(bottom * w + right) * 3 + k] * further) * lower;
                    float low = Limit(least), high = Limit(most), middle = (low + high) / 2, half = Math.Max(1, high - low) / 2;
                    clear = Math.Max(clear, Math.Clamp((half - 10) / 24, 0, 1));
                    (soft[k], sharp[k]) = (even, middle + half * MathF.Tanh(Math.Clamp((even - middle) / half, -1, 1) * Pull) / full);
                }
                for (var k = 0; k < 3; k++) done[(y * W + x) * 3 + k] = (byte)Math.Clamp(MathF.Round(soft[k] + (sharp[k] - soft[k]) * clear), 0, 255);
            }
        }
        return done;
    }

    private static (int From, float[] Part)[] Bicubic(int size) => Enumerable.Range(0, size * 4).Select(i =>
    {
        var middle = (i + .5f) / 4;
        int from = Math.Max(0, (int)(middle - 1.5f)), to = Math.Min(size, (int)(middle + 2.5f));
        var part = new float[to - from];
        for (var n = 0; n < part.Length; n++)
        {
            var d = MathF.Abs(from + n + .5f - middle);
            part[n] = d < 1 ? (1.5f * d - 2.5f) * d * d + 1 : d < 2 ? ((-.5f * d + 2.5f) * d - 4) * d + 2 : 0;
        }
        var sum = part.Sum();
        for (var n = 0; n < part.Length; n++) part[n] /= sum;
        return (from, part);
    }).ToArray();
}
