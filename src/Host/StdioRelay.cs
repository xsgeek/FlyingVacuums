using System.Diagnostics;
using System.Net;
using System.Net.Http.Headers;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace FlyingVacuums.Host;

/// <summary>
/// "FlyingVacuums.Host.exe mcp": MCP over standard input and output, for clients that start their servers. Each
/// message is passed to the host's HTTP endpoint with the token, and each answer is written back on one line. If
/// the host isn't running, this starts it and waits for it, so a client may start before the host does.
/// </summary>
internal static class StdioRelay
{
    private static readonly TimeSpan HostStartTimeout = TimeSpan.FromSeconds(30);

    public static async Task<int> RunAsync(TextReader input, TextWriter output, Uri endpoint, string tokenPath,
        Func<bool> startHost, TimeSpan? hostStartTimeout = null)
    {
        using var http = new HttpClient { Timeout = TimeSpan.FromMinutes(2) };
        string? session = null;
        var hostStarted = false;
        while (await input.ReadLineAsync().ConfigureAwait(false) is { } line)
        {
            if (string.IsNullOrWhiteSpace(line)) continue;
            JsonNode? id = null;
            try
            {
                id = (JsonNode.Parse(line) as JsonObject)?["id"]?.DeepClone();
            }
            catch (JsonException)
            {
            }

            var deadline = DateTime.UtcNow + (hostStartTimeout ?? HostStartTimeout);
            var triedFreshToken = false;
            while (true)
            {
                try
                {
                    AccessToken.TryLoad(tokenPath, out var token);
                    using var request = new HttpRequestMessage(HttpMethod.Post, endpoint)
                    {
                        Content = new StringContent(line, Encoding.UTF8, "application/json"),
                    };
                    request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", token);
                    request.Headers.Accept.ParseAdd("application/json");
                    request.Headers.Accept.ParseAdd("text/event-stream");
                    if (session is not null) request.Headers.Add("Mcp-Session-Id", session);
                    using var response = await http.SendAsync(request, HttpCompletionOption.ResponseHeadersRead).ConfigureAwait(false);
                    if (response.StatusCode == HttpStatusCode.Unauthorized && !triedFreshToken)
                    {
                        triedFreshToken = true; // the host may have just made the token
                        await Task.Delay(500).ConfigureAwait(false);
                        continue;
                    }
                    if (response.Headers.TryGetValues("Mcp-Session-Id", out var ids)) session = ids.FirstOrDefault();
                    if (!response.IsSuccessStatusCode)
                    {
                        if (id is not null)
                            await WriteError(output, id, $"The host answered {(int)response.StatusCode}.").ConfigureAwait(false);
                        break;
                    }
                    await Relay(response, output).ConfigureAwait(false);
                    break;
                }
                catch (HttpRequestException) when (!hostStarted)
                {
                    // Not running: start it, and wait for it from now.
                    hostStarted = true;
                    if (startHost()) deadline = DateTime.UtcNow + (hostStartTimeout ?? HostStartTimeout);
                }
                catch (HttpRequestException) when (DateTime.UtcNow < deadline)
                {
                    await Task.Delay(500).ConfigureAwait(false);
                }
                catch (Exception e) when (e is HttpRequestException or TaskCanceledException)
                {
                    if (id is not null)
                        await WriteError(output, id,
                            $"{HostDefaults.ProductName} host is not running at {endpoint} and could not be started.").ConfigureAwait(false);
                    break;
                }
            }
        }
        return 0;
    }

    /// <summary>Copies an answer: plain JSON, or the data of each server-sent event.</summary>
    internal static async Task Relay(HttpResponseMessage response, TextWriter output)
    {
        var type = response.Content.Headers.ContentType?.MediaType;
        if (type == "text/event-stream")
        {
            using var reader = new StreamReader(await response.Content.ReadAsStreamAsync().ConfigureAwait(false));
            var data = new StringBuilder();
            while (await reader.ReadLineAsync().ConfigureAwait(false) is { } line)
            {
                if (line.Length == 0)
                {
                    if (data.Length > 0) await WriteLine(output, data.ToString()).ConfigureAwait(false);
                    data.Clear();
                }
                else if (line.StartsWith("data:", StringComparison.Ordinal))
                {
                    if (data.Length > 0) data.Append('\n');
                    data.Append(line.AsSpan(line.StartsWith("data: ", StringComparison.Ordinal) ? 6 : 5));
                }
            }
            if (data.Length > 0) await WriteLine(output, data.ToString()).ConfigureAwait(false);
        }
        else
        {
            var body = await response.Content.ReadAsStringAsync().ConfigureAwait(false);
            if (!string.IsNullOrWhiteSpace(body)) await WriteLine(output, body).ConfigureAwait(false);
        }
    }

    // One message per line: JSON that spans lines is written again on one.
    private static async Task WriteLine(TextWriter output, string json)
    {
        if (json.Contains('\n'))
        {
            try
            {
                json = JsonNode.Parse(json)?.ToJsonString() ?? json;
            }
            catch (JsonException)
            {
            }
        }
        await output.WriteAsync(json + "\n").ConfigureAwait(false);
        await output.FlushAsync().ConfigureAwait(false);
    }

    private static Task WriteError(TextWriter output, JsonNode id, string message) =>
        WriteLine(output, new JsonObject
        {
            ["jsonrpc"] = "2.0",
            ["id"] = id,
            ["error"] = new JsonObject { ["code"] = -32000, ["message"] = message },
        }.ToJsonString());

    /// <summary>Starts the tray host (this program with no arguments), without handing it our standard streams.</summary>
    public static bool StartHost()
    {
        try
        {
            var path = Environment.ProcessPath;
            if (path is null) return false;
            // Through the shell, so the host doesn't inherit the client's pipes and keep them open after we exit.
            using var process = Process.Start(new ProcessStartInfo(path) { UseShellExecute = true });
            return process is not null;
        }
        catch (System.ComponentModel.Win32Exception)
        {
            return false;
        }
    }
}
