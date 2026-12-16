using System.Text.Json;
using System.Text.Json.Nodes;

namespace FlyingVacuums.Host;

/// <summary>
/// The saver's settings.json, written by the host for start_saver's "remember: default". Same shape as the saver's
/// (core/settings_model.h): {"version": 1, "module": id, "modules": {id: {key: value}}}. Keys the host doesn't
/// know are kept, and the file is written to a temporary file first, then moved over the old one.
/// </summary>
internal static class SettingsFile
{
    public static void Remember(string path, string module, IReadOnlyDictionary<string, JsonNode?> options)
    {
        JsonObject doc;
        try
        {
            doc = JsonNode.Parse(File.ReadAllText(path)) as JsonObject ?? new JsonObject();
        }
        catch (Exception e) when (e is IOException or JsonException or UnauthorizedAccessException)
        {
            doc = new JsonObject();
        }
        doc["version"] ??= 1;
        doc["module"] = module;
        if (doc["modules"] is not JsonObject modules)
        {
            modules = new JsonObject();
            doc["modules"] = modules;
        }
        if (modules[module] is not JsonObject saved)
        {
            saved = new JsonObject();
            modules[module] = saved;
        }
        foreach (var (key, value) in options) saved[key] = value?.DeepClone();

        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        var temp = path + ".tmp";
        File.WriteAllText(temp, doc.ToJsonString(new JsonSerializerOptions { WriteIndented = true }) + "\n");
        File.Move(temp, path, overwrite: true);
    }
}
