using System.Diagnostics;
using Companion.Launcher.Core;
using static Companion.Launcher.Core.UiText;

/// <summary>
/// The game folder that the Linux AppImage made can move to another folder or drive. The copy is complete and has been started
/// once before anything changes; the old folder goes only when the Companion runs from the new one.
/// packaging/linux/AppRun names the file that says where the game is (BOF3_PLACE_NOTE): line 1 the place, line 2 the
/// folder it was moved from, as long as that one still has to go.
/// </summary>
internal static class MoveGame
{
    public const string NoteVariable = "BOF3_PLACE_NOTE", FolderName = "Breath of Fire III Recomp";
    private const string Launcher = "Breath of Fire III Companion", Version = "VERSION";

    /// <summary>Null when the game was not put in place by the AppImage: then the player moves the folder like any other.</summary>
    public static string? Note => Environment.GetEnvironmentVariable(NoteVariable) is { Length: > 0 } note && Path.IsPathFullyQualified(note) ? note : null;

    /// <summary>The chosen folder itself when it is empty, else a new folder in it.</summary>
    public static string Target(string chosen) =>
        Path.TrimEndingDirectorySeparator(Path.GetFullPath(Directory.Exists(chosen) && !Directory.EnumerateFileSystemEntries(chosen).Any() ? chosen : Path.Combine(chosen, FolderName)));

    /// <summary>Copies the game and writes the note. Throws with words for the player; then nothing has changed.</summary>
    public static void Move(string from, string to, string note, IProgress<OperationProgress>? progress, CancellationToken cancel, Func<string, bool>? starts = null)
    {
        from = Path.TrimEndingDirectorySeparator(Path.GetFullPath(from));
        to = Path.TrimEndingDirectorySeparator(Path.GetFullPath(to));
        if (!IsGame(from)) throw new InvalidOperationException("The game was not found in " + from + ".");
        if (GameProcess.IsRunning(from)) throw new InvalidOperationException("Close the game first, then move it.");
        if (Inside(to, from) || Inside(from, to)) throw new InvalidOperationException("Choose a folder outside the one the game is in now: " + from);
        if (Directory.Exists(to) && Directory.EnumerateFileSystemEntries(to).Any()) throw new InvalidOperationException(to + " is there already and is not empty. Choose another folder.");
        var files = Files(new DirectoryInfo(from)).ToArray();
        var total = files.Sum(file => file.Length);
        var existed = Directory.Exists(to);
        try
        {
            Directory.CreateDirectory(to);
            var free = new DriveInfo(OperatingSystem.IsWindows() ? Path.GetPathRoot(to)! : to).AvailableFreeSpace;
            if (free < total + (50L << 20)) throw new InvalidOperationException(TrF($"There is not enough room: the game needs {total >> 20} MB, and {free >> 20} MB are free there."));
            foreach (var folder in Folders(new DirectoryInfo(from))) Directory.CreateDirectory(Path.Combine(to, Path.GetRelativePath(from, folder.FullName)));
            long done = 0;
            foreach (var file in files)
            {
                cancel.ThrowIfCancellationRequested();
                var copy = Path.Combine(to, Path.GetRelativePath(from, file.FullName));
                file.CopyTo(copy);
                if (new FileInfo(copy).Length != file.Length) throw new IOException(file.Name + " was not copied completely.");
                done += file.Length;
                progress?.Report(new(TrF($"Copying the game: {done >> 20} of {total >> 20} MB…"), total == 0 ? 1 : (double)done / total));
            }
            // Settings can name a file in the game's own folder by its full path.
            foreach (var file in new DirectoryInfo(to).EnumerateFiles().Where(file => file.Extension is ".toml" or ".ini"))
            {
                var text = File.ReadAllText(file.FullName);
                var changed = text.Replace(from + Path.DirectorySeparatorChar, to + Path.DirectorySeparatorChar, StringComparison.Ordinal);
                if (changed != text) File.WriteAllText(file.FullName, changed);
            }
            // Some drives do not let programs start from them (exFAT and NTFS sticks, depending on how the system opened them).
            if (!(starts ?? Starts)(to)) throw new InvalidOperationException("Programs cannot be started from that drive, so the game would not run there. Choose another one. A drive formatted as ext4 or btrfs works.");
            cancel.ThrowIfCancellationRequested();
            WriteNote(note, to, from);
        }
        catch (Exception error)
        {
            // Only what this made: the folder was missing or empty.
            try { DeleteTree(new DirectoryInfo(to)); if (existed) Directory.CreateDirectory(to); }
            catch (Exception left) when (left is IOException or UnauthorizedAccessException) { }
            if (error is IOException or UnauthorizedAccessException) throw new InvalidOperationException("The game could not be copied, and stays where it is. " + error.Message, error);
            throw;
        }
    }

