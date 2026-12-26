using Android.App;
using Android.Content;
using Android.Content.PM;
using Android.OS;
using Environment = System.Environment;
using Avalonia;
using Avalonia.Android;
using Avalonia.Controls;
using Avalonia.Platform.Storage;
using Companion.Launcher.Android;
using Companion.Launcher.Avalonia;
using Companion.Launcher.Core;

namespace BreathOfFire3.Companion;

/// <summary>The Companion on Android. The game folder is <c>files/game</c> in the app's private storage: the packaged data files
/// are laid out there on the first start of each version, beside the player's settings, saves and packs.</summary>
[Activity(Label = "Breath of Fire III", MainLauncher = true, Exported = true, Theme = "@style/CompanionTheme", LaunchMode = LaunchMode.SingleTop,
    ConfigurationChanges = ConfigChanges.Orientation | ConfigChanges.ScreenSize | ConfigChanges.ScreenLayout | ConfigChanges.SmallestScreenSize | ConfigChanges.UiMode | ConfigChanges.Keyboard | ConfigChanges.KeyboardHidden | ConfigChanges.Density)]
[IntentFilter(new[] { Intent.ActionMain }, Categories = new[] { Intent.CategoryLeanbackLauncher })]
public sealed class MainActivity : AvaloniaMainActivity
{
    private static bool watching;
    private GameLauncher? launches;
    private AndroidControllers? controllers;

    protected override void OnCreate(Android.OS.Bundle? state)
    {
        var files = FilesDir!.AbsolutePath;
        var game = Path.Combine(files, "game");
        InstallGameFiles(game);
        launches = new GameLauncher(this);
        controllers ??= new AndroidControllers(this);
        HostPlatform.PackageGameRunning = GameRunning;
        FileQuestions.Open = PickAsync;
        FileQuestions.Save = PlaceAsync;
        FileQuestions.Saved = HandOverAsync;
        HostPlatform.DescribeDevice = DescribeDevice;
        HostPlatform.GameLog = GameLog;
        HostPlatform.ShareReport = Share;
        CompanionApp.AdapterFactory = () => new GameAdapter(Path.Combine(files, "companion"), game);
        CompanionApp.LaunchServiceFactory = () => launches;
        CompanionApp.ControllerBackendFactory = () => controllers.Backend;
        CompanionApp.SoundOutputFactory = () => new AndroidUiSoundOutput();
        base.OnCreate(state);
        if (watching) return;
        watching = true;
        // An error nobody expected is written down and shown; it does not take the app away. Settings are saved all or nothing.
        Avalonia.Threading.Dispatcher.UIThread.UnhandledException += (_, error) =>
        {
            ProblemReport.Write(game, error.Exception);
            error.Handled = true;
            Android.Widget.Toast.MakeText(this, "Something went wrong. Tools, Problem report has the details.", Android.Widget.ToastLength.Long)?.Show();
        };
        AppDomain.CurrentDomain.UnhandledException += (_, error) => ProblemReport.Write(game, error.ExceptionObject as Exception);
    }

    /// <summary>Copies the packaged data files out when this build has not done it yet. The player's own files have other names.</summary>
    private void InstallGameFiles(string folder)
    {
        var stamp = Path.Combine(folder, ".installed");
        var build = PackageManager!.GetPackageInfo(PackageName!, 0)!.LastUpdateTime.ToString(System.Globalization.CultureInfo.InvariantCulture);
        if (File.Exists(stamp) && File.ReadAllText(stamp) == build) return;
        Directory.CreateDirectory(folder);
        Copy("game", folder);
        File.WriteAllText(stamp, build);

        void Copy(string from, string to)
        {
            foreach (var name in Assets!.List(from) ?? Array.Empty<string>())
            {
                var asset = from + "/" + name;
                // Android's packer leaves out folders whose names begin with _, so tools/package_android.py would put a u before it.
                var target = Path.Combine(to, name.StartsWith("u_", StringComparison.Ordinal) ? name[1..] : name);
                if (Assets.List(asset) is { Length: > 0 }) { Directory.CreateDirectory(target); Copy(asset, target); continue; }
                using (var input = Assets.Open(asset))
                using (var output = File.Create(target + ".new")) input.CopyTo(output);
                File.Move(target + ".new", target, overwrite: true);
            }
        }
    }

