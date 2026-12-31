using System.Diagnostics;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;

namespace FlyingVacuums.Host;

/// <summary>
/// Modules made of data (scenes), from AI agents or shared as zips. A submitted one becomes a draft in
/// %LOCALAPPDATA%\FlyingVacuums\drafts\&lt;id&gt; and the saver tests it; a preview shows it in a window with Approve and
/// Reject. Only a person's Approve moves a draft into modules\&lt;id&gt; and onto the approved list (approved.json), which
/// is what the saver plays. No tool can approve.
/// </summary>
internal sealed partial class SceneDrafts(SaverControl control, string dataFolder)
{
    public const int MaxPictures = 96;
    public const int MaxTotalPictureBytes = 512 * 1024;
    public const int MaxSceneBytes = 64 * 1024;
    private const long TestMemory = 512L * 1024 * 1024;
    private static readonly TimeSpan TestTimeout = TimeSpan.FromSeconds(60);
    private const int Approved = 10, Rejected = 11;

    private readonly Lock gate = new();
    private readonly SemaphoreSlim submitting = new(1);
    private readonly ApprovedModules approved = new(Path.Combine(dataFolder, "approved.json"), Path.Combine(dataFolder, "modules"));
    private readonly Dictionary<string, string> states = new(StringComparer.Ordinal); // id -> "ready", "previewing", ...

    public string DraftsFolder => Path.Combine(dataFolder, "drafts");
    public string ModulesFolder => Path.Combine(dataFolder, "modules");

    /// <summary>Raised (on a worker thread) when a preview ends, with the draft's id and what the person chose.</summary>
    public event Action<string, string>? Decided;

    public sealed record Submitted(JsonObject Report, byte[]? Png);

    /// <summary>Makes the approved list from the modules already there, if this version runs for the first time.</summary>
    public void EnsureApprovedList()
    {
        lock (gate) approved.EnsureExists();
    }

    public bool IsApproved(string id)
    {
        lock (gate) return approved.Load().Contains(id) && Directory.Exists(Path.Combine(ModulesFolder, id));
    }

    /// <summary>
    /// What was put in the modules folder and is not approved: zips, and folders with a
    /// scene.json that are not on the list. Also forgets approved
    /// modules whose folder is gone, so another one with that id has to be approved again.
    /// </summary>
    public List<string> NewInModulesFolder()
    {
        lock (gate)
        {
            if (!Directory.Exists(ModulesFolder)) return [];
            var ids = approved.Load();
            var folders = Directory.GetDirectories(ModulesFolder);
            if (ids.RemoveWhere(id => !Directory.Exists(Path.Combine(ModulesFolder, id))) > 0)
            {
                approved.Save(ids);
                control.ForgetCatalog();
            }
            return Directory.GetFiles(ModulesFolder)
                .Where(f => Path.GetExtension(f).Equals(".zip", StringComparison.OrdinalIgnoreCase))
                .Concat(folders.Where(f => !ids.Contains(Path.GetFileName(f)) && !f.EndsWith(".old", StringComparison.Ordinal) &&
                                           File.Exists(Path.Combine(f, "scene.json"))))
                .Order(StringComparer.Ordinal).ToList();
        }
    }

    /// <summary>Saves an approved module as a zip to share.</summary>
    public void SaveZip(string id, string path)
    {
        if (!IsApproved(id)) throw new HostException($"There is no approved module '{id}'.");
        ModuleZip.Write(Path.Combine(ModulesFolder, id), path);
    }

    public async Task<Submitted> SubmitAsync(JsonObject? scene, IReadOnlyDictionary<string, string>? pictures)
    {
        await submitting.WaitAsync().ConfigureAwait(false); // one at a time: two may have the same id
        try
        {
            return await SubmitOneAsync(scene, pictures).ConfigureAwait(false);
        }
        finally
        {
            submitting.Release();
        }
    }

