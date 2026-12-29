namespace FreeInput.BehaviorMapping;

public readonly record struct TouchContact(int Slot,int Id,double X,double Y);
// Resolve display-independent port IDs once at snapshot creation. The adapter
// consumes the endpoint, while recordings still expose the original string.
public enum OutputDevice { Keyboard, Mouse, Pad }
public sealed record OutputAddress(string Id,OutputDevice Device,string Model,string Control)
{
    public static OutputAddress Parse(string id){
        int split=id.IndexOf(" / ",StringComparison.Ordinal);
        if(split<1)throw new InvalidDataException("输出标识无效");
        var model=id[..split];
        var type=model switch{"键盘"=>OutputDevice.Keyboard,"鼠标"=>OutputDevice.Mouse,_=>OutputDevice.Pad};
        return new(id,type,model,id[(split+3)..]);
    }
    public static implicit operator OutputAddress(string id)=>Parse(id);
}
public sealed record OutputChange(long AtUs,[property:System.Text.Json.Serialization.JsonIgnore] OutputAddress Address,bool Down,int Notches=0,double X=0,double Y=0,
    double[]? Angular=null,double[]? Gravity=null,TouchContact[]? Touch=null,bool TouchClick=false,
    ulong MeasurementNs=0,ulong Segment=0,double MatchedInterval=0)
{
    public string Port=>Address.Id;
}
