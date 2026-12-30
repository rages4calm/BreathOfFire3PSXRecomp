using System.Text.Json;
using Companion.Launcher.Core;
using Companion.Launcher.Input;
using Companion.Launcher.Updates;
using static Companion.Launcher.Core.UiText;

/// <summary>
/// Breath of Fire III on the Companion launcher. The launcher's own choices (disc, game folder) are kept in its
/// settings.json; everything else is the game's own files in the game folder, read fresh each time (NativeConfig).
/// The option pages come from options/options.json (GameOptions).
/// </summary>
public sealed partial class GameAdapter : JsonGameAdapterBase, IControllerAwareGame, IGameSaves, IUpdatableGame, IGameDiagnostics,
    IGameTools, IGamePresets, IGameVersion, IOptionAvailability, IBackgroundCheck
{
    public const string GameId = "breath-of-fire-3";
    public const string FolderId = "game.folder", DiscId = "disc.path";
    /// <summary>In the launcher's own file: what RecompLauncher gave as the disc when the player chose another one here.</summary>
    private const string GivenDiscId = "disc.given";
    private const string DiscPage = "Disc";
    public static readonly ProfileDescriptor Original = new("original", "USA", "original");
    private static readonly string[] LauncherKeys = { FolderId, DiscId, PlayId, ArchipelagoTools.StoryItemsId, ArchipelagoTools.ProgressionId };

    private readonly GameOptions options;
    private readonly DiscCheck disc;

    /// <summary>The repository's VERSION, which every host project is built with.</summary>
    public string DisplayVersion { get; } = typeof(GameAdapter).Assembly.GetName().Version is { } v ? $"{v.Major}.{v.Minor}.{v.Build}" : "";

    /// <summary>The game folder the launcher opened on.</summary>
    public string StartupFolder { get; }

    /// <param name="dataRoot">Where the launcher keeps its own files. Default: COMPANION_DATA_ROOT, else the shared Companion folder.</param>
    /// <param name="gameFolder">The game folder to use instead of the saved one (the --game argument).</param>
    public GameAdapter(string? dataRoot = null, string? gameFolder = null) : this(Prepare(dataRoot, gameFolder), GameOptions.Load(), Country.Tomls()) { }

    internal GameAdapter((string Root, string Folder) startup, GameOptions options, params string[] gameTomls)
        : this(startup, options, gameTomls, new Hacks(Path.Combine(startup.Root, GameId, "hacks"))) { }

    private GameAdapter((string Root, string Folder) startup, GameOptions options, string[] gameTomls, Hacks hacks)
        : base(BuildDefinition(startup.Root, startup.Folder, options, hacks), new[] { Original }, startup.Root)
    {
        StartupFolder = startup.Folder;
        if (OperatingSystem.IsLinux()) BringAppImageSaves(Environment.GetEnvironmentVariable("APPIMAGE"), startup.Folder);
        if (OperatingSystem.IsLinux() && MoveGame.Note is not null) _ = Task.Run(() => FinishMove());     // it may wait for the Companion that moved the game to close
        this.options = options;
        this.hacks = hacks;
        disc = new(gameTomls, new FileHashCache(Path.Combine(DataRoot, GameId, "disc-hashes.json")), HostPlatform.Mobile ? null : Path.Combine(DataRoot, GameId, "disc"));
    }

    internal static (string, string) Prepare(string? dataRoot, string? gameFolder)
    {
        var root = Path.GetFullPath(dataRoot ?? Environment.GetEnvironmentVariable("COMPANION_DATA_ROOT") ?? CompanionDataPaths.DesktopRoot());
        if (gameFolder is null && RecompLauncherHome.Data is { } data) { Directory.CreateDirectory(data); return (root, data); }
        string? saved = null;
        try { saved = Text(new JsonSettingsStore(Path.Combine(Identity.ProfileDirectory(root, GameId, Original), "settings.json")).Read().Values, FolderId); }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or JsonException) { }
        return (root, FindGameFolder(gameFolder, saved));
    }

    private static string? SavedDisc(string root)
    {
        try { return DiscIn(new JsonSettingsStore(Path.Combine(Identity.ProfileDirectory(root, GameId, Original), "settings.json")).Read().Values); }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or JsonException) { return null; }
    }

    /// <summary>The disc chosen here; else, and after a new choice there, the one chosen in RecompLauncher.</summary>
    private static string? DiscIn(IReadOnlyDictionary<string, JsonElement> stored)
    {
        var own = Text(stored, DiscId);
        return RecompLauncherHome.Data is null || RecompLauncherHome.Disc is not { Length: > 0 } given || own is { Length: > 0 } && File.Exists(own) && Text(stored, GivenDiscId) == given ? own : given;
    }

    /// <summary>The --game folder if given; else the folder this launcher sits in, or one above it, that holds the game;
    /// else the saved one. The launcher's own copy comes first so that after an update (a new version folder beside the
    /// old one) it runs the new game, not the copy it was pointed at before.</summary>
    public static string FindGameFolder(string? requested, string? saved, string? launcherFolder = null)
    {
        if (!string.IsNullOrWhiteSpace(requested)) return Path.GetFullPath(requested);
        for (var directory = new DirectoryInfo(launcherFolder ?? AppContext.BaseDirectory); directory is not null; directory = directory.Parent)
            if (HoldsGame(directory.FullName)) return directory.FullName;
        return saved is { Length: > 0 } && Path.IsPathFullyQualified(saved) ? saved : "";
    }

    public static bool HoldsGame(string? folder) =>
        folder is { Length: > 0 } && Path.IsPathFullyQualified(folder) && File.Exists(Path.Combine(RecompLauncherHome.Shipped(folder), GameProcess.Marker));
    private static bool Usable(string? folder) => folder is { Length: > 0 } && Path.IsPathFullyQualified(folder) && Directory.Exists(folder);

    private static GameDefinition BuildDefinition(string root, string folder, GameOptions options, Hacks hacks)
    {
        var rows = new List<OptionDefinition>
        {
            OptionDefinition.FilePath(DiscId, DiscPage, "Your disc", "", PathPicker.File("PlayStation discs", "cue", "bin", "chd"),
                HostPlatform.Mobile ? DiscCheck.Any + ". The app makes a copy of about 440 MB for itself." : DiscCheck.Any + ". It is only read, never changed."),
            OptionDefinition.FolderPath(FolderId, DiscPage, "Game folder", folder, MoveGame.Note is null ? "The folder holding the game. Normally already set." : "The folder the game is in. To have it on another drive, press Move the game."),
        };
        rows.AddRange(HackRows(hacks));
        rows.AddRange(options.All.Select(entry => entry.Row));
        if (rows.FindLastIndex(row => options.Find(row.Id)?.Folder.Length > 0) is >= 0 and var last) rows.Insert(last + 1, PackRow(options));
        rows.InsertRange(rows.FindLastIndex(row => row.Section == ApSection) + 1, ApRows());
        rows.AddRange(NativeConfig.KeyRows());
        rows.RemoveAll(row => !HostPlatform.Offers(row, options));
        var intros = new Dictionary<string, string>(options.Intros, StringComparer.Ordinal)
        {
            [DiscPage] = HostPlatform.Mobile ? DiscCheck.PhoneHelp : "The game needs your own PlayStation disc as a file: a .cue with its .bin files, or a .chd.",
            [HackPage] = "Play the game with someone's hack or in another language. You bring the file; the launcher makes it ready from your own disc.",
            [NativeConfig.KeysPage] = "The keys that stand in for the PlayStation buttons. A controller has its own page.",
        };
        return new(GameId, "Breath of Fire\u00A0III", "PlayStation recomp port", rows, Branding: Look.Theme(root) with { Sounds = HostPlatform.Mobile ? null : MenuSounds.Ensure(root, SavedDisc(root)) }) { SectionIntros = intros, Languages = Translations() };
    }

    /// <summary>The launcher's texts in other languages: launcher/languages, one file each, inside the program.</summary>
    private static UiLanguage[] Translations()
    {
        var here = typeof(GameAdapter).Assembly;
        return here.GetManifestResourceNames().Where(name => name.StartsWith("languages/", StringComparison.Ordinal)).Order(StringComparer.Ordinal).Select(name =>
        {
            using var file = here.GetManifestResourceStream(name)!;
            return UiLanguage.Read(file);
        }).ToArray();
    }

    /// <summary>Every id and value here must be in options.json; the tests check it.</summary>
    internal static readonly IReadOnlyDictionary<string, JsonElement> EnhancedValues = new Dictionary<string, JsonElement>
    {
        ["video.internal_resolution"] = OptionValue.From(HostPlatform.Mobile ? "2x" : "4x"), ["video.antialiasing_mode"] = OptionValue.From("fxaa"),
        ["video.geometry_correction"] = OptionValue.From(true), ["video.perspective_texturing"] = OptionValue.From(true),
        ["screen.gaps"] = OptionValue.From(true),
    };
    /// <summary>These ship shorter than on the PlayStation. The default of every other option is the original.</summary>
    internal static readonly IReadOnlyDictionary<string, JsonElement> Waits = new Dictionary<string, JsonElement>
    {
        ["comfort.loading"] = OptionValue.From("original"), ["comfort.transitions"] = OptionValue.From("original"), ["comfort.europe_speed"] = OptionValue.From("original"), ["video.fast_boot"] = OptionValue.From(false),
    };
    private static bool IsButton(string id) => id == "game.map_button" || id.StartsWith("hotkeys.", StringComparison.Ordinal) && id.EndsWith("_pad", StringComparison.Ordinal);
    public IReadOnlyList<OptionPreset> Presets => new[]
    {
        new OptionPreset("original", "Original", "Every option as on the PlayStation, the waiting too. Keys and controllers stay as they are.",
            options.All.Where(entry => HostPlatform.Offers(entry.Row, options) && !IsButton(entry.Id)).ToDictionary(entry => entry.Id, entry => Waits.TryGetValue(entry.Id, out var original) ? original : entry.Row.DefaultValue)),
        new OptionPreset("enhanced", "Enhanced", "A sharper 3D world with smooth edges, that does not wobble or bend. Everything else stays as you set it.", EnhancedValues),
    };

    // ---------------------------------------------------------------- settings

    private string? readProblem;
    private IReadOnlyDictionary<string, string> notes = new Dictionary<string, string>();

    public override SettingsSnapshot ReadSettings(ProfileDescriptor profile)
    {
        var stored = base.ReadSettings(profile);
        var values = new Dictionary<string, JsonElement>(StringComparer.Ordinal);
        var folder = RecompLauncherHome.Data is null ? Text(stored.Values, FolderId) ?? StartupFolder : StartupFolder;
        // A launcher inside a game folder runs that copy, also after an update or a move.
        if (HoldsGame(StartupFolder) && !HoldsGame(folder)) folder = StartupFolder;
        values[FolderId] = OptionValue.From(folder);
        values[DiscId] = OptionValue.From(DiscIn(stored.Values) ?? "");
        FindPacks(folder);
        if (Usable(folder)) FollowDeadzone(profile, folder);
        foreach (var id in new[] { ArchipelagoTools.StoryItemsId, ArchipelagoTools.ProgressionId }) if (stored.Values.TryGetValue(id, out var kept)) values[id] = kept.Clone();
        values[PlayId] = OptionValue.From(hacks.Find(Text(stored.Values, PlayId))?.Id ?? Unchanged);
        var native = "none";
        readProblem = null;
        notes = new Dictionary<string, string>();
        if (Usable(folder))
            try
            {
                var read = NativeConfig.Read(folder, options);
                foreach (var pair in read.Values) values[pair.Key] = pair.Value;
                (notes, native) = (read.Notes, read.Revision);
            }
            catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or System.Text.DecoderFallbackException)
            {
                readProblem = "The game's settings cannot be read, so they are shown at their defaults. " + error.Message;
                native = "unreadable";
            }
        foreach (var option in Definition.Options) values.TryAdd(option.Id, option.DefaultValue.Clone());
        return new(values, stored.Revision + "|" + folder + "|" + native);
    }

    public override IReadOnlyList<string> ValidateCustom(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values)
    {
        var errors = new List<string>(NativeConfig.Problems(values));
        if (!Path.IsPathFullyQualified(Text(values, FolderId) ?? "")) errors.Add($"Game folder: enter the full path of the folder holding {GameProcess.ExeName}.");
        else if (MoveGame.Note is not null && Text(values, FolderId) is { } folder && Directory.Exists(folder) && !HoldsGame(folder)) errors.Add("Game folder: the game is not in " + folder + ". To put it there, press Move the game and choose that folder.");
        if (Text(values, DiscId) is { Length: > 0 } path && !Path.IsPathFullyQualified(path)) errors.Add("Your disc: enter the full path of the .cue, .bin or .chd file.");
        return errors;
    }

    public override void ApplySettings(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values, string expectedRevision)
    {
        values = TakeInPack(TakeIn(HostPlatform.Mobile ? DiscCheck.TakeInDisc(WithHidden(profile, values)) : RecompLauncherHome.Data is null ? values : WithHidden(profile, values)));
        var errors = OptionValidation.Validate(Definition, values).Concat(ValidateCustom(profile, values)).ToArray();
        if (errors.Length > 0) throw new SettingsValidationException(errors);
        Directory.CreateDirectory(ProfileDirectory(profile));
        using var gate = new FileStream(Path.Combine(ProfileDirectory(profile), "game-files.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
        var current = ReadSettings(profile);
        if (current.Revision != expectedRevision) throw new SettingsConflictException();

        // The launcher's own file: its two keys, plus anything else a newer launcher saved there.
        var stored = base.ReadSettings(profile);
        var json = stored.Values.ToDictionary(pair => pair.Key, pair => pair.Value.Clone(), StringComparer.Ordinal);
        foreach (var key in LauncherKeys.Where(values.ContainsKey))              // a phone lacks some of the rows
            // A value never chosen stays unsaved, so it keeps following the game folder.
            if (!Same(values[key], current.Values[key]))
            {
                json[key] = values[key].Clone();
                if (key == DiscId && RecompLauncherHome.Data is not null && RecompLauncherHome.Disc is { } given) json[GivenDiscId] = OptionValue.From(given);
            }
        var jsonChanged = json.Count != stored.Values.Count || json.Any(pair => !stored.Values.TryGetValue(pair.Key, out var old) || !Same(old, pair.Value));
        void WriteJson() { if (jsonChanged) Store(profile).Write(json, stored.Revision); }

        var folder = Text(values, FolderId)!;
        // A different game folder: save the choice only. Its own settings are read from it next, not overwritten with these.
        if (!SamePath(folder, Text(current.Values, FolderId))) { WriteJson(); return; }
        var (edits, changed) = readProblem is not null || !Usable(folder) ? (Array.Empty<FileEdit>(), values.Any(pair => !LauncherKeys.Contains(pair.Key) && !Same(pair.Value, current.Values[pair.Key])))
            : NativeConfig.Plan(folder, options, current.Values, values, Playing(values)?.SaveFolder);
        changed |= !Same(values[PlayId], current.Values[PlayId]) || Playing(values)?.Id != Playing(current.Values)?.Id;      // the second: another disc
        if (changed) RequireWritable(folder);
        // Only filling in defaults can wait: choosing a disc works while the game runs.
        else if (!HoldsGame(folder) || GameProcess.IsRunning(folder)) edits = Array.Empty<FileEdit>();
        if (changed && SelectionEdit(folder, Playing(values)?.Id) is { } selection) edits = edits.Append(selection).ToArray();
        Commit(edits, WriteJson);
    }

    /// <summary>On a phone some rows are not shown; what the files say for them stays.</summary>
    private IReadOnlyDictionary<string, JsonElement> WithHidden(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values)
    {
        var all = ReadSettings(profile).Values.ToDictionary(pair => pair.Key, pair => pair.Value, StringComparer.Ordinal);
        foreach (var (id, value) in values) all[id] = value;
        return all;
    }

    private void RequireWritable(string folder)
    {
        if (!HoldsGame(folder)) throw new InvalidOperationException(TrF($"There is no {GameProcess.ExeName} in {(folder.Length == 0 ? Tr("the game folder") : folder)}. Set the Game folder on the Disc page first."));
        if (readProblem is not null) throw new InvalidOperationException(readProblem);
        if (GameProcess.IsRunning(folder)) throw new InvalidOperationException(Tr("Close the game first. It saves its own files when it closes, which would undo this."));
    }

    /// <summary>Writes every file, then <paramref name="last"/>. If any step fails, the files already written are put back.</summary>
    internal static void Commit(IReadOnlyList<FileEdit> edits, Action last)
    {
        var done = new List<(FileEdit Edit, string Revision)>();
        try
        {
            foreach (var edit in edits)
            {
                new NativeFileStore(edit.Path).Write(edit.Updated, edit.Revision);
                done.Add((edit, NativeFileStore.Revision(edit.Updated)));
            }
            last();
        }
        catch
        {
            foreach (var (edit, revision) in Enumerable.Reverse(done))
                try
                {
                    if (edit.Original is not null) new NativeFileStore(edit.Path).Write(edit.Original, revision);
                    else if (File.Exists(edit.Path) && NativeFileStore.Revision(File.ReadAllBytes(edit.Path)) == revision) File.Delete(edit.Path);
                }
                catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
            throw;
        }
    }

    public OptionAvailability CheckOptions(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values)
    {
        var answer = new OptionAvailability();
        foreach (var entry in options.All)
            if (options.Reason(entry, values) is { } reason) answer.Disable(entry.Id, reason);
        foreach (var (id, note) in notes) answer.Note(id, note);
        var country = CountryOf(values);
        foreach (var entry in options.All.Where(entry => entry.NotIn.Contains(country.Id)))
            answer.Disable(entry.Id, entry.NotIn.Contains(Country.America.Id) ? "Only for the European discs: French, German and British." : "Only in the American game: it needs the English texts or the numbers of that disc.");
        if (Cheating(values)) answer.Note("retroachievements.enabled", "Nothing unlocks while Party health, AP, Max stats, Enemies or Add items and skills on the page Cheats is changed.");
        if (Shuffled(values)) answer.Disable("retroachievements.enabled", "Achievements are off with the randomizer.");
        if (InRoom(values)) { answer.Disable("retroachievements.enabled", "Achievements are off in an Archipelago room."); answer.Disable("randomizer.enabled", "The room decides what lies where: turn Archipelago off first."); }
        CheckHackOptions(answer, values);
        if (Text(values, DiscId) is { Length: > 0 } path) answer.Note(DiscId, disc.Look(path).Message);
        return answer;
    }

    // ---------------------------------------------------------------- the disc and starting

    public string? PendingCheck(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values)
    {
        var verdict = disc.Look(Text(values, DiscId));
        if (verdict is not { Kind: DiscCheck.Kind.NotChecked, Track: { } track }) return PendingHack(values, verdict);
        var file = new FileInfo(track.FilePath);
        return $"{file.FullName}|{file.Length}|{file.LastWriteTimeUtc.Ticks}|{track.Offset}";
    }

    public async Task RunCheckAsync(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values, IProgress<OperationProgress>? progress, CancellationToken cancellationToken)
    {
        if (disc.Look(Text(values, DiscId)).Track is { } track)
            await disc.CheckAsync(track, progress is null ? null : new Forward(progress, Tr("Checking your disc…")), cancellationToken).ConfigureAwait(false);
        MakeHack(values, disc.Look(Text(values, DiscId)), progress, cancellationToken);
    }

    private sealed class Forward(IProgress<OperationProgress> to, string words) : IProgress<double>
    {
        public void Report(double part) => to.Report(new(words, part));
    }

    public override Readiness CheckReady(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values)
    {
        var verdict = disc.Look(Text(values, DiscId));
        if (!HoldsGame(Text(values, FolderId))) return new(false, "Choose the game folder to begin.") { Choose = verdict.Playable ? new[] { FolderId } : new[] { FolderId, DiscId } };
        if (!verdict.Playable) return new(false, verdict.Message) { Choose = verdict.Kind == DiscCheck.Kind.NotChecked ? Array.Empty<string>() : new[] { DiscId } };
        if (HackNotReady(values, verdict) is { } reason) return new(false, reason);
        var message = Playing(values) is { } entry ? TrF($"You are playing {entry.Name}.") + " " + GameText(verdict.Message) : GameText(verdict.Message);
        return new(true, readProblem is null ? message : message + " " + readProblem);
    }

    public override LaunchPlan BuildLaunchPlan(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values, bool resume)
    {
        if (resume) throw new NotSupportedException("This game has no resume.");
        var ready = CheckReady(profile, values);
        if (!ready.Ready) throw new InvalidOperationException(ready.Summary);
        var folder = Text(values, FolderId)!;
        // Someone may have put another copy of the game in place since the choice was made.
        if (!GameProcess.IsRunning(folder) && SelectionEdit(folder, Playing(values)?.Id) is { } selection) Commit(new[] { selection }, () => { });
        CheckWritable(folder);
        // The folder is named, so that nothing in the environment (RECOMP_DATA_DIR, RecompLauncher's own) sends the game to other settings and saves than these.
        var verdict = disc.Look(Text(values, DiscId));
        var arguments = new List<string> { "--no-launcher", "--disc", verdict.Mount!, "--data-dir", folder };
        var program = verdict.Country.ExeName;
        var programs = RecompLauncherHome.Shipped(folder);
        if (!HostPlatform.Mobile && !File.Exists(Path.Combine(programs, program))) throw new InvalidOperationException(TrF($"{program} is missing from the game folder. Unpack the download again, over the folder you have: your saves and settings stay."));
        var environment = new Dictionary<string, string> { ["BOF3_LOG"] = "1" };
        // A controller used in RecompLauncher's overlay must not play the game behind it.
        if (RecompLauncherHome.Data is not null) environment["SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS"] = "0";
        if (!HostPlatform.Mobile) return new(Path.Combine(programs, program), programs, arguments, environment);
        arguments.AddRange(new[] { "--log-file", Path.Combine(folder, "logs", "game.log") });
        return new(verdict.Country.PackageRoute, folder, arguments);
    }

    private Country CountryOf(IReadOnlyDictionary<string, JsonElement> values) => disc.Look(Text(values, DiscId)).Country;

    /// <summary>The memory card of the game this disc belongs to: those of other countries have a save folder of their own.</summary>
    private string CardPath(string folder, int card) => NativeConfig.CardPath(folder, card, disc.Look(SavedDisc(DataRoot)).Country, Playing(ReadSettings(Original).Values) is not null);

    internal const string WriteTest = ".write-test";
    /// <summary>The game ends at once in a folder it cannot save in, and could not even write down why.</summary>
    private static void CheckWritable(string folder)
    {
        try { using var file = new FileStream(Path.Combine(folder, WriteTest), FileMode.Create, FileAccess.Write, FileShare.None, 1, FileOptions.DeleteOnClose); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            throw new InvalidOperationException(TrF($"The game cannot write in its folder, so nothing would be saved. Move the whole folder to a place of your own, such as Documents: {folder}"), error);
        }
    }

    /// <summary>The game folder in the saved launcher settings (a new one is used once it is saved).</summary>
    public string CurrentFolder(ProfileDescriptor profile)
    {
        if (RecompLauncherHome.Data is not null) return StartupFolder;
        try
        {
            var folder = Text(base.ReadSettings(profile).Values, FolderId) ?? StartupFolder;
            return HoldsGame(StartupFolder) && !HoldsGame(folder) ? StartupFolder : folder;
        }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or JsonException) { return StartupFolder; }
    }

    private static string? Text(IReadOnlyDictionary<string, JsonElement> values, string key) =>
        values.TryGetValue(key, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString() : null;
    private static bool Same(JsonElement a, JsonElement b) => a.GetRawText() == b.GetRawText();

    public static bool SamePath(string? a, string? b)
    {
        if (string.IsNullOrEmpty(a) || string.IsNullOrEmpty(b)) return string.IsNullOrEmpty(a) && string.IsNullOrEmpty(b);
        try { return string.Equals(Path.GetFullPath(a).TrimEnd('\\', '/'), Path.GetFullPath(b).TrimEnd('\\', '/'), OperatingSystem.IsWindows() ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal); }
        catch (Exception error) when (error is ArgumentException or NotSupportedException or PathTooLongException) { return false; }
    }

    // ---------------------------------------------------------------- updates: GitHub releases of this repository, one zip per platform and the .apk

    public UpdateSource UpdateSource { get; } = new("rages4calm", "BreathOfFire3PSXRecomp",
        new Dictionary<string, string> { ["windows-x64"] = "breathoffire3-{version}-windows-x64.zip", ["linux-x64"] = "breathoffire3-{version}-linux-x64.zip",
            ["android-arm64"] = "breathoffire3-{version}-android-arm64.apk" },
        OperatingSystem.IsWindows() ? "Breath of Fire III Companion.exe" : "Breath of Fire III Companion");
    public string UpdateDataDirectory => Path.Combine(DataRoot, GameId);
    /// <summary>An update links the HD pictures into the new version instead of copying their two gigabytes. Files here are only ever replaced, never written in place.</summary>
    public IReadOnlyList<string> LinkedFolders => ["hd-pictures/replacements"];

    // No MigrateInstall hook: files the old package did not ship (settings.toml, bof3.ini, input.ini, keybinds.ini, saves\ ...)
    // are carried to the new version by the library. The release must not ship any file players change.

    // ---------------------------------------------------------------- controllers (input.ini)

    private const string PadPrefix = "psx.";
    public IReadOnlyList<InputActionDefinition> InputActions { get; } = PsxRecompInput.Actions(PadPrefix, rightStick: false, stickPresses: false);
    public string ControllerConfigurationPath(ProfileDescriptor profile) => Path.Combine(DataRoot, GameId, "controllers.json");
    /// <summary>The guided setup for a controller SDL does not know, beside the game: src/bof3_options.cpp hands it to SDL before that starts.</summary>
    public string? GamepadMappingsPath(ProfileDescriptor profile) => CurrentFolder(profile) is { } folder && Usable(folder) ? Path.Combine(folder, NativeConfig.MappingsFile) : null;
    public IEnumerable<string> Sdl3SearchDirectories => Usable(StartupFolder) ? new[] { RecompLauncherHome.Shipped(StartupFolder) } : Array.Empty<string>();
    /// <summary>The 24% the game comes with (game.toml, [controller] deadzone).</summary>
    private const double GameDeadzone = 7849 / 32767.0;
    /// <summary>One stick deadzone; button maps can differ per controller.</summary>
    public ControllerRuntimeFeatures RuntimeFeatures => new(Vibration: false, StickShaping: true, PerDeviceProfiles: true) { OneDeadzone = true, DefaultStick = new() { InnerDeadzone = GameDeadzone } };

    /// <summary>Starts from the game's own map and deadzone, so the first look matches what the game does now.</summary>
    public ControllerConfiguration? ImportExisting(ProfileDescriptor profile)
    {
        var folder = CurrentFolder(profile);
        if (!Usable(folder)) return null;
        try
        {
            var (document, _) = new NativeFileStore(Path.Combine(folder, NativeConfig.PadFile)).ReadIni();
            var configuration = ControllerConfiguration.CreateDefault(InputActions);
            if (document is not null)
                foreach (var (id, bindings) in PsxRecompInput.Read(document, InputActions, PadPrefix)) configuration.DefaultProfile.Bindings[id] = bindings;
            var index = configuration.Profiles.IndexOf(configuration.DefaultProfile);
            var stick = configuration.DefaultProfile.LeftStick with { InnerDeadzone = NativeConfig.Deadzone(folder) };
            configuration.Profiles[index] = configuration.DefaultProfile with { LeftStick = stick, RightStick = stick };
            return configuration;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or FormatException or System.Text.DecoderFallbackException or InvalidDataException) { return null; }
    }

    /// <summary>
    /// The Controllers page keeps a deadzone of its own in controllers.json. The game's goes first: it may have been changed in the
    /// game's menu, and a page saved for its buttons alone still holds the 10% the game came with once. Saving a button would write
    /// that back as if the player had chosen it.
    /// </summary>
    private void FollowDeadzone(ProfileDescriptor profile, string folder)
    {
        try
        {
            var store = new ControllerConfigurationStore(ControllerConfigurationPath(profile));
            var (configuration, revision) = store.Read();
            if (configuration is null) return;
            var now = NativeConfig.Deadzone(folder);
            if (configuration.Profiles.All(pad => Math.Abs(pad.LeftStick.InnerDeadzone - now) < 0.005)) return;
            store.Write(configuration with
            {
                Profiles = configuration.Profiles.Select(pad => pad with { LeftStick = pad.LeftStick with { InnerDeadzone = now }, RightStick = pad.RightStick with { InnerDeadzone = now } }).ToList(),
            }, revision);
        }
        // The page then shows what it had, and says so itself when its file cannot be read.
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException or JsonException or FormatException or SettingsConflictException or System.Text.DecoderFallbackException) { }
    }

    /// <summary>Writes the button map into input.ini, and the deadzone there and in settings.toml, whose value goes first.</summary>
    public void ExportToRuntime(ProfileDescriptor profile, ControllerConfiguration configuration)
    {
        var folder = CurrentFolder(profile);
        RequireWritable(folder);
        var path = Path.Combine(folder, NativeConfig.PadFile);
        var (bytes, revision) = new NativeFileStore(path).Read();
        var document = bytes is null ? PsxRecompInput.Default() : IniDocument.FromBytes(bytes);
        PsxRecompInput.Write(document, configuration.DefaultProfile, InputActions, PadPrefix);
        var own = configuration.Profiles.Where(entry => entry.DeviceGuid is { Length: > 0 }).ToList();
        foreach (var pad in own) PsxRecompInput.Write(document, pad, InputActions, PadPrefix, pad.DeviceGuid);
        // A controller whose own map was removed here goes back to the shared one. Sections the launcher did not write stay.
        try
        {
            var before = new ControllerConfigurationStore(ControllerConfigurationPath(profile)).Read().Configuration;
            foreach (var gone in before?.Profiles.Where(entry => entry.DeviceGuid is { Length: > 0 } guid && own.All(pad => !guid.Equals(pad.DeviceGuid, StringComparison.OrdinalIgnoreCase))) ?? Array.Empty<ControllerProfile>())
                document.RemoveSection(PsxRecompInput.DeviceSection(gone.DeviceGuid!));
        }
        catch (Exception error) when (error is IOException or InvalidDataException or JsonException) { }
        var deadzone = configuration.DefaultProfile.LeftStick.InnerDeadzone;
        if (Math.Abs(PsxRecompInput.ReadDeadzone(document) - deadzone) >= 0.005) document.Set(PsxRecompInput.ControllerSection, "deadzone", PsxRecompInput.ToRaw(deadzone).ToString(System.Globalization.CultureInfo.InvariantCulture));
        var edits = new List<FileEdit>();
        var updated = document.ToBytes();
        if (bytes is null || !bytes.AsSpan().SequenceEqual(updated)) edits.Add(new(path, bytes, revision, updated));
        if (NativeConfig.PlanDeadzone(folder, deadzone) is { } edit) edits.Add(edit);
        Commit(edits, () => { });
    }

    // ---------------------------------------------------------------- saves

    /// <summary>saves\ beside the game holds the memory cards and the save states; a card settings.toml puts elsewhere is added.</summary>
    public IReadOnlyList<string> SaveSources(ProfileDescriptor profile)
    {
        var folder = CurrentFolder(profile);
        if (!Usable(folder)) return Array.Empty<string>();
        var saves = Path.Combine(folder, "saves");
        return new[] { 1, 2 }.Select(card => CardPath(folder, card)).Where(card => !card.StartsWith(saves + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase)).Prepend(saves).ToArray();
    }
    public string BackupDirectory(ProfileDescriptor profile) => Path.Combine(DataRoot, GameId, "save-backups");
    /// <summary>The game writes its reports beside itself.</summary>
    public string? LogDirectory(ProfileDescriptor profile) => CurrentFolder(profile) is { Length: > 0 } folder ? folder : null;
}
