using System.ComponentModel;
using System.IO;
using System.Runtime.InteropServices;

namespace Mapper.Frontend;

// The UI may refresh frequently. Creating a fresh GameInput provider on every
// refresh can reinitialize controllers that another process is already reading.
// Cache only discovery metadata, never live input, against passive PnP topology.
internal sealed class DeviceInventoryCache {
 readonly Func<string> topology;
 string? fingerprint;
 string[]? rows;
 internal DeviceInventoryCache(Func<string>? topology=null) {
  this.topology=topology??WindowsTopology;
 }
 internal void Invalidate(){fingerprint=null;}
 internal async Task<string[]> Read(Func<CancellationToken,Task<string[]>> discover,CancellationToken token) {
  token.ThrowIfCancellationRequested();
  var before=topology();
  if(rows!=null&&fingerprint==before)return (string[])rows.Clone();
  var next=await discover(token);
  token.ThrowIfCancellationRequested();
  var after=topology();
  // A plug/unplug during discovery must not leave a permanently stale catalog.
  fingerprint=before==after?after:null;
  rows=(string[])next.Clone();
  return next;
 }
 static string WindowsTopology() {
  const uint present=0x100,bufferSmall=0x1a;
  for(var attempt=0;attempt<4;attempt++) {
   var result=CM_Get_Device_ID_List_SizeW(out var size,null,present);
   if(result!=0)throw new Win32Exception($"Device inventory size failed: 0x{result:X}");
   var buffer=new char[Math.Max(size,2)];
   result=CM_Get_Device_ID_ListW(null,buffer,(uint)buffer.Length,present);
   if(result==bufferSmall)continue;
   if(result!=0)throw new Win32Exception($"Device inventory read failed: 0x{result:X}");
   var ids=new string(buffer).Split('\0',StringSplitOptions.RemoveEmptyEntries);
   Array.Sort(ids,StringComparer.OrdinalIgnoreCase);
   return string.Join('\n',ids).ToUpperInvariant();
  }
  throw new IOException("Device connections changed repeatedly during discovery; retry.");
 }
 [DllImport("cfgmgr32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
 static extern uint CM_Get_Device_ID_List_SizeW(out uint length,string? filter,uint flags);
 [DllImport("cfgmgr32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
 static extern uint CM_Get_Device_ID_ListW(string? filter,[Out]char[] buffer,uint length,uint flags);
}
