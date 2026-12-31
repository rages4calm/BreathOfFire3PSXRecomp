using System.Collections.Concurrent;
using System.Diagnostics;
using System.Runtime.InteropServices;
using Companion.Launcher.Core;
using static Companion.Launcher.Core.UiText;

/// <summary>
/// Makes a picture pack from the player's own disc: people, monsters, places and faces at four times the size, enlarged on the
/// player's own graphics card with Real-ESRGAN. Nothing of the game is in the launcher, and the disc is only read.
/// A run that was stopped goes on where it was.
/// </summary>
public sealed class HdPictures
{
    /// <summary>In the game folder; the game looks there while HD pictures is on (src/bof3_pictures.cpp).</summary>
    public const string FolderName = "hd-pictures";
    /// <summary>Raised when the pictures would come out differently: an older pack is then made again.</summary>
    private const string Made = "1";
    private const string Model = "realesrgan-x4plus-anime";
    private const int SheetSize = 1536, Border = 8;

    private readonly string upscaler, folder, replacements;
    /// <summary>A picture of the pack. Several places use parts of the same one: each adds the dots (a bit each) it enlarged.</summary>
    private sealed class Entry { public byte[]? Done = Array.Empty<byte>(); public string? TwinOf; }
    private readonly ConcurrentDictionary<string, Entry> known = new();

    public HdPictures(string gameFolder)
    {
        upscaler = Path.Combine(RecompLauncherHome.Shipped(gameFolder), "hd", "realesrgan-ncnn-vulkan" + (OperatingSystem.IsWindows() ? ".exe" : ""));
        folder = Path.Combine(gameFolder, FolderName);
        replacements = Path.Combine(folder, "replacements");
    }

    /// <summary>The upscaler came with the game. It does not on a phone.</summary>
    public bool Available => File.Exists(upscaler);
    public bool Exists => Directory.Exists(replacements);
    public string Folder => folder;

    public void Delete() { if (Directory.Exists(folder)) Directory.Delete(folder, recursive: true); }
    private int pictures;
    public int Pictures => pictures;

    /// <summary>One file of the disc: its pictures, and what to do when all of them are back.</summary>
    internal sealed record Unit(string Name, List<HdJob> Jobs, List<Action> Finish);

