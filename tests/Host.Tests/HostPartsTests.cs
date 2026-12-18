using System.Net;
using System.Net.Http.Headers;
using System.Net.Sockets;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using FlyingVacuums.Host;

namespace FlyingVacuums.Host.Tests;

[TestClass]
public sealed class HostPartsTests
{
    // What "FlyingVacuums.scr /list-modules" prints, cut down.
    private const string Modules = """
        { "version": 1, "default": "vacuums", "modules": [
          { "id": "vacuums", "name": "Vacuums", "description": "d", "options": [
            { "key": "style", "label": "Flight", "kind": "choice", "default": "mix",
              "choices": [ { "value": "wings", "label": "Wings" }, { "value": "mix", "label": "Mix" } ] },
            { "key": "count", "label": "Vacuums", "kind": "number", "default": 11, "min": 1, "max": 24, "step": 1 } ] },
          { "id": "starfield", "name": "Star Field", "description": "d", "options": [] } ] }
        """;

    private static string TempFolder()
    {
        var folder = Path.Combine(Path.GetTempPath(), "fv-host-tests-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(folder);
        return folder;
    }

    [TestMethod]
    public void Token_IsMadeOnceAndKept()
    {
        var path = Path.Combine(TempFolder(), "token");
        var first = AccessToken.LoadOrCreate(path);
        Assert.AreEqual(64, first.Length);
        Assert.AreEqual(first, AccessToken.LoadOrCreate(path));
        Assert.IsTrue(AccessToken.Matches(first, first));
        Assert.IsFalse(AccessToken.Matches(first, first[..63] + "x"));
        Assert.IsFalse(AccessToken.Matches(first, null));
    }

    [TestMethod]
    public void Settings_RememberKeepsWhatItDoesNotKnow()
    {
        var path = Path.Combine(TempFolder(), "settings.json");
        File.WriteAllText(path, """{"version":1,"module":"starfield","host":{"x":1},"modules":{"vacuums":{"speed":2},"starfield":{"speed":1}}}""");
        SettingsFile.Remember(path, "vacuums", new Dictionary<string, JsonNode?> { ["count"] = 5, ["style"] = "wings" });
        var doc = JsonNode.Parse(File.ReadAllText(path))!;
        Assert.AreEqual("vacuums", doc["module"]!.GetValue<string>());
        Assert.AreEqual(1, doc["host"]!["x"]!.GetValue<int>());
        Assert.AreEqual(2, doc["modules"]!["vacuums"]!["speed"]!.GetValue<int>());
        Assert.AreEqual(5, doc["modules"]!["vacuums"]!["count"]!.GetValue<int>());
        Assert.AreEqual("wings", doc["modules"]!["vacuums"]!["style"]!.GetValue<string>());
        Assert.AreEqual(1, doc["modules"]!["starfield"]!["speed"]!.GetValue<int>());
    }

    [TestMethod]
    public void Settings_RememberMakesTheFile()
    {
        var path = Path.Combine(TempFolder(), "new", "settings.json");
        SettingsFile.Remember(path, "starfield", new Dictionary<string, JsonNode?>());
        var doc = JsonNode.Parse(File.ReadAllText(path))!;
        Assert.AreEqual(1, doc["version"]!.GetValue<int>());
        Assert.AreEqual("starfield", doc["module"]!.GetValue<string>());
    }

    [TestMethod]
    public void Catalog_ChecksModulesAndOptions()
    {
        var catalog = ModuleCatalog.Parse(Modules);
        Assert.AreEqual("vacuums", catalog.DefaultId);
        var options = JsonSerializer.Deserialize<Dictionary<string, JsonElement>>("""{"style":"wings","count":5}""");
        var clean = catalog.Check("vacuums", options);
        Assert.AreEqual("wings", ModuleCatalog.ToText(clean["style"]));
        Assert.AreEqual("5", ModuleCatalog.ToText(clean["count"]));

        string Refusal(string module, string json) => Assert.ThrowsExactly<HostException>(() =>
            catalog.Check(module, JsonSerializer.Deserialize<Dictionary<string, JsonElement>>(json))).Message;
        StringAssert.Contains(Refusal("mystify", "{}"), "vacuums, starfield");
        StringAssert.Contains(Refusal("vacuums", """{"colour":"red"}"""), "style, count");
        StringAssert.Contains(Refusal("vacuums", """{"style":"jets"}"""), "wings, mix");
        StringAssert.Contains(Refusal("vacuums", """{"count":99}"""), "from 1 to 24");
        StringAssert.Contains(Refusal("vacuums", """{"count":"lots"}"""), "from 1 to 24");
    }

    private static int FreePort()
    {
        var listener = new TcpListener(IPAddress.Loopback, 0);
        listener.Start();
        var port = ((IPEndPoint)listener.LocalEndpoint).Port;
        listener.Stop();
        return port;
    }

    private static async Task<(Microsoft.AspNetCore.Builder.WebApplication App, int Port, string Token)> StartServer()
    {
        var token = AccessToken.LoadOrCreate(Path.Combine(TempFolder(), "token"));
        var link = new SaverLink("FlyingVacuums-test-" + Guid.NewGuid().ToString("N"));
        var control = new SaverControl(link, () => null, Path.Combine(TempFolder(), "settings.json"));
        var port = FreePort();
        var app = McpWebHost.Build(control, new SceneDrafts(control, TempFolder()), token, port);
        await app.StartAsync();
        return (app, port, token);
    }

    private static HttpRequestMessage Post(int port, string? token, string body, string? host = null, string? origin = null)
    {
        var request = new HttpRequestMessage(HttpMethod.Post, $"http://127.0.0.1:{port}/mcp")
        {
            Content = new StringContent(body, Encoding.UTF8, "application/json"),
        };
        request.Headers.Accept.ParseAdd("application/json");
        request.Headers.Accept.ParseAdd("text/event-stream");
        if (token is not null) request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", token);
        if (host is not null) request.Headers.Host = host;
        if (origin is not null) request.Headers.Add("Origin", origin);
        return request;
    }

    private const string Initialize = """
        {"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"test","version":"1"}}}
        """;

    [TestMethod]
    public async Task Http_NeedsTheTokenAndThisAddress()
    {
        var (app, port, token) = await StartServer();
        await using var _ = app;
        using var http = new HttpClient();
        Assert.AreEqual(HttpStatusCode.Unauthorized, (await http.SendAsync(Post(port, null, Initialize))).StatusCode);
        Assert.AreEqual(HttpStatusCode.Unauthorized, (await http.SendAsync(Post(port, new string('0', 64), Initialize))).StatusCode);
        Assert.AreEqual(HttpStatusCode.MisdirectedRequest,
            (await http.SendAsync(Post(port, token, Initialize, host: $"evil.example:{port}"))).StatusCode);
        Assert.AreEqual(HttpStatusCode.Forbidden,
            (await http.SendAsync(Post(port, token, Initialize, origin: "http://evil.example"))).StatusCode);
        var ok = await http.SendAsync(Post(port, token, Initialize, origin: $"http://localhost:{port}"));
        Assert.AreEqual(HttpStatusCode.OK, ok.StatusCode);
        StringAssert.Contains(await ok.Content.ReadAsStringAsync(), "flying-vacuums");
    }

    [TestMethod]
    public async Task Relay_PassesMessagesAndListsTheTools()
    {
        var (app, port, token) = await StartServer();
        await using var _ = app;
        var tokenPath = Path.Combine(TempFolder(), "token");
        File.WriteAllText(tokenPath, token);
        var input = new StringReader(string.Join("\n",
            Initialize.Trim(),
            """{"jsonrpc":"2.0","method":"notifications/initialized"}""",
            """{"jsonrpc":"2.0","id":2,"method":"tools/list"}""",
            """{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"get_status","arguments":{}}}""")
            + "\n");
        var output = new StringWriter();
        await StdioRelay.RunAsync(input, output, new Uri($"http://127.0.0.1:{port}/mcp"), tokenPath, () => false);
        var lines = output.ToString().Split('\n', StringSplitOptions.RemoveEmptyEntries);
        Assert.HasCount(3, lines);
        var tools = JsonNode.Parse(lines[1])!["result"]!["tools"]!.AsArray().Select(t => t!["name"]!.GetValue<string>()).ToList();
        CollectionAssert.AreEquivalent(
            new[]
            {
                "get_status", "list_modules", "start_saver", "stop_saver", "black_screen", "snapshot",
                "get_module_format", "submit_module", "preview_module", "list_drafts",
            }, tools);
        var status = JsonNode.Parse(lines[2])!["result"]!["content"]![0]!["text"]!.GetValue<string>();
        StringAssert.Contains(status, "\"running\": false");
    }

    [TestMethod]
    public async Task Relay_SaysWhenThereIsNoHost()
    {
        var input = new StringReader(Initialize.Trim() + "\n");
        var output = new StringWriter();
        var asked = false;
        await StdioRelay.RunAsync(input, output, new Uri($"http://127.0.0.1:{FreePort()}/mcp"),
            Path.Combine(TempFolder(), "token"), () => asked = true, TimeSpan.FromSeconds(1));
        Assert.IsTrue(asked);
        var error = JsonNode.Parse(output.ToString())!;
        Assert.AreEqual(1, error["id"]!.GetValue<int>());
        StringAssert.Contains(error["error"]!["message"]!.GetValue<string>(), "not running");
    }

    [TestMethod]
    public void SetupCommand_QuotesThePath()
    {
        Assert.AreEqual("claude mcp add --scope user flying-vacuums -- \"C:\\A B\\FlyingVacuums.Host.exe\" mcp",
            TrayApp.SetupCommand(@"C:\A B\FlyingVacuums.Host.exe"));
    }
}
