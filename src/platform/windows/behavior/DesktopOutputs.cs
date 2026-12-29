using System.IO;
using System.Runtime.InteropServices;
using FreeInput.BehaviorMapping;

// Windows injection is confined to the live host. Recording has no sink.
internal sealed class DesktopOutputs(Action<DesktopOutputs.Input> write) : IDisposable
{
    [StructLayout(LayoutKind.Sequential)]
    internal struct Keyboard { public ushort Vk,Scan; public uint Flags,Time; public nuint Extra; }
    [StructLayout(LayoutKind.Sequential)]
    internal struct Mouse { public int X,Y,Data; public uint Flags,Time; public nuint Extra; }
    [StructLayout(LayoutKind.Explicit)]
    internal struct Input {
        [FieldOffset(0)] public uint Type;
        [FieldOffset(8)] public Keyboard Key;
        [FieldOffset(8)] public Mouse Pointer;
    }
    [DllImport("user32",SetLastError=true)] static extern uint SendInput(uint count,ref Input input,int size);
    [DllImport("user32")] static extern uint MapVirtualKeyW(uint code,uint mode);
    static readonly Dictionary<string,ushort> Keys=new(){
        ["Esc"]=27,["Back"]=8,["Tab"]=9,["Enter"]=13,["Space"]=32,["Caps"]=20,
        ["Shift"]=160,["RShift"]=161,["Ctrl"]=162,["RCtrl"]=163,["Alt"]=164,["RAlt"]=165,
        ["Win"]=91,["RWin"]=92,["Menu"]=93,["PrtSc"]=44,["ScrLk"]=145,["Pause"]=19,
        ["Ins"]=45,["Del"]=46,["Home"]=36,["End"]=35,["PgUp"]=33,["PgDn"]=34,
        ["←"]=37,["↑"]=38,["→"]=39,["↓"]=40,[";"]=186,["="]=187,[","]=188,
        ["-"]=189,["."]=190,["/"]=191,["`"]=192,["["]=219,["\\"]=220,["]"]=221,["'"]=222
    };
    static DesktopOutputs(){
        foreach(char c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")Keys[c.ToString()]=c;
        for(int i=1;i<=12;i++)Keys["F"+i]=(ushort)(111+i);
    }
    readonly HashSet<OutputAddress> held=[];
    public static void Inject(Input input){
        if(SendInput(1,ref input,Marshal.SizeOf<Input>())!=1)
            throw new IOException("系统未接受键鼠输出，请检查游戏与 FreeInput 的权限级别");
    }
    public static bool Supports(string key)=>Keys.ContainsKey(key);
    internal static Input Encode(OutputChange change){
        var name=change.Address.Control;
        if(change.Address.Device==OutputDevice.Keyboard){
            ushort vk=Keys[name];
            uint scan=MapVirtualKeyW(vk,4);
            bool physical=scan!=0 && vk!=19;
            uint flags=(physical?8u:0u)|((scan>>8)==0xe0?1u:0u)|(change.Down?0u:2u);
            return new(){Type=1,Key=new(){Vk=physical?(ushort)0:vk,Scan=(ushort)(scan&255),Flags=flags}};
        }
        uint mask=name switch {
            "移动"=>1,"左键"=>2,"右键"=>8,"中键"=>32,"侧键1" or "侧键2"=>128,
            "滚轮上" or "滚轮下"=>2048,_=>throw new InvalidDataException(change.Port)
        };
        int data=mask==128?(name=="侧键1"?1:2):change.Notches*120;
        if(!change.Down && mask is not (1 or 2048))mask<<=1;
        // Windows takes signed LONG coordinates. Drop an unrepresentable
        // packet as a unit, never wrap, saturate or tear down held outputs.
        static bool Fits(double n)=>n is >=int.MinValue and <=int.MaxValue;
        if(!Fits(change.X)||!Fits(change.Y))return default;
        return new(){Pointer=new(){X=(int)change.X,Y=(int)change.Y,Data=data,Flags=mask}};
    }
    public void Apply(OutputChange change){
        if(change.Address.Control=="移动"||change.Notches!=0){
            var packet=Encode(change);
            if(packet.Pointer.Flags!=0)write(packet);
            return;
        }
        if(held.Contains(change.Address)==change.Down)return;
        write(Encode(change));
        if(change.Down)held.Add(change.Address);else held.Remove(change.Address);
    }
    public void Dispose(){
        Exception? failure=null;
        foreach(var key in held.ToArray())try{Apply(new(0,key,false));}catch(Exception e){failure=e;}
        if(failure!=null)throw failure;
    }
}