    /// <param name="serial">Whose disc it is: another country's pictures are not the same ones.</param>
    public void Make(DiscTrack disc, string serial, IProgress<OperationProgress>? progress, CancellationToken stop, Func<string, bool>? only = null)
    {
        Directory.CreateDirectory(replacements);
        var list = Path.Combine(folder, "made.txt");
        var before = File.Exists(list) ? File.ReadAllLines(list) : Array.Empty<string>();
        if (before.Length > 0 && before[0] != Made) { Directory.Delete(replacements, recursive: true); Directory.CreateDirectory(replacements); File.Delete(list); before = Array.Empty<string>(); }
        if (before.Length == 0) File.WriteAllText(list, Made + "\n");
        // Water and lava move because the game copies pieces of picture over each other. This makes the moved pieces HD too.
        File.WriteAllText(Path.Combine(folder, "config.yaml"), "ConvertCopiesToWrites: true\n");
        foreach (var file in Directory.EnumerateFiles(replacements, "*.png")) known[Path.GetFileName(file)] = new() { Done = null };
        var work = Directory.CreateDirectory(Path.Combine(folder, ".work")).FullName;
        Task finishing = Task.CompletedTask;
        try
        {
            using var files = new HdDisc(disc);
            var names = HdSource.Units(files).Where(name => only?.Invoke(name) ?? true).ToArray();
            var left = names.Where(name => !before.Contains($"{serial} {name}")).ToArray();
            var done = names.Length - left.Length;
            // While the graphics card works on one batch, the processor finishes the one before.
            for (var at = 0; at < left.Length;)
            {
                stop.ThrowIfCancellationRequested();
                progress?.Report(new(TrF($"{done} of {names.Length} parts of the game. You can stop and go on later."), (double)done / names.Length));
                var units = new List<Unit>();
                for (long dots = 0; at < left.Length && dots < 3_000_000 && units.Count < 16;)
                {
                    var some = left.Skip(at).Take(2).AsParallel().AsOrdered().WithDegreeOfParallelism(Threads).Select(name => HdSource.Read(files, name, this)).ToArray();
                    at += some.Length;
                    units.AddRange(some);
                    dots += some.Sum(unit => unit.Jobs.Where(job => !job.Lines).Sum(job => (long)(job.Width + 2 * Border) * (job.Height + 2 * Border)));
                }
                var jobs = units.SelectMany(unit => unit.Jobs).ToArray();
                var ready = jobs.AsParallel().AsOrdered().WithDegreeOfParallelism(Threads).Select(HdArt.Prepare).ToArray();
                var big = new byte[jobs.Length][];
                var drawn = Enumerable.Range(0, jobs.Length).Where(i => !jobs[i].Lines).ToArray();
                foreach (var (i, picture) in drawn.Zip(Enlarge(drawn.Select(i => ready[i]).ToArray(), work, stop))) big[i] = picture;
                finishing.GetAwaiter().GetResult();
                GC.Collect();                                               // large pictures; left alone they pile up to several GB
                finishing = Task.Run(() =>
                {
                    Parallel.For(0, jobs.Length, new ParallelOptions { MaxDegreeOfParallelism = Threads, CancellationToken = stop }, i => { jobs[i].Done(jobs[i].Lines ? HdArt.Crisp(jobs[i], ready[i].Rgb, ready[i].Width, ready[i].Height) : HdArt.Keep(jobs[i], big[i], ready[i].Rgb, ready[i].Width, ready[i].Height)); big[i] = Array.Empty<byte>(); });
                    Parallel.ForEach(units.SelectMany(unit => unit.Finish), new ParallelOptions { MaxDegreeOfParallelism = Threads, CancellationToken = stop }, finish => finish());
                    File.AppendAllLines(list, units.Select(unit => $"{serial} {unit.Name}"));
                }, CancellationToken.None);
                done += units.Count;
            }
            finishing.GetAwaiter().GetResult();
        }
        catch (AggregateException error) { System.Runtime.ExceptionServices.ExceptionDispatchInfo.Capture(error.Flatten().InnerExceptions[0]).Throw(); }
        finally
        {
            try { finishing.Wait(CancellationToken.None); } catch (AggregateException) { }      // whatever stopped it was already said, or the player stopped it
            try { Directory.Delete(work, recursive: true); } catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        }
    }

    /// <summary>Half of the processor: the computer stays usable meanwhile.</summary>
    private static int Threads => Math.Max(1, Environment.ProcessorCount / 2);