    /// <summary>A picked document has no path here, so the tool gets a copy in the cache. Android has no type for most of these
    /// files, so every file can be picked and the tool checks it.</summary>
    private async Task<string?> PickAsync(object? owner, string title, string kind, IReadOnlyList<string> extensions)
    {
        if (owner is not TopLevel window) return null;
        var picked = await window.StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions { Title = title, FileTypeFilter = new[] { FilePickerFileTypes.All } });
        if (picked.FirstOrDefault() is not { } file) return null;
        using (file)
        {
            var folder = Path.Combine(CacheDir!.AbsolutePath, "picked");
            if (Directory.Exists(folder)) Directory.Delete(folder, recursive: true);     // the one before it
            Directory.CreateDirectory(folder);
            var copy = Path.Combine(folder, PickedImports.SafeName(file.Name, "file." + extensions[0]));
            await using var input = await file.OpenReadAsync();
            await using var output = File.Create(copy);
            await input.CopyToAsync(output);
            return copy;
        }
    }

    private readonly Dictionary<string, IStorageFile> places = new();
    private async Task<string?> PlaceAsync(object? owner, string title, string kind, string extension, string name)
    {
        if (owner is not TopLevel window) return null;
        if (await window.StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions { Title = title, SuggestedFileName = name, DefaultExtension = extension }) is not { } file) return null;
        var path = Path.Combine(Directory.CreateDirectory(Path.Combine(CacheDir!.AbsolutePath, "saved")).FullName, PickedImports.SafeName(file.Name, name));
        places[path] = file;
        return path;
    }
    private async Task HandOverAsync(string path)
    {
        if (!places.Remove(path, out var file)) return;
        using (file)
        {
            await using (var input = File.OpenRead(path))
            await using (var output = await file.OpenWriteAsync()) await input.CopyToAsync(output);
            File.Delete(path);
        }
    }

    private bool Share(string text)
    {
        var send = new Intent(Intent.ActionSend).SetType("text/plain")!.PutExtra(Intent.ExtraSubject, "Breath of Fire III: problem report")!.PutExtra(Intent.ExtraText, text)!;
        StartActivity(Intent.CreateChooser(send, "Send the problem report"));
        return true;
    }

    private string DescribeDevice()
    {
        var text = new System.Text.StringBuilder($"{Build.Manufacturer} {Build.Model}, Android {Build.VERSION.Release}, page size {Environment.SystemPageSize}");
        // What makes a game slow on a phone that is fast enough: heat, power saving, too little memory.
        if (OperatingSystem.IsAndroidVersionAtLeast(31)) text.Append($", {Build.SocManufacturer} {Build.SocModel}");
        var memory = new ActivityManager.MemoryInfo();
        ((ActivityManager)GetSystemService(ActivityService)!).GetMemoryInfo(memory);
        var power = (PowerManager)GetSystemService(PowerService)!;
        text.Append($"\nmemory {memory.AvailMem >> 20} of {memory.TotalMem >> 20} MB free, power saving {(power.IsPowerSaveMode ? "on" : "off")}");
        if (OperatingSystem.IsAndroidVersionAtLeast(29)) text.Append($", heat {power.CurrentThermalStatus}");
        if ((OperatingSystem.IsAndroidVersionAtLeast(30) ? Display : WindowManager?.DefaultDisplay) is { } screen)
            text.Append($"\nscreen {screen.GetMode()?.PhysicalWidth} x {screen.GetMode()?.PhysicalHeight}, density {Resources?.DisplayMetrics?.Density}, {screen.RefreshRate:0.#} Hz of {string.Join(" ", (screen.GetSupportedModes() ?? []).Select(mode => $"{mode.RefreshRate:0.#}").Distinct())}");
        if (OperatingSystem.IsAndroidVersionAtLeast(30))
            foreach (var end in ((ActivityManager)GetSystemService(ActivityService)!).GetHistoricalProcessExitReasons(PackageName, 0, 5))
                text.Append($"\n{DateTimeOffset.FromUnixTimeMilliseconds(end.Timestamp).LocalDateTime:g} {(end.ProcessName?.EndsWith(GameLauncher.ProcessSuffix) == true ? "game" : "launcher")} ended: reason {end.Reason}, status {end.Status}, {end.Description}");
        return text.ToString();
    }

    /// <summary>What the game and SDL wrote since the game's last start. Android keeps it for a while, and an app may read its own lines there.
    /// The game keeps a log of its own too (logs/game.log), but not of what goes wrong before that is open.</summary>
    private static string? GameLog()
    {
        try
        {
            using var log = Java.Lang.Runtime.GetRuntime()!.Exec(new[] { "logcat", "-d", "-v", "time", "psxrecomp:V", "SDL:W", "*:S" });
            using var reader = new StreamReader(log!.InputStream!);
            var all = reader.ReadToEnd();
            return all.LastIndexOf("psxrecomp: main() entered", StringComparison.Ordinal) is > 0 and var start ? all[(all.LastIndexOf('\n', start) + 1)..] : all;
        }
        catch (Java.Lang.Exception) { return null; }
        catch (IOException) { return null; }
    }

    private bool GameRunning() =>
        ((ActivityManager)GetSystemService(ActivityService)!).RunningAppProcesses?.Any(process => process.ProcessName == PackageName + GameLauncher.ProcessSuffix) == true
        && launches?.Playing == true;

    public override bool DispatchKeyEvent(Android.Views.KeyEvent? e) => controllers?.Handle(e) == true || base.DispatchKeyEvent(e);
    public override bool DispatchGenericMotionEvent(Android.Views.MotionEvent? e) => controllers?.Handle(e) == true || base.DispatchGenericMotionEvent(e);
    protected override void OnDestroy() { if (IsFinishing) { controllers?.Dispose(); controllers = null; } base.OnDestroy(); }
    protected override void OnActivityResult(int code, Result result, Intent? data)
    {
        if (launches?.Returned(code, (int)result) != true) base.OnActivityResult(code, result, data);
    }
}

/// <summary>Starts java/GameActivity.java, which is not a .NET type, with the adapter's command line and the game folder.</summary>
internal sealed class GameLauncher(Activity owner) : IGameLaunchService
{
    public const string ProcessSuffix = ":game";
    private const int RequestCode = 17494;
    private const int Restart = 7;                 // GameActivity.RESTART
    private TaskCompletionSource? pending;
    private Intent? last;
    public bool Playing => pending is not null;

    public Task RunAsync(LaunchPlan plan, CancellationToken cancellationToken = default)
    {
        cancellationToken.ThrowIfCancellationRequested();
        if (pending is not null) throw new InvalidOperationException("The game is already running.");
        if (plan.Executable is not (HostPlatform.PackageRoute or HostPlatform.PackageRouteJapan)) throw new InvalidOperationException("This launch plan is not for the packaged game.");
        var intent = new Intent();
        intent.SetClassName(owner, "org.breathoffire3.companion.GameActivity");
        intent.PutExtra("companion.arguments", plan.Arguments.ToArray());
        intent.PutExtra("companion.japan", plan.Executable == HostPlatform.PackageRouteJapan);
        intent.PutExtra("companion.sessionDirectory", plan.WorkingDirectory);
        var run = pending = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        last = intent;
        try { owner.StartActivityForResult(intent, RequestCode); }
        catch { pending = null; throw; }
        return run.Task;
    }

    public bool Returned(int code, int result)
    {
        if (code != RequestCode) return false;
        if (result == Restart && pending is not null && last is not null)
        {
            StartAgain(last, 0);
            return true;
        }
        var run = pending; pending = null;
        run?.TrySetResult();
        return true;
    }

    /// <summary>The old process is on its way out. Its name is free for the new one as soon as it is gone.</summary>
    private void StartAgain(Intent intent, int waited)
    {
        var there = ((ActivityManager)owner.GetSystemService(Context.ActivityService)!).RunningAppProcesses?.Any(process => process.ProcessName == owner.PackageName + ProcessSuffix) == true;
        if (waited > 0 && !there || waited >= 1500) owner.StartActivityForResult(intent, RequestCode);
        else new Handler(Looper.MainLooper!).PostDelayed(() => StartAgain(intent, waited + 50), 50);
    }
}

[Application]
public sealed class CompanionAndroidApp(nint reference, Android.Runtime.JniHandleOwnership ownership) : AvaloniaAndroidApplication<CompanionApp>(reference, ownership)
{
    /// <summary>The game's own process shows nothing of the Companion, so there it is not started at all.</summary>
    public override void OnCreate()
    {
        var process = OperatingSystem.IsAndroidVersionAtLeast(28) ? ProcessName : File.ReadAllText("/proc/self/cmdline").TrimEnd('\0');
        if (process?.EndsWith(GameLauncher.ProcessSuffix, StringComparison.Ordinal) != true) base.OnCreate();
    }

    protected override AppBuilder CustomizeAppBuilder(AppBuilder builder) => base.CustomizeAppBuilder(builder).WithInterFont();
}
