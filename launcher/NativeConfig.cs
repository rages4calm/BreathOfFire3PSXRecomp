using System.Globalization;
using System.Text.Json;
using Companion.Launcher.Core;
using Companion.Launcher.Input;

/// <summary>A planned write to one game file: its bytes as read, their revision, and the new bytes.</summary>
public sealed record FileEdit(string Path, byte[]? Original, string Revision, byte[] Updated);

/// <summary>
/// The game's own files beside its program: settings.toml (the toolkit's), bof3.ini (this game's) and keybinds.ini (the
/// keyboard). Comments, order and keys the launcher does not know stay as they are.
/// </summary>
public static class NativeConfig
{
    public const string SettingsFile = "settings.toml", GameFile = "bof3.ini", KeysFile = "keybinds.ini", PadFile = "input.ini", MappingsFile = "controller-mappings.txt", TitleFile = "game.toml", RoomFile = "archipelago.key";
    public const string KeysPage = "Keyboard", KeyPrefix = "keys.", KeysSection = "player1";
    private const string FormatKey = "settings_format";
    private const long Format = 2;   // without it the game takes video.fast_boot for an old leftover and ignores it

    /// <summary>The buttons of the first, digital PlayStation pad: that is what the game reads.</summary>
    private static readonly (string Key, string Label, string Default)[] Keys =
    {
        ("up", "Up", "Up"), ("down", "Down", "Down"), ("left", "Left", "Left"), ("right", "Right", "Right"),
        ("cross", "✕ Cross", "X"), ("circle", "○ Circle", "S"), ("square", "□ Square", "Z"), ("triangle", "△ Triangle", "A"),
        ("l1", "L1", "Q"), ("r1", "R1", "W"), ("l2", "L2", "E"), ("r2", "R2", "R"), ("start", "Start", "Return"), ("select", "Select", "Right Shift"),
    };
    public static IEnumerable<OptionDefinition> KeyRows() => Keys.Select(key => OptionDefinition.KeyBinding(KeyPrefix + key.Key, KeysPage, key.Label, key.Default));

    /// <summary>Shortcuts that were pressed in the game (src/bof3_press.h). settings.toml says 0 for them, which is "Off" to a launcher that
    /// does not know this, and bof3.ini has "Button C + L2 | ...": the name and then what only the game reads. Here that is one more choice.</summary>
    private static readonly IReadOnlyDictionary<string, string> PressedKeys = new Dictionary<string, string>(StringComparer.Ordinal)
    {
        ["hotkeys.save_state_menu_pad"] = "save_states", ["hotkeys.fast_forward_pad"] = "fast_forward", ["hotkeys.rewind_pad"] = "rewind",
        ["hotkeys.quick_save_pad"] = "quick_save", ["hotkeys.quick_load_pad"] = "quick_load",
        ["hotkeys.next_step_pad"] = "next_step", ["hotkeys.guide_pad"] = "guide", ["hotkeys.run_pad"] = "run",
    };
    internal const string PressedSection = "shortcuts", Pressed = "pressed", PressedNote = " (set in the game)";

    /// <summary>What was read: the rows' values, notes for rows whose file says more than the row can, and a revision of all files.</summary>
    public sealed record Reading(Dictionary<string, JsonElement> Values, Dictionary<string, string> Notes, string Revision);

    private static (byte[]? Bytes, string Revision) Load(string folder, string name) => new NativeFileStore(Path.Combine(folder, name)).Read();
    private static (string Section, string Key) Split(string id, bool first) { var dot = first ? id.IndexOf('.') : id.LastIndexOf('.'); return (id[..dot], id[(dot + 1)..]); }

    private static TomlDocument Toml(byte[]? bytes, string name = SettingsFile)
    {
        try { return bytes is null ? TomlDocument.Parse("") : TomlDocument.FromBytes(bytes); }
        catch (InvalidDataException error) { throw new InvalidDataException($"{name}: {error.Message}"); }
    }

