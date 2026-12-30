using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Companion.Launcher.Core;
using Companion.Launcher.Input;
using Companion.Launcher.RetroAchievements;
using Companion.Launcher.Updates;

// Checks for the launcher, on made-up files in a temporary folder. The game is never started.
var root = Directory.CreateTempSubdirectory("bof3-companion-test-").FullName;
var checks = 0;
void Check(bool condition, string label) { if (!condition) throw new Exception("FAIL: " + label); checks++; }
string Fails(Action action, string label)
{
    try { action(); } catch (Exception error) when (error is InvalidOperationException or SettingsValidationException or InvalidDataException) { checks++; return error.Message; }
    throw new Exception("FAIL: " + label + " was not refused");
}
var running = false;
GameProcess.Pretend = _ => running;
var profile = GameAdapter.Original;
var track = MadeUpDisc.Track("SLUS_004.22");
var toml = MadeUpDisc.GameToml(track);
var trackJapan = MadeUpDisc.Track("SLPS_009.90")[..^2352];
var tomlJapan = MadeUpDisc.GameToml(trackJapan, "SLPS-00990");
var trackFrance = MadeUpDisc.Track("SLES_013.19")[..^4704];
var tomlFrance = MadeUpDisc.GameToml(trackFrance, "SLES-01319");
var trackGermany = MadeUpDisc.Track("SLES_013.20").Concat(new byte[2352]).ToArray();
var tomlGermany = MadeUpDisc.GameToml(trackGermany, "SLES-01320");
var trackBritain = MadeUpDisc.Track("SLES_013.04").Concat(new byte[4704]).ToArray();
var tomlBritain = MadeUpDisc.GameToml(trackBritain, "SLES-01304");
string NewGame(string name)
{
    var folder = Path.Combine(root, name);
    Directory.CreateDirectory(folder);
    foreach (var country in Country.All) File.WriteAllText(Path.Combine(folder, country.ExeName), "not a program");
    return folder;
}
GameAdapter Adapter(string folder, string data = "data", GameOptions? options = null, string? game = null) => new((Path.Combine(root, data), folder), options ?? GameOptions.Load(), game ?? toml, tomlJapan, tomlFrance, tomlGermany, tomlBritain);
JsonElement On(string value) => OptionValue.From(value);

