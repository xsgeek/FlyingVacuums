using System.ComponentModel;
using System.Reflection;
using System.Text.Json;
using System.Text.Json.Nodes;
using ModelContextProtocol.Protocol;
using ModelContextProtocol.Server;

namespace FlyingVacuums.Host;

/// <summary>The MCP tools for making scenes: the format, submitting a draft, and showing it to the person.</summary>
[McpServerToolType]
internal sealed class SceneTools(SceneDrafts drafts)
{
    private static readonly JsonSerializerOptions Indented = new() { WriteIndented = true };

    [McpServerTool(Name = "get_module_format", ReadOnly = true, Idempotent = true, OpenWorld = false)]
    [Description("How to make a new screen-saver module (a scene): what is possible, the scene.json format, its motions, " +
                 "animations and limits, and the rules for its SVG pictures. Things can have many parts with tails, wings, " +
                 "joints, smoke or bubbles, come in many kinds, visit now and then, or lie on a floor that goes back to a " +
                 "horizon. With two worked examples; Star Field II is in the shape submit_module takes. Read this before " +
                 "submit_module, each time: the format grows with new versions.")]
    public CallToolResult GetModuleFormat()
    {
        var example = new JsonObject
        {
            ["scene"] = JsonNode.Parse(Embedded("star-field-ii.scene.json")),
            ["pictures"] = new JsonObject { ["star.svg"] = Embedded("star-field-ii.star.svg") },
        };
        return new CallToolResult
        {
            Content =
            [
                new TextContentBlock { Text = Embedded("scene-format.md") },
                new TextContentBlock { Text = "The Star Field II example, as submit_module takes it:\n" + example.ToJsonString(Indented) },
            ],
        };
    }

    [McpServerTool(Name = "submit_module", Destructive = false, OpenWorld = false)]
    [Description("Submits a scene as a draft. The host checks scene.json and the SVG pictures, then has the screen " +
                 "saver play it off screen for a minute. The answer is a report (errors to fix, or the processor time a " +
                 "frame) and, when it passed, a picture of it. Submitting the same id again replaces the draft. A draft " +
                 "is not used until the person approves it in preview_module.")]
    public async Task<CallToolResult> SubmitModule(
        [Description("The contents of scene.json, as a JSON object (see get_module_format).")] JsonObject scene,
        [Description("The pictures: file name to SVG text, such as {\"star.svg\": \"<svg ...>\"}. Every file scene.json " +
                     "names must be here.")]
        Dictionary<string, string> pictures)
    {
        try
        {
            var (report, png) = await drafts.SubmitAsync(scene, pictures).ConfigureAwait(false);
            var content = new List<ContentBlock> { new TextContentBlock { Text = report.ToJsonString(Indented) } };
            if (png is not null) content.Add(ImageContentBlock.FromBytes(png, "image/png"));
            return new CallToolResult { Content = content, IsError = report["ok"]?.GetValue<bool>() != true };
        }
        catch (HostException e)
        {
            return Error(e.Message);
        }
    }

    [McpServerTool(Name = "preview_module", Destructive = false, OpenWorld = false)]
    [Description("Shows a submitted draft in a window on the person's screen, with Approve and Reject buttons. Only " +
                 "the person can choose; this returns at once. An approved scene joins the screen saver's modules. " +
                 "Ask the person to look before calling this.")]
    public async Task<CallToolResult> PreviewModule([Description("The draft's id.")] string id)
    {
        try
        {
            return Text(await drafts.PreviewAsync(id).ConfigureAwait(false));
        }
        catch (HostException e)
        {
            return Error(e.Message);
        }
    }

    [McpServerTool(Name = "list_drafts", ReadOnly = true, Idempotent = true, OpenWorld = false)]
    [Description("The drafts and their state (ready, previewing, approved, rejected), and the approved scenes.")]
    public CallToolResult ListDrafts() => Text(drafts.List());

    private static CallToolResult Text(JsonObject value) =>
        new() { Content = [new TextContentBlock { Text = value.ToJsonString(Indented) }] };

    private static CallToolResult Error(string message) =>
        new() { IsError = true, Content = [new TextContentBlock { Text = message }] };

    internal static string Embedded(string name)
    {
        using var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(name)
                           ?? throw new InvalidOperationException($"{name} is not embedded");
        using var reader = new StreamReader(stream);
        return reader.ReadToEnd();
    }
}