    private static string? InFile(GameOptions.Entry entry, TomlDocument settings, IniDocument game)
    {
        var (section, key) = Split(entry.Id, first: entry.Store == GameOptions.Store.Game);
        if (entry.Store == GameOptions.Store.Game) return game.Get(section, key)?.Trim();
        // A value of the wrong type is one the game ignores.
        return settings.Get(section, key) is { } value && value.Kind switch
        {
            TomlKind.Boolean => entry.IsSwitch, TomlKind.String => !entry.IsSwitch && !entry.Number, TomlKind.Integer or TomlKind.Float => entry.Number, _ => false,
        } ? value.Text : null;
    }

    public static Reading Read(string folder, GameOptions options)
    {
        var (settingsBytes, settingsRevision) = Load(folder, SettingsFile);
        var (gameBytes, gameRevision) = Load(folder, GameFile);
        var (keyBytes, keyRevision) = Load(folder, KeysFile);
        var settings = Toml(settingsBytes);
        var game = gameBytes is null ? IniDocument.Parse("") : IniDocument.FromBytes(gameBytes);
        var values = new Dictionary<string, JsonElement>(StringComparer.Ordinal);
        var notes = new Dictionary<string, string>(StringComparer.Ordinal);
        foreach (var entry in options.All)
            values[entry.Id] = (InFile(entry, settings, game) is { } text ? GameOptions.ValueOf(entry, text) : null) ?? entry.Row.DefaultValue.Clone();
        foreach (var (id, key) in PressedKeys)
        {
            if (options.Find(id)?.Row.Choices is not GameOptions.LiveChoices choices) continue;
            choices.Remove(Pressed);
            if (GameOptions.TextOf(values[id]) == "0" && game.Get(PressedSection, key) is { } line && line.LastIndexOf('|') is > 0 and var bar)
                values[id] = OptionValue.From(choices.Add(Pressed, line[..bar].Trim() + PressedNote));
        }
        var keys = keyBytes is null ? null : IniDocument.FromBytes(keyBytes);
        foreach (var key in Keys)
        {
            var (now, second) = KeyIn(keys, key.Key);
            var shown = now is null ? key.Default : KeyNames.Normalize(now, chords: false);
            values[KeyPrefix + key.Key] = OptionValue.From(shown ?? KeyNames.None);
            var also = new[] { shown is null ? now : null, second }.Where(name => name is not null).ToArray();
            if (also.Length > 0) notes[KeyPrefix + key.Key] = $"Also {string.Join(" and ", also)}, set in {KeysFile}.";
        }
        var (roomBytes, roomRevision) = Load(folder, RoomFile);
        values[GameAdapter.PasswordId] = OptionValue.From(roomBytes is { Length: > 4 } ? GameAdapter.PasswordStored : "");
        return new(values, notes, string.Join('|', settingsRevision, gameRevision, keyRevision, roomRevision));
    }

    private static (string? First, string? Second) KeyIn(IniDocument? keys, string key)
    {
        if (keys?.Get(KeysSection, key) is not { } text) return (null, null);
        var parts = text.Split(',', 2, StringSplitOptions.TrimEntries);
        return (parts[0], parts.Length > 1 && parts[1].Length > 0 ? parts[1] : null);
    }

    public static IEnumerable<string> Problems(IReadOnlyDictionary<string, JsonElement> values) =>
        // The file separates two keys with a comma.
        Keys.Where(key => values.TryGetValue(KeyPrefix + key.Key, out var value) && value.GetString() == ",").Select(key => $"{key.Label}: the comma key cannot be used here.");

