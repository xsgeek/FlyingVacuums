using System.IO.Compression;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;

namespace FlyingVacuums.Host;

/// <summary>
/// A module as people share it: a zip of scene.json and its SVG pictures (docs/scene-format.md). Reading one only
/// takes text into memory. Nothing is unpacked to disk, and no path in the zip is ever used as a path here. What it
/// holds is then checked like any submitted module (SceneDrafts.SubmitAsync).
/// </summary>
internal static partial class ModuleZip
{
    public const long MaxZipBytes = 4 * 1024 * 1024;
    public const int MaxFiles = 128;

    public sealed record Module(JsonObject Scene, Dictionary<string, string> Pictures);

    /// <exception cref="HostException">Says what is wrong with the zip.</exception>
    public static Module Read(string path)
    {
        using var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read);
        if (file.Length > MaxZipBytes) throw new HostException("The zip is too big for a module (at most 4 MB).");
        try
        {
            using var zip = new ZipArchive(file, ZipArchiveMode.Read);
            if (zip.Entries.Count > MaxFiles) throw new HostException($"The zip has too many files (at most {MaxFiles}).");
            var texts = new Dictionary<string, string>(StringComparer.Ordinal);
            string? folder = null; // the one folder everything may be in; "" for none
            foreach (var entry in zip.Entries)
            {
                var name = entry.FullName.Replace('\\', '/');
                if (IsSystemFile(name)) continue;
                var parts = name.TrimEnd('/').Split('/');
                if (parts.Length > 2 || parts.Any(p => p.Length == 0 || p is "." or ".." || p.Contains(':')))
                    throw Unexpected(name);
                if (name.EndsWith('/'))
                {
                    if (parts.Length > 1) throw Unexpected(name);
                    continue;
                }
                var inside = parts.Length == 2 ? parts[0] : "";
                folder ??= inside;
                if (folder != inside) throw new HostException("Put scene.json and its pictures together, at the top of the zip or in one folder.");
                if (!IsWanted(parts[^1], name)) continue;
                using var stream = entry.Open();
                if (!texts.TryAdd(parts[^1], ReadText(stream, parts[^1])))
                    throw new HostException($"The zip has '{parts[^1]}' twice.");
            }
            return FromTexts(texts);
        }
        catch (Exception e) when (e is InvalidDataException or NotSupportedException)
        {
            throw new HostException("The zip could not be read: it is damaged, protected by a password, or not a zip.");
        }
    }

    /// <summary>The same for a module's folder.</summary>
    /// <exception cref="HostException">Says what is wrong with the folder.</exception>
    public static Module ReadFolder(string folder)
    {
        var texts = new Dictionary<string, string>(StringComparer.Ordinal);
        foreach (var item in new DirectoryInfo(folder).EnumerateFileSystemInfos().Take(MaxFiles + 1))
        {
            if (IsSystemFile(item.Name)) continue;
            if (item is not FileInfo file || file.Attributes.HasFlag(FileAttributes.ReparsePoint)) throw Unexpected(item.Name);
            if (!IsWanted(file.Name, file.Name)) continue;
            using var stream = new FileStream(file.FullName, FileMode.Open, FileAccess.Read, FileShare.Read);
            texts[file.Name] = ReadText(stream, file.Name);
        }
        return FromTexts(texts);
    }

    /// <summary>Saves a module's folder as a zip to share: scene.json and the pictures it names, nothing else.</summary>
    public static void Write(string folder, string path)
    {
        var scene = File.ReadAllBytes(Path.Combine(folder, "scene.json"));
        var files = new List<(string Name, byte[] Data)> { ("scene.json", scene) };
        var pictures = (Parse(new UTF8Encoding(false).GetString(scene))["pictures"] as JsonArray ?? [])
            .Select(p => p?["file"]?.GetValue<string>() ?? "").Distinct(StringComparer.Ordinal);
        foreach (var name in pictures)
        {
            if (!SceneDrafts.FilePattern().IsMatch(name)) throw new HostException($"'{name}' is not a picture's file name.");
            files.Add((name, File.ReadAllBytes(Path.Combine(folder, name))));
        }
        // Written beside the target, then moved over it, so a failed write leaves an older zip as it was.
        var temp = path + ".tmp";
        try
        {
            using (var zip = new ZipArchive(File.Create(temp), ZipArchiveMode.Create))
                foreach (var (name, data) in files)
                {
                    using var stream = zip.CreateEntry(name).Open();
                    stream.Write(data);
                }
            File.Move(temp, path, overwrite: true);
        }
        finally
        {
            File.Delete(temp);
        }
    }

    // What macOS and Windows add to folders and zips by themselves.
    private static bool IsSystemFile(string name) =>
        name.StartsWith("__MACOSX/", StringComparison.Ordinal) ||
        name[(name.LastIndexOf('/') + 1)..] is ".DS_Store" or "Thumbs.db" or "desktop.ini";

    // True for a file to read, false for one to pass over (a read-me or licence).
    private static bool IsWanted(string file, string name)
    {
        if (file == "scene.json" || SceneDrafts.FilePattern().IsMatch(file)) return true;
        if (NotesPattern().IsMatch(file)) return false;
        throw Unexpected(name);
    }

    private static HostException Unexpected(string name) => new(
        $"'{(name.Length > 60 ? name[..60] + "…" : name)}' does not belong in a module: only scene.json, .svg pictures " +
        "(lower-case names), and a README or LICENSE.");

    // Counts what is really unpacked; the sizes a zip states can be false.
    private static string ReadText(Stream stream, string name)
    {
        var limit = name == "scene.json" ? SceneDrafts.MaxSceneBytes : SvgCheck.MaxBytes;
        var buffer = new byte[limit + 1];
        var read = stream.ReadAtLeast(buffer, buffer.Length, throwOnEndOfStream: false);
        if (read > limit) throw new HostException($"{name}: at most {limit / 1024} KB.");
        ReadOnlySpan<byte> bytes = buffer.AsSpan(0, read);
        if (bytes.StartsWith("\uFEFF"u8)) bytes = bytes[3..];
        try
        {
            return new UTF8Encoding(false, throwOnInvalidBytes: true).GetString(bytes);
        }
        catch (DecoderFallbackException)
        {
            throw new HostException($"{name}: not UTF-8 text.");
        }
    }

    private static Module FromTexts(Dictionary<string, string> texts)
    {
        if (!texts.Remove("scene.json", out var scene)) throw new HostException("There is no scene.json in it, so it is not a module.");
        return new Module(Parse(scene), texts);
    }

    private static JsonObject Parse(string text)
    {
        try
        {
            return JsonNode.Parse(text, documentOptions: new JsonDocumentOptions { AllowDuplicateProperties = false }) as JsonObject
                   ?? throw new HostException("scene.json: not a JSON object.");
        }
        catch (JsonException e)
        {
            throw new HostException($"scene.json: not valid JSON (line {e.LineNumber + 1}).");
        }
    }

    [GeneratedRegex(@"^(readme|license|licence)(\.(txt|md))?$", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex NotesPattern();
}
