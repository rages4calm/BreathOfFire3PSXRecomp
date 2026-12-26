using Companion.Launcher.Core;

/// <summary>
/// What a phone does differently (android/). Rows it has no use for are not shown there; their values stay in the game's
/// files untouched, so a folder moved between systems keeps every setting.
/// </summary>
public static class HostPlatform
{
    public static bool Mobile { get; } =
#if PHONE_TEST
        true;   // launcher/tests/phone: the same rows, tools and saving as on Android, on a computer
#else
        OperatingSystem.IsAndroid();
#endif
    /// <summary>What the Android app starts instead of a program: its own game activity.</summary>
    public const string PackageRoute = "game", PackageRouteJapan = "game-japan";
    /// <summary>Set by the Android app: whether the game's own process is alive.</summary>
    public static Func<bool>? PackageGameRunning { get; set; }
    /// <summary>Set by the Android app: gives the text to the system's share menu, where the player picks who gets it. The
    /// logs are in the app's private storage, which nobody can open otherwise.</summary>
    public static Func<string, bool>? ShareReport { get; set; }
    /// <summary>Set by the Android app: the device, and how the last runs ended according to Android.</summary>
    public static Func<string>? DescribeDevice { get; set; }
    /// <summary>Set by the Android app: what the game wrote about itself lately, which Android keeps instead of a file.</summary>
    public static Func<string?>? GameLog { get; set; }

    /// <summary>Tools that need a folder window, or an Archipelago install, which only a computer has.</summary>
    private static readonly HashSet<string> DesktopTools = new() { "ap-next", "ap-install", "ap-yaml", "packs.open" };
    /// <summary>Rows only the player YAML needs, which a computer writes.</summary>
    private static readonly HashSet<string> DesktopRows = new() { GameAdapter.FolderId, ArchipelagoTools.StoryItemsId, ArchipelagoTools.ProgressionId };

    public static bool Offers(LauncherTool tool) => !(Mobile && DesktopTools.Contains(tool.Id));
    /// <summary>options.json marks a row with "phone": false.</summary>
    public static bool Offers(OptionDefinition row, GameOptions options) =>
        !Mobile || !(DesktopRows.Contains(row.Id) || row.Section == NativeConfig.KeysPage || options.Find(row.Id) is { Phone: false });
}
