using FreeInput.Client;
using System.Text.Json;
using System.Text.Json.Nodes;

internal record TraceEvent(ulong AtUs,string Target,bool Down,double Notches,double X,double Y);
internal interface IRecording : IDisposable
{
    TraceEvent[] Step(ulong now,JsonObject? frame,bool reset,int[]? values);
    ulong DeadlineNs {get;}
    bool FinishingRelease {get;}
}
internal sealed class NativeRecording(MappingClient.Preview session) : IRecording
{
    public ulong DeadlineNs {get;private set;}
    public bool FinishingRelease {get;private set;}
    public void Dispose()=>session.Dispose();
    public TraceEvent[] Step(ulong now,JsonObject? frame,bool reset,int[]? values)
    {
        JsonObject request=new(){["atNs"]=now};
        if(reset)request["stop"]=true;
        else if(values!=null){
            request["manual"]=JsonSerializer.SerializeToNode(values);
            request["holdManual"]=true;
        }
        else if(frame==null)request["timer"]=true;
        else{
            // Missing samples stay absent. JSON null is not a 3-component signal.
            void Copy(string field,string port){
                if(frame[field] is JsonNode value)request[port]=value.DeepClone();
            }
            Copy("keys","keys");
            Copy("values","axes");
            Copy("directions","hats");
            Copy("touch","touch");
            if(frame["motionSample"]?.GetValue<bool>()!=false){
                Copy("angular","gyroRadS");
                if(frame["gyroBiasDps"]!=null)Copy("gyroBiasDps","gyroBiasDps");
            }
            Copy("gravity","accel");
            // The monitor publishes IMU epochs, not device disconnects.
            // Zero is the first valid measurement in an epoch.
            Copy("timeNs","reportNs");
            Copy(frame["measurementNs"]!=null?"measurementNs":"timeNs","measurementNs");
            Copy("segment","imuSegment");
        }
        var result=session.Step(request);
        FinishingRelease=result["finishingRelease"]?.GetValue<bool>()==true;
        DeadlineNs=result["nextNs"]!.GetValue<ulong>();
        return result["events"]!.AsArray().Select(n=>{
            var e=n!.AsObject();
            string id=e["target"]!.ToString();
            return new TraceEvent(e["atNs"]!.GetValue<ulong>()/1000,session.Description["labels"]?[id]?.ToString()??id,
                e["down"]!.GetValue<bool>(),e["notches"]?.GetValue<double>()??0,
                e["value"]![0]!.GetValue<double>(),e["value"]![1]!.GetValue<double>());
        }).ToArray();
    }
}
