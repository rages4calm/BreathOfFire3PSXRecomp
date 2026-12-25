using System.Text;
using System.Text.RegularExpressions;
using Companion.Launcher.Core;

/// <summary>What went wrong last, for a player to send along (the Tools page). Nothing is sent by the launcher itself.</summary>
public static class ProblemReport
{
    private const string FileName = "companion-error.txt";
    private const int LogHead = 4000, LogTail = 6000;
    /// <summary>Rows that say where or as whom someone plays.</summary>
    private static readonly string[] PrivateRows = { "server", "slot", "password", "token", "user" };

    /// <summary>Keeps the last unexpected error of the launcher in the game's logs folder. Never throws.</summary>
    public static void Write(string gameFolder, Exception? error)
    {
        try
        {
            var logs = Path.Combine(gameFolder, "logs");
            Directory.CreateDirectory(logs);
            File.WriteAllText(Path.Combine(logs, FileName), $"{DateTimeOffset.Now:u}\n{error}\n");
        }
        catch (Exception problem) when (problem is IOException or UnauthorizedAccessException) { }
    }

    /// <summary>The report as a file in the logs folder, for a computer.</summary>
    public static string Save(string gameFolder, string version, string? device)
    {
        var file = Path.Combine(gameFolder, "logs", "problem-report.txt");
        Directory.CreateDirectory(Path.GetDirectoryName(file)!);
        File.WriteAllText(file, Text(gameFolder, version, device));
        return file;
    }

    /// <summary>Without the names of the player's folders, which often hold their own name.</summary>
    private static string Anonymous(string text, string gameFolder)
    {
        foreach (var (folder, name) in new[] { (gameFolder, "[game]"), (Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "[home]") })
            if (folder.TrimEnd('/', '\\') is { Length: > 3 } path)
                foreach (var form in new[] { path, path.Replace('\\', '/'), path.Replace("\\", "\\\\") }) text = text.Replace(form, name, StringComparison.OrdinalIgnoreCase);
        return text;
    }

    /// <summary>Without the room of an Archipelago game, and without the player's name in it: the game's log names both.</summary>
    private static string WithoutRoom(string text, string gameFolder)
    {
        text = Regex.Replace(text, @"(?<=Joining room |\bap[\\/])[^\s""\\/]+", "[room]");
        string[] lines;
        try { lines = File.ReadAllLines(Path.Combine(gameFolder, "bof3.ini")); }
        catch (Exception problem) when (problem is IOException or UnauthorizedAccessException) { return text; }
        string Row(string key) => lines.Where(line => line.IndexOf('=') is > 0 and var at && line[..at].Trim() == key).Select(line => line[(line.IndexOf('=') + 1)..].Trim()).LastOrDefault() ?? "";
        if (Host(Row("server")) is { Length: > 0 } host)
            text = Regex.Replace(text, @"(?<!\w)\[?" + Regex.Escape(host) + @"\]?(:\d+| port \d+)?(?![\w-])", "[server]", RegexOptions.IgnoreCase);
        if (Row("slot") is not { Length: > 0 } slot) return text;
        // The save folder is called after the room and the player (bof3_ap.cpp), and a message can name it without the "ap/" before it. In the run report a new line is a backslash and an n.
        var inFolders = string.Concat(Encoding.UTF8.GetBytes(slot).Select(letter => char.IsAsciiLetterOrDigit((char)letter) || letter is (byte)'-' or (byte)'_' ? (char)letter : '_').Take(60));
        text = Regex.Replace(text, @"(?<=\\n|(?<![\w\\-]))\w+-" + Regex.Escape(inFolders) + @"(?![\w-])", "[room]");
        // Only the lines about the room name the player. A name can be any word, or a number, and the rest of the report has to stay readable.
        return Regex.Replace(text, @"(?<!\w)" + Regex.Escape(slot) + @"(?!\w)(?<=\[ap\] .*)", "[slot]");
    }

