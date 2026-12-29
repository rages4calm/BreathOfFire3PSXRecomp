using Companion.Launcher.Core;

/// <summary>
/// A copy that RecompLauncher installed. An update there replaces the program files, so the player's own files (settings.toml, bof3.ini,
/// saves, pictures ...) are in the data folder it names in RECOMPLAUNCHER_DATA, where the game has kept them with --data-dir since the first
/// release. There this launcher's "game folder" is that data folder, and only what a release ships is read beside the launcher.
/// Everywhere else both are one folder and nothing here does anything.
/// </summary>
public static class RecompLauncherHome
{
    /// <summary>The folder with the program files; the tests set it.</summary>
    internal static string Install = AppContext.BaseDirectory;
    /// <summary>What RecompLauncher says about itself; the tests answer instead.</summary>
    internal static Func<string, string?>? Pretend;
    /// <summary>The disc the player chose in RecompLauncher (--disc).</summary>
    public static string? Disc { get; internal set; }

    /// <summary>RecompLauncher's data folder; null for every other copy, and for a whole game that lies inside that folder.</summary>
    public static string? Data =>
        !HostPlatform.Mobile && RecompLauncherEnvironment.DataDirectory(Pretend) is { } data && !Inside(Install, data) ? data : null;

    /// <summary>Where the files a release ships are, for the player's folder <paramref name="folder"/>.</summary>
    public static string Shipped(string folder) => Data is { } data && GameAdapter.SamePath(folder, data) ? Install : folder;

    /// <summary>Takes this launcher's own arguments out: --game FOLDER, --disc FILE, and --companion, which is for the AppImage (packaging/linux/AppRun).</summary>
    public static string[] Take(string[] args, out string? game)
    {
        game = null;
        var rest = new List<string>();
        for (var i = 0; i < args.Length; i++)
            if (args[i] == "--game" && i + 1 < args.Length) game = args[++i];
            else if (args[i] == "--disc" && i + 1 < args.Length) Disc = args[++i];
            else if (args[i] != "--companion") rest.Add(args[i]);
        return rest.ToArray();
    }

    private static bool Inside(string path, string folder) =>
        (Path.GetFullPath(path).TrimEnd('\\', '/') + Path.DirectorySeparatorChar).StartsWith(Path.GetFullPath(folder).TrimEnd('\\', '/') + Path.DirectorySeparatorChar,
            OperatingSystem.IsWindows() ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal);
}
