using FreeInput.Client;
using Microsoft.Web.WebView2.Core;
using System.Text.Json.Nodes;

// An inspector owns a private, output-free native processor. Rebuilding the
// processor never starts a mapping or borrows the running mapper's state.
internal static class InstrumentHost
{
    const string Type = "freeinput-instrument";
    public static void Attach(CoreWebView2 web, SessionDiagnostics diagnostics)
    {
        MappingClient.Preview? processor = null;
        string? owner = null;
        void Close()
        {
            processor?.Dispose();
            processor = null;
            owner = null;
        }
        web.NavigationStarting += (_, _) => Close();
        web.ProcessFailed += (_, _) => Close();
        web.WebMessageReceived += (_, e) =>
        {
            if (!e.Source.StartsWith("https://appassets.local/index.html?", StringComparison.Ordinal)) return;
            var json = e.WebMessageAsJson;
            if (!json.StartsWith("{\"type\":\"" + Type + "\"", StringComparison.Ordinal)) return;
            var reply = new JsonObject { ["type"] = Type };
            try
            {
                var request = JsonNode.Parse(json)!.AsObject();
                var id = request["session"]!.GetValue<string>();
                reply["session"] = id;
                reply["seq"] = request["seq"]?.DeepClone();
                if (request["close"] != null)
                {
                    if (id == owner) Close();
                    return;
                }
                if (request["observe"] is JsonObject probe)
                {
                    Close();
                    processor = new MappingClient.Preview(new() { ["observe"] = probe.DeepClone() });
                    owner = id;
                }
                if (owner != id || processor == null) return;
                reply["result"] = processor.Step(request["frame"]!.AsObject());
            }
            catch (Exception ex)
            {
                Close();
                diagnostics.Log("仪表预览 · " + ex.Message);
                reply["error"] = ex.Message;
            }
            web.PostWebMessageAsJson(reply.ToJsonString());
        };
    }
}
