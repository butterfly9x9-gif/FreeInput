using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;

// No frontend or native project reference. Resolve only the library under test.
if (args.Length != 1) throw new ArgumentException("Pass the path of the mapping library");
NativeLibrary.SetDllImportResolver(typeof(Mapping).Assembly, (name, _, _) =>
    name == Mapping.Library ? NativeLibrary.Load(Path.GetFullPath(args[0])) : IntPtr.Zero);

var document = Encoding.UTF8.GetBytes("""
    {"schema":1,"buttons":["A"],"actions":[
      {"id":"jump","name":"跳跃","inputs":[{"button":"A","gesture":"press"}],"keys":[44]}
    ]}
    """);
var error = new byte[256];
var mapping = Mapping.fi_mapping_open_v1(document, (uint)document.Length, error, (uint)error.Length);
if (mapping == 0) throw new InvalidOperationException(Encoding.UTF8.GetString(error));
IntPtr run;
try
{
    using var result = JsonDocument.Parse(Marshal.PtrToStringUTF8(Mapping.fi_mapping_explain_v1(mapping))!);
    if (result.RootElement.GetProperty("actions")[0].GetProperty("name").GetString() != "跳跃")
        throw new InvalidOperationException("Name did not survive UTF-8 round trip");
    run = Mapping.fi_replay_start_v1(mapping, error, (uint)error.Length);
}
finally { Mapping.fi_mapping_close_v1(mapping); }
if (run == 0) throw new InvalidOperationException(Encoding.UTF8.GetString(error));
var log = new List<Mapping.Key>();
Mapping.Record record = (_, e) => log.Add(Marshal.PtrToStructure<Mapping.Key>(e));
try
{
    if (Mapping.fi_replay_step_v1(run, 1_000_000, 1, [1], 1, record, 0) != 0 ||
        Mapping.fi_replay_step_v1(run, 20_000_000, 1, [0], 1, record, 0) != 0 ||
        Mapping.fi_replay_step_v1(run, 21_000_000, 3, null, 0, record, 0) != 0)
        throw new InvalidOperationException("Replay failed");
}
finally { Mapping.fi_replay_close_v1(run); }
if (log.Count != 2 || log.Any(e => e.Version != 1 || e.Size != Marshal.SizeOf<Mapping.Key>() || e.Usage != 44)
    || log[0].Down != 1 || log[0].Ns != 1_000_000 || log[1].Down != 0 || log[1].Ns != 20_000_000)
    throw new InvalidOperationException("Unexpected output edges");
Console.WriteLine("PASS A -> 跳跃 -> Space (C#)");

internal static class Mapping
{
    internal const string Library = "freeinput_mapping";
    [StructLayout(LayoutKind.Sequential)]
    internal struct Key
    {
        public uint Version, Size;
        public ulong Ns;
        public uint Usage, Down;
    }
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    internal delegate void Record(IntPtr context, IntPtr @event);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern IntPtr fi_mapping_open_v1(byte[] json, uint bytes, [Out] byte[] error, uint capacity);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern IntPtr fi_mapping_explain_v1(IntPtr mapping);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void fi_mapping_close_v1(IntPtr mapping);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern IntPtr fi_replay_start_v1(IntPtr mapping, [Out] byte[] error, uint capacity);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern int fi_replay_step_v1(IntPtr run, ulong ns, uint kind, byte[]? buttons,
        uint count, Record record, IntPtr context);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    internal static extern void fi_replay_close_v1(IntPtr run);
}
