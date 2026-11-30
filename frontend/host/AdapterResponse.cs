using System.IO;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Mapper.Frontend;

// Process transport diagnostics stay in the host, outside the mapping compiler.
internal static class AdapterResponse
{
    internal static JsonNode Read(int exitCode, string stdout, string stderr, string evidencePath)
    {
        JsonObject? envelope = null;
        string? parseError = null;
        try { envelope = JsonNode.Parse(stdout.Trim().Trim('\uFEFF')) as JsonObject; }
        catch (JsonException e) { parseError = e.Message; }
        bool ok = false;
        bool valid = envelope?["ok"] is JsonValue flag && flag.TryGetValue(out ok);
        if (exitCode == 0 && valid && ok)
            return envelope!["result"]?.DeepClone() ?? new JsonArray();

        string code = !valid
            ? exitCode != 0 ? "CONFIG_SERVICE_PROCESS_FAILED" : "CONFIG_SERVICE_RESPONSE_INVALID"
            : "CONFIG_SERVICE_FAILED";
        string reason = valid ? envelope?["error"]?.ToString() ?? "配置服务执行失败"
            : exitCode != 0 ? "配置服务未正常启动或意外退出" : "配置服务未返回有效响应";
        string evidence = $"exitCode={exitCode}\n[stdout]\n{stdout}\n[stderr]\n{stderr}\n[response validation]\n{parseError}\n";
        string saved;
        try { File.WriteAllText(evidencePath, evidence, new UTF8Encoding(false)); saved = "诊断记录：" + evidencePath; }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        { saved = "诊断记录无法写入：" + e.Message; }
        // Keep the toast readable; the complete stderr (including parser locations) is in the evidence.
        string detail = string.IsNullOrWhiteSpace(stderr) ? "" : "；" + stderr.Trim()[..Math.Min(stderr.Trim().Length, 300)];
        throw new InvalidDataException($"{code}: {reason}（退出码 {exitCode}）{detail}。{saved}");
    }
}
