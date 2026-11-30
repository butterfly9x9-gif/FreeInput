using System.Text.RegularExpressions;
namespace Mapper.Frontend;
// State comes only from native events, never elapsed UI time or polling rate.
internal sealed class SessionCalibration {
 string? status,source; int samples;bool retained;
 public void Reset(){status=null;source=null;samples=0;retained=false;}
 public void Observe(string line){
 if(!line.StartsWith("GYRO_CALIBRATION status=",StringComparison.Ordinal))return;
 string Field(string name)=>Regex.Match(line,@"(?:^|\s)"+name+@"=([^\s]+)").Groups[1].Value;
 var next=Field("status");if(next is not ("READY" or "COLLECTING" or "RECALIBRATING" or "FAILED" or "UNCALIBRATED"))return;
 status=next;source=Field("source_instance");int.TryParse(Field("samples"),out samples);retained=Field("old_bias_retained")=="1";
 }
 public object? Snapshot()=>status==null?null:new {status,samples,oldBiasRetained=retained,sourceInstance=source};
}
