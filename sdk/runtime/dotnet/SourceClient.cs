using System.Runtime.InteropServices;
using System.Text.Json.Nodes;

namespace FreeInput.Client;

// The scan owns the discovered endpoints. Open retains its own reference so a
// slow re-enumeration never blocks acquisition or tears down a working source.
public sealed class SourceScan : IDisposable
{
    const string Library="freeinput_runtime";
    [DllImport(Library)] static extern nint fi_sources_scan_v1();
    [DllImport(Library)] static extern void fi_sources_free_v1(nint scan);
    [DllImport(Library)] static extern nint fi_sources_list_v1(nint scan);
    [DllImport(Library)] static extern nint fi_sources_open_v1(nint scan,[MarshalAs(UnmanagedType.LPUTF8Str)] string key);
    [DllImport(Library)] static extern nint fi_sources_read_v1(nint stream);
    [DllImport(Library)] static extern void fi_sources_close_v1(nint stream);
    [DllImport(Library)] static extern int fi_sources_calibration_v1(nint stream,CalibrationSession session);
    [DllImport(Library)] static extern int fi_sources_recalibrate_v1(nint stream);
    public static bool AttachCalibration(nint stream,CalibrationSession session)=>fi_sources_calibration_v1(stream,session)!=0;
    public static bool Recalibrate(nint stream)=>fi_sources_recalibrate_v1(stream)!=0;
    public static string? Preview(nint stream)=>Marshal.PtrToStringUTF8(fi_sources_read_v1(stream));
    public static void Close(nint stream)=>fi_sources_close_v1(stream);
    nint handle;
    public JsonArray Items { get; }
    public string[] Ids { get; }
    public SourceScan()
    {
        handle=fi_sources_scan_v1();
        try {
            if(handle==0)throw new InvalidOperationException("无法枚举手柄");
            Items=JsonNode.Parse(Marshal.PtrToStringUTF8(fi_sources_list_v1(handle))!)!.AsArray();
            Ids=Items.Select(x=>x!["key"]!.ToString()).ToArray();
            if(Ids.Distinct().Count()!=Ids.Length)throw new InvalidOperationException("设备身份重复");
        } catch {Dispose();throw;}
    }
    public nint Open(string key)=>fi_sources_open_v1(handle,key);
    public void Dispose(){if(handle!=0)fi_sources_free_v1(handle);handle=0;}
}