try
{
    // ---- options.json: every row comes from it
    {
        var options = GameOptions.Load();
        using var json = JsonDocument.Parse(GameOptions.Resource("options.json"));
        var listed = json.RootElement.GetProperty("options").EnumerateArray().Where(option => !option.TryGetProperty("controllers", out _)).ToList();
        var adapter = Adapter(NewGame("rows"));
        var pages = json.RootElement.GetProperty("pages").EnumerateArray().ToDictionary(page => page.GetProperty("id").GetString()!, page => page.GetProperty("label").GetString()!);
        foreach (var option in listed)
        {
            var row = adapter.Definition.Options.Single(row => row.Id == option.GetProperty("id").GetString());
            Check(row.Label == option.GetProperty("label").GetString() && row.Section == pages[option.GetProperty("page").GetString()!] && row.Help == option.GetProperty("help").GetString()
                && GameOptions.TextOf(row.DefaultValue) == option.GetProperty("default").GetString(), "row " + row.Id);
        }
        Check(options.All.Count == listed.Count && adapter.Definition.Options.Count == listed.Count + 22, "no other rows than the disc, the folder, the hacks, the packs, the room's password and YAML, and the keys");
        foreach (var preset in adapter.Presets)
            foreach (var (id, value) in preset.Values)
                Check(options.Find(id) is { } entry && OptionValidation.ValidateValue(entry.Row, value) is null, $"preset {preset.Id}: {id} is in options.json with this value");
        Check(adapter.Presets[0].Values.Count == listed.Count - 9 && !adapter.Presets[0].Values.Keys.Any(id => id == "game.map_button" || id.EndsWith("_pad", StringComparison.Ordinal)) && adapter.Presets[1].Values.Count == 5, "two presets, which leave the buttons alone");
        // "Original" means the PlayStation, also where something else is shipped.
        Check(GameAdapter.Waits.All(wait => adapter.Presets[0].Values[wait.Key].GetRawText() == wait.Value.GetRawText() && options.Find(wait.Key)!.Row.DefaultValue.GetRawText() != wait.Value.GetRawText()), "the preset Original gives the PlayStation's waiting back");
        foreach (var (id, value) in adapter.Presets[0].Values)
            if (options.Find(id)!.Row.Choices?.FirstOrDefault(choice => choice.Label.StartsWith("Original", StringComparison.Ordinal)) is { } original)
                Check(GameOptions.TextOf(value) == original.Value, "the preset Original leaves " + id + " as on the PlayStation");
        // Setting everything Enhanced sets leaves none of its rows greyed out.
        var all = options.All.ToDictionary(entry => entry.Id, entry => entry.Row.DefaultValue);
        foreach (var (id, value) in adapter.Presets[1].Values) all[id] = value;
        Check(adapter.Presets[1].Values.Keys.All(id => options.Reason(options.Find(id)!, all) is null), "Enhanced turns on what its options need");
        foreach (var broken in new[] { ("\"page\": \"sound\"", "\"page\": \"nowhere\""), ("\"video.rewind\": [\"true\"]", "\"video.gone\": [\"true\"]"), ("\"store\": \"settings\"", "\"store\": \"cloud\"") })
            Fails(() => GameOptions.Parse(GameOptions.Resource("options.json").Replace(broken.Item1, broken.Item2)), "options.json with " + broken.Item2);
    }

    // ---- settings.toml: typed, complete, and nothing of the player's is lost
    {
        var folder = NewGame("settings");
        var file = Path.Combine(folder, "settings.toml");
        var adapter = Adapter(folder, "settings-data");
        var controller = new LauncherController(adapter);
        Check(controller.Snapshot.Values["video.internal_resolution"].GetString() == "1x" && controller.Snapshot.Values["video.fast_boot"].GetBoolean() && !File.Exists(file), "without a file the rows show options.json's defaults, and reading writes nothing");
        controller.Commit("audio.volume", On("80"));
        var made = File.ReadAllText(file);
        Check(made.StartsWith("settings_format = 2\n\n["), "a new file starts with settings_format = 2: " + made);
        foreach (var line in new[] { "internal_resolution = \"1x\"", "fullscreen = 0", "volume = 80", "scanline_strength = 0.5", "fast_boot = true", "rewind_depth = 100", "vsync = \"on\"", "spu_hq = false" })
            Check(made.Contains("\n" + line + "\n"), "written as the game reads it: " + line);
        Check(!made.Contains("window_width"), "an empty value leaves the key out");
        controller.Commit("video.window_width", On("1280"));
        Check(File.ReadAllText(file).Contains("\nwindow_width = 1280\n"), "a window size is a number");
        controller.Commit("video.window_width", On(""));
        Check(!File.ReadAllText(file).Contains("window_width"), "and goes away again");
        controller.Commit("video.scanline_strength", On("1"));
        Check(File.ReadAllText(file).Contains("\nscanline_strength = 1.0\n"), "a fraction keeps its decimal point");

        const string Mine = "# mine\n[video]\nfullscreen = 0 # window\nwindow_width = 1500\nscanline_strength = 0.50\ninternal_resolution = \"7x\"\nvsync = 1\nfuture = [1, 2]\n\n[audio]\nvolume = 100\n\n[controller]\np1_device = \"pad\"\n\n[secret.table]\nx = 1\n";
        File.WriteAllText(file, Mine);
        controller = new(adapter);
        var values = controller.Snapshot.Values;
        Check(values["video.window_width"].GetString() == "1500" && values["video.scanline_strength"].GetString() == "0.5" && values["video.internal_resolution"].GetString() == "7x" && values["video.vsync"].GetString() == "on",
            "numbers compare as numbers, values outside the list are shown, a value of the wrong type is the default");
        Check(adapter.Definition.Options.Single(option => option.Id == "video.window_width").Choices![^1].Label == "1500 (set in the file)", "the extra value has a label");
        controller.Commit("audio.volume", On("30"));
        var kept = File.ReadAllText(file);
        Check(kept.StartsWith("# mine\nsettings_format = 2\n") || kept.StartsWith("settings_format = 2\n"), "a missing settings_format is added at the top: " + kept);
        foreach (var line in new[] { "# mine", "fullscreen = 0 # window", "window_width = 1500", "scanline_strength = 0.50", "internal_resolution = \"7x\"", "future = [1, 2]", "p1_device = \"pad\"", "[secret.table]", "x = 1", "volume = 30", "vsync = \"on\"", "rewind = false" })
            Check(kept.Split('\n').Contains(line), "kept or filled in: " + line);
        Check(TomlDocument.Parse(kept).Get("", "settings_format") == TomlValue.Of(2), "settings_format is above every section");
        File.WriteAllText(file, kept.Replace("settings_format = 2", "settings_format = 3"));
        controller = new(adapter);
        controller.Commit("audio.volume", On("40"));
        Check(File.ReadAllText(file).Contains("settings_format = 3\n"), "a newer format number stays");

        // A shortcut that was pressed in the game: shown by name, kept, and gone once a choice of the list takes its place.
        {
            var pressing = NewGame("pressed");
            string Toml() => File.ReadAllText(Path.Combine(pressing, "settings.toml"));
            string Ini() => File.ReadAllText(Path.Combine(pressing, "bof3.ini"));
            const string Line = "fast_forward = Button C + L2 | pull 4, joy 17 05000000aabb0000ccdd000000000000";
            File.WriteAllText(Path.Combine(pressing, "settings.toml"), "settings_format = 2\n\n[hotkeys]\nfast_forward_pad = 0\nrewind_pad = 1384\nsave_state_menu_pad = 0\n");
            File.WriteAllText(Path.Combine(pressing, "bof3.ini"), "[shortcuts]\n" + Line + "\n");
            var own = Adapter(pressing, "pressed-data");
            var opened = new LauncherController(own);
            string Shown(string id) => own.Definition.Options.Single(option => option.Id == id).Choices!.Single(choice => choice.Value == opened.Snapshot.Values[id].GetString()).Label;
            Check(Shown("hotkeys.fast_forward_pad") == "Button C + L2 (set in the game)", "a pressed shortcut is shown by its name");
            Check(Shown("hotkeys.save_state_menu_pad") == "Off", "off is off when nothing was pressed");
            Check(Shown("hotkeys.rewind_pad") == "1384 (set in the file)", "a number the list does not have opens too");
            opened.Commit("audio.volume", On("30"));
            Check(Ini().Contains(Line) && Toml().Contains("fast_forward_pad = 0\n") && Toml().Contains("rewind_pad = 1384\n") && Toml().Contains("volume = 30\n"), "both stay when something else is changed: " + Toml());
            opened = new(own);
            Check(Shown("hotkeys.fast_forward_pad").StartsWith("Button C", StringComparison.Ordinal), "and it is there the next time");
            opened.Commit("hotkeys.fast_forward_pad", On("1528"));
            Check(!Ini().Contains("Button C") && Toml().Contains("fast_forward_pad = 1528\n"), "a choice of the list takes its place");
            File.WriteAllText(Path.Combine(pressing, "settings.toml"), Toml().Replace("fast_forward_pad = 1528", "fast_forward_pad = 0"));
            File.WriteAllText(Path.Combine(pressing, "bof3.ini"), Ini() + "\n[shortcuts]\n" + Line + "\n");
            opened = new(own);
            opened.Commit("hotkeys.fast_forward_pad", On("0"));
            Check(!Ini().Contains("Button C") && Shown("hotkeys.fast_forward_pad") == "Off", "so does Off");
        }

        // The game is running
        running = true;
        var before = File.ReadAllText(file);
        Check(Fails(() => controller.Commit("audio.volume", On("50")), "a change while the game runs").Contains("Close the game"), "the refusal says why");
        Check(File.ReadAllText(file) == before, "and nothing was written");
        controller = new(adapter);
        File.WriteAllText(file, "[video]\nrewind = true\n");
        controller = new(adapter);
        controller.Commit(GameAdapter.DiscId, On(Path.Combine(root, "later.cue")));
        Check(File.ReadAllText(file) == "[video]\nrewind = true\n", "choosing a disc works meanwhile and leaves the file alone");
        running = false;

        // A broken file: the game would throw it away, the launcher does not write over it.
        File.WriteAllText(file, "[video]\nrewind = perhaps\n");
        controller = new(adapter);
        Check(Fails(() => controller.Commit("audio.volume", On("50")), "a change to a broken file").Contains("Line 2") && File.ReadAllText(file).Contains("perhaps"), "a broken settings.toml is named and left alone");
        File.Delete(file);

        // Greyed out rows
        controller = new(adapter);
        var available = adapter.CheckOptions(profile, controller.Snapshot.Values);
        Check(available.Options["video.rewind_depth"] == "Turn on \"Rewind\" first." && !available.Options.ContainsKey("video.window_width"), "a row that needs another one says so");
        controller.Commit("video.fullscreen", On("1"));
        Check(adapter.CheckOptions(profile, controller.Snapshot.Values).Options["video.window_width"] == "Only when \"Full screen\" is set to Window.", "and names the choice");
        // Presets
        foreach (var preset in adapter.Presets.Reverse())
        {
            var next = controller.Snapshot.Values.ToDictionary(pair => pair.Key, pair => pair.Value);
            foreach (var (id, value) in preset.Values) next[id] = value;
            adapter.ApplySettings(profile, next, adapter.ReadSettings(profile).Revision);
            var read = adapter.ReadSettings(profile).Values;
            Check(preset.Values.All(pair => read[pair.Key].GetRawText() == pair.Value.GetRawText()), "preset reads back: " + preset.Id);
        }
    }

    // ---- bof3.ini: the game's own options, as soon as options.json has one
    {
        var options = GameOptions.Parse("""
            { "pages": [ { "id": "p", "label": "Extras", "about": "Made up." } ], "options": [
              { "id": "play.speed", "page": "p", "label": "Speed", "kind": "choice", "store": "game", "default": "1", "help": "", "choices": [["1", "Normal"], ["2", "Fast"]] },
              { "id": "play.hint", "page": "p", "label": "Hints", "kind": "bool", "store": "game", "default": "false", "help": "" } ] }
            """);
        var folder = NewGame("own");
        var file = Path.Combine(folder, "bof3.ini");
        File.WriteAllText(file, "# game\n\n[later]\nthing = 5\n\n[play]\nspeed = 2\n");
        var controller = new LauncherController(Adapter(folder, "own-data", options));
        Check(controller.Snapshot.Values["play.speed"].GetString() == "2" && !controller.Snapshot.Values["play.hint"].GetBoolean(), "bof3.ini is read");
        controller.Commit("play.hint", OptionValue.From(true));
        Check(File.ReadAllText(file) == "# game\n\n[later]\nthing = 5\n\n[play]\nspeed = 2\nhint=true\n", "and written, with the keys of a newer game kept: " + File.ReadAllText(file));
        Check(!File.ReadAllText(Path.Combine(folder, "settings.toml")).Contains("speed"), "not into settings.toml");
    }

    // ---- keybinds.ini
    {
        var folder = NewGame("keys");
        var file = Path.Combine(folder, "keybinds.ini");
        var adapter = Adapter(folder, "keys-data");
        var controller = new LauncherController(adapter);
        Check(controller.Snapshot.Values["keys.cross"].GetString() == "X" && controller.Snapshot.Values["keys.select"].GetString() == "Right Shift", "the game's own default keys");
        File.WriteAllText(file, "# keys\n[player1]\nup        = Up\ncross     = K, Mouse1\ncircle    = Mouse2\nl3 = T\n\n[player2]\ncross     = X\n");
        controller = new(adapter);
        var notes = adapter.CheckOptions(profile, controller.Snapshot.Values).Notes;
        Check(controller.Snapshot.Values["keys.cross"].GetString() == "K" && notes["keys.cross"].Contains("Mouse1") && controller.Snapshot.Values["keys.circle"].GetString() == "None" && notes["keys.circle"].Contains("Mouse2"), "what a row cannot show is noted");
        controller.Commit("keys.cross", On("J"));
        var text = File.ReadAllText(file);
        Check(text.Contains("= J, Mouse1") && text.Contains("circle    = Mouse2") && text.Contains("l3 = T") && text.Contains("[player2]\ncross     = X\n"), "only the changed key is written, its second key stays: " + text);
        Check(Fails(() => controller.Commit("keys.up", On(",")), "the comma key").Contains("comma"), "the comma cannot be a key here");
    }

    // ---- the disc
    {
        var folder = NewGame("disc-game");
        var adapter = Adapter(folder, "disc-data");
        var values = adapter.ReadSettings(profile).Values.ToDictionary(pair => pair.Key, pair => pair.Value);
        Readiness With(string path) { values[GameAdapter.DiscId] = On(path); return adapter.CheckReady(profile, values); }
        Check(With("") is { Ready: false } none && none.Choose.Contains(GameAdapter.DiscId), "no disc yet");
        var cue = MadeUpDisc.Write(Path.Combine(root, "disc"), track);
        Check(!With(cue).Ready && adapter.PendingCheck(profile, values) is not null, "a new disc has to be checked");
        await adapter.RunCheckAsync(profile, values, null, default);
        Check(With(cue).Ready && adapter.PendingCheck(profile, values) is null && With(cue).Summary.Contains("disc is right"), "the right disc");
        Check(Adapter(folder, "disc-data").CheckReady(profile, values).Ready, "remembered at the next start");
        With(Path.Combine(root, "disc", "two.bin"));
        var plan = adapter.BuildLaunchPlan(profile, values, false);
        var gameFolder = plan.WorkingDirectory; var writeTest = Path.Combine(gameFolder, GameAdapter.WriteTest);
        Check(!File.Exists(writeTest), "the write test leaves no file");
        Directory.CreateDirectory(writeTest);       // the same answer from Windows as a folder without write access
        try { adapter.BuildLaunchPlan(profile, values, false); Check(false, "no start from a folder the game cannot write in"); }
        catch (InvalidOperationException error) { Check(error.Message.Contains("cannot write") && error.Message.Contains(gameFolder), "a folder without write access is named"); }
        Directory.Delete(writeTest);
        Check(plan.Arguments.SequenceEqual(new[] { "--no-launcher", "--disc", cue, "--data-dir", folder }) && plan.WorkingDirectory == folder && plan.Executable == Path.Combine(folder, GameProcess.ExeName), "picking any .bin starts the game with the cue sheet");
        Check(adapter.CheckOptions(profile, values).Notes[GameAdapter.DiscId].Contains("right"), "the disc row says so too");

        async Task Refused(string name, byte[] bytes, string says)
        {
            var path = MadeUpDisc.Write(Path.Combine(root, "disc-" + name), bytes);
            With(path);
            await adapter.RunCheckAsync(profile, values, null, default);
            var answer = With(path);
            Check(!answer.Ready && answer.Summary.Contains(says) && answer.Choose.Contains(GameAdapter.DiscId), $"{name}: {answer.Summary}");
        }
        var patched = (byte[])track.Clone();
        patched[20 * 2352 + 100] ^= 1;
        await Refused("patched", patched, "patch");
        await Refused("short", track[..^2352], "size");
        await Refused("europe", MadeUpDisc.Track("SLES_111.11"), "a European PlayStation disc, SLES-11111");
        await Refused("japan", MadeUpDisc.Track("SLPS_111.11"), "a Japanese PlayStation disc");
        await Refused("other", MadeUpDisc.Track("SLUS_111.11"), "SLUS-11111");
        await Refused("not", MadeUpDisc.Track("X.EXE", "SOMETHING ELSE"), "not a PlayStation disc");
        File.Delete(Path.Combine(root, "disc-not", "two.bin"));
        Check(With(Path.Combine(root, "disc-not", "disc.cue")).Summary.Contains("two.bin"), "a missing track is named");
        var alone = Path.Combine(root, "alone.bin");
        File.WriteAllBytes(alone, track);
        With(alone);
        await adapter.RunCheckAsync(profile, values, null, default);
        Check(With(alone).Ready && adapter.BuildLaunchPlan(profile, values, false).Arguments[2] is var made && Path.GetExtension(made) == ".cue" && File.ReadAllText(made).Contains($"\"{alone}\""), "a .bin without its cue sheet gets one");
        Directory.CreateDirectory(Path.Combine(root, "renamed"));
        var renamed = Path.Combine(root, "renamed", "Game (Track 1).bin");
        File.WriteAllBytes(renamed, track);
        File.WriteAllText(Path.Combine(root, "renamed", "Game.cue"), "FILE \"Game (Track 1) [SLUS-00422].bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n");
        With(Path.Combine(root, "renamed", "Game.cue"));
        await adapter.RunCheckAsync(profile, values, null, default);
        Check(With(Path.Combine(root, "renamed", "Game.cue")).Ready && File.ReadAllText(adapter.BuildLaunchPlan(profile, values, false).Arguments[2]).Contains($"\"{renamed}\""), "a .cue that names other files is put right");

        // The Japanese disc: its own program, its own saves, and without what only the American game has.
        var japan = MadeUpDisc.Write(Path.Combine(root, "disc-japanese"), trackJapan);
        With(japan);
        await adapter.RunCheckAsync(profile, values, null, default);
        Check(With(japan) is { Ready: true } right && right.Summary.Contains("(Japan)"), "the Japanese disc is right: " + With(japan).Summary);
        Check(adapter.BuildLaunchPlan(profile, values, false) is var plays && plays.Executable == Path.Combine(folder, Country.Japan.ExeName) && plays.Arguments[2] == japan, "it starts the Japanese program");
        var without = adapter.CheckOptions(profile, values);
        Check(new[] { "voice.read", "comfort.descriptions", "definitive.levels", "randomizer.enabled", "archipelago.enabled" }.All(id => without.Options.ContainsKey(id)) && !without.Options.ContainsKey(GameAdapter.PlayId) && !without.Options.ContainsKey("picture.shape"), "what needs the American disc is greyed out");
        Check(NativeConfig.CardPath(folder, 1, Country.Japan) == Path.Combine(folder, "saves", "japan", "card1.mcd") && NativeConfig.CardPath(folder, 1) == Path.Combine(folder, "saves", "card1.mcd"), "each game has its own memory cards");
        File.Delete(Path.Combine(folder, Country.Japan.ExeName));
        Check(Fails(() => adapter.BuildLaunchPlan(profile, values, false), "a missing program").Contains(Country.Japan.ExeName), "a missing Japanese program is named");
        File.WriteAllText(Path.Combine(folder, Country.Japan.ExeName), "not a program");
        // The French disc, as one .bin with the music track behind the data, which is how many copies come: with its cue sheet, and without.
        Check(without.Options["comfort.europe_speed"].Contains("French"), "its speed is only for the French disc");
        var france = Path.Combine(root, "disc-french", "disc.cue");
        Directory.CreateDirectory(Path.GetDirectoryName(france)!);
        var whole = trackFrance.Concat(new byte[2352 * 5]).ToArray();
        var second = trackFrance.Length / 2352;
        File.WriteAllBytes(Path.Combine(root, "disc-french", "disc.bin"), whole);
        File.WriteAllText(france, $"FILE \"disc.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n  TRACK 02 AUDIO\n    PREGAP 00:02:00\n    INDEX 01 00:{second / 75:00}:{second % 75:00}\n");
        var bare = Path.Combine(root, "french.bin");
        File.WriteAllBytes(bare, whole);
        foreach (var (path, what) in new[] { (france, "with a cue sheet"), (bare, "alone") })
        {
            With(path);
            await adapter.RunCheckAsync(profile, values, null, default);
            Check(With(path) is { Ready: true } french && french.Summary.Contains("(France)"), $"the French disc in one file, {what}: " + With(path).Summary);
            Check(adapter.BuildLaunchPlan(profile, values, false).Executable == Path.Combine(folder, Country.France.ExeName), "it starts the French program");
        }
        without = adapter.CheckOptions(profile, values);
        Check(!without.Options.ContainsKey("comfort.europe_speed") && without.Options.ContainsKey("randomizer.enabled"), "the French game has its speed and not the randomizer");
        Check(NativeConfig.CardPath(folder, 1, Country.France) == Path.Combine(folder, "saves", "france", "card1.mcd"), "and its own memory cards");
        // The German disc.
        With(MadeUpDisc.Write(Path.Combine(root, "disc-german"), trackGermany));
        await adapter.RunCheckAsync(profile, values, null, default);
        Check(adapter.CheckReady(profile, values) is { Ready: true } german && german.Summary.Contains("(Germany)"), "the German disc is right: " + adapter.CheckReady(profile, values).Summary);
        Check(adapter.BuildLaunchPlan(profile, values, false).Executable == Path.Combine(folder, Country.Germany.ExeName), "it starts the German program");
        without = adapter.CheckOptions(profile, values);
        Check(!without.Options.ContainsKey("comfort.europe_speed") && without.Options.ContainsKey("randomizer.enabled"), "the German game has its speed and not the randomizer");
        Check(NativeConfig.CardPath(folder, 1, Country.Germany) == Path.Combine(folder, "saves", "germany", "card1.mcd"), "and its own memory cards");
        // The British disc.
        With(MadeUpDisc.Write(Path.Combine(root, "disc-british"), trackBritain));
        await adapter.RunCheckAsync(profile, values, null, default);
        Check(adapter.CheckReady(profile, values) is { Ready: true } british && british.Summary.Contains("(Europe)"), "the British disc is right: " + adapter.CheckReady(profile, values).Summary);
        Check(adapter.BuildLaunchPlan(profile, values, false).Executable == Path.Combine(folder, Country.Britain.ExeName), "it starts the British program");
        without = adapter.CheckOptions(profile, values);
        Check(!without.Options.ContainsKey("comfort.europe_speed") && without.Options.ContainsKey("randomizer.enabled"), "the British game has its speed and not the randomizer");
        Check(NativeConfig.CardPath(folder, 1, Country.Britain) == Path.Combine(folder, "saves", "britain", "card1.mcd"), "and its own memory cards");
        whole[19 * 2352 + 1000] ^= 1;
        await Refused("french-patched", whole, "patch");
        Check(!With(Path.Combine(root, "nothing.cue")).Ready, "a file that is gone");
        var chd = Path.Combine(root, "disc.chd");
        File.WriteAllBytes(chd, MadeUpDisc.Chd(MadeUpDisc.Bytes / 2352));
        Check(With(chd) is { Ready: true } left && left.Summary.Contains("when it starts") && adapter.BuildLaunchPlan(profile, values, false).Arguments[2] == chd, "a CHD is left to the game");
        File.WriteAllBytes(chd, MadeUpDisc.Chd(99));
        Check(!With(chd).Ready, "a CHD of another size");
        Check(MenuSounds.Ensure(root, Path.Combine(root, "disc-right", "disc.cue")) is null && MenuSounds.Ensure(root, null) is null, "no menu sounds without the real disc");
        // The real files can be read.
        _ = new DiscCheck(Country.Tomls(), new FileHashCache(Path.Combine(root, "x.json")));

        foreach (var name in new[] { "BOF3_DISC_JAPAN", "BOF3_DISC_FRANCE", "BOF3_DISC_GERMANY", "BOF3_DISC_BRITAIN" })
        {
            if (Environment.GetEnvironmentVariable(name) is not { Length: > 0 } real) continue;
            var own = new GameAdapter((Path.Combine(root, "real-" + name), folder), GameOptions.Load(), Country.Tomls());
            values[GameAdapter.DiscId] = On(real);
            await own.RunCheckAsync(profile, values, null, default);
            Console.WriteLine($"{name}: {own.CheckReady(profile, values)}");
            Check(own.CheckReady(profile, values).Ready, "the real disc is right: " + name);
            Check(MenuSounds.Ensure(Path.Combine(root, "sounds-" + name), real) is { } heard && File.Exists(heard.Page), "the menu sounds are found on it");
            var starts = own.BuildLaunchPlan(profile, values, false);
            Console.WriteLine($"{starts.Executable} {string.Join(' ', starts.Arguments)}");
            if (Path.GetExtension(starts.Arguments[2]) == ".cue") Console.WriteLine(File.ReadAllText(starts.Arguments[2]));
        }
        // Your own discs, read in place.
        foreach (var name in new[] { "BOF3_DISC", "BOF3_DISC_11" })
            if (Environment.GetEnvironmentVariable(name) is { Length: > 0 } real)
            {
                var own = Adapter(folder, "real-data", game: GameOptions.Resource("game.toml"));
                values[GameAdapter.DiscId] = On(real);
                var first = own.CheckReady(profile, values).Summary;
                var time = System.Diagnostics.Stopwatch.StartNew();
                await own.RunCheckAsync(profile, values, null, default);
                Console.WriteLine($"{name}: {first} -> {time.Elapsed.TotalSeconds:0.0} s -> {own.CheckReady(profile, values)}");
                if (name == "BOF3_DISC") Check(own.CheckReady(profile, values).Ready, "the real disc is right");
                if (name == "BOF3_DISC") Check(MenuSounds.Ensure(Path.Combine(root, "sounds"), real) is { Move: { } move, Page: { } page } && new FileInfo(move).Length > 9000 && new FileInfo(page).Length > 5000, "the menu sounds are found on it");
            }
    }

    // ---- hacks and translations
    {
        var plain = MadeUpDisc.Game();
        var folder = NewGame("hack-game");
        var cue = MadeUpDisc.Write(Path.Combine(root, "hack-disc"), plain);
        var adapter = Adapter(folder, "hack-data", game: MadeUpDisc.GameToml(plain));
        var controller = new LauncherController(adapter);
        controller.Commit(GameAdapter.DiscId, On(cue));
        string Put(string name, byte[] bytes) { var path = Path.Combine(root, name); File.WriteAllBytes(path, bytes); return path; }
        async Task<string> Prepare() { try { await adapter.RunCheckAsync(profile, controller.Snapshot.Values, null, default); return ""; } catch (InvalidDataException error) { return error.Message; } }
        string Now() => controller.Snapshot.Values[GameAdapter.PlayId].GetString()!;
        string Manifest() => File.ReadAllText(Path.Combine(Hacks.PackageFolder(folder, Now()), "manifest.toml"));
        await Prepare();
        Check(Now() == "original" && adapter.CheckReady(profile, controller.Snapshot.Values).Ready && !Directory.Exists(Path.Combine(folder, "mods")), "without a hack nothing is made");
        var state = Path.Combine(folder, "mods", "state.toml");
        Directory.CreateDirectory(Path.GetDirectoryName(state)!);
        const string Before = "format_version = 2\n\n[[feature]]\npackage_id = \"other\"\nid = \"x\"\nenabled = true\n\n[feature.values]\nsize = \"2\"\n\n[quick_mods]\nother = true\n";
        File.WriteAllText(state, Before);

        // The same change as a PPF, an xdelta, in a zip, and as a patched disc that also moved the file: always the same package.
        void Change(byte[] exe) { exe[2100] ^= 0xff; exe[2101] ^= 0xff; }
        void Area(byte[] file) { file[5000] = 1; file[10000] = 2; }
        var changed = MadeUpDisc.Game(0, Change, Area);
        var moved = MadeUpDisc.Game(2, Change, Area);
        controller.Commit(GameAdapter.AddId, On(Put("Trange_Tale v2.ppf", MadeUpDisc.Ppf(plain, changed))));
        Check(controller.Snapshot.Values[GameAdapter.AddId].GetString() == "" && adapter.Definition.Options.Single(row => row.Id == GameAdapter.PlayId).Choices!.Single(choice => choice.Value == Now()).Label == "Trange Tale v2", "an added patch is chosen, by its name");
        Check(adapter.CheckReady(profile, controller.Snapshot.Values) is { Ready: false } wait && wait.Summary.Contains("being prepared") && adapter.PendingCheck(profile, controller.Snapshot.Values) is not null, "it is prepared first");
        await Prepare();
        Check(adapter.PendingCheck(profile, controller.Snapshot.Values) is null && adapter.CheckReady(profile, controller.Snapshot.Values) is { Ready: true } go && go.Summary.Contains("Trange Tale v2"), "then it can be played");
        var first = Manifest();
        var expected = $"offset = {27 * 2352}\n";
        Check(first.Contains(expected) && first.Contains($"offset = {29 * 2352}\n") && first.Split("[[overlay]]").Length == 3 && first.Split("[[patch]]").Length == 2 && first.Contains("address = 0x80096834") && first.Contains(Convert.ToHexString(SHA256.HashData(plain)).ToLowerInvariant()), "two sectors and one piece of the program: " + first);
        Check(!Directory.Exists(Path.Combine(folder, "mods", "making")), "nothing is left behind");
        string Same(string text) => string.Join('\n', text.Split('\n').Where(line => !line.StartsWith("id = \"hack.") && !line.StartsWith("name = ")));
        var id = Now();
        foreach (var (name, bytes) in new[] { ("two.xdelta", MadeUpDisc.Delta(plain, changed)), ("three.xdelta", MadeUpDisc.Delta(plain, moved)),
            ("one file.xdelta", MadeUpDisc.Delta(plain.Concat(new byte[4 * 2352]).ToArray(), changed.Concat(new byte[4 * 2352]).ToArray())) })
        {
            controller.Commit(GameAdapter.AddId, On(Put(name, bytes)));
            Check(await Prepare() == "" && Same(Manifest()) == Same(first), name + " makes the same package");
        }
        var zip = Path.Combine(root, "four.zip");
        using (var archive = ZipFile.Open(zip, ZipArchiveMode.Create))
        {
            using (var note = new StreamWriter(archive.CreateEntry("readme.txt").Open())) note.Write("made up");
            using var patch = archive.CreateEntry("in/Four.ppf").Open();
            patch.Write(MadeUpDisc.Ppf(plain, MadeUpDisc.Game(0, Change)));
        }
        controller.Commit(GameAdapter.AddId, On(zip));
        Check(await Prepare() == "" && Manifest().Contains("name = \"Four\"") && !Manifest().Contains("[[overlay]]"), "a patch inside a zip");
        controller.Commit(GameAdapter.AddId, On(MadeUpDisc.Write(Path.Combine(root, "Patched disc"), moved)));
        Check(await Prepare() == "" && Same(Manifest()) == Same(first), "a disc that is already patched");

        // Going back and forth
        controller.Commit(GameAdapter.PlayId, On(id));
        var settings = Path.Combine(folder, "settings.toml");
        var said = File.ReadAllText(state);
        Check(said.StartsWith(Before.TrimEnd()) && said.Contains($"package_id = \"{id}\"\nid = \"hack\"\nenabled = true") && said.Split("hack.").Length == 3, "only this one is on, other mods stay: " + said);
        Check(File.ReadAllText(settings).Contains("\"saves/hacks/trange-tale-v2-") && NativeConfig.CardPath(folder, 1).Contains("trange-tale-v2-"), "with saves of its own");
        Check(adapter.PendingCheck(profile, controller.Snapshot.Values) is null, "made once");
        File.WriteAllText(state, Before);
        adapter.BuildLaunchPlan(profile, controller.Snapshot.Values, false);
        Check(File.ReadAllText(state) == said, "the choice is checked again before the start");
        var rows = adapter.CheckOptions(profile, controller.Snapshot.Values);
        Check(rows.Options["comfort.descriptions"].Contains("Trange Tale v2") && rows.Notes["definitive.all"].Contains("same things") && !rows.Options.ContainsKey("definitive.all"), "an unknown patch only warns");
        Check(adapter.GameFor(profile, controller.Snapshot.Values) is null && adapter.BlockedReason(profile, controller.Snapshot.Values)!.Contains("Trange Tale v2"), "no achievements with a hack");
        running = true;
        Check(Fails(() => controller.Commit(GameAdapter.PlayId, On("original")), "a change while the game runs").Contains("Close the game"), "not while the game runs");
        running = false;
        controller.Commit(GameAdapter.PlayId, On("original"));
        Check(File.ReadAllText(state) == Before && !File.ReadAllText(settings).Contains("hacks") && NativeConfig.CardPath(folder, 1) == Path.Combine(folder, "saves", "card1.mcd"), "the original game has everything back: " + File.ReadAllText(state));
        Check(adapter.GameFor(profile, controller.Snapshot.Values) is { GameId: 11269 } && adapter.BlockedReason(profile, controller.Snapshot.Values) is null, "achievements with the original game");
        // The randomizer: the seed is free text, the save folder the game sets stays while it is on and goes with it
        controller.Commit("randomizer.enabled", OptionValue.From(true));
        controller.Commit("randomizer.seed", OptionValue.From("  Teepo, was = here  "));
        Check(File.ReadAllLines(Path.Combine(folder, "bof3.ini")).Contains("seed=Teepo, was = here"), "the seed is one line of the game's file: " + File.ReadAllText(Path.Combine(folder, "bof3.ini")));
        Check(new LauncherController(adapter).Snapshot.Values["randomizer.seed"].GetString() == "Teepo, was = here", "and is read again");
        Check(adapter.GameFor(profile, controller.Snapshot.Values) is null && adapter.BlockedReason(profile, controller.Snapshot.Values)!.Contains("randomizer"), "no achievements with the randomizer");
        File.WriteAllText(settings, File.ReadAllText(settings).Replace("[memcard]", "[memcard]\ndir = \"saves/rando/ABCD1234\""));
        controller = new(adapter);
        controller.Commit("randomizer.shops", OptionValue.From(true));
        Check(File.ReadAllText(settings).Contains("\"saves/rando/ABCD1234\"") && NativeConfig.CardPath(folder, 1).Contains("ABCD1234"), "the seed's own saves stay while it is played");
        controller.Commit("randomizer.enabled", OptionValue.From(false));
        Check(!File.ReadAllText(settings).Contains("rando") && NativeConfig.CardPath(folder, 1) == Path.Combine(folder, "saves", "card1.mcd"), "and the ordinary ones are back after it: " + File.ReadAllText(settings));
        controller.Commit("cheats.ap", OptionValue.From("full"));
        Check(adapter.CheckOptions(profile, controller.Snapshot.Values).Notes.TryGetValue("retroachievements.enabled", out var rests) && rests.Contains("Cheats"), "says that achievements rest with cheats");
        controller.Commit("cheats.ap", OptionValue.From("off"));
        Check(!adapter.CheckOptions(profile, controller.Snapshot.Values).Notes.ContainsKey("retroachievements.enabled"), "and not without them");
        adapter.CredentialStore(profile).Save(new("Tester", "made-up"));
        Check(File.ReadAllLines(Path.Combine(folder, "retroachievements.token")) is ["Tester", "made-up", ..], "the sign-in is left where the game reads it");
        adapter.CredentialStore(profile).Clear();
        Check(!File.Exists(Path.Combine(folder, "retroachievements.token")), "and taken away again");
        File.WriteAllText(settings, "settings_format = 2\n[memcard]\ndir = \"D:/my cards\"\n");
        controller = new(adapter);
        controller.Commit(GameAdapter.PlayId, On(id));
        Check(File.ReadAllText(settings).Contains("\"D:/my cards/hacks/trange-tale-v2-"), "a card folder of the player's own is the base");
        controller.Commit(GameAdapter.PlayId, On("original"));
        Check(File.ReadAllText(settings).Contains("\"D:/my cards\""), "and comes back");

        // Another start of the launcher, another copy of the game: the patch is kept, the download is not needed.
        File.Delete(Path.Combine(root, "Trange_Tale v2.ppf"));
        var second = NewGame("hack-game-2");
        adapter = Adapter(second, "hack-data", game: MadeUpDisc.GameToml(plain));
        controller = new(adapter);
        controller.Commit(GameAdapter.FolderId, On(second));
        controller.Commit(GameAdapter.PlayId, On(id));
        Check(await Prepare() == "" && Hacks.Made(second, id), "made again for a new copy of the game");
        var context = new LauncherToolContext(profile, controller.Snapshot.Values, null, null, default);
        Check((await adapter.Tools.Single(tool => tool.Id == "hack.remove").RunForResultAsync(context))!.Succeeded, "it can be removed");
        controller = new(adapter);
        Check(Now() == "original" && !Hacks.Made(second, id) && adapter.Definition.Options.Single(row => row.Id == GameAdapter.PlayId).Choices!.All(choice => choice.Value != id), "and is gone everywhere");

        // What cannot work is said in words, and nothing changes.
        string Refuse(string name, byte[] bytes) => Fails(() => controller.Commit(GameAdapter.AddId, On(Put(name, bytes))), name);
        Check(Refuse("notes.txt", "just words"u8.ToArray()).Contains("not a patch"), "not a patch");
        Check(Refuse("packed.rar", "Rar!...."u8.ToArray()).Contains(".rar"), "a .rar");
        Check(Fails(() => controller.Commit(GameAdapter.AddId, On(MadeUpDisc.Write(Path.Combine(root, "eu-disc"), MadeUpDisc.Track("SLES_111.11")))), "a European disc").Contains("the game can play"), "a disc of another game");
        Check(Now() == "original", "nothing was chosen");
        async Task Bad(string name, byte[] bytes, string says)
        {
            controller.Commit(GameAdapter.AddId, On(Put(name, bytes)));
            var why = await Prepare();
            var ready = adapter.CheckReady(profile, controller.Snapshot.Values);
            Check(why.Contains(says) && !ready.Ready && ready.Summary.Contains(says) && !Hacks.Made(second, Now()) && !Directory.Exists(Path.Combine(second, "mods", "making")), $"{name}: {why}");
        }
        await Bad("other.xdelta", MadeUpDisc.Delta(MadeUpDisc.Game(0, null, file => Array.Fill(file, (byte)9)), MadeUpDisc.Game(0, Change, file => Array.Fill(file, (byte)9))), "another version of the disc");
        await Bad("nothing.xdelta", MadeUpDisc.Delta(plain, plain), "changes nothing");
        var broken = MadeUpDisc.Delta(plain, changed);
        await Bad("cut.xdelta", broken[..(broken.Length / 2)], "damaged");
        // A patch belongs to one disc: made for the British one it plays there, with saves of its own, and the American disc plays the original game.
        {
            var third = NewGame("hack-game-3");
            byte[] British(int shift = 0, Action<byte[]>? exe = null, Action<byte[]>? file = null) => MadeUpDisc.Game(shift, exe, file, "SLES_013.04");
            var uk = British();
            var both = new GameAdapter((Path.Combine(root, "hack-data-3"), third), GameOptions.Load(), MadeUpDisc.GameToml(plain), tomlJapan, tomlFrance, tomlGermany, MadeUpDisc.GameToml(uk, "SLES-01304"));
            var window = new LauncherController(both);
            var ukCue = MadeUpDisc.Write(Path.Combine(root, "hack-disc-uk"), uk);
            async Task<string> Make() { try { await both.RunCheckAsync(profile, window.Snapshot.Values, null, default); return ""; } catch (InvalidDataException error) { return error.Message; } }
            window.Commit(GameAdapter.DiscId, On(ukCue));
            await Make();
            window.Commit(GameAdapter.AddId, On(Put("spanish.xdelta", MadeUpDisc.Delta(uk, British(0, Change, Area)))));
            var why = await Make();
            var spanish = window.Snapshot.Values[GameAdapter.PlayId].GetString()!;
            Check(why == "" && Hacks.MadeFor(third, spanish) == "SLES-01304" && both.CheckReady(profile, window.Snapshot.Values) is { Ready: true } ok && ok.Summary.Contains("spanish"), $"a patch for the British disc: {why} " + both.CheckReady(profile, window.Snapshot.Values).Summary);
            Check(File.ReadAllText(Path.Combine(Hacks.PackageFolder(third, spanish), "manifest.toml")).Contains($"disc_sha256 = \"{Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(uk)).ToLowerInvariant()}\""), "for exactly this copy of it");
            Check(both.BuildLaunchPlan(profile, window.Snapshot.Values, false).Executable == Path.Combine(third, Country.Britain.ExeName) && File.ReadAllText(Path.Combine(third, "mods", "state.toml")).Contains(spanish), "the British program plays it");
            Check(NativeConfig.CardPath(third, 1, Country.Britain, hack: true) is var card && card.Contains(Path.Combine("saves", "hacks", "spanish-")) && card.EndsWith(Path.Combine("britain", "card1.mcd")), "with saves of its own: " + card);
            window.Commit(GameAdapter.DiscId, On(cue));
            await Make();
            Check(both.CheckReady(profile, window.Snapshot.Values) is { Ready: true } plainly && !plainly.Summary.Contains("spanish") && !File.ReadAllText(Path.Combine(third, "mods", "state.toml")).Contains(spanish), "with the American disc the original game is played");
            Check(both.CheckOptions(profile, window.Snapshot.Values).Notes[GameAdapter.PlayId].Contains("another disc"), "and the page says why");
            window.Commit(GameAdapter.DiscId, On(ukCue));
            Check(both.CheckReady(profile, window.Snapshot.Values).Summary.Contains("spanish") && File.ReadAllText(Path.Combine(third, "mods", "state.toml")).Contains(spanish), "back with the British disc it is there again");
        }
        var chd = Path.Combine(root, "hack.chd");
        File.WriteAllBytes(chd, MadeUpDisc.Chd(plain.Length / 2352));
        controller.Commit(GameAdapter.DiscId, On(chd));
        Check(adapter.CheckReady(profile, controller.Snapshot.Values).Summary.Contains("CHD"), "a CHD cannot be used for this");
    }

    // ---- Archipelago
    {
        var folder = NewGame("ap");
        var adapter = Adapter(folder, "ap-data");
        var controller = new LauncherController(adapter);
        string Settings() => File.ReadAllText(Path.Combine(folder, "settings.toml"));
        var key = Path.Combine(folder, NativeConfig.RoomFile);
        controller.Commit("archipelago.enabled", OptionValue.From(true));
        controller.Commit("archipelago.server", OptionValue.From(" localhost:38282 "));
        controller.Commit(GameAdapter.PasswordId, OptionValue.From("launcher-test-pw"));
        Check(File.ReadAllText(Path.Combine(folder, "bof3.ini")).Contains("server=localhost:38282") && !Directory.EnumerateFiles(folder, "*", SearchOption.AllDirectories).Any(file => File.ReadAllText(file).Contains("launcher-test-pw"))
            && NativeConfig.StoredPassword(folder) == "launcher-test-pw", "the server in bof3.ini, the password only encrypted");
        var again = new LauncherController(adapter);
        Check(again.Snapshot.Values[GameAdapter.PasswordId].GetString() == GameAdapter.PasswordStored && GameAdapter.TestPassword(again.Snapshot.Values, folder) == "launcher-test-pw", "the password is never shown again, and still tried by the test");
        var before = File.ReadAllText(key);
        again.Commit("archipelago.deathlink", OptionValue.From(true));
        again.Commit(ArchipelagoTools.StoryItemsId, OptionValue.From("vanilla"));
        again = new LauncherController(adapter);
        Check(File.ReadAllText(key) == before && again.Snapshot.Values[ArchipelagoTools.StoryItemsId].GetString() == "vanilla" && !File.ReadAllText(Path.Combine(folder, "bof3.ini")).Contains("story_items"), "other rows leave it alone; the YAML's own rows stay in the launcher");
        Check(adapter.GameFor(GameAdapter.Original, again.Snapshot.Values) is null && adapter.BlockedReason(GameAdapter.Original, again.Snapshot.Values)!.Contains("Archipelago"), "no achievements in a room");
        File.WriteAllText(Path.Combine(folder, "settings.toml"), Settings() + "\n[memcard]\ndir = \"saves/ap/0123abcd-Ryu\"\n");
        again = new LauncherController(adapter);
        again.Commit("archipelago.slot", OptionValue.From("Ryu"));
        Check(Settings().Contains("saves/ap/0123abcd-Ryu"), "the room's own saves stay while it is played");
        again.Commit("archipelago.enabled", OptionValue.From(false));
        Check(!Settings().Contains("saves/ap"), "and the ordinary ones are back after it");
        again.Commit(GameAdapter.PasswordId, OptionValue.From(""));
        Check(NativeConfig.StoredPassword(folder) == "", "clearing the row removes the password");

        var yaml = new Dictionary<string, JsonElement> { ["archipelago.slot"] = OptionValue.From(" Ryu's 1 "), ["archipelago.deathlink"] = OptionValue.From(true), [ArchipelagoTools.ProgressionId] = OptionValue.From(false) };
        Check(GameAdapter.YamlFor(yaml).EndsWith("name: 'Ryu''s 1'\ndescription: Breath of Fire III player options saved by Breath of Fire III Companion\ngame: Breath of Fire III\nrequires:\n"
            + "  version: 0.6.8 # Version of Archipelago required for this yaml to work as expected.\n\nBreath of Fire III:\n  story_items: shuffled\n  progression_in_world: 'false'\n  death_link: 'true'\n"), "player YAML: " + GameAdapter.YamlFor(yaml));
        Check(new[] { "", new string('a', 17), "Ryu{number}", "Who?", "Archipelago" }.All(name => ArchipelagoTools.SlotProblem(name) is not null) && ArchipelagoTools.SlotProblem(new string('a', 16)) is null, "slot names Archipelago would change are refused");
        Check(ArchipelagoTools.YamlFileName("Ryu: A/B") == "Ryu AB.yaml" && ArchipelagoTools.YamlFileName("??") == "player.yaml", "a file name every system takes");

        // Installing the world (made-up folders only)
        var home = Path.Combine(root, "ap-home");
        Directory.CreateDirectory(home);
        Check(ArchipelagoTools.Find(new[] { null, "", Path.Combine(root, "missing"), home }) is null, "no Archipelago in a folder without its files");
        File.WriteAllBytes(Path.Combine(home, OperatingSystem.IsWindows() ? "ArchipelagoLauncher.exe" : "ArchipelagoLauncher"), Array.Empty<byte>());
        Check(ArchipelagoTools.Find(new[] { root, home + Path.DirectorySeparatorChar }) == home, "Archipelago is found by its launcher");
        Check(!ArchipelagoTools.InstallWorld(folder, home).Ok, "a game folder without the world says so");
        void MakeWorld(string version)
        {
            var world = ArchipelagoTools.WorldSource(folder);
            Directory.CreateDirectory(Path.GetDirectoryName(world)!);
            File.Delete(world);
            using var archive = System.IO.Compression.ZipFile.Open(world, System.IO.Compression.ZipArchiveMode.Create);
            using var writer = new StreamWriter(archive.CreateEntry("bof3/archipelago.json").Open());
            writer.Write("{\"world_version\": \"" + version + "\"}");
        }
        MakeWorld("0.1.0");
        var installed = ArchipelagoTools.InstallWorld(folder, home);
        var target = Path.Combine(home, "custom_worlds", ArchipelagoTools.WorldFile);
        Check(installed.Ok && File.ReadAllBytes(target).SequenceEqual(File.ReadAllBytes(ArchipelagoTools.WorldSource(folder))) && installed.Message.Contains("0.1.0 is installed"), "the world is copied into Archipelago");
        Check(ArchipelagoTools.InstallWorld(folder, home).Message.Contains("already installed"), "the same world again changes nothing");
        MakeWorld("0.2.0");
        Directory.CreateDirectory(Path.Combine(home, "worlds", "bof3"));
        installed = ArchipelagoTools.InstallWorld(folder, home);
        Check(installed.Ok && installed.Message.Contains("replaced version 0.1.0") && installed.Message.Contains("Warning:"), "an older one is replaced, an unpacked one warned about");

        // Test connection
        Check(ArchipelagoTools.ServerUris("archipelago.gg").Select(uri => uri.ToString()).SequenceEqual(new[] { "wss://archipelago.gg:38281/", "ws://archipelago.gg:38281/" })
            && ArchipelagoTools.ServerUris("ws://localhost:1234").Single().ToString() == "ws://localhost:1234/" && ArchipelagoTools.ServerUris(" archipelago.gg:50000 ")[0].Port == 50000, "server addresses as the game tries them");
        var silent = new System.Net.Sockets.TcpListener(System.Net.IPAddress.Loopback, 0);   // accepts, never answers
        silent.Start();
        var port = ((System.Net.IPEndPoint)silent.LocalEndpoint).Port;
        var mute = await ArchipelagoTools.TestConnectionAsync("ws://127.0.0.1:" + port, "Ryu", "", TimeSpan.FromSeconds(1), CancellationToken.None);
        silent.Stop();
        Check(!mute.Ok && mute.Message.Contains("did not answer within 1 seconds"), "a server that never answers: " + mute.Message);
        // With a room running (python tools/test/ap/room.py --port 38291 --dir FOLDER --password kipw) and BOF3_AP_ROOM=127.0.0.1:38291
        if (Environment.GetEnvironmentVariable("BOF3_AP_ROOM") is { Length: > 0 } room)
        {
            Task<ArchipelagoTools.Outcome> Try(string slot, string password) => ArchipelagoTools.TestConnectionAsync(room, slot, password, TimeSpan.FromSeconds(8), CancellationToken.None);
            var (right, wrong, nobody, other) = (await Try("Ryu", "kipw"), await Try("Ryu", "no"), await Try("Nobody", "kipw"), await Try("Pal", "kipw"));
            Console.WriteLine($"{right.Message}\n{wrong.Message}\n{nobody.Message}\n{other.Message}");
            Check(right.Ok && !wrong.Ok && !nobody.Ok && !other.Ok && new[] { right, wrong, nobody, other }.Select(o => o.Message).Distinct().Count() == 4, "a real room answers each case");
        }
        var closed = await ArchipelagoTools.TestConnectionAsync("ws://127.0.0.1:" + port, "Ryu", "", TimeSpan.FromSeconds(5), CancellationToken.None);
        Check(!closed.Ok && closed.Message.StartsWith("Could not reach a room at 127.0.0.1:" + port), "a closed one: " + closed.Message);
        Check((await ArchipelagoTools.TestConnectionAsync("https://archipelago.gg/room/abc", "Ryu", "", TimeSpan.FromSeconds(5), CancellationToken.None)).Message.Contains("not a web page"), "a pasted link is explained, not tried");
        // A room on this computer (tools/test/ap/room.py): BOF3_AP_SERVER=host:port, BOF3_AP_SLOT, BOF3_AP_PASSWORD.
        if (Environment.GetEnvironmentVariable("BOF3_AP_SERVER") is { Length: > 0 } server)
        {
            var (slot, password) = (Environment.GetEnvironmentVariable("BOF3_AP_SLOT") ?? "", Environment.GetEnvironmentVariable("BOF3_AP_PASSWORD") ?? "");
            Task<ArchipelagoTools.Outcome> Try(string name, string word) => ArchipelagoTools.TestConnectionAsync(server, name, word, ArchipelagoTools.ConnectTimeout, CancellationToken.None);
            var (good, slotless, wrong) = (await Try(slot, password), await Try("Nobody", password), await Try(slot, password + "x"));
            Check(good.Ok && good.Message.Contains("(Breath of Fire III)"), "a room: " + good.Message);
            Check(!slotless.Ok && slotless.Message.Contains("no player named") && !wrong.Ok && wrong.Message.Contains("password is wrong"), "a room refuses in plain words: " + slotless.Message + wrong.Message);
        }
    }

    // ---- controllers: input.ini and the deadzone in settings.toml
    {
        var folder = NewGame("pads");
        var file = Path.Combine(folder, "input.ini");
        File.WriteAllText(file, "; mine\n[controller]\nenabled = true\ndeadzone = 3277\n\n[mapping]\ncross = b\ncircle = a\nr3 = rightstick\n\n[mapping.0300other]\ncross = y\n");
        File.WriteAllText(Path.Combine(folder, "settings.toml"), "settings_format = 2\n\n[controller]\np1_deadzone = 6553\n");
        var adapter = Adapter(folder, "pads-data");
        var pads = adapter.ImportExisting(profile)!;
        Check(pads.DefaultProfile.BindingsFor("psx.cross").Single().Control == PhysicalControl.East && pads.DefaultProfile.LeftStick.InnerDeadzone == 0.2, "starts from what the game does now");
        Check(adapter.InputActions.Count == 18 && adapter.InputActions.All(action => !action.Id.Contains("rs_") && !action.Id.EndsWith("3")), "only buttons the game reads");
        pads.DefaultProfile.Bindings["psx.cross"] = new() { new PadBinding(PhysicalControl.West).ToString() };
        pads.Profiles[0] = pads.DefaultProfile with { LeftStick = pads.DefaultProfile.LeftStick with { InnerDeadzone = 0.3 } };
        pads.Profiles.Add(pads.DefaultProfile with { Id = "own", DeviceKey = "1234:5678", DeviceGuid = "0300AA", Bindings = new(pads.DefaultProfile.Bindings) { ["psx.circle"] = new() } });
        adapter.ExportToRuntime(profile, pads);
        var text = File.ReadAllText(file);
        var ini = IniDocument.Parse(text);
        Check(text.StartsWith("; mine\n") && ini.Get("mapping", "cross") == "x" && ini.Get("mapping", "circle") == "a" && ini.Get("mapping", "r3") == "rightstick" && ini.Get("mapping.0300aa", "circle") == "none" && ini.Get("mapping.0300other", "cross") == "y", "input.ini: " + text);
        Check(File.ReadAllText(Path.Combine(folder, "settings.toml")).Contains("p1_deadzone = 9830\n") && ini.Get("controller", "deadzone") == "9830", "the deadzone is in both files");
        var padStore = new ControllerConfigurationStore(adapter.ControllerConfigurationPath(profile));
        padStore.Write(pads, padStore.Read().Revision);
        pads.Profiles.RemoveAt(1);
        adapter.ExportToRuntime(profile, pads);
        Check(!File.ReadAllText(file).Contains("0300aa") && File.ReadAllText(file).Contains("[mapping.0300other]"), "a controller's own map goes away with its profile; others stay");
        running = true;
        Fails(() => adapter.ExportToRuntime(profile, pads), "changing buttons while the game runs");
        running = false;
    }

    // ---- the deadzone: settings.toml, then game.toml, as the game has it; and controllers.json follows
    {
        var folder = NewGame("deadzone");
        string settings = Path.Combine(folder, "settings.toml"), title = Path.Combine(folder, "game.toml");
        double Now() => NativeConfig.Deadzone(folder);
        File.WriteAllText(Path.Combine(folder, "input.ini"), "[controller]\ndeadzone = 16384\n");
        Check(Now() == 0.1, "without a word in settings.toml and game.toml it is the toolkit's 10%, whatever input.ini says");
        File.WriteAllText(title, GameOptions.Resource("game.toml"));
        Check(Now() == 0.24, "game.toml brings 24%");
        using (var json = JsonDocument.Parse(GameOptions.Resource("options.json")))
        {
            var row = json.RootElement.GetProperty("options").EnumerateArray().Single(option => option.GetProperty("id").GetString() == "controller.p1_deadzone");
            Check(GameOptions.Resource("game.toml").Contains($"\ndeadzone = {row.GetProperty("default").GetString()}"), "options.json and game.toml have the same default");
        }
        foreach (var (text, wanted) in new[] { ("deadzone = 9830", 0.3), ("p1_deadzone = 6554\ndeadzone = 9830", 0.2), ("p1_deadzone = 40000", 0.24), ("p1_deadzone = \"6554\"", 0.24), ("p1_deadzone = 3277", 0.1), ("p1_deadzone = 0", 0) })
        {
            File.WriteAllText(settings, "settings_format = 2\n\n[controller]\n" + text + "\n");
            Check(Now() == wanted, $"{text}: {Now()}");
        }
        File.Delete(settings);

        // A player of 0.1.2 who once changed a button: controllers.json has the old 10%, settings.toml nothing.
        var adapter = Adapter(folder, "deadzone-data");
        var store = new ControllerConfigurationStore(adapter.ControllerConfigurationPath(profile));
        var old = ControllerConfiguration.CreateDefault(adapter.InputActions);
        old.Profiles.Add(old.DefaultProfile with { Id = "own", DeviceKey = "1234:5678", DeviceGuid = "0300AA" });
        old.DefaultProfile.Bindings["psx.cross"] = new() { new PadBinding(PhysicalControl.West).ToString() };
        store.Write(old, store.Read().Revision);
        var controller = new LauncherController(adapter);
        var page = new ControllerSession(adapter, profile, null);
        controller.AddExtension(page);
        Check(page.Draft.Profiles.Count == 2 && page.Draft.Profiles.All(pad => pad.LeftStick.InnerDeadzone == 0.24 && pad.RightStick.InnerDeadzone == 0.24) && page.Draft.DefaultProfile.BindingsFor("psx.cross").Single().Control == PhysicalControl.West, "the old default gives way, the buttons stay");
        page.ClearBinding("psx.l2", 0);
        controller.CommitExtensions();
        controller.Commit("audio.volume", On("80"));
        Check(!File.ReadAllText(settings).Contains("deadzone") && Now() == 0.24, "changing a button or a setting writes no deadzone nobody chose");
        page.SetLeftStick(page.Profile.LeftStick with { InnerDeadzone = 0.1 });
        controller.CommitExtensions();
        controller.Reload();
        Check(File.ReadAllText(settings).Contains("p1_deadzone = 3277\n") && Now() == 0.1 && page.Draft.DefaultProfile.LeftStick.InnerDeadzone == 0.1, "10% chosen by the player stays");
        // The game's menu writes both names (the toolkit's writer).
        File.WriteAllText(settings, File.ReadAllText(settings).Replace("p1_deadzone = 3277\n", "p1_deadzone = 13107\ndeadzone  = 13107\n"));
        controller.Reload();
        Check(page.Draft.Profiles.All(pad => pad.LeftStick.InnerDeadzone == 0.4), "a choice in the game's menu is on the page");
        page.RestoreBinding("psx.l2");
        controller.CommitExtensions();
        Check(File.ReadAllText(settings).Contains("p1_deadzone = 13107\n") && Now() == 0.4, "and saving a button keeps it");
    }

    // ---- picture and music packs
    {
        var folder = NewGame("packs");
        var adapter = Adapter(folder, "packs-data");
        var controller = new LauncherController(adapter);
        string Zip(string name, params string[] files)
        {
            var path = Path.Combine(root, name);
            using var zip = ZipFile.Open(path, ZipArchiveMode.Create);
            foreach (var file in files) using (var to = new StreamWriter(zip.CreateEntry(file).Open())) to.Write("made up " + file);
            return path;
        }
        IEnumerable<string> Choices(string id) => adapter.Definition.Options.Single(row => row.Id == id).Choices!.Select(choice => choice.Value);
        string Now(string id) => controller.Snapshot.Values[id].GetString()!;
        string Add(string path) { controller.Commit(GameAdapter.PackId, On(path)); return Now(GameAdapter.PackId); }

        Check(Choices("packs.music").SequenceEqual(new[] { "off" }), "no packs at first");
        Check(Add(Zip("songs.zip", "Piano/109 Battle.ogg", "Piano/town-1.pcm", "Piano/cover.png", "Piano/readme.txt", "Piano/setup.exe")) == "" && Now("packs.music") == "Piano" && Now("packs.pictures") == "off", "a music pack is found out and chosen");
        Check(Directory.GetFiles(Path.Combine(folder, "music", "Piano")).Select(Path.GetFileName).Order().SequenceEqual(new[] { "109 Battle.ogg", "readme.txt", "town-1.pcm" }), "only music and texts are unpacked");
        Check(File.ReadAllText(Path.Combine(folder, "bof3.ini")).Contains("Piano"), "the game is told");
        Add(Zip("Bright.zip", "a.png", "deep/b.png"));
        Check(Now("packs.pictures") == "Bright" && File.Exists(Path.Combine(folder, "pictures", "Bright", "replacements", "a.png")) && File.Exists(Path.Combine(folder, "pictures", "Bright", "replacements", "deep", "b.png")), "loose pictures go where the game looks");
        Add(Zip("x.zip", "Sharp/replacements/one.png", "Sharp/dumps/two.png", "Sharp/readme.txt"));
        Check(Now("packs.pictures") == "Sharp" && File.Exists(Path.Combine(folder, "pictures", "Sharp", "replacements", "one.png")) && !Directory.Exists(Path.Combine(folder, "pictures", "Sharp", "dumps")), "a finished pack keeps its shape");
        Add(Zip("y.zip", "Sharp/replacements/one.png"));
        Check(Now("packs.pictures") == "Sharp (2)" && File.Exists(Path.Combine(folder, "pictures", "Sharp", "replacements", "one.png")), "never over another pack");
        Add(Zip("z.zip", "SLUS-00422-texture-replacements/Hashes.ini", "SLUS-00422-texture-replacements/p/1.png"));
        Check(File.Exists(Path.Combine(folder, "pictures", "SLUS-00422-texture-replacements", "p", "1.png")), "a pack of another emulator stays as it is");
        Fails(() => Add(Zip("bad.zip", "a/../../../out.ogg", "a/1.ogg")), "a file that wants out of its folder");
        Check(!File.Exists(Path.Combine(root, "out.ogg")) && !Directory.EnumerateDirectories(Path.Combine(folder, "music"), ".new-*").Any(), "nothing is left of it");
        Fails(() => Add(Zip("none.zip", "readme.txt")), "a file without a pack");
        running = true;
        Fails(() => Add(Zip("late.zip", "1.ogg")), "adding a pack while the game runs");
        running = false;
        Directory.Delete(Path.Combine(folder, "music", "Piano"), recursive: true);
        controller = new LauncherController(adapter);
        Check(Now("packs.music") == "off" && Choices("packs.music").SequenceEqual(new[] { "off" }), "a deleted pack is the game's own music again");
        var opened = "";
        GameAdapter.OpenFolder = path => opened = path;
        Check((await adapter.Tools.Single(tool => tool.Id == "packs.open").RunForResultAsync(new LauncherToolContext(profile, controller.Snapshot.Values, null, null, default)))!.Succeeded && opened == folder, "the folder is opened");

        // ---- HD pictures: names, files and the ways it can be refused; the pictures themselves need a real disc
        Check(Xxh3.Name(Enumerable.Range(0, 32).Select(i => (byte)i).ToArray()) == "3523581fe96e4c05" && Xxh3.Name(Enumerable.Range(0, 64).Select(i => (byte)i).ToArray()) == "6187eb9089b0ed55" && Xxh3.Name(new byte[200]) == "8f8c9188233578c2", "short names are those of the toolkit");
        Check(new[] { (512, "f6fe51471f2fa1ec"), (2048, "848d24cc268f7498"), (20001, "504f3236f8b57263") }.All(each => Xxh3.Name(Enumerable.Range(0, each.Item1).Select(i => (byte)(i * 7)).ToArray()) == each.Item2), "long ones too");
        var dots = Enumerable.Range(0, 7 * 5 * 3).Select(i => (byte)(i * 41)).ToArray();
        var back = Png.Read(Png.Write(dots, 7, 5, 3));
        Check(back.Width == 7 && back.Height == 5 && back.Pixels.SequenceEqual(dots), "a picture comes back as it was written");
        var flat = new HdJob(Enumerable.Range(0, 6 * 6 * 4).Select(i => (byte)(i % 4 == 3 ? 255 : 90)).ToArray(), 6, 6, _ => { });
        var ready = HdArt.Prepare(flat);
        Check(ready is { Width: 8, Height: 8 } && HdArt.Keep(flat, new byte[32 * 32 * 3], ready.Rgb, 8, 8) is { Length: 24 * 24 * 3 } kept && kept.All(value => Math.Abs(value - 90) <= 1), "the upscaler cannot change a colour");
        async Task<LauncherToolResult> Hd(string id) => (await adapter.Tools.Single(tool => tool.Id == id).RunForResultAsync(new LauncherToolContext(profile, controller.Snapshot.Values, null, null, default)))!;
        Check((await Hd("hd.make")).Message.Contains("\"hd\" is missing") && (await Hd("hd.remove")).Message == "There are no HD pictures.", "no upscaler and no pictures");
        Directory.CreateDirectory(Path.Combine(folder, "hd"));
        File.WriteAllText(Path.Combine(folder, "hd", "realesrgan-ncnn-vulkan.exe"), "not a program");
        Check(!(await Hd("hd.make")).Succeeded && !Directory.Exists(Path.Combine(folder, "hd-pictures")), "without a disc nothing is begun");
        // The room is measured where the pictures go, not at the root of the path: on SteamOS that is another partition, and full.
        var asked = new List<string>();
        long? room = (4L << 30) - 1;
        var roomy = new GameAdapter((Path.Combine(root, "packs-data"), folder), GameOptions.Load(), toml, tomlJapan, tomlFrance, tomlGermany, tomlBritain) { FreeRoom = where => { asked.Add(where); return room; } };
        var rightDisc = MadeUpDisc.Write(Path.Combine(root, "hd-disc"), track);
        var values = new Dictionary<string, JsonElement>(controller.Snapshot.Values) { [GameAdapter.DiscId] = OptionValue.From(rightDisc) };
        await roomy.RunCheckAsync(profile, values, null, default);
        async Task<string> Asked()
        {
            try { return (await roomy.Tools.Single(tool => tool.Id == "hd.make").RunForResultAsync(new LauncherToolContext(profile, values, null, null, default)))!.Message; }
            catch (Exception error) { return error.GetType().Name + ": " + error.Message; }
            finally { if (Directory.Exists(Path.Combine(folder, "hd-pictures"))) Directory.Delete(Path.Combine(folder, "hd-pictures"), true); }
        }
        var refused = await Asked();
        Check(refused.Contains("not enough room") && asked.SequenceEqual(new[] { Path.Combine(folder, "hd-pictures") }), "too little room for the HD pictures, asked for at their own folder: " + refused);
        foreach (var enough in new long?[] { 4L << 30, null })
        {
            room = enough;
            var said = await Asked();
            Check(!said.Contains("not enough room"), "enough room, or a drive that cannot say: it goes on: " + said);
        }
        Check(DriveRoom.Free(folder) > 0 && DriveRoom.Free(Path.Combine(folder, "not", "there", "yet")) > 0, "the room for a folder that is not there yet");
        Check(DriveRoom.Nearest(Path.Combine(folder, "not", "there", "yet")) == folder, "it is that of the closest folder above it");
        var link = Path.Combine(root, "link");
        using (var made = System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo("cmd.exe", $"/c mklink /J \"{link}\" \"{folder}\"") { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true })!) made.WaitForExit();
        Check(Directory.Exists(link) && DriveRoom.Nearest(Path.Combine(link, "hd-pictures")) == folder && DriveRoom.Nearest(Path.Combine(link, "hd")) == Path.Combine(folder, "hd"), "a link counts as the place it leads to");
        Directory.Delete(link);
        Check(DriveRoom.Free(@"\\localhost\no-such-share-here\game") is null, "a network folder that cannot say");
        Directory.CreateDirectory(Path.Combine(folder, "hd-pictures", "replacements"));
        Check((await Hd("hd.remove")).Succeeded && !Directory.Exists(Path.Combine(folder, "hd-pictures")), "the pictures are deleted");

        // ---- the problem report
        Directory.CreateDirectory(Path.Combine(folder, "logs"));
        File.WriteAllText(Path.Combine(folder, "logs", "game.log"), $"loading {folder.Replace('\\', '/')}/game.toml\n"
            // as bof3_ap.cpp and bof3_ap_net.c write them
            + "[ap] Connecting to my.room:12345\n[ap] connected to wss://my.room:12345 (compressed: permessage-deflate)\n[ap] Joining room 4242 as MyName\n[ap] Connected as MyName (slot 1)\n"
            + "[ap] 284 places, saves in ap/4242-MyName\n" + new string('x', 20000) + "\nthe end");
        File.WriteAllText(Path.Combine(folder, "settings.toml"), "[memcard]\ndir = \"saves/ap/4242-MyName\"\n");
        File.WriteAllText(Path.Combine(folder, "bof3.ini"), "[archipelago]\nserver = my.room:12345\nslot = MyName\n[comfort]\ntext_speed = fast\n");
        Check((await adapter.Tools.Single(tool => tool.Id == "report").RunForResultAsync(new LauncherToolContext(profile, controller.Snapshot.Values, null, null, default)))!.Succeeded, "the problem report is written");
        File.WriteAllText(Path.Combine(folder, "psx_last_run_report.json"), System.Text.Json.JsonSerializer.Serialize(new { reason = "atexit", start_refused = new { message = "cannot read " + Path.Combine(folder, "game.toml") + ", already running:\n4242-MyName\n\nTwo at a time" } }));
        var report = ProblemReport.Text(folder, "1.2.3", "a device");
        Check(report.Contains("\"reason\":\"atexit\"") && report.Contains("cannot read [game]") && report.Contains("already running:\\n[room]") && !report.Contains("4242") && !report.Contains("MyName"), "how the last run ended is in it, without the room: " + report);
        File.Delete(Path.Combine(folder, "psx_last_run_report.json"));
        report = File.ReadAllText(opened);
        Check(report.Contains("the end") && report.Contains("text_speed = fast") && report.Contains("[game]/game.toml") && report.Length < 14000, "it holds the log, shortened, and the settings");
        Check(!report.Contains(folder.Replace('\\', '/')) && !report.Contains("my.room") && !report.Contains("12345") && !report.Contains("4242") && !report.Contains("MyName"), "it holds no folder name and no room");
        Check(report.Contains("[ap] Connecting to [server]") && report.Contains("[ap] Connected as [slot]"), "what happened to the connection is still there");
        string Report(string server, string slot, string log)
        {
            File.WriteAllText(Path.Combine(folder, "logs", "game.log"), log);
            File.WriteAllText(Path.Combine(folder, "bof3.ini"), $"[archipelago]\nserver = {server}\nslot = {slot}\n[comfort]\ntext_speed = fast\nexp = 1x\n");
            return ProblemReport.Text(folder, "1.2.3", "a device");
        }
        foreach (var (server, log) in new[]
        {
            ("wss://my.room:12345/", "[ap] Connecting to wss://my.room:12345/\n[ap] wss://my.room:12345/: Could not resolve host: my.room"),
            ("my.room:12345/play", "[ap] Connecting to my.room:12345/play"), ("my.room", "[ap] ws://my.room:38281: Failed to connect to MY.ROOM port 38281 after 3 ms"),
            ("[2001:db8::77]:12345", "[ap] Connecting to [2001:db8::77]:12345\n[ap] wss://[2001:db8::77]:12345: Failed to connect to 2001:db8::77 port 12345"), ("2001:db8::77", "[ap] Connecting to 2001:db8::77"),
        })
        {
            var made = Report(server, "Ryu", "12:30:05 started\n" + log);
            Check(!made.Contains("my.room", StringComparison.OrdinalIgnoreCase) && !made.Contains("db8") && !made.Contains("12345") && !made.Contains("38281") && made.Contains("[server]") && made.Contains("12:30:05 started"), $"a server written as {server}: {made}");
        }
        foreach (var slot in new[] { "R(y.u+*[", "$1 \\ Ryu", "fast", "1x" })
        {
            var made = Report("my.room:12345", slot, $"text is fast at 1x\n[ap] Connected as {slot} (slot 1)");
            Check(made.Contains("[ap] Connected as [slot] (slot 1)") && made.Contains("text is fast at 1x") && made.Contains("text_speed = fast\nexp = 1x"), $"a player called {slot}: {made}");
        }
    }

    // ---- memory cards
    {
        var folder = NewGame("cards");
        var adapter = Adapter(folder, "cards-data");
        var context = new LauncherToolContext(profile, adapter.ReadSettings(profile).Values, null, null, default);
        LauncherTool Tool(string id) => adapter.Tools.Single(tool => tool.Id == id);
        var card = Path.Combine(folder, "saves", "card1.mcd");
        Check(adapter.Tools.Count == 12 && Tool("card.1.import").Description.StartsWith("There is no card yet") && !(await Tool("card.1.export").RunForResultAsync(context))!.Succeeded, "no card yet");
        Directory.CreateDirectory(Path.GetDirectoryName(card)!);
        var old = PlayStationMemoryCard.Blank().ToBytes();
        old[5 * 8192] = 7;   // something to recognise it by
        File.WriteAllBytes(card, old);
        Check(Tool("card.1.import").Description.StartsWith("The card is empty."), "an empty card");
        var mine = CardWithSave();
        var picked = Path.Combine(root, "other.gme");
        var header = new byte[3904];
        "123-456-STD"u8.CopyTo(header);
        File.WriteAllBytes(picked, header.Concat(mine).ToArray());

        FileQuestions.Open = (_, _, _, _) => Task.FromResult<string?>(null);
        Check((await Tool("card.1.import").RunForResultAsync(context))!.Message == "Nothing was changed." && File.ReadAllBytes(card).SequenceEqual(old), "no answer changes nothing");
        var wrong = Path.Combine(root, "wrong.mcr");
        File.WriteAllText(wrong, "no card");
        FileQuestions.Open = (_, _, _, _) => Task.FromResult<string?>(wrong);
        Check(!(await Tool("card.1.import").RunForResultAsync(context))!.Succeeded && File.ReadAllBytes(card).SequenceEqual(old), "a file that is no card changes nothing");
        FileQuestions.Open = (_, _, _, _) => Task.FromResult<string?>(picked);
        var result = await Tool("card.1.import").RunForResultAsync(context);
        Check(result!.Succeeded && result.Message.Contains("MADE UP SAVE (1 block)") && result.Message.Contains("1 block of 15 used") && File.ReadAllBytes(card).SequenceEqual(mine), "a card is put in place: " + result.Message);
        using (var zip = ZipFile.OpenRead(Directory.GetFiles(adapter.BackupDirectory(profile), "manual-*.zip").Single()))
        using (var stream = zip.Entries.Single(item => item.Name == "card1.mcd").Open())
        {
            var saved = new MemoryStream();
            stream.CopyTo(saved);
            Check(saved.ToArray().SequenceEqual(old), "the old card was backed up first");
        }
        var copy = Path.Combine(root, "copy.mcr");
        FileQuestions.Save = (_, _, _, _, _) => Task.FromResult<string?>(copy);
        Check((await Tool("card.1.export").RunForResultAsync(context))!.Succeeded && File.ReadAllBytes(copy).SequenceEqual(mine), "a copy is the plain card");
        FileQuestions.Save = (_, _, _, _, _) => Task.FromResult<string?>(card);
        Check(!(await Tool("card.1.export").RunForResultAsync(context))!.Succeeded, "never over the game's own card");
        running = true;
        try { await Tool("card.1.import").RunForResultAsync(context); Check(false, "a card is not changed while the game runs"); } catch (InvalidOperationException) { checks++; }
        running = false;
        File.WriteAllText(Path.Combine(folder, "settings.toml"), "[memcard]\ncard2 = \"elsewhere/two.mcd\"\n");
        Check(adapter.SaveSources(profile).SequenceEqual(new[] { Path.Combine(folder, "saves"), Path.Combine(folder, "elsewhere", "two.mcd") }), "a card kept elsewhere is backed up too");

        // What the 0.1.4 game of the Linux AppImage left beside the .AppImage file.
        var beside = Path.Combine(root, "appimage");
        var image = Path.Combine(beside, "BreathOfFire3.AppImage");
        var home = NewGame("appimage-home");
        string At(string name) => Path.Combine(home, "saves", name);
        void Bring(string? from = null) => GameAdapter.BringAppImageSaves(from ?? image, home);
        Directory.CreateDirectory(Path.Combine(beside, "openbios"));
        Bring(); Bring("");
        Check(!File.Exists(At("card1.mcd")), "nothing beside the AppImage, nothing brought");
        File.WriteAllBytes(Path.Combine(beside, "card1.mcd"), mine);
        File.WriteAllBytes(Path.Combine(beside, "card2.mcd"), old);
        File.WriteAllText(Path.Combine(beside, "openbios", "state_8014AA0C_slot00.pst"), "a state");
        Directory.CreateDirectory(Path.Combine(home, "saves"));
        File.WriteAllBytes(At("card1.mcd"), old);   // the empty one a first start made
        Directory.Delete(At("openbios"), true);
        Bring();
        Check(File.ReadAllBytes(At("card1.mcd")).SequenceEqual(mine) && !File.Exists(At("card2.mcd")) && File.ReadAllText(At("openbios/state_8014AA0C_slot00.pst")) == "a state", "the saves beside the AppImage are brought");
        var newer = (byte[])mine.Clone();
        newer[3 * 8192] = 9;
        File.WriteAllBytes(At("card1.mcd"), newer);
        File.Delete(At("openbios/state_8014AA0C_slot00.pst"));
        Bring();
        Check(File.ReadAllBytes(At("card1.mcd")).SequenceEqual(newer) && !File.Exists(At("openbios/state_8014AA0C_slot00.pst")) && File.ReadAllBytes(Path.Combine(beside, "card1.mcd")).SequenceEqual(mine), "never over a card with saves, and the old one stays");
    }

    // ---- the game an AppImage unpacked moves to another folder
    {
        var here = NewGame("move-from");
        // profile: the one from above
        var data = Path.Combine(root, "move-data");
        var note = Path.Combine(data, "note.place");
        void Put(string name, string text) { Directory.CreateDirectory(Path.GetDirectoryName(Path.Combine(here, name))!); File.WriteAllText(Path.Combine(here, name), text); }
        Put("VERSION", "0.7.1"); Put("saves/openbios/state.pst", "a state"); Put("own disc.cue", "x");
        Put("bof3.ini", "[picture]\npack = " + Path.Combine(here, "pictures", "mine") + "\n");
        GameAdapter At(string folder) => new(data, folder);
        var chosen = Path.Combine(root, "move-to"); Directory.CreateDirectory(chosen); File.WriteAllText(Path.Combine(chosen, "someone's.txt"), "stays");
        Check(At(here).Tools.All(tool => tool.Id != GameAdapter.MoveId), "no Move the game without the AppImage");
        Environment.SetEnvironmentVariable(MoveGame.NoteVariable, note);
        try
        {
            var adapter = At(here);
            Check(adapter.Tools.Any(tool => tool.Id == GameAdapter.MoveId), "Move the game with the AppImage");
            var values = new Dictionary<string, JsonElement>(adapter.ReadSettings(profile).Values) { [GameAdapter.FolderId] = OptionValue.From(chosen) };
            Check(adapter.ValidateCustom(profile, values).Any(error => error.Contains("Move the game")), "a game folder without the game says how to move it");
            values[GameAdapter.FolderId] = OptionValue.From(here); values[GameAdapter.DiscId] = OptionValue.From(Path.Combine(here, "own disc.cue"));
            adapter.ApplySettings(profile, values, adapter.ReadSettings(profile).Revision);
            string? Refused(string to, Func<string, bool>? starts = null) { try { adapter.MoveTo(profile, to, null, default, starts ?? (_ => true)); return null; } catch (InvalidOperationException error) { return error.Message; } }
            Check(Refused(here)?.Contains("outside") == true && Directory.GetFiles(here).Length > 3, "not into itself");
            var target = Path.Combine(chosen, MoveGame.FolderName);
            Check(Refused(chosen, _ => false)?.Contains("cannot be started") == true && !Directory.Exists(target) && !File.Exists(note), "a drive that starts no programs: nothing changed");
            Directory.CreateDirectory(target); File.WriteAllText(Path.Combine(target, "x"), "y");
            Check(Refused(chosen)?.Contains("not empty") == true && File.Exists(Path.Combine(target, "x")), "never over something else");
            Directory.Delete(target, true);

            Check(adapter.MoveTo(profile, chosen, null, default, _ => true).Contains(target), "moved");
            Check(File.ReadAllText(Path.Combine(target, "saves", "openbios", "state.pst")) == "a state" && File.ReadAllText(Path.Combine(chosen, "someone's.txt")) == "stays", "the saves came along");
            Check(File.ReadAllText(Path.Combine(target, "bof3.ini")).Contains(Path.Combine(target, "pictures", "mine")), "a setting that named a file in the old folder names the new one");
            Check(File.ReadAllLines(note).SequenceEqual(new[] { target, here }) && GameAdapter.HoldsGame(here), "the note has both folders, and the old one is still whole");
            Check(GameAdapter.SamePath(adapter.CurrentFolder(profile), target), "from now on it plays from the new folder");
            Check(MoveGame.Finish(note, here, _ => false) is null && GameAdapter.HoldsGame(here), "the old Companion removes nothing");
            Check(MoveGame.Finish(note, target, _ => true) is null && GameAdapter.HoldsGame(here), "nothing is removed while something runs there");
            var next = At(target);
            next.FinishMove(_ => false);
            Check(!Directory.Exists(here) && GameAdapter.HoldsGame(target) && File.ReadAllLines(note).SequenceEqual(new[] { target }), "the new one removes the old folder");
            var after = next.ReadSettings(profile).Values;
            Check(after[GameAdapter.DiscId].GetString() == Path.Combine(target, "own disc.cue") && after[GameAdapter.FolderId].GetString() == target, "the disc in that folder is still chosen");
            Check(!File.ReadAllText(Directory.GetFiles(data, "settings.json", SearchOption.AllDirectories).Single()).Contains(GameAdapter.FolderId), "after an update the launcher follows its own folder again");
            var empty = Path.Combine(root, "move-empty"); Directory.CreateDirectory(empty);
            Check(MoveGame.Target(empty) == empty, "an empty folder is taken as it is");
        }
        finally { Environment.SetEnvironmentVariable(MoveGame.NoteVariable, null); }
    }

    // ---- started by RecompLauncher: the player's files are in the folder it names, the programs beside the launcher
    {
        var install = NewGame("recomp-install");
        var home = Path.Combine(install, "recompdata");
        void Put(string name, byte[] bytes) { Directory.CreateDirectory(Path.GetDirectoryName(Path.Combine(home, name))!); File.WriteAllBytes(Path.Combine(home, name), bytes); }
        var save = CardWithSave();
        Put("saves/card1.mcd", save); Put("bof3.ini", "[comfort]\nrun = always\n"u8.ToArray()); Put("settings.toml", "settings_format = 2\n"u8.ToArray());
        Directory.CreateDirectory(Path.Combine(install, "archipelago")); File.WriteAllText(Path.Combine(install, "archipelago", ArchipelagoTools.WorldFile), "x");
        var (first, second, own) = (MadeUpDisc.Write(Path.Combine(root, "recomp-disc"), track), MadeUpDisc.Write(Path.Combine(root, "recomp-disc-2"), trackJapan), MadeUpDisc.Write(Path.Combine(root, "recomp-own"), track));
        string? game = "x";
        string[] Args(string disc) => RecompLauncherHome.Take(new[] { "--companion", "--launcher", "--disc", disc }, out game);
        try
        {
            Check(Args(first).SequenceEqual(new[] { "--launcher" }) && game is null && RecompLauncherHome.Disc == first, "RecompLauncher's arguments");
            RecompLauncherHome.Install = install;
            Check(RecompLauncherHome.Data is null && RecompLauncherHome.Shipped(home) == home, "every other copy is as before");
            RecompLauncherHome.Pretend = name => name switch { "RECOMPLAUNCHER" => "1", "RECOMPLAUNCHER_DATA" => home, _ => null };
            GameAdapter Here() => new((home, home), GameOptions.Load(), toml, tomlJapan, tomlFrance, tomlGermany, tomlBritain);
            Check(GameAdapter.Prepare(home, null) == (home, home), "it opens on RecompLauncher's folder");
            var adapter = Here();
            // An older Companion's own file, copied in by the library, names a game and a disc somewhere else.
            Directory.CreateDirectory(Path.GetDirectoryName(Directory.CreateDirectory(Identity.ProfileDirectory(home, GameAdapter.GameId, profile)).FullName)!);
            new JsonSettingsStore(Path.Combine(Identity.ProfileDirectory(home, GameAdapter.GameId, profile), "settings.json")).Write(new Dictionary<string, JsonElement> { [GameAdapter.FolderId] = On(root), [GameAdapter.DiscId] = On(own) }, new JsonSettingsStore(Path.Combine(Identity.ProfileDirectory(home, GameAdapter.GameId, profile), "settings.json")).Read().Revision);
            var values = adapter.ReadSettings(profile).Values;
            Check(values[GameAdapter.DiscId].GetString() == first && values["comfort.run"].GetString() == "always" && adapter.CurrentFolder(profile) == home, "the disc and the settings from there");
            Check(adapter.Definition.Options.All(row => row.Id != GameAdapter.FolderId), "no Game folder to choose");
            Check(adapter.Tools.Single(tool => tool.Id == "card.1.export") is not null && adapter.Tools.Single(tool => tool.Id == "card.1.import").Description.Contains("MADE UP SAVE"), "the save is found");
            void Set(string id, string value) { var now = adapter.ReadSettings(profile); var next = now.Values.Where(pair => pair.Key != GameAdapter.FolderId).ToDictionary(pair => pair.Key, pair => pair.Value); next[id] = On(value); adapter.ApplySettings(profile, next, now.Revision); }
            Set("comfort.run", "fast");
            Check(File.ReadAllText(Path.Combine(home, "bof3.ini")).Contains("run = fast") && !File.Exists(Path.Combine(install, "bof3.ini")), "settings are written there");
            var ready = adapter.PendingCheck(profile, adapter.ReadSettings(profile).Values) is null; if (!ready) adapter.RunCheckAsync(profile, adapter.ReadSettings(profile).Values, null, default).GetAwaiter().GetResult();
            var plan = adapter.BuildLaunchPlan(profile, adapter.ReadSettings(profile).Values, false);
            Check(plan.Executable == Path.Combine(install, GameProcess.ExeName) && plan.Arguments.SequenceEqual(new[] { "--no-launcher", "--disc", first, "--data-dir", home }) && plan.Environment!["SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS"] == "0", "the game starts with that disc and that folder");
            Set(GameAdapter.DiscId, own);
            Check(Here().ReadSettings(profile).Values[GameAdapter.DiscId].GetString() == own, "a disc chosen in the Companion stays");
            Args(second);
            Check(Here().ReadSettings(profile).Values[GameAdapter.DiscId].GetString() == second, "until another one is chosen in RecompLauncher");
            Check(ArchipelagoTools.WorldSource(home) == Path.Combine(install, "archipelago", ArchipelagoTools.WorldFile), "what the release ships is beside the launcher");
            Check(File.ReadAllBytes(Path.Combine(home, "saves", "card1.mcd")).SequenceEqual(save), "the save was not touched");
        }
        finally { RecompLauncherHome.Pretend = null; RecompLauncherHome.Install = AppContext.BaseDirectory; Args(""); }
    }

    // ---- an update keeps everything the player made
    {
        var parent = Path.Combine(root, "installs");
        var old = Path.Combine(parent, "breathoffire3-0.1.0");
        void Fill(string folder, string version)
        {
            Directory.CreateDirectory(folder);
            foreach (var name in new[] { GameProcess.ExeName, "Breath of Fire III Companion.exe", "game.toml" }) File.WriteAllText(Path.Combine(folder, name), name + " " + version);
        }
        Fill(old, "0.1.0");
        var player = new Dictionary<string, string>
        {
            ["settings.toml"] = "settings_format = 2\n", ["bof3.ini"] = "[play]\nspeed = 2\n", ["input.ini"] = "[mapping]\ncross = b\n", ["keybinds.ini"] = "[player1]\ncross = J\n",
            ["saves/card1.mcd"] = "card one", ["saves/card2.mcd"] = "card two", ["mods/state.toml"] = "format_version = 2\n", ["mods/installed/hack.a/1.0.0/manifest.toml"] = "made", ["saves/openbios/state_1.pst"] = "a state",
            ["pictures/A pack/replacements/one.png"] = "a picture", ["hd-pictures/replacements/one.png"] = "an HD picture", ["hd-pictures/made.txt"] = "1\n", ["music/A pack/1.ogg"] = "a song", ["stats.json"] = "{}", ["speedrun/pb.json"] = "{ }", ["retroachievements.token"] = "Tester\nmade-up\n",
        };
        foreach (var (name, text) in player)
        {
            var path = Path.Combine(old, name);
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            File.WriteAllText(path, text);
        }
        var release = Path.Combine(root, "release", "breathoffire3-0.2.0");
        Fill(release, "0.2.0");
        var adapter = Adapter(old, "update-data");
        foreach (var system in new[] { "windows-x64", "linux-x64", "android-arm64" })
        {
            var name = $"breathoffire3-0.2.0-{system}" + (system.StartsWith("android") ? ".apk" : ".zip");
            var feed = JsonSerializer.Serialize(new[] { new { tag_name = "v0.2.0", name = "0.2.0", body = "", draft = false, prerelease = false, html_url = "https://github.com/rages4calm/BreathOfFire3PSXRecomp/releases/tag/v0.2.0",
                assets = new[] { new { name, size = 1000, browser_download_url = $"https://github.com/rages4calm/BreathOfFire3PSXRecomp/releases/download/v0.2.0/{name}", state = "uploaded" } } } });
            Check(UpdateFeed.PickLatest(feed, adapter.UpdateSource, system)?.Version.ToString() == "0.2.0", "a release is found by its file name: " + name);
        }
        // With BOF3_LIVE_UPDATES=1: what the Android app of version 0.5.0 finds on the real release page.
        if (Environment.GetEnvironmentVariable("BOF3_LIVE_UPDATES") == "1")
        {
            using var service = new UpdateService(new InstallAt(adapter, old, "0.5.0", Path.Combine(root, "live-data")), null, "android-arm64");
            var found = service.CheckAsync().GetAwaiter().GetResult();
            Console.WriteLine($"live: {found.Latest?.Version} {(found.Latest is { } live ? service.DownloadAddress(live) : null)}");
            Check(found.IsNewer && service.DownloadAddress(found.Latest!).AbsolutePath.EndsWith("-android-arm64.apk"), "the Android app finds the newest release");
        }
        const string Asset = "breathoffire3-0.2.0-windows-x64.zip";
        var zip = Path.Combine(root, Asset);
        ZipFile.CreateFromDirectory(Path.Combine(root, "release"), zip);
        var update = new UpdateRelease(SemanticVersion.Parse("0.2.0"), "v0.2.0", "0.2.0", "", new UpdateAsset(Asset, new Uri(zip), new FileInfo(zip).Length, null), null, null, false);
        var next = UpdateInstaller.Install(new InstallAt(adapter, old, "0.1.0", Path.Combine(root, "update-data")), update, zip, Path.Combine(parent, ".companion-update-test"), new UpdateInstallOptions { ShortcutDirectories = Array.Empty<string>() }).NewDirectory;
        Check(next != old && File.ReadAllText(Path.Combine(next, GameProcess.ExeName)).EndsWith("0.2.0"), "the new game is in place: " + next);
        foreach (var (name, text) in player) Check(File.ReadAllText(Path.Combine(next, name)) == text, "survives an update: " + name);
        // The HD pictures are the same files in both, so that an update does not need two gigabytes more. The list of what is made is not.
        File.AppendAllText(Path.Combine(old, "hd-pictures/replacements/one.png"), "!");
        File.AppendAllText(Path.Combine(old, "hd-pictures/made.txt"), "!");
        Check(File.ReadAllText(Path.Combine(next, "hd-pictures/replacements/one.png")).EndsWith('!'), "an update links the HD pictures");
        Check(!File.ReadAllText(Path.Combine(next, "hd-pictures/made.txt")).EndsWith('!'), "an update copies the list of HD pictures");
        Check(GameAdapter.FindGameFolder(null, old, next) == next, "the new launcher runs the new game");
    }

    // ---- the colours can be read
    {
        static double Light(string hex) => new[] { (1, 0.2126), (3, 0.7152), (5, 0.0722) }.Sum(part =>
        {
            var c = Convert.ToInt32(hex.Substring(part.Item1, 2), 16) / 255.0;
            return part.Item2 * (c <= 0.03928 ? c / 12.92 : Math.Pow((c + 0.055) / 1.055, 2.4));
        });
        static double Contrast(string a, string b) { var (x, y) = (Light(a), Light(b)); return (Math.Max(x, y) + 0.05) / (Math.Min(x, y) + 0.05); }
        var theme = Look.Colours;
        foreach (var ground in new[] { theme.Background, theme.Surface })
            foreach (var ink in new[] { theme.Text, theme.Muted, theme.Accent })
                Check(Contrast(ground, ink) >= 4.5, $"{ink} on {ground}: {Contrast(ground, ink):0.0}");
    }
    Console.WriteLine($"All {checks} checks passed.");
    return 0;
}
catch (Exception error) { Console.Error.WriteLine(error); return 1; }
finally { try { Directory.Delete(root, true); } catch (IOException) { } }

static byte[] CardWithSave()
{
    var card = PlayStationMemoryCard.Blank().ToBytes();
    var entry = card.AsSpan(128, 128);
    entry[0] = 0x51;
    entry[5] = 0x20;   // 8192 bytes
    (entry[8], entry[9]) = (0xff, 0xff);
    "BASLUS-00422MADEUP"u8.CopyTo(entry[10..]);
    byte sum = 0;
    foreach (var value in entry[..127]) sum ^= value;
    entry[127] = sum;
    "SC"u8.CopyTo(card.AsSpan(8192));
    "MADE UP SAVE"u8.CopyTo(card.AsSpan(8192 + 4));
    return card;
}

/// <summary>The adapter as the updater sees it, installed somewhere else.</summary>
sealed class InstallAt(GameAdapter game, string folder, string version, string data) : IUpdatableGame
{
    public UpdateSource UpdateSource => game.UpdateSource;
    public string UpdateDataDirectory => data;
    public string CurrentVersion => version;
    public string InstallDirectory => folder;
    public IReadOnlyList<string> LinkedFolders => game.LinkedFolders;
}
