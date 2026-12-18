using System.Diagnostics;
using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace FlyingVacuums.Host;

/// <summary>
/// What the MCP tools and the tray menu do: start, stop, black out and picture the screen saver, through the pipe
/// when it runs, or by starting FlyingVacuums.scr when it doesn't. A start from here wins over the activity rules
/// until the saver ends; a black screen lasts as long as asked, then the rules decide again.
/// </summary>
internal sealed class SaverControl(SaverLink link, Func<string?> findSaver, string settingsPath)
{
    private static readonly TimeSpan CommandTimeout = TimeSpan.FromSeconds(10);
    private static readonly TimeSpan StartTimeout = TimeSpan.FromSeconds(20);
    private readonly Lock gate = new();
    private (string Path, DateTime Written, ModuleCatalog Catalog)? cached;

    public SaverLink Link => link;

    public string SaverPath => findSaver() ?? throw new HostException(
        "FlyingVacuums.scr was not found next to the host or in its install folder. Install Before Light Flying Vacuums first.");

    /// <summary>The module list, asked of the saver once and again whenever the .scr changes.</summary>
    public ModuleCatalog Catalog()
    {
        var path = SaverPath;
        var written = File.GetLastWriteTimeUtc(path);
        lock (gate)
        {
            if (cached is { } c && c.Path == path && c.Written == written) return c.Catalog;
        }
        var catalog = ModuleCatalog.Load(path);
        lock (gate) cached = (path, written, catalog);
        return catalog;
    }

    /// <summary>Asks the saver for the module list again next time (a scene was approved).</summary>
    public void ForgetCatalog()
    {
        lock (gate) cached = null;
    }

    /// <summary>The status, asked of the running saver now (its own reports come only every 10 seconds).</summary>
    public async Task<JsonObject> StatusAsync()
    {
        if (link.Status is null) return Status();
        try
        {
            return await FreshStatusAsync().ConfigureAwait(false);
        }
        catch (HostException)
        {
            return Status(); // it went away meanwhile
        }
    }

    public JsonObject Status()
    {
        var status = link.Status;
        var result = new JsonObject { ["running"] = status is not null };
        if (status is not null)
        {
            status.Remove("event");
            foreach (var (key, value) in status.ToList())
            {
                status.Remove(key);
                result[key] = value;
            }
        }
        else
        {
            result["saved_module"] = SavedModule() ?? "(the default)";
        }
        result["saver_program"] = findSaver();
        result["mcp_url"] = HostDefaults.McpUrl.ToString();
        return result;
    }

    /// <summary>
    /// Starts the saver, or switches the running one to another module. "remember: default" also saves the module and
    /// options as the screen saver's own settings.
    /// </summary>
    public async Task<JsonObject> StartAsync(string? module, IReadOnlyDictionary<string, JsonElement>? options, string remember)
    {
        if (remember is not ("once" or "default"))
            throw new HostException("remember takes 'once' (this run only) or 'default' (from now on).");
        var running = link.Status;
        var catalog = Catalog();
        module ??= options is { Count: > 0 } || remember == "default"
            ? running?["module"]?.GetValue<string>() ?? SavedModule() ?? catalog.DefaultId
            : null;
        var clean = module is null ? new Dictionary<string, JsonNode?>() : catalog.Check(module, options);
        if (remember == "default" && module is not null)
        {
            SettingsFile.Remember(settingsPath, module, clean);
            HostLog.Write($"saved {module} as the default");
        }

        if (running is not null)
        {
            var answer = module is null
                ? await link.SendAsync("resume", null, CommandTimeout).ConfigureAwait(false)
                : await link.SendAsync("module", new JsonObject
                {
                    ["module"] = module,
                    ["options"] = new JsonObject(clean.Select(kv => KeyValuePair.Create(kv.Key, kv.Value?.DeepClone()))),
                }, CommandTimeout).ConfigureAwait(false);
            Check(answer);
            await Task.Delay(300).ConfigureAwait(false); // the saver changes mode on its next frame
            return Done("switched", await FreshStatusAsync().ConfigureAwait(false));
        }

        var arguments = new List<string> { "/s", "/mode", "full" };
        if (module is not null) arguments.AddRange(["/module", module]);
        foreach (var (key, value) in clean) arguments.AddRange(["/set", $"{key}={ModuleCatalog.ToText(value)}"]);
        return Done("started", await LaunchAsync(arguments).ConfigureAwait(false));
    }

    public async Task<JsonObject> StopAsync()
    {
        var pid = link.Pid;
        if (pid is null) return new JsonObject { ["result"] = "it was not running" };
        Check(await link.SendAsync("stop", null, CommandTimeout).ConfigureAwait(false));
        try
        {
            using var process = Process.GetProcessById(pid.Value);
            await process.WaitForExitAsync(new CancellationTokenSource(5000).Token).ConfigureAwait(false);
        }
        catch (Exception e) when (e is ArgumentException or OperationCanceledException or InvalidOperationException)
        {
            // Already gone, or slow to close: it has been asked.
        }
        return new JsonObject { ["result"] = "stopped" };
    }

