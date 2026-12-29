using System.Text.Json.Nodes;

namespace FreeInput.BehaviorMapping;

internal static class Fields
{
    public static string Text(this JsonNode? n,string key,string d="")=>n?[key]?.ToString()??d;
    public static bool Flag(this JsonNode? n,string key,bool d=false)=>n?[key]?.GetValue<bool>()??d;

}

// Normalized by the protocol translator. Names refer to the selected physical
// layout only, never to editable labels, game actions or the output device.
public sealed class PhysicalFrame
{
    public ulong MeasurementNs {get;set;}
    public ulong Segment {get;set;}
    public bool MotionSample {get;set;}=true;
    public ulong TimeNs {get;set;}
    public int[] Keys {get;set;}=[];
    public int[] Values {get;set;}=[];
    public int[] Directions {get;set;}=[];
    public double[] Angular {get;set;}=[0,0,0];
    public double[] Gravity {get;set;}=[0,0,0];
    public double[][] Touch {get;set;}=[];
}
