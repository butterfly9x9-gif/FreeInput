using System.IO;
using System.Text.Json.Nodes;

namespace Mapper.Frontend;
// Inspect compiled destinations, not controller brands or UI labels. This also
// covers touch, posture and camera actions compiled to ordinary mouse routes.
internal static class MouseOutputChoice
{
    internal static bool HasMouse(JsonNode profile)
    {
        var basic=profile["basic_controls"];
        if(basic?["bindings"] is JsonArray bindings && bindings.Any(b=>b?["enabled"]?.GetValue<bool>()!=false &&
            b?["target"]?["kind"]?.ToString() is "mouse_motion" or "mouse_button" or "mouse_wheel"))return true;
        return basic?["quaternion_motions"] is JsonArray motions && motions.Any(m=>m?["mouse_mapping"]!=null || m?["laser_pointer"]?["target"]?.ToString()=="mouse");
    }
    internal static string[] Arguments(IEnumerable<string> plan,string mode,string backend)
    {
        if(mode is not ("standard" or "virtual-hid"))throw new InvalidDataException("INVALID_MOUSE_OUTPUT");
        var args=plan.ToList();
        if(mode=="standard")return args.ToArray();
        if(!args.Contains("--desktop-basic"))throw new InvalidDataException("MOUSE_OUTPUT_REQUIRES_DESKTOP_ROUTE");
        args.AddRange(["--mouse-output","virtual-hid"]);
        if(!args.Contains("--hidmaestro203-bridge"))args.AddRange(["--hidmaestro203-bridge",Path.Combine(backend,"build","v1-bridge","OfficialBridge.dll")]);
        if(!args.Contains("--hidmaestro203-custom-profiles"))args.AddRange(["--hidmaestro203-custom-profiles",Path.Combine(backend,"profiles","hidmaestro203-source-follow")]);
        if(!args.Contains("--authorize-hidmaestro203-maintenance"))args.Add("--authorize-hidmaestro203-maintenance");
        return args.ToArray();
    }
}