    /// <summary>
    /// The edits that make the files say <paramref name="after"/>. Every option is written, also the ones at their default,
    /// because the toolkit's own defaults are not this game's. <c>Changed</c>: the player changed something, not only filled in.
    /// </summary>
    public static (IReadOnlyList<FileEdit> Edits, bool Changed) Plan(string folder, GameOptions options, IReadOnlyDictionary<string, JsonElement> before, IReadOnlyDictionary<string, JsonElement> after, string? hackSaves = null)
    {
        var edits = new List<FileEdit>();
        var changed = false;
        bool Differs(string id) => before[id].GetRawText() != after[id].GetRawText();
        void Add(string name, byte[]? old, string revision, byte[] updated)
        {
            if (old is null ? updated.Length > 0 : !old.AsSpan().SequenceEqual(updated)) edits.Add(new(Path.Combine(folder, name), old, revision, updated));
        }

        var (settingsBytes, settingsRevision) = Load(folder, SettingsFile);
        var (gameBytes, gameRevision) = Load(folder, GameFile);
        var settings = Toml(settingsBytes);
        var game = gameBytes is null ? IniDocument.Parse("") : IniDocument.FromBytes(gameBytes);
        if (!(settings.Get("", FormatKey) is { Kind: TomlKind.Integer } format && long.TryParse(format.Text, NumberStyles.Integer, CultureInfo.InvariantCulture, out var version) && version >= Format))
            settings.Set("", FormatKey, TomlValue.Of(Format));
        foreach (var entry in options.All)
        {
            changed |= Differs(entry.Id);
            var text = GameOptions.TextOf(after[entry.Id]);
            if (entry.IsText) text = GameOptions.Line(text);
            if (PressedKeys.TryGetValue(entry.Id, out var pressed))
            {
                if (text == Pressed) text = "0";
                else if (game.Get(PressedSection, pressed) is not null) game.Remove(PressedSection, pressed);     // a choice of the list takes its place
            }
            // What already means the same stays as it is written.
            if (InFile(entry, settings, game) is { } now && GameOptions.ValueOf(entry, now) is { } same && GameOptions.TextOf(same) == text) continue;
            var own = entry.Store == GameOptions.Store.Game;
            var (section, key) = Split(entry.Id, own);
            if (own) game.Set(section, key, text);
            else if (text.Length == 0) settings.Remove(section, key);
            else settings.Set(section, key, entry.IsSwitch ? TomlValue.Of(text == "true") : !entry.Number ? TomlValue.Of(text) : Number(entry, text));
        }
        // A hack has a save folder of its own, below the ordinary one. A seed of the randomizer or an Archipelago room has one below that: the game sets
        // it at its start, and here it only goes away again with the randomizer.
        var written = settings.Get("memcard", "dir") is { Kind: TomlKind.String, Text.Length: > 0 } set ? set.Text : null;
        var seed = written is null ? "" : SeedFolder.Match(written).Value;
        var cards = written?[..^seed.Length];
        if (!(after.TryGetValue(seed.Length > 0 && seed[1] == 'r' ? "randomizer.enabled" : "archipelago.enabled", out var kept) && GameOptions.TextOf(kept) == "true")) seed = "";
        var ordinary = cards is null ? null : HackFolder.Replace(CountryFolder.Replace(cards, ""), "");
        var wanted = hackSaves is not null ? $"{ordinary ?? "saves"}/hacks/{hackSaves}{seed}" : seed.Length > 0 ? ordinary + seed : ordinary == "saves" && ordinary != written ? null : ordinary;
        if (wanted is null && written is not null) settings.Remove("memcard", "dir");
        else if (wanted is not null && wanted != written) settings.Set("memcard", "dir", TomlValue.Of(wanted));
        Add(SettingsFile, settingsBytes, settingsRevision, settings.ToBytes());
        if (options.All.Any(entry => entry.Store == GameOptions.Store.Game)) Add(GameFile, gameBytes, gameRevision, game.ToBytes());

        if (after.ContainsKey(GameAdapter.PasswordId) && Differs(GameAdapter.PasswordId))
        {
            changed = true;
            var (old, revision) = Load(folder, RoomFile);
            var text = GameOptions.Line(after[GameAdapter.PasswordId].GetString()!);
            if (text != GameAdapter.PasswordStored) Add(RoomFile, old, revision, System.Text.Encoding.ASCII.GetBytes(text.Length == 0 ? "\n" : Dpapi.Protect(text) + "\n"));
        }
        if (Keys.Any(key => Differs(KeyPrefix + key.Key)))
        {
            changed = true;
            var (bytes, revision) = Load(folder, KeysFile);
            // A new file needs only what is not the default: the game knows the rest.
            var keys = bytes is null ? IniDocument.Parse($"# The keyboard. \"None\" is no key; a second key goes after a comma.\n[{KeysSection}]\n") : IniDocument.FromBytes(bytes);
            foreach (var key in Keys.Where(key => Differs(KeyPrefix + key.Key)))
                keys.Set(KeysSection, key.Key, after[KeyPrefix + key.Key].GetString() + (KeyIn(keys, key.Key).Second is { } second ? ", " + second : ""));
            Add(KeysFile, bytes, revision, keys.ToBytes());
        }
        return (edits, changed);
    }

