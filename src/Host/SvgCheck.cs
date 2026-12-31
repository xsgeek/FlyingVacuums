using System.Text.RegularExpressions;
using System.Xml;

namespace FlyingVacuums.Host;

/// <summary>
/// Checks a scene's SVG picture against a list of the elements and attributes Direct2D draws and nothing else: no
/// scripts, no links out of the file, no DTD. docs/scene-format.md lists the same rules for the people and agents who
/// write pictures. The saver has a second, simpler fence of its own.
/// </summary>
internal static partial class SvgCheck
{
    public const int MaxBytes = 256 * 1024;

    private static readonly HashSet<string> Elements =
    [
        "svg", "g", "defs", "path", "rect", "circle", "ellipse", "line", "polyline", "polygon", "linearGradient",
        "radialGradient", "stop", "clipPath", "title", "desc",
    ];

    private static readonly HashSet<string> Attributes =
    [
        "id", "class", "style", "viewBox", "width", "height", "x", "y", "x1", "y1", "x2", "y2", "cx", "cy", "r", "rx", "ry",
        "fx", "fy", "d", "points", "transform", "opacity", "fill", "fill-opacity", "fill-rule", "stroke", "stroke-opacity",
        "stroke-width", "stroke-linecap", "stroke-linejoin", "stroke-miterlimit", "stroke-dasharray",
        "stroke-dashoffset", "clip-path", "clip-rule", "clipPathUnits", "gradientUnits", "gradientTransform",
        "spreadMethod", "offset", "stop-color", "stop-opacity", "preserveAspectRatio", "visibility", "display",
        "color", "href", "version",
    ];

    private const string SvgNamespace = "http://www.w3.org/2000/svg";
    private const string XlinkNamespace = "http://www.w3.org/1999/xlink";

    /// <summary>What is wrong with the picture, each as "pictures/&lt;file&gt;: ..."; empty when it is fine.</summary>
    public static List<string> Check(string file, string svg)
    {
        var errors = new List<string>();
        var where = $"pictures/{file}";
        if (System.Text.Encoding.UTF8.GetByteCount(svg) > MaxBytes)
        {
            errors.Add($"{where}: at most 256 KB");
            return errors;
        }
        var settings = new XmlReaderSettings
        {
            DtdProcessing = DtdProcessing.Prohibit,
            XmlResolver = null,
            IgnoreComments = true,
            IgnoreProcessingInstructions = false,
            MaxCharactersInDocument = MaxBytes,
        };
        try
        {
            using var reader = XmlReader.Create(new StringReader(svg), settings);
            var root = true;
            while (reader.Read())
            {
                switch (reader.NodeType)
                {
                    case XmlNodeType.ProcessingInstruction:
                        errors.Add($"{where}: processing instructions are not allowed");
                        break;
                    case XmlNodeType.CDATA:
                        errors.Add($"{where}: CDATA is not allowed");
                        break;
                    case XmlNodeType.Element:
                        CheckElement(reader, where, root, errors);
                        root = false;
                        break;
                }
                if (errors.Count >= 20) break;
            }
            if (root) errors.Add($"{where}: there is no <svg> element");
        }
        catch (XmlException e)
        {
            errors.Add($"{where}: not well-formed XML (line {e.LineNumber}: {e.Message.Split('.')[0]})");
        }
        return errors;
    }

    private static void CheckElement(XmlReader reader, string where, bool root, List<string> errors)
    {
        var name = reader.LocalName;
        if (reader.NamespaceURI != SvgNamespace)
        {
            errors.Add($"{where}: <{reader.Name}> is not in the SVG namespace (put xmlns=\"{SvgNamespace}\" on <svg>)");
            return;
        }
        if (root && name != "svg") errors.Add($"{where}: the root element must be <svg>, not <{name}>");
        if (!Elements.Contains(name))
        {
            errors.Add($"{where}: <{name}> is not allowed; the elements are {string.Join(", ", Elements)}");
            return;
        }
        var hasViewBox = false;
        while (reader.MoveToNextAttribute())
        {
            if (reader.Prefix == "xmlns" || reader.Name == "xmlns")
            {
                if (reader.Value != SvgNamespace && reader.Value != XlinkNamespace)
                    errors.Add($"{where}: the namespace {reader.Value} is not allowed");
                continue;
            }
            var attribute = reader.LocalName;
            var known = (reader.NamespaceURI == "" && (Attributes.Contains(attribute) || attribute.StartsWith("data-", StringComparison.Ordinal)))
                        || (reader.NamespaceURI == XlinkNamespace && attribute == "href");
            if (!known)
            {
                errors.Add($"{where}: <{name} {reader.Name}> is not an allowed attribute");
                continue;
            }
            hasViewBox |= attribute == "viewBox";
            var value = reader.Value;
            if (attribute == "href" && !LocalReference().IsMatch(value))
                errors.Add($"{where}: <{name} href> may only point inside the file, as \"#id\"");
            foreach (Match url in Url().Matches(value))
                if (!LocalUrl().IsMatch(url.Value))
                    errors.Add($"{where}: <{name} {attribute}> may only use url(#id)");
            if (attribute == "style" && (value.Contains('@') || value.Contains("expression", StringComparison.OrdinalIgnoreCase)))
                errors.Add($"{where}: <{name} style> holds something that is not plain drawing");
        }
        reader.MoveToElement();
        if (root && name == "svg" && !hasViewBox) errors.Add($"{where}: the <svg> element needs a viewBox");
    }

    [GeneratedRegex(@"^#[A-Za-z_][\w.-]*$")]
    private static partial Regex LocalReference();

    [GeneratedRegex(@"url\s*\([^)]*\)?", RegexOptions.IgnoreCase)]
    private static partial Regex Url();

    [GeneratedRegex(@"^url\(\s*['""]?#[A-Za-z_][\w.-]*['""]?\s*\)$", RegexOptions.IgnoreCase)]
    private static partial Regex LocalUrl();
}
