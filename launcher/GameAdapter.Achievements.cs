using System.Text.Json;
using Companion.Launcher.Core;
using Companion.Launcher.RetroAchievements;
using static Companion.Launcher.Core.UiText;

/// <summary>The RetroAchievements page: signing in, and what is unlocked. The game reads the token this leaves beside it.</summary>
public sealed partial class GameAdapter : IRetroAchievementsGame
{
    /// <summary>Breath of Fire III on RetroAchievements, and the disc as the site knows it (src/bof3_achievements.cpp has the same).</summary>
    private const int SetId = 11269;
    private const string SetHash = "2f598d7acd95c461ffe66b7faeceb7c7", TokenFile = "retroachievements.token";

    public string RaClientName => "BreathOfFire3Companion";

    public IRaCredentialStore CredentialStore(ProfileDescriptor profile)
    {
        var folder = CurrentFolder(profile);
        return new TokenFileStore(Path.Combine(Usable(folder) ? folder : AppContext.BaseDirectory, TokenFile));
    }

    public RaGameReference? GameFor(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values) =>
        CountryOf(values).American && Playing(values) is null && !Shuffled(values) && !InRoom(values) ? new("Breath of Fire III", SetId, SetHash) : null;

    public string? BlockedReason(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values) =>
        !CountryOf(values).American ? "Achievements are only for the American game." : Playing(values) is { } entry ? TrF($"Achievements are only for the original English game. You are playing {entry.Name}.")
            : Shuffled(values) ? "Achievements are off with the randomizer. Turn it off on its page to earn them."
            : InRoom(values) ? "Achievements are off in an Archipelago room. Turn Archipelago off on its page to earn them." : null;

    private static bool Shuffled(IReadOnlyDictionary<string, JsonElement> values) =>
        values.TryGetValue("randomizer.enabled", out var on) && GameOptions.TextOf(on) == "true";

    /// <summary>The page Cheats, as in src/bof3_cheats.cpp. The sign-in stays usable: the game only rests while one of these is on, and they can be changed in it.</summary>
    private static bool Cheating(IReadOnlyDictionary<string, JsonElement> values) =>
        new[] { ("cheats.health", "off"), ("cheats.ap", "off"), ("cheats.stats", "off"), ("cheats.enemies", "original"), ("cheats.give", "false") }
            .Any(row => values.TryGetValue(row.Item1, out var value) && GameOptions.TextOf(value) != row.Item2);
}
