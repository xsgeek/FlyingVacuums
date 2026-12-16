using System.Globalization;

namespace FlyingVacuums.Host;

/// <summary>A short log in %LOCALAPPDATA%\FlyingVacuums\host.log, started again when it passes 1 MB.</summary>
internal static class HostLog
{
    private static readonly Lock Gate = new();

    public static string? PathOverride { get; set; }

    public static void Write(string text)
    {
        var path = PathOverride ?? HostDefaults.LogPath;
        var line = $"{DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss", CultureInfo.InvariantCulture)} {text}{Environment.NewLine}";
        lock (Gate)
        {
            try
            {
                Directory.CreateDirectory(Path.GetDirectoryName(path)!);
                var info = new FileInfo(path);
                if (info.Exists && info.Length > 1024 * 1024) File.Delete(path);
                File.AppendAllText(path, line);
            }
            catch (IOException)
            {
                // A log that can't be written is not worth stopping for.
            }
            catch (UnauthorizedAccessException)
            {
            }
        }
    }
}