    /// <summary>Many small pictures share a sheet: started for each one, the upscaler would take four times as long.</summary>
    private byte[][] Enlarge((byte[] Rgb, int Width, int Height)[] pictures, string work, CancellationToken stop)
    {
        var results = new byte[pictures.Length][];
        if (pictures.Length == 0) return results;
        var places = new (int Sheet, int X, int Y)[pictures.Length];
        var sheets = new List<int>();                                       // the height each one needs
        int x = 0, y = 0, high = 0;
        foreach (var i in Enumerable.Range(0, pictures.Length).OrderByDescending(i => pictures[i].Height).ThenBy(i => i))
        {
            int w = pictures[i].Width + 2 * Border, h = pictures[i].Height + 2 * Border;
            if (x + w > SheetSize) { x = 0; y += high; high = 0; }
            if (sheets.Count == 0 || y + h > SheetSize) { sheets.Add(0); x = y = high = 0; }
            places[i] = (sheets.Count - 1, x, y);
            x += w; high = Math.Max(high, h);
            sheets[^1] = Math.Max(sheets[^1], y + h);
        }
        string from = Path.Combine(work, "in"), to = Path.Combine(work, "out");
        foreach (var each in new[] { from, to }) { if (Directory.Exists(each)) Directory.Delete(each, recursive: true); Directory.CreateDirectory(each); }
        Parallel.For(0, sheets.Count, new ParallelOptions { MaxDegreeOfParallelism = Threads }, s =>
        {
            var sheet = new byte[SheetSize * sheets[s] * 3];
            for (var i = 0; i < pictures.Length; i++)
            {
                if (places[i].Sheet != s) continue;
                var (rgb, w, h) = pictures[i];
                for (var row = -Border; row < h + Border; row++)
                    for (var column = -Border; column < w + Border; column++)
                        rgb.AsSpan((Math.Clamp(row, 0, h - 1) * w + Math.Clamp(column, 0, w - 1)) * 3, 3).CopyTo(sheet.AsSpan(((places[i].Y + Border + row) * SheetSize + places[i].X + Border + column) * 3));
            }
            File.WriteAllBytes(Path.Combine(from, $"{s:d4}.png"), Png.Write(sheet, SheetSize, sheets[s], 3));
        });
        Run(from, to, stop);
        // An enlarged sheet takes over 100 MB in memory, and twice that while it is read.
        Parallel.For(0, sheets.Count, new ParallelOptions { MaxDegreeOfParallelism = Math.Min(3, Threads) }, s =>
        {
            var (sheet, width, height) = Png.Read(File.ReadAllBytes(Path.Combine(to, $"{s:d4}.png")));
            if (width != SheetSize * 4 || height != sheets[s] * 4) throw new InvalidDataException("The upscaler wrote a picture of another size.");
            for (var i = 0; i < pictures.Length; i++)
            {
                if (places[i].Sheet != s) continue;
                int w = pictures[i].Width * 4, h = pictures[i].Height * 4;
                var cut = results[i] = new byte[w * h * 3];
                for (var row = 0; row < h; row++) sheet.AsSpan((((places[i].Y + Border) * 4 + row) * width + (places[i].X + Border) * 4) * 3, w * 3).CopyTo(cut.AsSpan(row * w * 3));
            }
        });
        return results;
    }

    private void Run(string from, string to, CancellationToken stop)
    {
        if (!OperatingSystem.IsWindows() && (File.GetUnixFileMode(upscaler) & UnixFileMode.UserExecute) == 0) File.SetUnixFileMode(upscaler, File.GetUnixFileMode(upscaler) | UnixFileMode.UserExecute);
        var start = new ProcessStartInfo { FileName = upscaler, UseShellExecute = false, CreateNoWindow = true, RedirectStandardError = true, RedirectStandardOutput = true, WorkingDirectory = Path.GetDirectoryName(upscaler)! };
        foreach (var word in new[] { "-i", from, "-o", to, "-n", Model, "-s", "4", "-f", "png", "-m", Path.Combine(Path.GetDirectoryName(upscaler)!, "models") }) start.ArgumentList.Add(word);
        using var program = Process.Start(start) ?? throw new IOException("The upscaler did not start.");
        try { program.PriorityClass = ProcessPriorityClass.BelowNormal; } catch (Exception error) when (error is InvalidOperationException or System.ComponentModel.Win32Exception or NotSupportedException) { }
        using var end = stop.Register(() => { try { program.Kill(entireProcessTree: true); } catch (InvalidOperationException) { } });
        var said = program.StandardError.ReadToEndAsync();
        program.StandardOutput.ReadToEnd();
        program.WaitForExit();
        stop.ThrowIfCancellationRequested();
        if (said.Result.Contains("error while loading shared libraries", StringComparison.Ordinal))
            throw new IOException("This Linux is missing something the upscaler needs. Install libvulkan1 and libgomp1 (Fedora and Arch: vulkan-loader and libgomp or gcc-libs), then try again.");
        if (program.ExitCode != 0 || Directory.GetFiles(from).Length != Directory.GetFiles(to).Length)
            throw new IOException(said.Result.Contains("invalid gpu", StringComparison.OrdinalIgnoreCase) || said.Result.Contains("vkCreateInstance", StringComparison.Ordinal)
                ? "The upscaler found no graphics card it can use. It needs one with Vulkan and its newest driver." : "The upscaler stopped with an error. It needs a graphics card with Vulkan and its newest driver.");
    }