    /// <summary>The room password the game would send.</summary>
    public static string StoredPassword(string folder) => Load(folder, RoomFile).Bytes is { Length: > 4 } bytes ? Dpapi.Unprotect(System.Text.Encoding.ASCII.GetString(bytes).Trim()) : "";

    private static readonly System.Text.RegularExpressions.Regex HackFolder = new(@"[\\/]hacks[\\/][^\\/]+$"), SeedFolder = new(@"[\\/](rando|ap)[\\/][^\\/]+$"), CountryFolder = new(@"[\\/](japan|france|germany|britain)$");

    private static TomlValue Number(GameOptions.Entry entry, string text)
    {
        var number = double.Parse(text, NumberStyles.Float, CultureInfo.InvariantCulture);
        return !entry.Fraction && number == Math.Floor(number) ? TomlValue.Of((long)number) : TomlValue.Of(number);
    }

    // ---------------------------------------------------------------- the stick deadzone and the memory cards, also in settings.toml

    /// <summary>
    /// The deadzone the game uses: the player's in settings.toml, else the one game.toml comes with, else the toolkit's own 10%.
    /// input.ini has one too, which the toolkit writes and reads but then always replaces with one of these (main.cpp, after
    /// load_input_config), so what it says there is not asked.
    /// </summary>
    public static double Deadzone(string folder)
    {
        var settings = Toml(Load(folder, SettingsFile).Bytes);
        var raw = Raw(settings, "p1_deadzone") ?? Raw(settings, "deadzone") ?? Raw(Toml(Load(RecompLauncherHome.Shipped(folder), TitleFile).Bytes, TitleFile), "deadzone");
        return raw is { } known ? PsxRecompInput.FromRaw(known) : 0.10;

        // The game leaves out what is not a whole number from 0 to 32767.
        static long? Raw(TomlDocument file, string key) => file.Get("controller", key) is { Kind: TomlKind.Integer } value
            && long.TryParse(value.Text, NumberStyles.Integer, CultureInfo.InvariantCulture, out var number) && number is >= 0 and <= 32767 ? number : null;
    }

    public static FileEdit? PlanDeadzone(string folder, double deadzone)
    {
        var (bytes, revision) = Load(folder, SettingsFile);
        if (Math.Abs(Deadzone(folder) - deadzone) < 0.005) return null;
        var settings = Toml(bytes);
        if (settings.Get("", FormatKey) is null) settings.Set("", FormatKey, TomlValue.Of(Format));
        settings.Set("controller", "p1_deadzone", TomlValue.Of(PsxRecompInput.ToRaw(deadzone)));
        return new(Path.Combine(folder, SettingsFile), bytes, revision, settings.ToBytes());
    }

    /// <summary>The file of memory card 1 or 2: saves/card1.mcd, unless settings.toml names another. The Japanese game keeps its own in the folder japan
    /// below that, the French one in france, the German one in germany, the British one in britain; it writes so in settings.toml when it starts, and the American game takes it out again.</summary>
    public static string CardPath(string folder, int card, Country? country = null, bool hack = false)
    {
        TomlDocument settings;
        try { settings = Toml(Load(folder, SettingsFile).Bytes); }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException) { settings = TomlDocument.Parse(""); }
        string? Named(string key) => settings.Get("memcard", key) is { Kind: TomlKind.String, Text.Length: > 0 } value ? value.Text : null;
        var saves = CountryFolder.Replace(Named("dir") ?? "saves", "");
        if (country is { American: false }) saves = (hack ? SeedFolder.Replace(saves, "") : HackFolder.Replace(SeedFolder.Replace(saves, ""), "")) + country.Saves;
        return Path.GetFullPath(Path.Combine(folder, Named("card" + card) ?? Path.Combine(saves, $"card{card}.mcd")));
    }
}
