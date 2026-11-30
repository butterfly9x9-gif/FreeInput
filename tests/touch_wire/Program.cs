using System;
using System.Reflection;
using HIDMaestro;
class Program {
 static void Check(bool value,string message){if(!value)throw new Exception(message);}
 static byte[] Encode(HMGamepadState s,bool ds4)=>(byte[])typeof(Bridge).GetMethod(ds4?"BuildDs4Data":"BuildDseData",BindingFlags.NonPublic|BindingFlags.Static)!.Invoke(null,new object[]{s,(byte)37,(uint)123456})!;
 static (bool active,int id,int x,int y) Finger(byte[] d,int at)=>(0==(d[at]&128),d[at]&127,d[at+1]|(d[at+2]&15)<<8,d[at+2]>>4|d[at+3]<<4);
 static void Main(){
  foreach(var ds4 in new[]{false,true}) {
   int at=ds4?34:32;int ymax=ds4?941:1079;
   HMGamepadState s=default;s.TouchpadFinger0Active=s.TouchpadFinger1Active=true;
   s.TouchpadFinger0Id=7;s.TouchpadFinger1Id=127;
   s.TouchpadFinger0X=Bridge.SonyTouchCoordinate(1,false,ds4);s.TouchpadFinger0Y=Bridge.SonyTouchCoordinate(1,true,ds4);
   s.TouchpadFinger1X=Bridge.SonyTouchCoordinate(.25f,false,ds4);s.TouchpadFinger1Y=Bridge.SonyTouchCoordinate(.5f,true,ds4);
   s.Buttons=HMButton.Touchpad;var data=Encode(s,ds4);
   Check(Finger(data,at)==(true,7,1919,ymax),"first contact coordinate/id encoding");
   Check(Finger(data,at+4)==(true,127,480,(int)MathF.Round(ymax*.5f)),"second contact independent");
   Check((data[ds4?6:9]&2)!=0,"physical touch click bit");
   s.TouchpadFinger0Active=false;data=Encode(s,ds4);
   Check(Finger(data,at)==(false,7,0,0)&&Finger(data,at+4).active,"one lift preserves the other finger");
   data=Encode(default,ds4);Check(!Finger(data,at).active&&!Finger(data,at+4).active,"stop releases both fingers");
   Check(Bridge.SonyTouchCoordinate(-1,true,ds4)==0&&Bridge.SonyTouchCoordinate(2,true,ds4)==ymax,"coordinate limits");
   Console.WriteLine($"PASS {(ds4?"DS4":"DSE")}: two contacts, IDs, extents, click and lift encoded");
  }
 }
}