    private async Task<Submitted> SubmitOneAsync(JsonObject? scene, IReadOnlyDictionary<string, string>? pictures)
    {
        if (scene is null) throw new HostException("scene is missing: give the contents of scene.json as a JSON object.");
        var id = scene["id"] is JsonValue v && v.TryGetValue(out string? s) ? s : null;
        if (id is null || !IdPattern().IsMatch(id))
            throw new HostException("id: 3 to 32 characters, a lower-case letter, then letters, digits or -.");
        if (!Directory.Exists(Path.Combine(ModulesFolder, id)) && control.Catalog().Modules.ContainsKey(id))
            throw new HostException($"id: '{id}' belongs to a module that comes with the saver; choose another.");
        lock (gate)
        {
            if (states.GetValueOrDefault(id) == "previewing")
                throw new HostException($"'{id}' is being previewed now; wait for the person to choose, then submit again.");
        }

        var errors = new List<string>();
        pictures ??= new Dictionary<string, string>();
        if (pictures.Count is 0 or > MaxPictures) errors.Add($"pictures: give 1 to {MaxPictures} SVG files, by file name");
        var total = 0;
        foreach (var (file, svg) in pictures)
        {
            if (!FilePattern().IsMatch(file) || file.Length > 48 || file.StartsWith('.'))
            {
                errors.Add($"pictures/{file}: a file name of lower-case letters, digits, . _ -, ending in .svg");
                continue;
            }
            total += Encoding.UTF8.GetByteCount(svg);
            errors.AddRange(SvgCheck.Check(file, svg));
        }
        if (total > MaxTotalPictureBytes) errors.Add("pictures: at most 512 KB in all");
        var text = scene.ToJsonString(new JsonSerializerOptions { WriteIndented = true });
        if (Encoding.UTF8.GetByteCount(text) > MaxSceneBytes) errors.Add("scene.json: at most 64 KB");
        if (errors.Count > 0) return new Submitted(Failed(id, errors), null);

        // Written beside the old draft, then swapped in, so a failed write leaves nothing half done.
        Directory.CreateDirectory(DraftsFolder);
        var folder = Path.Combine(DraftsFolder, id);
        var fresh = folder + ".new";
        DeleteFolder(fresh);
        Directory.CreateDirectory(fresh);
        await File.WriteAllTextAsync(Path.Combine(fresh, "scene.json"), text, new UTF8Encoding(false)).ConfigureAwait(false);
        foreach (var (file, svg) in pictures)
            await File.WriteAllTextAsync(Path.Combine(fresh, file), svg, new UTF8Encoding(false)).ConfigureAwait(false);

        var png = Path.Combine(fresh, "preview.png");
        var run = await LimitedProcess.RunAsync(control.SaverPath, ["/test-scene", fresh, png], TestMemory, TestTimeout)
            .ConfigureAwait(false);
        JsonObject report;
        if (run.TimedOut) report = Failed(id, ["the test run took longer than a minute"]);
        else if (JsonNode.Parse(string.IsNullOrWhiteSpace(run.Output) ? "null" : run.Output) is JsonObject r) report = r;
        else report = Failed(id, [$"the test run ended without a report (exit code {run.ExitCode}); it may have used too much memory"]);

        var ok = report["ok"]?.GetValue<bool>() == true && run.ExitCode == 0;
        byte[]? picture = ok && File.Exists(png) ? await File.ReadAllBytesAsync(png).ConfigureAwait(false) : null;
        if (!ok)
        {
            DeleteFolder(fresh);
            report["next"] ??= "Fix these and submit again; get_module_format has the rules.";
            return new Submitted(report, null);
        }
        DeleteFolder(folder);
        Directory.Move(fresh, folder);
        lock (gate) states[id] = "ready";
        report.Remove("snapshot");
        report["draft"] = id;
        report["next"] = "Call preview_module to show it to the person, who chooses Approve or Reject.";
        HostLog.Write($"draft {id} submitted");
        return new Submitted(report, picture);
    }

    /// <summary>Opens the preview window and returns at once; the person's choice comes later (list_drafts).</summary>
    public async Task<JsonObject> PreviewAsync(string id)
    {
        var folder = Path.Combine(DraftsFolder, id);
        if (!IdPattern().IsMatch(id) || !File.Exists(Path.Combine(folder, "scene.json")))
            throw new HostException($"There is no draft '{id}'. Submit it with submit_module first.");
        lock (gate)
        {
            if (states.GetValueOrDefault(id) == "previewing") throw new HostException($"'{id}' is already being previewed.");
            states[id] = "previewing";
        }
        var start = new ProcessStartInfo(control.SaverPath) { UseShellExecute = false }; // the shell would run a .scr as "/S"
        start.ArgumentList.Add("/preview-scene");
        start.ArgumentList.Add(folder);
        Process process;
        try
        {
            process = Process.Start(start) ?? throw new HostException("Could not start the screen saver.");
        }
        catch
        {
            lock (gate) states[id] = "ready";
            throw;
        }
        HostLog.Write($"preview of {id} opened ({process.Id})");
        _ = Task.Run(async () =>
        {
            using (process)
            {
                await process.WaitForExitAsync().ConfigureAwait(false);
                Finish(id, process.ExitCode);
            }
        });
        await Task.Delay(1500).ConfigureAwait(false); // a scene the saver refuses ends at once: say so now
        var state = State(id);
        if (state.StartsWith("failed", StringComparison.Ordinal)) throw new HostException($"The preview could not open ({state}).");
        return new JsonObject
        {
            ["draft"] = id,
            ["state"] = state,
            ["note"] = "A window shows the scene on the person's screen, with Approve and Reject. Only they can choose; " +
                       "list_drafts shows what they chose. An approved scene appears in list_modules.",
        };
    }