    /// <summary>A black screen for some minutes (then the activity rules decide), or until the saver ends.</summary>
    public async Task<JsonObject> BlackAsync(double? minutes, string? until)
    {
        if (until is not null)
        {
            if (!DateTimeOffset.TryParse(until, CultureInfo.InvariantCulture, DateTimeStyles.AssumeLocal, out var when))
                throw new HostException($"'{until}' is not a time. Give it as 2026-12-16T22:30 (local) or with a zone.");
            minutes = (when - DateTimeOffset.Now).TotalMinutes;
            if (minutes <= 0) throw new HostException($"{until} has already passed.");
        }
        if (minutes is not null && (minutes <= 0 || minutes > 24 * 60))
            throw new HostException("minutes takes a number from 0 to 1440 (a day).");

        if (link.Status is not null)
        {
            var arguments = new JsonObject();
            if (minutes is not null) arguments["minutes"] = minutes;
            Check(await link.SendAsync("black", arguments, CommandTimeout).ConfigureAwait(false));
            await Task.Delay(300).ConfigureAwait(false);
            return Done("black", await FreshStatusAsync().ConfigureAwait(false));
        }
        var launch = new List<string> { "/s", "/mode", "black" };
        if (minutes is not null) launch.AddRange(["/for", ModuleCatalog.Format(minutes.Value)]);
        return Done("black", await LaunchAsync(launch).ConfigureAwait(false));
    }

    /// <summary>A PNG of what the saver shows now; when it isn't running, of the saved module after 3 seconds.</summary>
    public async Task<(byte[] Png, string Note)> SnapshotAsync()
    {
        var status = link.Status;
        if (status is not null)
        {
            if (status["mode"]?.GetValue<string>() == "black")
                throw new HostException("The screen is black (" + (status["reason"]?.GetValue<string>() ?? "") +
                                        "), so there is nothing to picture.");
            var answer = await link.SendAsync("snapshot", null, TimeSpan.FromSeconds(20)).ConfigureAwait(false);
            Check(answer);
            return (Convert.FromBase64String(answer["png"]?.GetValue<string>() ?? ""),
                $"What the screen saver shows now ({status["module"]}).");
        }

        var module = SavedModule() ?? Catalog().DefaultId;
        var file = Path.Combine(Path.GetTempPath(), $"FlyingVacuums-snapshot-{Guid.NewGuid():N}.png");
        try
        {
            var start = new ProcessStartInfo(SaverPath) { UseShellExecute = false, CreateNoWindow = true };
            foreach (var a in new[] { "/snapshot", file, "3", "/module", module }) start.ArgumentList.Add(a);
            using var process = Process.Start(start) ?? throw new HostException("Could not run the screen saver.");
            await process.WaitForExitAsync(new CancellationTokenSource(30_000).Token).ConfigureAwait(false);
            if (process.ExitCode != 0 || !File.Exists(file)) throw new HostException("The screen saver could not make a picture.");
            return (await File.ReadAllBytesAsync(file).ConfigureAwait(false),
                $"The screen saver is not running: this is {module} after 3 seconds, with its default options.");
        }
        finally
        {
            File.Delete(file);
        }
    }

    private async Task<JsonObject> LaunchAsync(List<string> arguments)
    {
        var start = new ProcessStartInfo(SaverPath) { UseShellExecute = false }; // the shell would run a .scr as "/S"
        foreach (var a in arguments) start.ArgumentList.Add(a);
        using var process = Process.Start(start) ?? throw new HostException("Could not start the screen saver.");
        HostLog.Write($"started saver {process.Id}: {string.Join(' ', arguments)}");
        if (!await link.WaitForHelloAsync(process.Id, StartTimeout).ConfigureAwait(false))
        {
            if (process.HasExited)
                throw new HostException($"The screen saver stopped at once (exit code {process.ExitCode}).");
            throw new HostException("The screen saver started but did not connect to the host.");
        }
        return Status();
    }

    private async Task<JsonObject> FreshStatusAsync()
    {
        var answer = await link.SendAsync("status", null, CommandTimeout).ConfigureAwait(false);
        var status = Status();
        if (answer["status"] is JsonObject fresh)
            foreach (var (key, value) in fresh.ToList())
            {
                fresh.Remove(key);
                status[key] = value;
            }
        return status;
    }

    private string? SavedModule()
    {
        try
        {
            return JsonNode.Parse(File.ReadAllText(settingsPath))?["module"]?.GetValue<string>();
        }
        catch (Exception e) when (e is IOException or JsonException or UnauthorizedAccessException or InvalidOperationException)
        {
            return null;
        }
    }

    private static void Check(JsonObject answer)
    {
        if (answer["ok"]?.GetValue<bool>() != true)
            throw new HostException(answer["error"]?.GetValue<string>() ?? "The screen saver refused.");
    }

    private static JsonObject Done(string result, JsonObject status)
    {
        var done = new JsonObject { ["result"] = result };
        foreach (var (key, value) in status.ToList())
        {
            status.Remove(key);
            done[key] = value;
        }
        return done;
    }
}

/// <summary>Finds FlyingVacuums.scr: next to the host, then where /install puts it.</summary>
internal static class SaverLocator
{
    public static string? Find()
    {
        string[] candidates =
        [
            Path.Combine(AppContext.BaseDirectory, "FlyingVacuums.scr"),
            Path.Combine(HostDefaults.InstalledFolder, "FlyingVacuums.scr"),
        ];
        return candidates.FirstOrDefault(File.Exists);
    }
}
