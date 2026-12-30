/// <summary>The games this port plays: one program each, made from the same source. All use the same folder and settings.</summary>
/// <param name="Id">As in options.json ("not_in") and the names of files and folders: game_japan.toml, saves/japan.</param>
/// <param name="Disc">The name a disc of it goes by.</param>
public sealed record Country(string Id, string Serial, string Disc, string Program)
{
    public static readonly Country America = new("usa", "SLUS-00422", "Breath of Fire III (USA)", "BreathOfFire3PSXRecomp");
    public static readonly Country Japan = new("japan", "SLPS-00990", "Breath of Fire III (Japan)", "BreathOfFire3Japan");
    public static readonly Country France = new("france", "SLES-01319", "Breath of Fire III (France)", "BreathOfFire3France");
    public static readonly Country Germany = new("germany", "SLES-01320", "Breath of Fire III (Germany)", "BreathOfFire3Germany");
    public static readonly Country Britain = new("britain", "SLES-01304", "Breath of Fire III (Europe)", "BreathOfFire3Britain");
    public static readonly IReadOnlyList<Country> All = new[] { America, Japan, France, Germany, Britain };

    public bool American => this == America;
    /// <summary>The game's own program on its disc: "SLUS_004.22".</summary>
    public string Boot => $"{Serial[..4]}_{Serial[5..8]}.{Serial[8..]}";
    /// <summary>The file with what the toolkit knows of this game.</summary>
    public string Toml => American ? "game.toml" : $"game_{Id}.toml";
    public string ExeName => OperatingSystem.IsWindows() ? Program + ".exe" : Program;
    /// <summary>What the Android app starts in place of a program.</summary>
    public string PackageRoute => American ? "game" : "game-" + Id;
    /// <summary>"/japan": where its saves are, below the ordinary folder.</summary>
    public string Saves => American ? "" : "/" + Id;

    public static string[] Tomls() => All.Select(country => GameOptions.Resource(country.Toml)).ToArray();
}
