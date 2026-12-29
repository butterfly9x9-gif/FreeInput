using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json.Nodes;

namespace FreeInput.Client;

// Transport only. The address of a workspace never comes from the document.
public static class MappingClient
{
    const string Library="freeinput_mapping";
    [DllImport(Library)] static extern nint fi_workspace_edit_v1(byte[] data,int bytes,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string? folder,byte[] error,int capacity);
    [DllImport(Library)] static extern nint fi_review_json_v1(nint result);
    [DllImport(Library)] static extern void fi_review_close_v1(nint result);
    [DllImport(Library)] static extern nint fi_preview_open_v1(byte[] data,int bytes,byte[] error,int capacity);
    [DllImport(Library)] static extern nint fi_preview_description_v1(nint preview);
    [DllImport(Library)] static extern void fi_preview_close_v1(nint preview);
    static nint Checked(nint handle,byte[] error)
    {
        if(handle==0)throw new InvalidOperationException(Encoding.UTF8.GetString(error).TrimEnd('\0'));
        return handle;
    }
    static JsonObject Read(nint p)=>JsonNode.Parse(Marshal.PtrToStringUTF8(p)!)!.AsObject();
    static JsonObject Take(nint p,byte[] error)
    {
        Checked(p,error);
        try{return Read(fi_review_json_v1(p));}
        finally{fi_review_close_v1(p);}
    }
    [DllImport(Library)] static extern nint fi_filters_v1(byte[] data,int bytes,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string? directory,byte[] error,int capacity);
    public static JsonObject Filters(JsonObject request,string? directory=null)
    {
        byte[] error=new byte[2048],bytes=Encoding.UTF8.GetBytes(request.ToJsonString());
        return Take(fi_filters_v1(bytes,bytes.Length,directory,error,error.Length),error);
    }
    public static JsonObject Edit(JsonObject request,string? folder=null)
    {
        var bytes=Encoding.UTF8.GetBytes(request.ToJsonString());
        byte[] error=new byte[2048];
        return Take(fi_workspace_edit_v1(bytes,bytes.Length,folder,error,error.Length),error);
    }
    public sealed class Preview : SafeHandle
    {
        [DllImport(Library,EntryPoint="fi_preview_step_v1")]
        static extern nint StepNative(Preview preview,byte[] data,int bytes,byte[] error,int capacity);
        public override bool IsInvalid=>handle==0;
        public JsonObject Description {get;}
        public Preview(JsonObject request):base(0,true)
        {
            var bytes=Encoding.UTF8.GetBytes(request.ToJsonString());
            byte[] error=new byte[2048];
            SetHandle(Checked(fi_preview_open_v1(bytes,bytes.Length,error,error.Length),error));
            Description=Read(fi_preview_description_v1(handle));
        }
        public JsonObject Step(JsonObject frame)
        {
            var bytes=Encoding.UTF8.GetBytes(frame.ToJsonString());
            byte[] error=new byte[2048];
            return Take(StepNative(this,bytes,bytes.Length,error,error.Length),error);
        }
        protected override bool ReleaseHandle(){fi_preview_close_v1(handle);return true;}
    }
}
