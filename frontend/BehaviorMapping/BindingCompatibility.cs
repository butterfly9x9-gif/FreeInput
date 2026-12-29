using System.Text.Json.Nodes;

namespace FreeInput.BehaviorMapping;

// A binding carries a capability, not a device-to-device conversion. The same
// contract is used for saved bindings, candidate selection and plan encoding.
internal enum Payload { Button, TouchButton, TouchVector, Gesture, Direction, Scalar, Vector, Rate, SixAxis, Contacts, Position, Delta }
internal enum RouteKind { Digital, Keys, Mouse, Analog, Motion, Touch }
internal enum Transfer { Button, Wheel, Directions, Fixed, Speed, Continuous, Angle, Relative, RawMotion, Match, RawTouch, Absolute, Offset }

internal readonly record struct OutputContract(RouteKind Kind,Transfer Mode)
{
    public static OutputContract Read(string id,JsonNode? settings,Destination kind)
    {
        if(kind!=Destination.Stream)
            return new(RouteKind.Digital,kind==Destination.Wheel?Transfer.Wheel:Transfer.Button);
        if(OutputPorts.IsGroup(id))return new(RouteKind.Keys,Transfer.Directions);
        var p=settings?["analogOutput"];
        if(id.EndsWith(" / 陀螺仪"))
            return new(RouteKind.Motion,p.Text("imuMode")=="match"?Transfer.Match:Transfer.RawMotion);
        if(id.EndsWith(" / 触摸板")){
            var t=settings?["touchOutput"];
            return new(RouteKind.Touch,t.Text("mode") switch{
                "raw"=>Transfer.RawTouch, "click"=>Transfer.Button,
                "move"=>t.Text("move","absolute") switch{
                    "absolute"=>Transfer.Absolute, "relative"=>Transfer.Relative, _=>Transfer.Offset
                },
                _=>Transfer.Fixed
            });
        }
        bool mouse=id=="鼠标 / 移动";
        var route=p.Text("route","xy");
        var path=p?["paths"]?[route=="split"?"x":route];
        return new(mouse?RouteKind.Mouse:RouteKind.Analog,path.Text("mode") switch{
            "fixed"=>Transfer.Fixed,
            "angle" when mouse=>Transfer.Angle,
            "relative" when mouse=>Transfer.Relative,
            _=>mouse?Transfer.Speed:Transfer.Continuous
        });
    }
}

internal sealed class BindingCompatibility(InputLayout layout,Func<string,bool>? supports=null)
{
    // Older snapshots with no zones used the entire native surface.
    public static bool RawTouch(JsonNode? p)=>p.Text("touchMode","raw")=="raw" &&
        p.Flag("passTouch",p?["touchInput"]==null);

    IEnumerable<Payload> Signals(string id,JsonNode? input)
    {
        if(id=="触摸板"){
            if(RawTouch(input))yield return Payload.Contacts;
            else if(input?["touchInput"] is JsonArray {Count:>0} items){
                foreach(var row in items)yield return row?["op"].Text("type") switch{
                    "swipe"=>Payload.TouchButton,"delta"=>Payload.Delta,"stick"=>Payload.TouchVector,
                    "position"=>Payload.Position,_=>Payload.TouchButton
                };
            }
            yield break;
        }
        if(id=="陀螺仪"){
            yield return input?["motion"].Text("mode") switch{
                "姿态"=>Payload.Gesture,"穿透"=>Payload.SixAxis,_=>Payload.Rate
            };
            yield break;
        }
        yield return layout.TypeOf(id,input) switch{
            ChannelType.Axis or ChannelType.Trigger=>Payload.Scalar,
            ChannelType.Signal=>Payload.Vector,
            _ when id.Length>0 && "↑→↓←".Contains(id[^1])=>Payload.Direction,
            _=>Payload.Button
        };
    }

    // The source mode determines the signal, even if a destination could
    // technically treat any nonzero value as a press.
    static bool Accepts(Transfer mode,Payload signal)=>signal switch{
        Payload.Contacts=>mode==Transfer.RawTouch,
        Payload.SixAxis=>mode==Transfer.RawMotion,
        Payload.Rate=>mode is Transfer.Continuous or Transfer.Speed or Transfer.Match or Transfer.Angle,
        Payload.Gesture=>mode==Transfer.Button,
        Payload.TouchButton=>mode is Transfer.Button or Transfer.Wheel or Transfer.Fixed,
        Payload.TouchVector or Payload.Delta or Payload.Position=>mode switch{
            Transfer.Directions or Transfer.Continuous or Transfer.Speed or Transfer.Offset=>true,
            Transfer.Absolute=>signal==Payload.Position,
            Transfer.Relative=>signal==Payload.Delta,
            Transfer.Angle or Transfer.Match=>signal==Payload.TouchVector,
            _=>false
        },
        _=>mode switch{
            Transfer.Button or Transfer.Wheel or Transfer.Fixed or Transfer.Continuous or Transfer.Speed=>true,
            Transfer.Directions or Transfer.Angle=>signal is Payload.Vector or Payload.Direction,
            Transfer.Match or Transfer.Offset=>signal is Payload.Vector or Payload.Direction or Payload.Scalar,
            _=>false
        }
    };

    public string? Issue(string id,JsonNode? input,string output,JsonNode? settings)
    {
        if(supports?.Invoke(output)==false)return output+" 当前输出协议不支持";
        if(OutputPorts.Kind(output,settings) is not Destination kind)return output+" 输出尚未接入";
        var mode=OutputContract.Read(output,settings,kind).Mode;
        foreach(var signal in Signals(id,input)){
            if(Accepts(mode,signal))continue;
            if(signal==Payload.TouchButton)
                return "触摸、按压和滑动手势可触发按键、滚轮或固定量，无法输出到「"+output+"」";
            if(signal==Payload.Contacts)return "原始触摸穿透需要虚拟触摸板的原生穿透输出";
            if(signal is Payload.TouchVector or Payload.Delta or Payload.Position)
                return "该触摸区域提供连续量，请选择对应的连续输出或方向按键组，无法输出到「"+output+"」";
            if(signal==Payload.Rate&&mode is Transfer.Button or Transfer.Wheel or Transfer.Fixed)
                return "陀螺仪瞄准提供连续量。触发按键请使用姿态模式";
            if(signal==Payload.SixAxis)return "陀螺仪穿透需要虚拟陀螺仪穿透输出";
            if(signal==Payload.Gesture)return "陀螺仪姿态只能映射到按键，无法输出到「"+output+"」";
            var need=mode switch{
                Transfer.Directions=>"方向组需要摇杆、双轴、方向键或触摸板连续输入",
                Transfer.Relative=>"相对位移需要触摸板连续滑动",
                Transfer.Absolute=>"绝对位置需要触摸板位置输入",
                Transfer.Offset=>"中心偏移需要轴或方向输入",
                Transfer.Angle=>"视角移动需要角速度或二维方向输入",
                Transfer.RawTouch=>"触摸穿透需要原始触摸板输入",
                Transfer.RawMotion=>"六轴穿透需要将输入陀螺仪设为穿透",
                Transfer.Match=>"指定空间需要角速度或轴向输入",
                _=>"请更换输入信号或输出模式"
            };
            return id+" → "+output+" · "+need;
        }
        return null;
    }
}
