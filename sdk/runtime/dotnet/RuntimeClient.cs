using System.Runtime.InteropServices;
using System.Text.Json.Nodes;

namespace FreeInput.Client;

// Serialized by its caller. Native owns reconnects, timing, release and leases.
// A failed close does not transfer ownership, so the caller can retry cleanup.
public sealed class RuntimeClient
{
    const string Library="freeinput_runtime";
    [DllImport(Library)] static extern nint fi_runtime_filters_v1(
        [MarshalAs(UnmanagedType.LPUTF8Str)] string? directory,int poll);
    public static JsonObject Filters(string? directory,bool poll=false)=>
        JsonNode.Parse(Marshal.PtrToStringUTF8(fi_runtime_filters_v1(directory,poll?1:0))??throw Error())!.AsObject();
    [Flags] public enum Permissions:uint { Desktop=1,Virtual=2,Maintenance=4,Feedback=8,Hide=16,StartPaused=32,Monitor=64,ReviewGravity=128 }
    [DllImport(Library)] static extern nint fi_runtime_prepare_v1(
        [MarshalAs(UnmanagedType.LPUTF8Str)] string document,[MarshalAs(UnmanagedType.LPUTF8Str)] string key);
    [DllImport(Library)] static extern nint fi_runtime_visibility_v1(
        [MarshalAs(UnmanagedType.LPUTF8Str)] string? key);
    public static JsonObject Visibility(string? key=null)=>
        JsonNode.Parse(Marshal.PtrToStringUTF8(fi_runtime_visibility_v1(key))??throw Error())!.AsObject();
    [DllImport(Library)] static extern nint fi_runtime_status_v1(nint h);
    [DllImport(Library)] static extern nint fi_runtime_preview_v1(nint h);
    [DllImport(Library)] static extern nint fi_runtime_error_v1();
    [DllImport(Library)] static extern int fi_runtime_start_v1(nint h,Permissions flags);
    [DllImport(Library)] static extern int fi_runtime_pause_v1(nint h,int paused);
    [DllImport(Library)] static extern int fi_runtime_retune_v1(nint h,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string document);
    [DllImport(Library)] static extern int fi_runtime_resolve_gravity_v1(nint h,int allow);
    [DllImport(Library)] static extern int fi_runtime_recalibrate_v1(nint h);
    [DllImport(Library)] static extern int fi_runtime_close_v1(ref nint h);
    nint handle;
    static Exception Error()=>new InvalidOperationException(Marshal.PtrToStringUTF8(fi_runtime_error_v1()));
    public RuntimeClient(string document,string key)
    {
        handle=fi_runtime_prepare_v1(document,key);
        if(handle==0)throw Error();
    }
    public JsonObject Status()=>JsonNode.Parse(Marshal.PtrToStringUTF8(fi_runtime_status_v1(handle))??throw Error())!.AsObject();
    public string Frame()=>Marshal.PtrToStringUTF8(fi_runtime_preview_v1(handle))??throw Error();
    public bool Start(Permissions flags)=>fi_runtime_start_v1(handle,flags)!=0;
    public bool Pause(bool value)=>fi_runtime_pause_v1(handle,value?1:0)!=0;
    public bool Retune(string document)=>fi_runtime_retune_v1(handle,document)!=0;
    public bool ResolveGravity(bool allow)=>fi_runtime_resolve_gravity_v1(handle,allow?1:0)!=0;
    public bool Recalibrate()=>fi_runtime_recalibrate_v1(handle)!=0;
    public bool Close()=>fi_runtime_close_v1(ref handle)!=0;
}
