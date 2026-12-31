using System.Text.Json;
using System.Text.Json.Nodes;

namespace FlyingVacuums.Host;

/// <summary>
/// approved.json: the ids of the added modules a person approved, {"version": 1, "modules": [id, ...]}. The saver
/// plays only these from the modules folder. Without the file it plays every folder there, as versions before it
/// did, so the first list is made from those. Not safe for several threads at once: SceneDrafts holds a lock.
/// </summary>
internal sealed class ApprovedModules(string path, string modulesFolder)
{
    /// <summary>Makes the list from the folders already there, if there is no list yet.</summary>
    public void EnsureExists()
    {
        if (File.Exists(path)) return;
        Save(Directory.Exists(modulesFolder)
            ? Directory.GetDirectories(modulesFolder)
                .Where(f => File.Exists(Path.Combine(f, "scene.json"))).Select(f => Path.GetFileName(f)!)
                .Where(id => SceneDrafts.IdPattern().IsMatch(id))
            : []);
    }

    /// <summary>The ids. A list that is not sound counts as empty, for the saver too.</summary>
    public HashSet<string> Load()
    {
        EnsureExists();
        try
        {
            var ids = JsonNode.Parse(File.ReadAllText(path))?["modules"]?.AsArray().Select(n => n!.GetValue<string>());
            return new HashSet<string>(ids ?? [], StringComparer.Ordinal);
        }
        catch (Exception e) when (e is JsonException or InvalidOperationException or NullReferenceException)
        {
            return new HashSet<string>(StringComparer.Ordinal);
        }
    }

    public void Save(IEnumerable<string> ids)
    {
        var doc = new JsonObject
        {
            ["version"] = 1,
            ["modules"] = new JsonArray(ids.Order(StringComparer.Ordinal).Select(id => (JsonNode?)JsonValue.Create(id)).ToArray()),
        };
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        var temp = path + ".tmp";
        File.WriteAllText(temp, doc.ToJsonString(new JsonSerializerOptions { WriteIndented = true }) + "\n");
        File.Move(temp, path, overwrite: true);
    }
}