    private void Finish(string id, int exitCode)
    {
        string state;
        try
        {
            state = exitCode switch
            {
                Approved => Approve(id),
                Rejected => "rejected",
                _ => $"failed (exit code {exitCode})",
            };
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            state = "approved, but it could not be moved into place: " + e.Message;
        }
        lock (gate) states[id] = state;
        HostLog.Write($"preview of {id}: {state}");
        Decided?.Invoke(id, state);
    }

    internal string Approve(string id)
    {
        var draft = Path.Combine(DraftsFolder, id);
        var target = Path.Combine(ModulesFolder, id);
        Directory.CreateDirectory(ModulesFolder);
        File.Delete(Path.Combine(draft, "preview.png"));
        var old = target + ".old";
        lock (gate)
        {
            // Moved first, then listed: if this stops half way, the module waits for approval again.
            var ids = approved.Load();
            DeleteFolder(old);
            if (Directory.Exists(target)) Directory.Move(target, old);
            Directory.Move(draft, target);
            if (ids.Add(id)) approved.Save(ids);
            DeleteFolder(old);
        }
        control.ForgetCatalog();
        return "approved";
    }

    public string State(string id)
    {
        lock (gate) return states.GetValueOrDefault(id) ?? (Directory.Exists(Path.Combine(DraftsFolder, id)) ? "ready" : "none");
    }

    /// <summary>The drafts and what became of them, and the approved scenes.</summary>
    public JsonObject List()
    {
        var drafts = new JsonArray();
        var seen = new HashSet<string>(StringComparer.Ordinal);
        foreach (var folder in Folders(DraftsFolder))
        {
            var id = Path.GetFileName(folder);
            seen.Add(id);
            drafts.Add(new JsonObject { ["id"] = id, ["name"] = NameIn(folder), ["state"] = State(id) });
        }
        lock (gate)
        {
            foreach (var (id, state) in states)
                if (!seen.Contains(id) && state != "ready") drafts.Add(new JsonObject { ["id"] = id, ["state"] = state });
        }
        var installed = new JsonArray();
        HashSet<string> ids;
        lock (gate) ids = approved.Load();
        foreach (var folder in Folders(ModulesFolder).Where(f => ids.Contains(Path.GetFileName(f))))
            installed.Add(new JsonObject { ["id"] = Path.GetFileName(folder), ["name"] = NameIn(folder) });
        return new JsonObject { ["drafts"] = drafts, ["approved"] = installed };
    }

    public void Delete(string id)
    {
        if (!IdPattern().IsMatch(id)) return;
        lock (gate)
        {
            if (states.GetValueOrDefault(id) == "previewing") return;
            states.Remove(id);
        }
        DeleteFolder(Path.Combine(DraftsFolder, id));
    }

    private static IEnumerable<string> Folders(string root) =>
        Directory.Exists(root)
            ? Directory.GetDirectories(root).Where(f => IdPattern().IsMatch(Path.GetFileName(f))).Order(StringComparer.Ordinal)
            : [];

    private static string NameIn(string folder)
    {
        try
        {
            return JsonNode.Parse(File.ReadAllText(Path.Combine(folder, "scene.json")))?["name"]?.GetValue<string>() ?? "";
        }
        catch (Exception e) when (e is IOException or JsonException or InvalidOperationException)
        {
            return "";
        }
    }

    private static JsonObject Failed(string id, IEnumerable<string> errors) => new()
    {
        ["id"] = id,
        ["ok"] = false,
        ["errors"] = new JsonArray(errors.Select(e => (JsonNode?)JsonValue.Create(e)).ToArray()),
        ["next"] = "Fix these and submit again; get_module_format has the rules.",
    };

    private static void DeleteFolder(string folder)
    {
        if (Directory.Exists(folder)) Directory.Delete(folder, recursive: true);
    }

    [GeneratedRegex("^[a-z][a-z0-9-]{2,31}$")]
    internal static partial Regex IdPattern();

    [GeneratedRegex(@"^[a-z0-9._-]+\.svg$")]
    internal static partial Regex FilePattern();
}
