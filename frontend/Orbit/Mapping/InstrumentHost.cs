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
        var streams = new Dictionary<string, MappingClient.Preview>();
        void Release(string id)
        {
            if (streams.Remove(id, out var processor)) processor.Dispose();
        }
        void Close()
        {
            foreach (var processor in streams.Values) processor.Dispose();
            streams.Clear();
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
                    Release(id);
                    return;
                }
                if (request["observe"] is JsonObject probe)
                {
                    Release(id);
                    if (streams.Count >= 32) throw new InvalidOperationException("同时预览的整形方案过多");
                    streams.Add(id, new MappingClient.Preview(new() { ["observe"] = probe.DeepClone() }));
                }
                if (!streams.TryGetValue(id, out var processor)) return;
                reply["result"] = processor.Step(request["frame"]!.AsObject());
            }
            catch (Exception ex)
            {
                if (reply["session"] is JsonValue session) Release(session.ToString());
                diagnostics.Log("仪表预览 · " + ex.Message);
                reply["error"] = ex.Message;
            }
            web.PostWebMessageAsJson(reply.ToJsonString());
        };
    }
}
