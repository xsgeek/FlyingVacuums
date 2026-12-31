using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json.Nodes;
using FlyingVacuums.Host;

namespace FlyingVacuums.Host.Tests;

[TestClass]
public sealed class ModuleZipTests
{
    private string data = "";

    [TestInitialize]
    public void MakeFolder()
    {
        data = Path.Combine(Path.GetTempPath(), "fv-zip-tests-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(data);
    }

    [TestCleanup]
    public void DeleteFolder() => Directory.Delete(data, recursive: true);

    private static string Star => SceneTools.Embedded("star-field-ii.star.svg");

    private static string Scene(string id)
    {
        var scene = JsonNode.Parse(SceneTools.Embedded("star-field-ii.scene.json"))!;
        scene["id"] = id;
        return scene.ToJsonString();
    }

    private string Zip(string name, params (string Name, string Text)[] files)
    {
        var path = Path.Combine(data, name);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        using var zip = new ZipArchive(File.Create(path), ZipArchiveMode.Create);
        foreach (var (file, text) in files)
        {
            using var stream = zip.CreateEntry(file).Open();
            stream.Write(Encoding.UTF8.GetBytes(text));
        }
        return path;
    }

    private void Refused(string expected, params (string Name, string Text)[] files)
    {
        var e = Assert.ThrowsExactly<HostException>(() => ModuleZip.Read(Zip("bad.zip", files)));
        StringAssert.Contains(e.Message, expected);
    }

    [TestMethod]
    [DataRow("")]
    [DataRow("my module/")]
    public void AGoodZipIsRead(string folder)
    {
        var files = new List<(string, string)>
        {
            (folder + "scene.json", "\uFEFF" + Scene("zip-test")), (folder + "star.svg", Star), (folder + "README.md", "hello"),
            ("__MACOSX/._star.svg", "x"), (folder + ".DS_Store", "x"),
        };
        if (folder.Length > 0) files.Insert(0, (folder, ""));
        var module = ModuleZip.Read(Zip("good.zip", [.. files]));
        Assert.AreEqual("zip-test", module.Scene["id"]!.GetValue<string>());
        Assert.AreEqual(Star, module.Pictures.Single().Value);
    }

    [TestMethod]
    public void BadZipsAreRefused()
    {
        var scene = ("scene.json", Scene("zip-test"));
        Refused("does not belong", scene, ("../star.svg", Star));
        Refused("does not belong", scene, ("..\\star.svg", Star));
        Refused("does not belong", scene, ("/star.svg", Star));
        Refused("does not belong", scene, ("C:/star.svg", Star));
        Refused("does not belong", scene, ("a/b/star.svg", Star));
        Refused("does not belong", scene, ("run.exe", "MZ"));
        Refused("does not belong", scene, ("photo.png", "x"));
        Refused("Put scene.json and its pictures together", scene, ("art/star.svg", Star));
        Refused("twice", scene, ("star.svg", Star), ("star.svg", Star));
        Refused("no scene.json", ("star.svg", Star));
        Refused("not valid JSON", ("scene.json", "{"));
        Refused("not valid JSON", ("scene.json", """{"id": "one", "id": "two"}"""));
        Refused("not a JSON object", ("scene.json", "[]"));
        Refused("too many files", [.. Enumerable.Range(0, ModuleZip.MaxFiles + 1).Select(i => ($"p{i}.svg", Star))]);
        Refused("star.svg: at most 256 KB", scene, ("star.svg", new string(' ', 50_000_000))); // packs to about 50 KB

        var text = Path.Combine(data, "text.zip");
        File.WriteAllText(text, "this is not a zip");
        StringAssert.Contains(Assert.ThrowsExactly<HostException>(() => ModuleZip.Read(text)).Message, "could not be read");
    }

    [TestMethod]
    public void TheFirstApprovedListIsTheModulesAlreadyThere()
    {
        var modules = Path.Combine(data, "modules");
        Directory.CreateDirectory(Path.Combine(modules, "old-one"));
        File.WriteAllText(Path.Combine(modules, "old-one", "scene.json"), Scene("old-one"));
        Directory.CreateDirectory(Path.Combine(modules, "empty-one"));
        var path = Path.Combine(data, "approved.json");
        var approved = new ApprovedModules(path, modules);
        CollectionAssert.AreEqual(new[] { "old-one" }, approved.Load().ToArray());

        Directory.CreateDirectory(Path.Combine(modules, "new-one"));
        File.WriteAllText(Path.Combine(modules, "new-one", "scene.json"), Scene("new-one"));
        CollectionAssert.AreEqual(new[] { "old-one" }, approved.Load().ToArray(), "a later folder is not approved by itself");

        File.WriteAllText(path, "{");
        Assert.IsEmpty(approved.Load(), "a broken list approves nothing");
    }

    // The built saver for this platform, if the solution was built (out\<platform>\Release).
    private static string? BuiltSaver()
    {
        var platform = RuntimeInformation.ProcessArchitecture == Architecture.Arm64 ? "ARM64" : "x64";
        for (var dir = new DirectoryInfo(AppContext.BaseDirectory); dir is not null; dir = dir.Parent)
        {
            var scr = Path.Combine(dir.FullName, "out", platform, "Release", "FlyingVacuums.scr");
            if (File.Exists(scr)) return scr;
        }
        return null;
    }

    [TestMethod]
    public async Task DroppedModulesBecomeDraftsAndCanBeSharedAgain()
    {
        var scr = BuiltSaver();
        if (scr is null) Assert.Inconclusive("Build the solution first: the test runs FlyingVacuums.scr.");
        var control = new SaverControl(new SaverLink("FlyingVacuums-test-" + Guid.NewGuid().ToString("N")), () => scr,
            Path.Combine(data, "settings.json"));
        var drafts = new SceneDrafts(control, data);
        drafts.EnsureApprovedList();
        var ready = new List<(string Id, bool Replaces)>();
        var failed = new List<string>();
        using var inbox = new ModuleInbox(drafts, Path.Combine(data, "imported"));
        inbox.Ready += (id, _, replaces) => ready.Add((id, replaces));
        inbox.Failed += (file, _) => failed.Add(file);

        // A zip, a folder, a bad zip, the id of a bundled scene, and a folder that is not a module (left alone).
        // The first zip is marked as Windows marks a download: it needs no "Unblock".
        var one = Zip(@"modules\one.zip", ("scene.json", Scene("zip-one")), ("star.svg", Star));
        File.WriteAllText(one + ":Zone.Identifier", "[ZoneTransfer]\r\nZoneId=3\r\n");
        var folder = Directory.CreateDirectory(Path.Combine(data, "modules", "Folder Two")).FullName;
        File.WriteAllText(Path.Combine(folder, "scene.json"), Scene("folder-two"));
        File.WriteAllText(Path.Combine(folder, "star.svg"), Star);
        Zip(@"modules\bad.zip", ("run.exe", "MZ"));
        Zip(@"modules\bundled.zip", ("scene.json", Scene("quiet-snow")), ("star.svg", Star));
        Directory.CreateDirectory(Path.Combine(data, "modules", "New folder"));
        Assert.IsTrue(await inbox.ScanAsync());
        CollectionAssert.AreEquivalent(new[] { ("zip-one", false), ("folder-two", false) }, ready);
        CollectionAssert.AreEquivalent(new[] { "bad.zip", "bundled.zip" }, failed);
        Assert.AreEqual("New folder", Path.GetFileName(Directory.GetFileSystemEntries(drafts.ModulesFolder).Single()));
        Assert.HasCount(4, Directory.GetFileSystemEntries(Path.Combine(data, "imported")));
        Assert.IsFalse(drafts.IsApproved("zip-one"));

        Assert.AreEqual("approved", drafts.Approve("zip-one"));
        Assert.IsTrue(drafts.IsApproved("zip-one"));
        Assert.IsEmpty(drafts.NewInModulesFolder(), "an approved module is not new");

        // Saved as a zip and dropped again: a draft that would replace it.
        ready.Clear();
        drafts.SaveZip("zip-one", Path.Combine(drafts.ModulesFolder, "one.zip"));
        Assert.IsTrue(await inbox.ScanAsync());
        CollectionAssert.AreEqual(new[] { ("zip-one", true) }, ready);
        Assert.AreEqual("approved", drafts.Approve("zip-one"));
        Assert.IsTrue(File.Exists(Path.Combine(data, "imported", "one (2).zip")));

        // A zip still being written stays where it is.
        var half = Zip(@"modules\half.zip", ("scene.json", Scene("half-done")), ("star.svg", Star));
        using (new FileStream(half, FileMode.Open, FileAccess.Write, FileShare.Read))
            Assert.IsFalse(await inbox.ScanAsync());
        Assert.IsTrue(File.Exists(half));

        // Deleted by hand: another folder with its id must be approved again.
        Directory.Delete(Path.Combine(drafts.ModulesFolder, "zip-one"), recursive: true);
        drafts.NewInModulesFolder();
        Directory.CreateDirectory(Path.Combine(drafts.ModulesFolder, "zip-one"));
        Assert.IsFalse(drafts.IsApproved("zip-one"));
    }

    // tools\Make-Modules.ps1 makes them: run it again after changing a scene.
    [TestMethod]
    public void TheFinishedModulesAreGoodAndUpToDate()
    {
        var root = new DirectoryInfo(AppContext.BaseDirectory);
        while (root is not null && !Directory.Exists(Path.Combine(root.FullName, "finished-modules"))) root = root.Parent;
        Assert.IsNotNull(root);
        static string Lines(string text) => text.Replace("\r\n", "\n");
        foreach (var path in Directory.GetFiles(Path.Combine(root.FullName, "finished-modules"), "*.zip"))
        {
            var module = ModuleZip.Read(path);
            Assert.AreEqual(Path.GetFileNameWithoutExtension(path), module.Scene["id"]!.GetValue<string>());
            foreach (var (file, svg) in module.Pictures) Assert.IsEmpty(SvgCheck.Check(file, svg), file);
        }
        foreach (var folder in Directory.GetDirectories(Path.Combine(root.FullName, "scenes")))
        {
            var id = Path.GetFileName(folder);
            var module = ModuleZip.Read(Path.Combine(root.FullName, "finished-modules", id + ".zip"));
            Assert.IsTrue(JsonNode.DeepEquals(JsonNode.Parse(File.ReadAllText(Path.Combine(folder, "scene.json"))), module.Scene), id);
            foreach (var (file, svg) in module.Pictures)
                Assert.AreEqual(Lines(File.ReadAllText(Path.Combine(folder, file))), Lines(svg), $"{id}: {file}");
        }
    }

    [TestMethod]
    public async Task TheWatcherSeesADroppedZip()
    {
        var control = new SaverControl(new SaverLink("FlyingVacuums-test-" + Guid.NewGuid().ToString("N")), () => null,
            Path.Combine(data, "settings.json"));
        using var inbox = new ModuleInbox(new SceneDrafts(control, data), Path.Combine(data, "imported"));
        var seen = new TaskCompletionSource<string>(TaskCreationOptions.RunContinuationsAsynchronously);
        inbox.Failed += (file, _) => seen.TrySetResult(file);
        inbox.Start();
        await Task.Delay(500);
        Zip(@"modules\dropped.zip", ("run.exe", "MZ"));
        Assert.AreEqual("dropped.zip", await seen.Task.WaitAsync(TimeSpan.FromSeconds(30)));
    }
}