    /// <summary>The address in a Server row: without ws:// or wss://, the port and a path. An IPv6 address has colons of its own.</summary>
    private static string Host(string server)
    {
        var text = Regex.Replace(server, @"^\w+://|/.*$", "");
        if (text.StartsWith('[') && text.IndexOf(']') is > 0 and var end) return text[1..end];
        return text.Count(letter => letter == ':') == 1 ? text[..text.IndexOf(':')] : text;
    }

    public static string Text(string gameFolder, string version, string? device)
    {
        var text = new StringBuilder($"Breath of Fire III Recomp {version}\n{device}\n");
        Add("Launcher error", Path.Combine(gameFolder, "logs", FileName));
        var newest = new[] { gameFolder, Path.Combine(gameFolder, "logs") }.Where(Directory.Exists)
            .SelectMany(folder => new DirectoryInfo(folder).EnumerateFiles("*.log")).OrderByDescending(file => file.LastWriteTimeUtc).FirstOrDefault();
        if (newest is not null) Add("Game log", newest.FullName);
        if (newest is { Name: "game.log" }) Add("Game log of the run before", Path.Combine(newest.DirectoryName!, "game-previous.log"));
        Add("How the last run ended", Path.Combine(gameFolder, "psx_last_run_report.json"));
        if (HostPlatform.GameLog?.Invoke() is { Length: > 0 } log) text.Append($"\n--- System log ---\n{(log.Length > LogHead + LogTail ? log[..LogHead] + "\n[...]\n" + log[^LogTail..] : log)}\n");
        foreach (var name in new[] { "bof3.ini", "settings.toml" }) Add("Settings, " + name, Path.Combine(gameFolder, name));
        return WithoutRoom(Anonymous(text.ToString(), gameFolder), gameFolder);

        void Add(string title, string file)
        {
            if (!File.Exists(file)) return;
            try
            {
                // The game may be running and still writing it.
                using var reader = new StreamReader(new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete));
                var all = string.Join('\n', reader.ReadToEnd().Split('\n').Where(line => !(line.IndexOf('=') is > 0 and var at && PrivateRows.Contains(line[..at].Trim()))));
                text.Append($"\n--- {title} ---\n{(all.Length > LogHead + LogTail ? all[..LogHead] + "\n[...]\n" + all[^LogTail..] : all)}\n");
            }
            catch (Exception problem) when (problem is IOException or UnauthorizedAccessException) { }
        }
    }
}

public sealed partial class GameAdapter
{
    private IEnumerable<LauncherTool> ReportTools => HostPlatform.ShareReport is { } share
        ? new[]
        {
            new LauncherTool("report", "Problem report", "After a crash: opens your phone's share menu with the last error, the game's log, your settings, the version and the device model. You choose where it goes; nothing is sent by itself.",
                context => Task.FromResult(share(ProblemReport.Text(CurrentFolder(context.Profile), DisplayVersion, HostPlatform.DescribeDevice?.Invoke()))
                    ? LauncherToolResult.Success("Send it to yourself, or paste it in a report on the project's GitHub page.") : LauncherToolResult.Failure("Nothing on this device can share text.")),
                RequiresCleanDraft: false),
        }
        : HostPlatform.Mobile ? Array.Empty<LauncherTool>() : new[]
        {
            new LauncherTool("report", "Problem report", "Something went wrong? Writes the game's log, your settings and the version to a text file and opens it, to copy into a report on the project's GitHub page. Nothing is sent by itself.",
                context =>
                {
                    var folder = CurrentFolder(context.Profile);
                    if (!HoldsGame(folder)) return Task.FromResult(LauncherToolResult.Failure("Set the Game folder on the Disc page first."));
                    try { OpenFolder(ProblemReport.Save(folder, DisplayVersion, System.Runtime.InteropServices.RuntimeInformation.OSDescription)); }
                    catch (System.ComponentModel.Win32Exception) { }    // No program for text files: the message says where it is.
                    return Task.FromResult(LauncherToolResult.Success("The report is \"problem-report.txt\" in the folder \"logs\" beside the game."));
                },
                RequiresCleanDraft: false),
        };
}
