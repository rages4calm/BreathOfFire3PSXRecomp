using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;

/// <summary>
/// Whether this copy of the game is running. The game rewrites settings.toml when it closes, so the launcher does not
/// write it while the game plays. Each candidate's image path is read with the least access Windows offers; a process
/// that cannot be opened at all counts as running, to stay safe.
/// </summary>
public static class GameProcess
{
    private const string Name = "BreathOfFire3PSXRecomp";
    private const string JapanName = "BreathOfFire3Japan";
    public static readonly string ExeName = OperatingSystem.IsWindows() ? Name + ".exe" : Name;
    /// <summary>The program for the Japanese disc. Both use the same folder and settings, so either one counts as running.</summary>
    public static readonly string JapanExeName = OperatingSystem.IsWindows() ? JapanName + ".exe" : JapanName;
    /// <summary>The file that tells a game folder: the program itself; on a phone, where that is inside the app, a data file.</summary>
    public static readonly string Marker = HostPlatform.Mobile ? "game.toml" : ExeName;

    [DllImport("kernel32.dll", SetLastError = true)] private static extern IntPtr OpenProcess(uint access, bool inherit, int pid);
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)] private static extern bool QueryFullProcessImageNameW(IntPtr process, int flags, StringBuilder name, ref int size);
    [DllImport("kernel32.dll")] private static extern bool GetExitCodeProcess(IntPtr process, out uint code);
    [DllImport("kernel32.dll")] private static extern bool CloseHandle(IntPtr handle);

    /// <summary>Tests answer for a game that is not there.</summary>
    internal static Func<string, bool>? Pretend;

    public static bool IsRunning(string gameFolder)
    {
        if (string.IsNullOrEmpty(gameFolder)) return false;
        if (Pretend is { } pretend) return pretend(gameFolder);
        if (HostPlatform.Mobile) return HostPlatform.PackageGameRunning?.Invoke() == true;
        return Runs(Name, Path.GetFullPath(Path.Combine(gameFolder, ExeName))) || Runs(JapanName, Path.GetFullPath(Path.Combine(gameFolder, JapanExeName)));
    }

    private static bool Runs(string program, string expected)
    {
        if (OperatingSystem.IsLinux()) return RunsOnLinux(expected);
        if (!OperatingSystem.IsWindows()) return false;
        foreach (var process in Process.GetProcessesByName(program))
            using (process)
            {
                var handle = OpenProcess(0x1000, false, process.Id);   // PROCESS_QUERY_LIMITED_INFORMATION
                if (handle == IntPtr.Zero)
                {
                    if (Marshal.GetLastWin32Error() == 87) continue;    // already gone
                    return true;
                }
                try
                {
                    var name = new StringBuilder(32768);
                    var size = name.Capacity;
                    if (QueryFullProcessImageNameW(handle, 0, name, ref size))
                    {
                        if (string.Equals(Path.GetFullPath(name.ToString()), expected, StringComparison.OrdinalIgnoreCase)) return true;
                    }
                    else if (!(GetExitCodeProcess(handle, out var code) && code != 259)) return true;   // still active and unreadable
                }
                finally { CloseHandle(handle); }
            }
        return false;
    }

    private static bool RunsOnLinux(string expected)
    {
        foreach (var folder in Directory.EnumerateDirectories("/proc"))
        {
            if (!int.TryParse(Path.GetFileName(folder), out _)) continue;
            // Processes of other users cannot be read; they are not the player's game.
            try { if (new FileInfo(Path.Combine(folder, "exe")).LinkTarget is { } target && target.Replace(" (deleted)", "") == expected) return true; }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        }
        return false;
    }
}