    // ---- what the game looks for ----

    private readonly ConcurrentDictionary<string, bool> read = new();
    /// <summary>False: the same data was in another file already.</summary>
    internal bool First(string data) => read.TryAdd(data, true);

    /// <summary>Which dots of a picture are enlarged already.</summary>
    internal byte[] Enlarged(string name)
    {
        if (!known.TryGetValue(name, out var entry)) return Array.Empty<byte>();
        lock (entry) return entry.Done ??= Png.Note(Path.Combine(replacements, name));
    }

    internal static bool Has(byte[] dots, int dot) => dot >> 3 < dots.Length && (dots[dot >> 3] >> (dot & 7) & 1) != 0;

    /// <param name="dots">Which dots are enlarged in this picture, a bit each; without it all are. The others are only filled in.</param>
    /// <param name="twin">The same picture under another name too. A hard link where the disk can do that, so it takes no room twice.</param>
    /// <param name="instead">Takes the place of what an older version made.</param>
    internal void Save(string name, byte[] picture, int width, int height, byte[]? dots = null, string? twin = null, bool instead = false)
    {
        string path = Path.Combine(replacements, name), part = path + ".part";
        var entry = known.GetOrAdd(name, _ => new());
        var linked = twin is null || twin == name;
        lock (entry)
        {
            var before = entry.Done = instead ? Array.Empty<byte>() : entry.Done ?? Png.Note(path);
            var now = new byte[(width / 4 * (height / 4) + 7) / 8];
            for (var i = 0; i < now.Length; i++) now[i] = (byte)((dots is null ? 255 : dots[i]) | (i < before.Length ? before[i] : 0));
            var there = !instead && File.Exists(path);
            if (!there || !now.AsSpan().SequenceEqual(before))
            {
                var rgba = (byte[])picture.Clone();
                if (there)
                {
                    var old = Png.Read(File.ReadAllBytes(path), 4).Pixels;
                    for (var y = 0; y < height; y++)
                        for (var x = 0; x < width; x += 4)
                            if (y / 4 * (width / 4) + x / 4 is var dot && (Has(before, dot) || !Has(now, dot))) old.AsSpan((y * width + x) * 4, 16).CopyTo(rgba.AsSpan((y * width + x) * 4));
                }
                // In a see-through picture the toolkit leaves out only what has no colour either.
                if (name.StartsWith("texupload-ST", StringComparison.Ordinal))
                    for (var i = 0; i < rgba.Length; i += 4) if (rgba[i + 3] == 0) rgba[i] = rgba[i + 1] = rgba[i + 2] = 0;
                File.WriteAllBytes(part, Png.Write(rgba, width, height, 4, now));
                File.Move(part, path, overwrite: true);
                entry.Done = now;
                if (!there) Interlocked.Increment(ref pictures);
            }
            if (!linked)
            {
                var other = known.GetOrAdd(twin!, _ => new() { TwinOf = name });
                lock (other)
                    if (instead || other.TwinOf == name)
                    {
                        var to = Path.Combine(replacements, twin!);
                        File.Delete(to);
                        if (!(OperatingSystem.IsWindows() ? CreateHardLink(to, path, IntPtr.Zero) : link(path, to) == 0)) File.Copy(path, to);
                        (other.Done, other.TwinOf) = (entry.Done, name);
                        linked = true;
                    }
            }
        }
        if (!linked) Save(twin!, picture, width, height, dots);
    }

    [DllImport("kernel32", CharSet = CharSet.Unicode, EntryPoint = "CreateHardLinkW")] private static extern bool CreateHardLink(string to, string from, IntPtr none);
    [DllImport("libc")] private static extern int link([MarshalAs(UnmanagedType.LPUTF8Str)] string from, [MarshalAs(UnmanagedType.LPUTF8Str)] string to);
}
