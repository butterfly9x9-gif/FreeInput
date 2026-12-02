using System.IO;
using System.Text;
using System.Text.Json;
namespace Mapper.Frontend;
internal static class DiagnosticsExport {
 internal static object Write(object status,IEnumerable<string>? roots=null,string? sessionLogDirectory=null){
 var data=JsonSerializer.SerializeToElement(status);string Value(string key)=>data.TryGetProperty(key,out var v)&&v.ValueKind!=JsonValueKind.Null?v.ToString():"无";
 var state=Value("state");var states=new Dictionary<string,string>{{"idle","未启动"},{"preview","输入监看"},{"running","映射运行中"},{"starting","正在启动"},{"exited","会话已结束"}};
 var calibration="尚无校准记录";
 if(data.TryGetProperty("calibration",out var c)&&c.ValueKind==JsonValueKind.Object&&c.TryGetProperty("status",out var cs)){
 calibration=cs.GetString() switch {"NOT_REQUIRED"=>"穿透模式不使用 FreeInput 静止校准","READY"=>"静止校准已完成","COLLECTING"=>"正在采集静止样本","RECALIBRATING"=>"正在重新校准","FAILED"=>"校准未完成","UNCALIBRATED"=>"等待静止校准",_=>"等待校准状态"};
 if(c.TryGetProperty("oldBiasRetained",out var retained)&&retained.GetBoolean())calibration+="；保留上次有效校准";
 }
 var input=data.TryGetProperty("input",out var snapshot)&&snapshot.ValueKind==JsonValueKind.Object?"已收到输入快照":"暂无输入快照";
 var text=$"FreeInput 诊断报告\n导出时间：{DateTimeOffset.Now:O}\n会话：{states.GetValueOrDefault(state,state)}\n来源：{Value("deviceKey")}\n输入：{input}\n输出：{(state=="running"?Value("outputName"):"当前未运行映射输出")}\n静止校准：{calibration}\n最近错误：{Value("lastError")}\n\n当前状态与最近日志（最多 120 行）\n"+JsonSerializer.Serialize(status,new JsonSerializerOptions{WriteIndented=true,Encoder=System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping});
 var recent=RecentSessionLogs.Read(sessionLogDirectory);
 text+="\n\n历史会话日志（与当前状态分开；保留最近会话及最近可识别的映射会话）\n"+
  "输入监看恢复不代表此前映射成功。以下文件时间为最后写入时间；mapping=false 也可能是启动早期失败，不能据此排除映射。\n"+
  JsonSerializer.Serialize(recent,new JsonSerializerOptions{WriteIndented=true,Encoder=System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping});
 Exception? failure=null;
 foreach(var root in roots??HostStorage.FallbackRoots(AppContext.BaseDirectory))try{
 var folder=Path.Combine(root,"Diagnostics");Directory.CreateDirectory(folder);
 var path=Path.Combine(folder,$"diagnostics-{DateTime.Now:yyyyMMdd-HHmmss}-{Guid.NewGuid():N}.txt");
 File.WriteAllText(path,text,new UTF8Encoding(true));return new{path,exported=true};
 }catch(Exception e) when(e is IOException or UnauthorizedAccessException){failure=e;}
 throw new IOException("诊断导出失败：诊断目录不可写。",failure);
 }
}
