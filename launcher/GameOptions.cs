using System.Globalization;
using System.Text.Json;
using Companion.Launcher.Core;
using static Companion.Launcher.Core.UiText;

/// <summary>
/// The game's options, read from options/options.json, which the in-game settings are made from too. Nothing about a
/// single option is written in C#: to add one, add it there.
/// </summary>
public sealed class GameOptions
{
    public enum Store { Settings, Game }

    /// <summary>One option. <see cref="When"/> greys it out until each named option has one of the listed values.</summary>
    public sealed record Entry(OptionDefinition Row, Store Store, bool Number, string Default, IReadOnlyDictionary<string, IReadOnlyList<string>> When)
    {
        public string Id => Row.Id;
        public bool IsSwitch => Row.Kind == OptionKind.Boolean;
        /// <summary>Free text, such as the seed: one line of up to 64 characters.</summary>
        public bool IsText => Row.Kind == OptionKind.Text;
        /// <summary>A number with a decimal point somewhere in its choices is always written with one.</summary>
        public bool Fraction { get; init; }
        /// <summary>Stays at its default while playing "hack": a hack, "any": any hack or translation, "translation": a translation. Empty: never.</summary>
        public string Clash { get; init; } = "";
        /// <summary>The folder in the game folder whose subfolders are choices too. Empty: none.</summary>
        public string Folder { get; init; } = "";
        /// <summary>Some choices are what this computer has. One that is gone means the default.</summary>
        public bool Found { get; init; }
        /// <summary>False: of no use on a phone, so not shown there.</summary>
        public bool Phone { get; init; } = true;
        /// <summary>The countries whose game does not have it.</summary>
        public IReadOnlyList<string> NotIn { get; init; } = Array.Empty<string>();
    }

    public IReadOnlyList<Entry> All { get; }
    public IReadOnlyDictionary<string, string> Intros { get; }
    private readonly Dictionary<string, Entry> byId;
    public Entry? Find(string id) => byId.GetValueOrDefault(id);

    private GameOptions(List<Entry> all, Dictionary<string, string> intros)
    {
        (All, Intros) = (all, intros);
        byId = all.ToDictionary(entry => entry.Id, StringComparer.Ordinal);
        foreach (var entry in all)
            foreach (var id in entry.When.Keys)
                if (!byId.ContainsKey(id)) throw new InvalidDataException($"options.json: {entry.Id} depends on {id}, which is not there.");
    }

    public static GameOptions Load() => Parse(Resource("options.json"));

    internal static string Resource(string name)
    {
        using var stream = typeof(GameOptions).Assembly.GetManifestResourceStream(name) ?? throw new InvalidOperationException(name + " is missing from the launcher.");
        using var reader = new StreamReader(stream);
        return reader.ReadToEnd();
    }

    public static GameOptions Parse(string json)
    {
        using var document = JsonDocument.Parse(json);
        var pages = new Dictionary<string, string>(StringComparer.Ordinal);
        var intros = new Dictionary<string, string>(StringComparer.Ordinal);
        foreach (var page in document.RootElement.GetProperty("pages").EnumerateArray())
        {
            var label = page.GetProperty("label").GetString()!;
            pages[page.GetProperty("id").GetString()!] = label;
            if (page.TryGetProperty("about", out var about)) intros[label] = about.GetString()!;
        }
        var all = new List<Entry>();
        foreach (var option in document.RootElement.GetProperty("options").EnumerateArray())
        {
            string Text(string key) => option.GetProperty(key).GetString()!;
            var id = Text("id");
            if (!id.Contains('.')) throw new InvalidDataException($"options.json: {id} is not \"section.key\".");
            // The stick's dead zone: the launcher has it on its Controllers page (GameAdapter, NativeConfig.Deadzone).
            if (option.TryGetProperty("controllers", out var pads) && pads.GetBoolean()) continue;
            var number = option.TryGetProperty("number", out var bare) && bare.GetBoolean();
            var help = option.TryGetProperty("help", out var words) ? words.GetString()! : "";
            var section = pages.TryGetValue(Text("page"), out var label) ? label : throw new InvalidDataException($"options.json: {id} is on a page that is not there.");
            var store = Text("store") switch { "settings" => Store.Settings, "game" => Store.Game, var other => throw new InvalidDataException($"options.json: {id} has an unknown store, {other}.") };
            var start = Text("default");
            var row = Text("kind") switch
            {
                "bool" => new OptionDefinition(id, section, Text("label"), OptionKind.Boolean, OptionValue.From(start == "true"), help),
                "choice" => new OptionDefinition(id, section, Text("label"), OptionKind.Choice, OptionValue.From(start), help,
                    Choices: new LiveChoices(option.GetProperty("choices").EnumerateArray().Select(pair => new ChoiceItem(pair[0].GetString()!, pair[1].GetString()!))
                        .Concat(option.TryGetProperty("list", out var list) && list.GetString() == "voices" ? Voices.Choices() : Array.Empty<ChoiceItem>()))),
                "text" => new OptionDefinition(id, section, Text("label"), OptionKind.Text, OptionValue.From(start), help),
                var other => throw new InvalidDataException($"options.json: {id} has an unknown kind, {other}."),
            };
            var when = option.TryGetProperty("when", out var needs)
                ? needs.EnumerateObject().ToDictionary(need => need.Name, need => (IReadOnlyList<string>)need.Value.EnumerateArray().Select(value => value.GetString()!).ToArray(), StringComparer.Ordinal)
                : new();
            all.Add(new(row, store, number, start, when) { Fraction = number && row.Choices!.Any(choice => choice.Value.Contains('.')), Clash = option.TryGetProperty("clash", out var clash) ? clash.GetString()! : "",
                Folder = option.TryGetProperty("folder", out var folder) ? folder.GetString()! : "",
                Found = option.TryGetProperty("list", out _), Phone = !option.TryGetProperty("phone", out var phone) || phone.GetBoolean(), NotIn = option.TryGetProperty("not_in", out var others) ? others.EnumerateArray().Select(other => other.GetString()!).ToArray() : Array.Empty<string>() });
        }
        return new(all, intros);
    }

