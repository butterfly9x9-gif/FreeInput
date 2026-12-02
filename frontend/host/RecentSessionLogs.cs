using System.IO;
using System.Text;
namespace Mapper.Frontend;

// Export-time evidence only. Never changes a session, profile, or device.
internal static class RecentSessionLogs {
 internal sealed record Entry(string file,DateTimeOffset modifiedUtc,bool mapping,bool errorMarker,string excerpt,bool truncated);
 internal sealed record Snapshot(Entry[] sessions,int inspected,bool scanLimited,string? warning);
 internal static Snapshot Read(string? directory){
  if(directory==null)return new([],0,false,null);
  const int scanLimit=40,partBytes=16*1024;
  var entries=new List<Entry>();int inspected=0;bool limited=false;string? warning=null;
  try {
   if(!Directory.Exists(directory))return new([],0,false,null);
   var files=new DirectoryInfo(directory).EnumerateFiles("session-*.log")
    .Where(f=>(f.Attributes&FileAttributes.ReparsePoint)==0)
    .OrderByDescending(f=>f.LastWriteTimeUtc).Take(scanLimit+1).ToArray();
   limited=files.Length>scanLimit;
   foreach(var file in files.Take(scanLimit)){
    ++inspected;
    try {
     using var stream=new FileStream(file.FullName,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete);
     var length=stream.Length;var head=new byte[(int)Math.Min(length,partBytes)];
     stream.ReadExactly(head);var first=Encoding.UTF8.GetString(head);var text=first;
     bool truncated=length>partBytes*2;
     if(length>partBytes){
      var start=Math.Max(partBytes,length-partBytes);stream.Position=start;
      var tail=new byte[(int)(length-start)];stream.ReadExactly(tail);
      text+=(truncated?"\n[中间内容已截短 / middle omitted]\n":"")+Encoding.UTF8.GetString(tail);
     }
     var mapping=text.Contains("mode=REAL_HIDMAESTRO_GAMEPAD",StringComparison.Ordinal)
      ||text.Contains("mode=REAL_DESKTOP",StringComparison.Ordinal)
      ||text.Contains("session_controls=",StringComparison.Ordinal);
     var error=text.Contains("ERROR:",StringComparison.Ordinal)||text.Contains("HIDMAESTRO203_SESSION_DETAIL ",StringComparison.Ordinal);
     // Keep recent context plus the most recent identifiable mapping session,
     // even when later monitor sessions have displaced it from the recent six.
     if(entries.Count<6 || mapping&&!entries.Any(e=>e.mapping) || error&&!entries.Any(e=>e.errorMarker))
      entries.Add(new(file.Name,file.LastWriteTimeUtc,mapping,error,text,truncated));
     if(entries.Count>=6&&entries.Any(e=>e.mapping)&&entries.Any(e=>e.errorMarker))break;
    }catch(Exception e) when(e is IOException or UnauthorizedAccessException){warning="部分历史会话日志未能读取 / Some session logs could not be read: "+e.GetType().Name;}
   }
  }catch(Exception e) when(e is IOException or UnauthorizedAccessException){warning="历史会话目录未能读取 / Session log directory could not be read: "+e.GetType().Name;}
  return new(entries.ToArray(),inspected,limited,warning);
 }
}
