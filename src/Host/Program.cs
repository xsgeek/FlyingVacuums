// Before Light Flying Vacuums host: a tray app that serves MCP, so an AI assistant can start, stop, black out and
// picture the screen saver. "FlyingVacuums.Host.exe mcp" is the same tools over standard input and output.
using System.Text;
using System.Windows.Forms;

namespace FlyingVacuums.Host;

internal static class Program
{
    [STAThread]
    private static int Main(string[] args)
    {
        if (args.Length > 0 && args[0].Equals("mcp", StringComparison.OrdinalIgnoreCase))
        {
            var input = new StreamReader(Console.OpenStandardInput(), new UTF8Encoding(false));
            var output = new StreamWriter(Console.OpenStandardOutput(), new UTF8Encoding(false)) { NewLine = "\n" };
            return StdioRelay.RunAsync(input, output, HostDefaults.McpUrl, HostDefaults.TokenPath, StdioRelay.StartHost)
                .GetAwaiter().GetResult();
        }

        using var single = new Mutex(true, HostDefaults.MutexName, out var first);
        if (!first) return 0; // already running for this user

        ApplicationConfiguration.Initialize();
        var token = AccessToken.LoadOrCreate(HostDefaults.TokenPath);
        var link = new SaverLink(HostDefaults.PipeName);
        link.Start();
        var control = new SaverControl(link, SaverLocator.Find, HostDefaults.SettingsPath);
        var drafts = new SceneDrafts(control, HostDefaults.DataFolder);
        drafts.EnsureApprovedList();
        using var inbox = new ModuleInbox(drafts, Path.Combine(HostDefaults.DataFolder, "imported"));

        Microsoft.AspNetCore.Builder.WebApplication? web = null;
        string? problem = null;
        try
        {
            web = McpWebHost.Build(control, drafts, token, HostDefaults.McpPort);
            web.StartAsync().GetAwaiter().GetResult();
            HostLog.Write($"started: MCP at {HostDefaults.McpUrl}, saver {SaverLocator.Find() ?? "not found"}");
        }
        catch (IOException e)
        {
            problem = $"MCP is off: port {HostDefaults.McpPort} is in use ({e.Message}).";
            HostLog.Write(problem);
        }

        using var tray = new TrayApp(control, drafts, inbox, problem);
        inbox.Start();
        using var exitSignal = new EventWaitHandle(false, EventResetMode.AutoReset, HostDefaults.ExitEventName);
        var waiting = ThreadPool.RegisterWaitForSingleObject(exitSignal, (_, _) => tray.RequestExit(), null, -1, true);
        Application.Run(tray);
        waiting.Unregister(null);

        web?.StopAsync().GetAwaiter().GetResult();
        link.DisposeAsync().AsTask().GetAwaiter().GetResult();
        HostLog.Write("stopped");
        return 0;
    }
}
