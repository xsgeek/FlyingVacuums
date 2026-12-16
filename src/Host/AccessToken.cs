using System.Security.Cryptography;
using System.Text;

namespace FlyingVacuums.Host;

/// <summary>
/// The bearer token MCP clients send: 32 random bytes as hex, kept in %LOCALAPPDATA%\FlyingVacuums\token and made
/// on first run. The folder is the user's own, so other users can't read it.
/// </summary>
internal static class AccessToken
{
    public static string LoadOrCreate(string path)
    {
        if (TryLoad(path, out var token)) return token;
        token = Convert.ToHexStringLower(RandomNumberGenerator.GetBytes(32));
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        var temp = path + ".tmp";
        File.WriteAllText(temp, token);
        File.Move(temp, path, overwrite: true);
        return token;
    }

    public static bool TryLoad(string path, out string token)
    {
        token = "";
        try
        {
            var text = File.ReadAllText(path).Trim();
            if (text.Length != 64 || !text.All(Uri.IsHexDigit)) return false;
            token = text;
            return true;
        }
        catch (IOException)
        {
            return false;
        }
        catch (UnauthorizedAccessException)
        {
            return false;
        }
    }

    /// <summary>Compares in constant time, so the time taken says nothing about the token.</summary>
    public static bool Matches(string expected, string? given) =>
        given is not null &&
        CryptographicOperations.FixedTimeEquals(Encoding.UTF8.GetBytes(expected), Encoding.UTF8.GetBytes(given));
}
