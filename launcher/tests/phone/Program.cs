using Avalonia;
using Avalonia.Controls;
using Avalonia.Headless;
using Avalonia.Interactivity;
using Avalonia.Threading;
using Avalonia.VisualTree;
using Companion.Launcher.Avalonia;
using Companion.Launcher.Core;
using Companion.Launcher.Updates;

// The whole way of a phone player: choose the disc, press Play, open every page, change every setting there is, use the tools.
internal static class Program
{
    private sealed class Launches : IGameLaunchService
    {
        public readonly List<LaunchPlan> Plans = new();
        public Task RunAsync(LaunchPlan plan, CancellationToken cancel = default) { Plans.Add(plan); return Task.CompletedTask; }
    }

    [STAThread]
    private static int Main()
    {
        var checks = 0;
        void Check(bool good, string name) { if (!good) throw new Exception("FAIL: " + name); checks++; }
        // One root for every path, many drives below it: /proc is one of its own that is always full.
        if (OperatingSystem.IsLinux()) Check(DriveRoom.Free("/") > 0 && DriveRoom.Free("/proc/self/not-there-yet") == 0, "the room of the folder's own drive, not of the root's");
        if (Environment.GetEnvironmentVariable("BOF3_TRACK1") is not { Length: > 0 } track) { Console.WriteLine("NOT RUN: set BOF3_TRACK1 to Track 1 of your disc (.bin)"); return 1; }
        Environment.SetEnvironmentVariable(CompanionView.SilentVariable, "1");
        AppBuilder.Configure<CompanionApp>().UseSkia().WithInterFont().UseHeadless(new AvaloniaHeadlessPlatformOptions { UseHeadlessDrawing = false }).SetupWithoutStarting();
        var root = Path.Combine(Path.GetTempPath(), "bof3-phone-test-" + Guid.NewGuid().ToString("N"));
        var game = Path.Combine(root, "game");
        Directory.CreateDirectory(game);
        try
        {
            File.WriteAllText(Path.Combine(game, GameProcess.Marker), GameOptions.Resource("game.toml"));
            var shared = "";
            HostPlatform.ShareReport = text => { shared = text; return true; };
            HostPlatform.DescribeDevice = () => "a test phone";
            var launches = new Launches();
            GameAdapter Adapter() => new(Path.Combine(root, "companion"), game);
            var adapter = Adapter();
            var controller = new LauncherController(adapter);
            var picked = new List<string>();
            var next = "";
            var view = new CompanionView(controller, launches)
            {
                ImportDirectory = Path.Combine(root, "imports"),
                // As Android's picker: a name and a stream, no path.
                PickItem = kind => { picked.Add(kind); return kind == "option:" + GameAdapter.DiscId ? new PickedFile(Path.GetFileName(next), null, _ => Task.FromResult<Stream>(File.OpenRead(next))) : null; },
            };
            // Every shape a player may hold: the page has to come to rest, or the app takes no touch at all.
            foreach (var (wide, high) in new[] { (360, 640), (915, 412), (1067, 576), (1280, 800), (800, 1280) })
            {
                using var stuck = new Timer(_ => { Console.WriteLine($"FAIL: the launcher never comes to rest at {wide} x {high}"); Environment.Exit(2); }, null, 15000, Timeout.Infinite);
                var shape = new Window { Width = wide, Height = high, Content = new CompanionView(new LauncherController(Adapter()), launches) };
                shape.Show();
                for (var i = 0; i < 60; i++) { Pump(); Thread.Sleep(10); }
                if (Environment.GetEnvironmentVariable("BOF3_PICTURES") is { Length: > 0 } where) shape.CaptureRenderedFrame()?.Save(Path.Combine(where, $"shape-{wide}x{high}.png"));
                shape.Close();
                Check(true, $"the launcher comes to rest at {wide} x {high}");
            }
            // And on every page of every shape no words lie on others or leave the screen. The narrow ones are phones with the largest display zoom.
            var pages = controller.Definition.Options.Select(option => "section:" + option.Section).Distinct().Where(page => page != "section:RetroAchievements").Concat(new[] { "play", "saves", "retroachievements", "tools" }).ToArray();
            var tangled = new List<string>();
            foreach (var (wide, high) in new[] { (320, 640), (360, 740), (384, 832), (412, 915), (640, 320), (740, 360), (832, 384), (915, 412), (600, 960), (1067, 576), (800, 1280) })
            {
                var all = new CompanionView(new LauncherController(Adapter()), launches);
                var shape = new Window { Width = wide, Height = high, Content = all };
                shape.Show();
                foreach (var page in pages)
                {
                    all.Navigate(page);
                    for (var i = 0; i < 6; i++) { Pump(); Thread.Sleep(5); }
                    tangled.AddRange(Tangled(shape).Select(what => $"{wide} x {high}, {page}: {what}"));
                }
                shape.Close();
            }
            foreach (var what in tangled.Take(60)) Console.WriteLine("WORDS " + what);
            Check(tangled.Count == 0, $"no words lie on others or leave the screen ({tangled.Count} do)");
            var window = new Window { Width = 412, Height = 915, Content = view };
            window.Show(); Pump();
            Button? Find(string name) => window.GetVisualDescendants().OfType<Button>().FirstOrDefault(button => button.Name == name);
            void Press(string name)
            {
                (Find(name) ?? throw new Exception("FAIL: no button " + name)).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                for (var i = 0; i < 20; i++) { Pump(); Thread.Sleep(10); }
            }
            bool Until(Func<bool> done, int seconds)
            {
                // The copy comes back to the window's thread after every piece, so the thread must not sleep.
                for (var end = DateTime.UtcNow.AddSeconds(seconds); DateTime.UtcNow < end && !done(); Pump()) for (var i = 0; i < 400; i++) { Dispatcher.UIThread.RunJobs(); Thread.Yield(); }
                return done();
            }
            void Look(string name) { for (var i = 0; i < 40; i++) { Pump(); Thread.Sleep(10); } if (Environment.GetEnvironmentVariable("BOF3_PICTURES") is { Length: > 0 } to) window.CaptureRenderedFrame()?.Save(Path.Combine(Directory.CreateDirectory(to).FullName, "phone-" + name + ".png")); }
            string Now(string id) => GameOptions.TextOf(controller.Snapshot.Values[id]);
            string Ready() => adapter.CheckReady(GameAdapter.Original, controller.Snapshot.Values).Summary;

            Check(HostPlatform.Mobile && Find("play") is { IsEnabled: false }, "no disc yet: Play waits");
            Look("first-start");
            // A .cue comes without the files it names, so the player is told which file to take.
            next = Path.Combine(root, "disc.cue"); File.WriteAllText(next, "FILE \"Track 1.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n");
            Press("play.browse:" + GameAdapter.DiscId); Until(() => Ready().Contains("Track 1"), 10);
            Check(Ready().Contains("Choose the big .bin (Track 1)") && Find("play") is { IsEnabled: false }, "a .cue alone is answered with what to choose instead: " + Ready());
            next = track;
            Press("play.browse:" + GameAdapter.DiscId);
            Check(Until(() => Find("play") is { IsEnabled: true }, 90), "a picked .bin is copied, gets its .cue, is checked and saved, and Play is ready: " + Ready());
            Check(picked.Count == 2 && Now(GameAdapter.DiscId).EndsWith(".cue") && File.Exists(Now(GameAdapter.DiscId)), "the game gets a .cue");
            var again = Adapter();
            Check(again.CheckReady(GameAdapter.Original, again.ReadSettings(GameAdapter.Original).Values).Ready, "it is still right after a restart");
            Look("play");
            // Another disc, picked on the page Disc: saved at once and named there, before the player leaves the page.
            if (Environment.GetEnvironmentVariable("BOF3_OTHER_TRACK1") is { Length: > 0 } other)
            {
                view.Navigate("section:Disc"); Pump();
                var first = Ready();
                foreach (var disc in new[] { other, track })
                {
                    var had = Now(GameAdapter.DiscId); var said = Ready(); next = disc;
                    Press("browse:" + GameAdapter.DiscId);
                    Check(Until(() => Now(GameAdapter.DiscId) != had, 60), "a disc picked on the page Disc is saved without leaving it");
                    Check(Until(() => Ready() is var now && now != said && now.Contains("is right") && window.GetVisualDescendants().OfType<TextBlock>().Any(text => text.IsEffectivelyVisible && text.Text == now), 60), "and the page names it: " + Ready());
                }
                Check(Ready() == first, "back to the first disc");
                view.Navigate("play"); Pump();
            }
            else Console.WriteLine("NOT RUN: changing the disc on the page Disc (set BOF3_OTHER_TRACK1 to another country's disc, .bin)");
            Press("play");
            Check(launches.Plans.Single() is { Executable: var program } plan && program == Country.All.Single(country => Ready().Contains(country.Disc)).PackageRoute && plan.WorkingDirectory == game && plan.Arguments.Contains("--disc") && plan.Arguments.Contains("--data-dir") && plan.Arguments[plan.Arguments.Count - 1].EndsWith("game.log"), "Play starts the game with it");

            foreach (var id in new[] { GameAdapter.FolderId, "video.fullscreen", "video.window_width", "game.mouse", "voice.name", "keys.up", ArchipelagoTools.StoryItemsId })
                Check(controller.Definition.Options.All(option => option.Id != id), id + " is not shown on a phone");
            Check(adapter.Tools.All(tool => tool.Id is not ("packs.open" or "ap-install" or "ap-yaml" or "ap-next")) && adapter.Tools.Any(tool => tool.Id == "ap-test"), "nor the tools a phone cannot use");
            foreach (var section in controller.Definition.Options.Select(option => option.Section).Distinct().Where(section => section != "RetroAchievements")) { view.Navigate("section:" + section); Look(section.ToLowerInvariant().Replace(' ', '-').Replace("/", "-")); checks++; }
            foreach (var page in new[] { "play", "saves", "retroachievements", "tools" }) { view.Navigate(page); Look("page-" + page); checks++; }

            // Every row, to another value and back. A refusal in words is fine; anything else would have closed the app.
            var refused = 0;
            foreach (var option in controller.Definition.Options.Where(option => option.Kind != OptionKind.Path))
            {
                var before = controller.Snapshot.Values[option.Id].Clone();
                foreach (var value in new[] { Other(option, before), before })
                {
                    try { controller.Commit(option.Id, value); }
                    catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidOperationException or ArgumentException) { refused++; }
                    checks++;
                }
            }
            controller.Commit("comfort.run", OptionValue.From("always"));
            Check(File.ReadAllText(Path.Combine(game, NativeConfig.GameFile)).Contains("always"), "a choice is in the game's own file");
            foreach (var preset in controller.Presets) { controller.CommitPreset(preset.Id); checks++; }
            Console.WriteLine($"{controller.Definition.Options.Count} rows changed, {refused} refusals in words");

            FileQuestions.Saved = path => { File.Move(path, path + ".handed"); return Task.CompletedTask; };
            var card = NativeConfig.CardPath(game, 1);
            Directory.CreateDirectory(Path.GetDirectoryName(card)!);
            if (Environment.GetEnvironmentVariable("BOF3_CARD") is { Length: > 0 } real)
            {
                File.Copy(real, card, true);
                FileQuestions.Save = (_, _, _, _, _) => Task.FromResult<string?>(Path.Combine(root, "copy.mcr"));
                view.Navigate("tools"); Pump(); Press("tool-run:card.1.export");
                Check(Until(() => File.Exists(Path.Combine(root, "copy.mcr.handed")), 5), "a copy of the memory card goes where the player says");
            }
            ProblemReport.Write(game, new InvalidOperationException("made up for the test"));
            HostPlatform.GameLog = () => "psxrecomp: OpenGL ES 3.0 is not available\n[ap] Joining room secret.example:1234 as Me";
            view.Navigate("tools"); Pump();
            Press("tool-run:report");
            Check(shared.Contains("made up for the test") && shared.Contains("a test phone"), "the problem report holds the last error");
            Check(shared.Contains("OpenGL ES 3.0 is not available") && !shared.Contains("secret.example"), "and what the game wrote, without the room");
            // With BOF3_LIVE_UPDATES=1: the page Updates as the app of version 0.5.0 shows it, from the real release page.
            if (Environment.GetEnvironmentVariable("BOF3_LIVE_UPDATES") == "1")
            {
                window.Close();
                window = new Window { Width = 412, Height = 915, Content = view = new CompanionView(new LauncherController(Adapter()), launches, new UpdateService(new Old(adapter), null, "android-arm64")) };
                window.Show(); Pump();
                view.Navigate("updates"); Pump();
                if (Find("update-check") is { IsEnabled: true }) Press("update-check");
                Check(Until(() => Find("update-download") is not null || Find("update-page") is not null, 30), "the phone's app offers the newest release");
                Look("updates");
                foreach (var button in window.GetVisualDescendants().OfType<Button>().Where(button => button.Name?.StartsWith("update-") == true)) Console.WriteLine($"button {button.Name}: {button.Content}");
                Check(Tangled(window).Count() == 0, "and its words fit");
            }
            Console.WriteLine($"All {checks} phone checks passed.");
            return 0;
        }
        finally { Directory.Delete(root, recursive: true); }
    }

    private static System.Text.Json.JsonElement Other(OptionDefinition option, System.Text.Json.JsonElement now) => option.Kind switch
    {
        OptionKind.Boolean => OptionValue.From(!now.GetBoolean()),
        OptionKind.Integer => OptionValue.From(now.GetInt32() == option.Minimum ? option.Maximum!.Value : option.Minimum!.Value),
        OptionKind.Choice => OptionValue.From(option.Choices!.FirstOrDefault(choice => choice.Value != now.GetString())?.Value ?? now.GetString()!),
        OptionKind.Key => OptionValue.From("F12"),
        _ => OptionValue.From("something"),
    };

    /// <summary>Texts that lie on each other or leave the window at a side. What a list has scrolled away is looked at too, beside its own neighbours.</summary>
    private static IEnumerable<string> Tangled(Window window)
    {
        var words = new List<(string Text, Visual Block, Visual? List, Rect All, Rect Seen)>();
        foreach (var block in window.GetVisualDescendants().OfType<TextBlock>())
        {
            var text = block.Text ?? block.Inlines?.Text;
            if (!block.IsEffectivelyVisible || string.IsNullOrWhiteSpace(text) || block.TransformToVisual(window) is not { } place) continue;
            if (block.GetSelfAndVisualAncestors().Any(up => up.Opacity < 0.05)) continue;      // the other word of a switch
            var seen = new Rect(0, 0, window.Width, window.Height);
            foreach (var up in block.GetVisualAncestors())
                if (up.ClipToBounds && up.TransformToVisual(window) is { } there) seen = seen.Intersect(new Rect(up.Bounds.Size).TransformToAABB(there));
            var y = block.Padding.Top;
            foreach (var line in block.TextLayout.TextLines)
            {
                var at = new Rect(block.Padding.Left + line.Start, y, line.Width, line.Height).TransformToAABB(place);
                y += line.Height;
                if (at.Width < 1) continue;
                if (at.X < -1 || at.Right > window.Width + 1) yield return $"\"{text}\" leaves the screen";
                words.Add((text, block, block.FindAncestorOfType<ScrollViewer>(), at, at.Intersect(seen)));
            }
        }
        for (var i = 0; i < words.Count; i++)
            for (var k = i + 1; k < words.Count; k++)
            {
                var (a, b) = (words[i], words[k]);
                if (a.Block == b.Block) continue;
                var both = a.List == b.List ? a.All.Intersect(b.All) : a.Seen.Intersect(b.Seen);
                if (both.Width > 1.5 && both.Height > 2.5) yield return $"\"{a.Text}\" on \"{b.Text}\" by {both.Width:0} x {both.Height:0}";
            }
    }

    private static void Pump() { Dispatcher.UIThread.RunJobs(); AvaloniaHeadlessPlatform.ForceRenderTimerTick(); Dispatcher.UIThread.RunJobs(); }
}

/// <summary>The adapter as an app of version 0.5.0 has it.</summary>
internal sealed class Old(GameAdapter game) : IUpdatableGame
{
    public UpdateSource UpdateSource => game.UpdateSource;
    public string CurrentVersion => "0.5.0";
    public string InstallDirectory => ((IUpdatableGame)game).InstallDirectory;
    public string UpdateDataDirectory => game.UpdateDataDirectory;
}
