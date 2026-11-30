using System;
using System.Collections.Generic;
using System.Reflection;
using HIDMaestro;
class Program {
 static byte[] Encode(HMGamepadState s) => (byte[])typeof(Bridge).GetMethod("BuildDseData",BindingFlags.NonPublic|BindingFlags.Static)!.Invoke(null,new object[]{s,(byte)37,(uint)123456})!;
 static void Check(bool ok,string why) {if(!ok)throw new Exception(why);}
 static void Main() {
  int cases=0;
  foreach(bool right in new[]{false,true}) foreach(int raw in new[]{0,1,2,63,127,128,254,255}) foreach(bool explicitDown in new[]{false,true}) {
   HMGamepadState s=default;
   s.Axes=new Dictionary<HMAxis,float>{{right?HMAxis.Ry:HMAxis.Rx,raw/255f}};
   if(explicitDown)s.Buttons=right?HMButton.RightTriggerClick:HMButton.LeftTriggerClick;
   var r=Encode(s); int mask=right?8:4;
   Check(r[right?5:4]==raw,"analog byte changed");
   Check(((r[8]&mask)!=0)==(raw>0||explicitDown),$"trigger digital mismatch right={right} raw={raw} explicit={explicitDown}");
   Check((r[8]&(right?4:8))==0,"other trigger leaked");cases++;
  }
  // A report is a fresh snapshot: stop, disconnect, and neutral must clear it.
  HMGamepadState held=default;held.Axes=new(){{HMAxis.Rx,1},{HMAxis.Ry,1}};
  Check((Encode(held)[8]&12)==12,"both triggers");
  Check((Encode(default)[8]&12)==0,"neutral retained trigger");
  // Digital ownership is OR'ed, never overwritten by an idle analog axis.
  held.Axes[HMAxis.Rx]=0;held.Buttons=HMButton.LeftTriggerClick|HMButton.A;
  Check((Encode(held)[8]&12)==12,"digital owner cleared");
  Check((Encode(held)[7]&32)!=0,"face button lost");
  var neutral=Encode(default);Check(neutral[0]==128&&neutral[1]==128&&neutral[2]==128&&neutral[3]==128,"stick neutral changed");
  held.GyroPitch=123;held.GyroYaw=-321;held.AccelX=8192;
  var before=Encode(held);held.Axes[HMAxis.Rx]=1;var after=Encode(held);
  for(int i=0;i<63;i++)if(i!=4&&i!=8)Check(before[i]==after[i],$"unrelated byte {i} changed");
  Console.WriteLine($"PASS {cases} trigger cases; neutral, explicit owner, face buttons, sticks, IMU byte isolation");
 }
}
