using System.IO;
using System.Text.Json;
namespace Mapper.Frontend;

// Host preference deliberately lives outside profile and web workspace checkpoints.
internal sealed class WindowCloseSettings(string path)
{
    internal static bool Valid(string value) => value is "ask" or "minimize" or "exit";
    internal string Read()
    {
        try {
            if (!File.Exists(path) || new FileInfo(path).Length > 4096) return "ask";
            using var doc = JsonDocument.Parse(File.ReadAllText(path));
            var value = doc.RootElement.GetProperty("behavior").GetString();
            return value != null && Valid(value) ? value : "ask";
        } catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException or KeyNotFoundException or InvalidOperationException) { return "ask"; }
    }
    internal void Write(string behavior)
    {
        if (!Valid(behavior)) throw new ArgumentException("Invalid window close behavior");
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        var temp = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try { File.WriteAllText(temp, JsonSerializer.Serialize(new { version = 1, behavior })); File.Move(temp, path, true); }
        finally { if (File.Exists(temp)) File.Delete(temp); }
    }
}
