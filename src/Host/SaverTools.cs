using System.ComponentModel;
using System.Text.Json;
using System.Text.Json.Nodes;
using ModelContextProtocol.Protocol;
using ModelContextProtocol.Server;

namespace FlyingVacuums.Host;

/// <summary>The MCP tools. Each answers with JSON text, or with an error that says what to do.</summary>
[McpServerToolType]
internal sealed class SaverTools(SaverControl control)
{
    private static readonly JsonSerializerOptions Indented = new() { WriteIndented = true };

    [McpServerTool(Name = "get_status", ReadOnly = true, Idempotent = true, OpenWorld = false)]
    [Description("Whether the Before Light Flying Vacuums screen saver is running; if so, its module and options, its " +
                 "mode (full, low or black) and why, frames a second, processor time a frame, and what each activity " +
                 "rule found.")]
    public Task<CallToolResult> GetStatus() => Run(control.StatusAsync);

    [McpServerTool(Name = "list_modules", ReadOnly = true, Idempotent = true, OpenWorld = false)]
    [Description("The screen saver's modules (scenes) and the options each takes: choices with their values, numbers " +
                 "with their range and default. The last two, cycle and random, play the others in turn for a time " +
                 "span (minutes), each with its own saved options.")]
    public Task<CallToolResult> ListModules() => Run(() => Task.FromResult(control.Catalog().Raw));

    [McpServerTool(Name = "start_saver", Destructive = false, OpenWorld = false)]
    [Description("Starts the screen saver on every monitor (or switches the running one to another module). It plays " +
                 "in full even while the activity rules would make it quiet, until it ends. Moving the mouse or " +
                 "pressing a key ends it, as usual.")]
    public Task<CallToolResult> StartSaver(
        [Description("A module id from list_modules, or cycle or random. Leave it out to keep the current (or saved) module.")]
        string? module = null,
        [Description("Options for the module, such as {\"count\": 5, \"style\": \"jets\"}; see list_modules.")]
        Dictionary<string, JsonElement>? options = null,
        [Description("'once' (the default): for this run only. 'default': also save the module and options as the " +
                     "screen saver's settings.")]
        string remember = "once") =>
        Run(() => control.StartAsync(module, options, remember));

    [McpServerTool(Name = "stop_saver", Destructive = false, OpenWorld = false)]
    [Description("Ends the screen saver, as a mouse move would.")]
    public Task<CallToolResult> StopSaver() => Run(control.StopAsync);

    [McpServerTool(Name = "black_screen", Destructive = false, OpenWorld = false)]
    [Description("Keeps the screen saved but plain black, with the graphics device let go, so a long job has the GPU " +
                 "to itself. Starts the screen saver if it isn't running. After the time given, the activity rules " +
                 "decide again; with no time, it stays black until the screen saver ends.")]
    public Task<CallToolResult> BlackScreen(
        [Description("How long, in minutes (up to 1440).")] double? minutes = null,
        [Description("Or until when, such as 2026-12-16T22:30 (local time) or with a zone.")] string? until = null) =>
        Run(() => control.BlackAsync(minutes, until));

    [McpServerTool(Name = "snapshot", ReadOnly = true, OpenWorld = false)]
    [Description("A PNG picture of what the screen saver shows now. When it isn't running: the saved module after " +
                 "3 seconds of flight.")]
    public async Task<CallToolResult> Snapshot()
    {
        try
        {
            var (png, note) = await control.SnapshotAsync().ConfigureAwait(false);
            return new CallToolResult
            {
                Content = [new TextContentBlock { Text = note }, ImageContentBlock.FromBytes(png, "image/png")],
            };
        }
        catch (HostException e)
        {
            return Error(e.Message);
        }
    }

    private static async Task<CallToolResult> Run(Func<Task<JsonObject>> action)
    {
        try
        {
            var result = await action().ConfigureAwait(false);
            return new CallToolResult { Content = [new TextContentBlock { Text = result.ToJsonString(Indented) }] };
        }
        catch (HostException e)
        {
            return Error(e.Message);
        }
    }

    private static CallToolResult Error(string message) =>
        new() { IsError = true, Content = [new TextContentBlock { Text = message }] };
}
