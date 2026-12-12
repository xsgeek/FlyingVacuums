namespace FlyingVacuums.Host;

/// <summary>Fixed names and addresses shared by the host and the screen saver.</summary>
internal static class HostDefaults
{
    /// <summary>The named pipe the saver connects to while it runs.</summary>
    public const string PipeName = "FlyingVacuums";

    /// <summary>The MCP server listens on loopback only.</summary>
    public const string ListenAddress = "127.0.0.1";

    public const int McpPort = 5077;

    public static Uri McpUrl => new($"http://{ListenAddress}:{McpPort}/mcp");
}
