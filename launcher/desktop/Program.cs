using System.Diagnostics;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Platform.Storage;
using Avalonia.Threading;
using Companion.Launcher.Avalonia;
using Companion.Launcher.Core;
using Companion.Launcher.Input;

/// <summary>The Companion on Linux: the same adapter as on Windows, in the library's Avalonia window.</summary>
internal static class Program
{
    [STAThread]
    private static void Main(string[] args)
    {
        string? game = null;
        var rest = new List<string>();
        for (var i = 0; i < args.Length; i++)
            if (args[i] == "--game" && i + 1 < args.Length) game = args[++i];
            else rest.Add(args[i]);
        args = rest.ToArray();
        if (DirectPlay.IsRequested(args) && DirectPlay.Run(new LauncherController(new GameAdapter(gameFolder: game)), Console.Error) is { } exitCode) { Environment.ExitCode = exitCode; return; }
        if (LanguageTemplate.IsRequested(args)) { Environment.ExitCode = LanguageTemplate.Run(new GameAdapter(gameFolder: game), args, Console.Error); return; }
        // What the button Move the game does, without its question: tools/linux/check_start.sh uses it. The window then opens and
        // starts again from the new folder, as after the button.
        string? movedTo = null;
        if (args is ["--move-game", var place])
        {
            try { var adapter = new GameAdapter(gameFolder: game); Console.WriteLine(adapter.MoveTo(GameAdapter.Original, place, null, CancellationToken.None)); movedTo = adapter.CurrentFolder(GameAdapter.Original); }
            catch (InvalidOperationException error) { Console.Error.WriteLine(error.Message); Environment.ExitCode = 1; return; }
            args = Array.Empty<string>();
        }
        FileQuestions.Open = async (owner, title, kind, extensions) =>
        {
            if (TopLevel.GetTopLevel(owner as Visual) is not { } window) return null;
            var files = await window.StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions { Title = title, FileTypeFilter = new[] { Kind(kind, extensions), FilePickerFileTypes.All } });
            return files.Count > 0 ? files[0].TryGetLocalPath() : null;
        };
        FileQuestions.Save = async (owner, title, kind, extension, name) =>
        {
            if (TopLevel.GetTopLevel(owner as Visual) is not { } window) return null;
            var file = await window.StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions { Title = title, SuggestedFileName = name, DefaultExtension = extension, FileTypeChoices = new[] { Kind(kind, new[] { extension }) } });
            return file?.TryGetLocalPath();
        };
        FileQuestions.Folder = async (owner, title) =>
        {
            if (TopLevel.GetTopLevel(owner as Visual) is not { } window) return null;
            var folders = await window.StorageProvider.OpenFolderPickerAsync(new FolderPickerOpenOptions { Title = title });
            return folders.Count > 0 ? folders[0].TryGetLocalPath() : null;
        };
        FileQuestions.StartAgain = folder => DispatcherTimer.RunOnce(() =>
        {
            // It goes on in the new folder. The game's place is noted down, so a start by hand works too.
            try { using var next = Process.Start(new ProcessStartInfo(Path.Combine(folder, Path.GetFileName(Environment.ProcessPath)!)) { WorkingDirectory = folder, UseShellExecute = false }); }
            catch (Exception error) when (error is System.ComponentModel.Win32Exception or InvalidOperationException) { Console.Error.WriteLine(error.Message); return; }
            if (Application.Current?.ApplicationLifetime is IClassicDesktopStyleApplicationLifetime app) app.Shutdown();
        }, TimeSpan.FromSeconds(2));
        CompanionApp.AdapterFactory = () => new GameAdapter(gameFolder: game);
        AppBuilder.Configure<CompanionApp>().UsePlatformDetect().WithInterFont().AfterSetup(_ => { if (movedTo is not null) Dispatcher.UIThread.Post(() => FileQuestions.StartAgain(movedTo)); }).StartWithClassicDesktopLifetime(args);
    }

    /// <summary>Linux file names tell big letters from small ones.</summary>
    private static FilePickerFileType Kind(string name, IEnumerable<string> extensions) =>
        new(name) { Patterns = extensions.SelectMany(e => new[] { "*." + e, "*." + e.ToUpperInvariant() }).ToArray() };
}
