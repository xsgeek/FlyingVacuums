namespace FlyingVacuums.Host;

/// <summary>Fixed names, addresses and paths shared by the host and the screen saver.</summary>
internal static class HostDefaults
{
    public const string ProductName = "Before Light Flying Vacuums";

    /// <summary>The named pipe the saver connects to while it runs.</summary>
    public const string PipeName = "FlyingVacuums";

    /// <summary>The MCP server listens on loopback only.</summary>
    public const string ListenAddress = "127.0.0.1";

    public const int McpPort = 5077;

    public static Uri McpUrl => new($"http://{ListenAddress}:{McpPort}/mcp");

    /// <summary>Only one host runs for each signed-in user.</summary>
    public const string MutexName = @"Local\FlyingVacuums.Host";

    /// <summary>/install and /uninstall set this to make a running host close, so its file can be replaced.</summary>
    public const string ExitEventName = @"Local\FlyingVacuums.Host.Exit";

    /// <summary>%LOCALAPPDATA%\FlyingVacuums: the settings, the activity rules, the token and the host's log.</summary>
    public static string DataFolder =>
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "FlyingVacuums");

    public static string TokenPath => Path.Combine(DataFolder, "token");
    public static string SettingsPath => Path.Combine(DataFolder, "settings.json");
    public static string LogPath => Path.Combine(DataFolder, "host.log");

    /// <summary>Where /install puts the program.</summary>
    public static string InstalledFolder =>
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Programs", "FlyingVacuums");
}