    /// <summary>Removes the folder the game was moved from, once this Companion runs from the new one and nothing runs from the old.</summary>
    /// <returns>The removed folder, or null.</returns>
    public static string? Finish(string note, string runningFrom, Func<string, bool>? busy = null)
    {
        string[] lines;
        try { lines = File.ReadAllLines(note); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return null; }
        if (lines.Length < 2 || lines[1].Length == 0) return null;
        var (now, old) = (lines[0], lines[1]);
        if (!GameAdapter.SamePath(now, runningFrom) || !IsGame(now)) return null;       // not moved after all: keep both
        if (!Path.IsPathFullyQualified(old) || Inside(now, old) || Inside(old, now) || !IsGame(old)) { WriteNote(note, now, null); return null; }
        if ((busy ?? Busy)(old)) return null;                                          // the next start tries again
        try
        {
            // VERSION first: a folder that is only half gone is no game to anyone.
            File.Delete(Path.Combine(old, Version));
            DeleteTree(new DirectoryInfo(old));
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { Console.Error.WriteLine("The old game folder could not be removed completely: " + old + ": " + error.Message); }
        WriteNote(note, now, null);
        return old;
    }

    private static bool IsGame(string folder) => GameAdapter.HoldsGame(folder) && File.Exists(Path.Combine(folder, Version))
        && (File.Exists(Path.Combine(folder, Launcher)) || OperatingSystem.IsWindows());

    private static bool Inside(string path, string folder) =>
        (path + Path.DirectorySeparatorChar).StartsWith(folder + Path.DirectorySeparatorChar, OperatingSystem.IsWindows() ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal);

    private static void WriteNote(string note, string now, string? old)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(note)!);
        File.WriteAllText(note + ".new", now + "\n" + (old is null ? "" : old + "\n"));
        File.Move(note + ".new", note, true);
    }

    private static bool Starts(string folder)
    {
        try
        {
            using var game = Process.Start(new ProcessStartInfo(Path.Combine(folder, GameProcess.ExeName), "--version") { WorkingDirectory = folder, RedirectStandardOutput = true, RedirectStandardError = true, UseShellExecute = false });
            if (game is null) return false;
            game.OutputDataReceived += (_, _) => { }; game.ErrorDataReceived += (_, _) => { };
            game.BeginOutputReadLine(); game.BeginErrorReadLine();
            if (game.WaitForExit(20_000)) return game.ExitCode == 0;
            game.Kill();
            return false;
        }
        catch (Exception error) when (error is System.ComponentModel.Win32Exception or InvalidOperationException) { return false; }
    }

    /// <summary>The Companion that moved the game is still closing: waits for it, at most half a minute.</summary>
    private static bool Busy(string old)
    {
        for (var i = 0; i < 60; i++)
        {
            if (!Directory.EnumerateDirectories("/proc").Any(process => RunsFrom(process, old))) return false;
            Thread.Sleep(500);
        }
        return true;
    }

    private static bool RunsFrom(string process, string folder)
    {
        try { return char.IsAsciiDigit(Path.GetFileName(process)[0]) && new FileInfo(Path.Combine(process, "exe")).LinkTarget is { } exe && Inside(exe, folder); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return false; }
    }

    private static bool Link(FileSystemInfo entry) => (entry.Attributes & FileAttributes.ReparsePoint) != 0;
    private static IEnumerable<DirectoryInfo> Folders(DirectoryInfo root) =>
        root.EnumerateDirectories().Where(folder => !Link(folder)).SelectMany(folder => Folders(folder).Prepend(folder));
    private static IEnumerable<FileInfo> Files(DirectoryInfo root)
    {
        foreach (var entry in root.EnumerateFileSystemInfos())
            if (Link(entry)) throw new InvalidOperationException($"{entry.FullName} is a link to another place. Move the game by hand, or remove the link first.");
            else if (entry is DirectoryInfo folder) foreach (var file in Files(folder)) yield return file;
            else yield return (FileInfo)entry;
    }

    /// <summary>Links are removed, never followed.</summary>
    private static void DeleteTree(DirectoryInfo root)
    {
        if (!root.Exists) return;
        foreach (var entry in root.EnumerateFileSystemInfos())
            if (entry is DirectoryInfo folder && !Link(folder)) DeleteTree(folder); else entry.Delete();
        root.Delete();
    }
}
