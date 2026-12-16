using System.Diagnostics;
using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace FlyingVacuums.Host;

/// <summary>One option of a module, as "FlyingVacuums.scr /list-modules" describes it.</summary>
internal sealed record ModuleOption(string Key, string Kind, IReadOnlyList<string> Choices, double Min, double Max);

/// <summary>
/// The modules and their options, asked of the screen saver itself ("/list-modules"), so the list has one source.
/// </summary>
internal sealed class ModuleCatalog
{
    private ModuleCatalog(JsonObject raw, string defaultId, Dictionary<string, List<ModuleOption>> modules)
    {
        Raw = raw;
        DefaultId = defaultId;
        Modules = modules;
    }

    /// <summary>The list as the saver printed it, for list_modules.</summary>
    public JsonObject Raw { get; }
    public string DefaultId { get; }
    public IReadOnlyDictionary<string, List<ModuleOption>> Modules { get; }

    public static ModuleCatalog Parse(string json)
    {
        var raw = JsonNode.Parse(json) as JsonObject ?? throw new HostException("The module list is not a JSON object.");
        var modules = new Dictionary<string, List<ModuleOption>>(StringComparer.Ordinal);
        foreach (var module in raw["modules"]?.AsArray() ?? [])
        {
            var options = new List<ModuleOption>();
            foreach (var o in module?["options"]?.AsArray() ?? [])
            {
                var choices = o?["choices"]?.AsArray().Select(c => c?["value"]?.GetValue<string>() ?? "").ToList() ?? [];
                options.Add(new ModuleOption(o?["key"]?.GetValue<string>() ?? "", o?["kind"]?.GetValue<string>() ?? "",
                    choices, o?["min"]?.GetValue<double>() ?? 0, o?["max"]?.GetValue<double>() ?? 0));
            }
            modules[module?["id"]?.GetValue<string>() ?? ""] = options;
        }
        return new ModuleCatalog(raw, raw["default"]?.GetValue<string>() ?? "", modules);
    }

    /// <summary>Runs the saver with /list-modules and reads what it prints.</summary>
    public static ModuleCatalog Load(string saverPath)
    {
        var start = new ProcessStartInfo(saverPath)
        {
            UseShellExecute = false, // a .scr opened by the shell always runs as "/S"
            RedirectStandardOutput = true,
            CreateNoWindow = true,
        };
        start.ArgumentList.Add("/list-modules");
        using var process = Process.Start(start) ?? throw new HostException("Could not run the screen saver.");
        var text = process.StandardOutput.ReadToEnd();
        if (!process.WaitForExit(10_000)) throw new HostException("The screen saver did not list its modules in time.");
        return Parse(text);
    }

    /// <summary>
    /// Checks a module and its options. Returns the options as they should be saved (choices as strings, numbers as
    /// numbers) and as text for the saver's "/set key=value".
    /// </summary>
    /// <exception cref="HostException">Says exactly what is wrong.</exception>
    public Dictionary<string, JsonNode?> Check(string module, IReadOnlyDictionary<string, JsonElement>? options)
    {
        if (!Modules.TryGetValue(module, out var known))
            throw new HostException($"There is no module '{module}'. The modules are: {string.Join(", ", Modules.Keys)}.");
        var clean = new Dictionary<string, JsonNode?>(StringComparer.Ordinal);
        foreach (var (key, value) in options ?? new Dictionary<string, JsonElement>())
        {
            var option = known.Find(o => o.Key == key) ?? throw new HostException(
                $"Module '{module}' has no option '{key}'. Its options are: {string.Join(", ", known.Select(o => o.Key))}.");
            if (option.Kind == "choice")
            {
                var text = value.ValueKind == JsonValueKind.String ? value.GetString() : null;
                if (text is null || !option.Choices.Contains(text))
                    throw new HostException($"Option '{key}' takes one of: {string.Join(", ", option.Choices)}.");
                clean[key] = text;
            }
            else
            {
                double number = double.NaN;
                var ok = value.ValueKind == JsonValueKind.Number ? value.TryGetDouble(out number)
                    : value.ValueKind == JsonValueKind.String &&
                      double.TryParse(value.GetString(), NumberStyles.Float, CultureInfo.InvariantCulture, out number);
                if (!ok || !double.IsFinite(number) || number < option.Min || number > option.Max)
                    throw new HostException(
                        $"Option '{key}' takes a number from {Format(option.Min)} to {Format(option.Max)}.");
                clean[key] = number;
            }
        }
        return clean;
    }

    public static string Format(double value) => value.ToString("R", CultureInfo.InvariantCulture);

    /// <summary>The value of a checked option as the saver's "/set" text.</summary>
    public static string ToText(JsonNode? value) =>
        value is JsonValue v && v.TryGetValue(out double d) ? Format(d) : value?.GetValue<string>() ?? "";
}
