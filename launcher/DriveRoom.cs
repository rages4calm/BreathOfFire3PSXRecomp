/// <summary>How much room is left where a folder is, or will be.</summary>
internal static class DriveRoom
{
    /// <summary>
    /// Null when the system cannot say (a network folder on Windows): then nothing should be refused because of it.
    /// On Linux every path has the same root, "/", and that is often another partition than the folder's. On SteamOS it is the
    /// small one of the system, almost full, while games lie in /home or on a card. So there the folder itself is asked: .NET
    /// hands its path to statfs, which follows links too.
    /// </summary>
    public static long? Free(string folder)
    {
        var there = Nearest(folder);
        try { return new DriveInfo(OperatingSystem.IsWindows() ? Path.GetPathRoot(there)! : there).AvailableFreeSpace; }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or ArgumentException) { return null; }
    }

    /// <summary>The folder with its links followed, or the closest one above it that is there: a new folder comes to lie on the same drive.</summary>
    internal static string Nearest(string folder)
    {
        var path = Path.GetFullPath(folder);
        while (!Directory.Exists(path) && Path.GetDirectoryName(path) is { } above) path = above;
        for (var at = path; Path.GetDirectoryName(at) is { } above; at = above)
        {
            // A link anywhere in the path can lead to another drive.
            try { if (new DirectoryInfo(at).ResolveLinkTarget(returnFinalTarget: true) is { } target) return Nearest(Path.Combine(target.FullName, Path.GetRelativePath(at, path))); }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        }
        return path;
    }
}