    /// <summary>The value as options.json writes it: "true", "false" or a choice's value.</summary>
    public static string TextOf(JsonElement value) => value.ValueKind switch { JsonValueKind.True => "true", JsonValueKind.False => "false", _ => value.GetString() ?? "" };

    /// <summary>The row's value for a text from one of the game's files, or null when the game would not take it. A value that is
    /// fine but not in the list, such as a window size of the player's own, becomes a choice of its own.</summary>
    public static JsonElement? ValueOf(Entry entry, string text)
    {
        if (entry.IsSwitch) return text is "true" or "false" ? OptionValue.From(text == "true") : null;
        if (entry.IsText) return OptionValue.From(Line(text));
        var choices = (LiveChoices)entry.Row.Choices!;
        // A pack that was deleted, a voice that was removed: the game's own.
        if (entry.Folder.Length > 0 || entry.Found) return OptionValue.From(choices.Any(choice => choice.Value == text) ? text : entry.Default);
        if (!entry.Number) return OptionValue.From(choices.Any(choice => choice.Value == text) ? text : choices.Add(text));
        if (!double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out var number) || !double.IsFinite(number)) return null;
        var same = choices.FirstOrDefault(choice => double.TryParse(choice.Value, NumberStyles.Float, CultureInfo.InvariantCulture, out var known) && known == number);
        return OptionValue.From(same?.Value ?? choices.Add(number.ToString(CultureInfo.InvariantCulture)));
    }

    /// <summary>What the game takes as one line of text: no line breaks, up to 64 bytes.</summary>
    public static string Line(string text)
    {
        var line = new string(text.Where(letter => !char.IsControl(letter)).ToArray()).Trim();
        while (System.Text.Encoding.UTF8.GetByteCount(line) > 64) line = line[..(char.IsLowSurrogate(line[^1]) ? ^2 : ^1)].TrimEnd();
        return line;
    }

    /// <summary>Why this option cannot be used with the current values, or null.</summary>
    public string? Reason(Entry entry, IReadOnlyDictionary<string, JsonElement> values)
    {
        foreach (var (id, allowed) in entry.When)
        {
            var other = byId[id];
            if (values.TryGetValue(id, out var now) && allowed.Contains(TextOf(now))) continue;
            if (other.IsSwitch) return allowed.Contains("true") ? TrF($"Turn on \"{GameText(other.Row.Label)}\" first.") : TrF($"Only when \"{GameText(other.Row.Label)}\" is off.");
            var names = allowed.Select(value => other.Row.Choices!.FirstOrDefault(choice => choice.Value == value)?.Label is { } label ? GameText(label) : value);
            return TrF($"Only when \"{GameText(other.Row.Label)}\" is set to {string.Join(Tr(" or "), names)}.");
        }
        return null;
    }

    /// <summary>A list of choices that can grow by a value found in the player's file, so it is shown and kept.</summary>
    internal sealed class LiveChoices(IEnumerable<ChoiceItem> items) : IReadOnlyList<ChoiceItem>
    {
        private volatile ChoiceItem[] items = items.ToArray();
        private readonly ChoiceItem[] own = items.ToArray();
        /// <summary>The list's own choices and then these.</summary>
        public void Follow(IEnumerable<string> found)
        {
            lock (this) items = own.Concat(found.Where(name => own.All(item => item.Value != name)).Select(name => new ChoiceItem(name, name))).ToArray();
        }
        public string Add(string value, string? label = null)
        {
            lock (this) if (!items.Any(item => item.Value == value)) items = items.Append(new(value, label ?? value + " (set in the file)")).ToArray();
            return value;
        }
        public void Remove(string value) { lock (this) items = items.Where(item => item.Value != value).ToArray(); }
        public ChoiceItem this[int index] => items[index];
        public int Count => items.Length;
        public IEnumerator<ChoiceItem> GetEnumerator() => ((IEnumerable<ChoiceItem>)items).GetEnumerator();
        System.Collections.IEnumerator System.Collections.IEnumerable.GetEnumerator() => GetEnumerator();
    }
}
