using Companion.Launcher.Windows;

internal static class Program
{
    /// <summary>--game FOLDER opens on another copy of the game; otherwise the folder this launcher sits in (or the saved one).</summary>
    [STAThread]
    private static int Main(string[] args)
    {
        var rest = RecompLauncherHome.Take(args, out var game);
        FileWindows.Use();
        return CompanionApplication.Run(new GameAdapter(gameFolder: game), rest);
    }
}
