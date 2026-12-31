using System.Runtime.InteropServices;
using System.Text.Json.Nodes;
using FlyingVacuums.Host;

namespace FlyingVacuums.Host.Tests;

[TestClass]
public sealed class SceneTests
{
    private const string Star = """
        <svg xmlns="http://www.w3.org/2000/svg" viewBox="-16 -16 32 32" data-part="star">
          <defs><radialGradient id="g"><stop offset="0" stop-color="#fff"/></radialGradient></defs>
          <!-- a comment -->
          <circle r="16" fill="url(#g)" style="opacity: 0.5"/>
        </svg>
        """;

    [TestMethod]
    public void PlainPicturesPass() => CollectionAssert.AreEqual(Array.Empty<string>(), SvgCheck.Check("star.svg", Star));

    [TestMethod]
    [DataRow("""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1 1"><script>x()</script></svg>""", "<script> is not allowed")]
    [DataRow("""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1 1" onload="x()"/>""", "<svg onload> is not an allowed attribute")]
    [DataRow("""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1 1"><rect fill="url(https://example.com/a#b)"/></svg>""", "may only use url(#id)")]
    [DataRow("""<svg xmlns="http://www.w3.org/2000/svg" xmlns:x="http://www.w3.org/1999/xlink" viewBox="0 0 1 1"><linearGradient x:href="http://example.com/"/></svg>""", "may only point inside the file")]
    [DataRow("""<!DOCTYPE svg [<!ENTITY a "aaaa">]><svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1 1"/>""", "not well-formed XML")]
    [DataRow("""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1 1"><image href="#a"/></svg>""", "<image> is not allowed")]
    [DataRow("""<svg xmlns="http://www.w3.org/2000/svg"/>""", "needs a viewBox")]
    [DataRow("""<svg viewBox="0 0 1 1"/>""", "not in the SVG namespace")]
    [DataRow("""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1 1"><g style="background: url(a.png)"/></svg>""", "may only use url(#id)")]
    public void UnsafePicturesAreRefused(string svg, string expected)
    {
        var errors = SvgCheck.Check("a.svg", svg);
        Assert.IsTrue(errors.Any(e => e.StartsWith("pictures/a.svg: ", StringComparison.Ordinal) && e.Contains(expected)),
            string.Join("\n", errors));
    }

    [TestMethod]
    public void TheFormatAndExampleAreEmbedded()
    {
        StringAssert.Contains(SceneTools.Embedded("scene-format.md"), "# Scene format, versions 1 to 4");
        StringAssert.Contains(SceneTools.Embedded("scene-format.md"), "## Worked example");
        Assert.AreEqual("star-field-ii", JsonNode.Parse(SceneTools.Embedded("star-field-ii.scene.json"))!["id"]!.GetValue<string>());
        CollectionAssert.AreEqual(Array.Empty<string>(), SvgCheck.Check("star.svg", SceneTools.Embedded("star-field-ii.star.svg")));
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

    // As an AI agent would: what the guide prints, sent in as it is.
    [TestMethod]
    public async Task TheGuidesWorkedExampleWorks()
    {
        var scr = BuiltSaver();
        if (scr is null) Assert.Inconclusive("Build the solution first: the test runs FlyingVacuums.scr.");
        var guide = SceneTools.Embedded("scene-format.md").Replace("\r\n", "\n");
        var blocks = guide[guide.IndexOf("## Worked example", StringComparison.Ordinal)..].Split("```");
        var scene = JsonNode.Parse(blocks[1]["json".Length..])!.AsObject();
        var pictures = blocks[3].Split('\n', StringSplitOptions.RemoveEmptyEntries)
            .ToDictionary(line => line[..line.IndexOf(' ')], line => line[line.IndexOf('<')..]);
        Assert.HasCount(3, pictures);
        var data = TempFolder();
        try
        {
            var control = new SaverControl(new SaverLink("FlyingVacuums-test-" + Guid.NewGuid().ToString("N")), () => scr,
                Path.Combine(data, "settings.json"));
            var (report, png) = await new SceneDrafts(control, data).SubmitAsync(scene, pictures);
            Assert.IsTrue(report["ok"]!.GetValue<bool>(), report.ToJsonString());
            Assert.IsNotNull(png);
        }
        finally
        {
            Directory.Delete(data, true);
        }
    }

    private static string TempFolder()
    {
        var folder = Path.Combine(Path.GetTempPath(), "fv-scene-tests-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(folder);
        return folder;
    }

    [TestMethod]
    public async Task SubmitTestsADraftWithTheSaver()
    {
        var scr = BuiltSaver();
        if (scr is null) Assert.Inconclusive("Build the solution first: the test runs FlyingVacuums.scr.");
        var data = TempFolder();
        var control = new SaverControl(new SaverLink("FlyingVacuums-test-" + Guid.NewGuid().ToString("N")), () => scr,
            Path.Combine(data, "settings.json"));
        var drafts = new SceneDrafts(control, data);
        var scene = JsonNode.Parse(SceneTools.Embedded("star-field-ii.scene.json"))!.AsObject();
        var pictures = new Dictionary<string, string> { ["star.svg"] = SceneTools.Embedded("star-field-ii.star.svg") };

        var builtIn = await Assert.ThrowsExactlyAsync<HostException>(() => drafts.SubmitAsync(scene, pictures));
        StringAssert.Contains(builtIn.Message, "belongs to a module that comes with the saver");

        scene["id"] = "spiral-test";
        var (report, png) = await drafts.SubmitAsync(scene, pictures);
        Assert.IsTrue(report["ok"]!.GetValue<bool>(), report.ToJsonString());
        Assert.IsNotNull(png);
        Assert.AreEqual(0x89, png[0]);
        Assert.AreEqual("ready", drafts.State("spiral-test"));
        Assert.IsTrue(File.Exists(Path.Combine(data, "drafts", "spiral-test", "scene.json")));

        scene["groups"]![0]!["count"] = 5000;
        (report, png) = await drafts.SubmitAsync(scene, pictures);
        Assert.IsFalse(report["ok"]!.GetValue<bool>());
        Assert.AreEqual("groups[0].count: must be from 1 to 1000 (it is 5000)", report["errors"]![0]!.GetValue<string>());
        Assert.IsNull(png);
        Assert.IsTrue(File.Exists(Path.Combine(data, "drafts", "spiral-test", "scene.json")), "a failed submit keeps the last good draft");

        pictures["star.svg"] = """<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1 1"><script/></svg>""";
        (report, _) = await drafts.SubmitAsync(scene, pictures);
        StringAssert.StartsWith(report["errors"]![0]!.GetValue<string>(), "pictures/star.svg: <script>");
        Assert.AreEqual(1, drafts.List()["drafts"]!.AsArray().Count);
    }
}
