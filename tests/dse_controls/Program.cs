using System;
using System.Reflection;
using System.Collections.Generic;
using HIDMaestro;
class Program {
 static byte[] Encode(HMGamepadState s)=>(byte[])typeof(Bridge).GetMethod("BuildDseData",BindingFlags.NonPublic|BindingFlags.Static)!.Invoke(null,new object[]{s,(byte)0,(uint)0})!;
 static unsafe void RawSwitch(){
  // Use the actual single-sample ingestion path without opening a controller.
  var type=typeof(Bridge).GetNestedType("Session",BindingFlags.NonPublic)!;
  var session=Activator.CreateInstance(type,BindingFlags.Instance|BindingFlags.Public|BindingFlags.NonPublic,null,new object[]{null,null,null},null)!;
  var add=typeof(Bridge).GetMethod("AddSwitchSamples",BindingFlags.NonPublic|BindingFlags.Static)!;
  var history=(List<Bridge.SwitchMotion>)type.GetField("SwitchHistory")!.GetValue(session)!;
  for(int n=0;n<3;n++){
   var samples=new Bridge.SensorSample[6];
   for(int a=0;a<6;a++)samples[a]=new Bridge.SensorSample{Page=0x20,Usage=(ushort)(a<3?0x453+a:0x457+a-3),MicroSi=(n+1)*100000,TimestampNs=(ulong)(100000000+n*5000000),SourceLo=7,SourceInstance=1,ReportSequence=(ulong)(n+1)};
   fixed(Bridge.SensorSample* data=samples)if(!(bool)add.Invoke(null,new object[]{session,Pointer.Box(data,typeof(Bridge.SensorSample*)),6})!)throw new Exception("single IMU report not ingested");
   var selected=Bridge.SelectSwitchSamples(history,true)!;
   if(selected[2]!=history[n] || (n==0&&(selected[0]!=null||selected[1]!=null)))throw new Exception("raw samples duplicated or lost");
  }
  var slots=Bridge.SelectSwitchSamples(history,true)!;var wire=Bridge.BuildSwitchData(default,slots);
  for(int n=0;n<3;n++){
   if(slots[n]!=history[n])throw new Exception("three physical report positions reordered");
   var expected=(short)Math.Round((double)(slots[n].Si[4]*180f/MathF.PI)*(13371.0/936));
   if(BitConverter.ToInt16(wire,22+n*12)!=expected)throw new Exception("Switch raw gyro not encoded");
  }
  if(Bridge.SelectSwitchSamples(history,false)!=null)throw new Exception("expired history reused");
  Console.WriteLine("PASS single IMU reports -> three timestamped Switch positions; no fabricated history");
 }
 static void Main(){
  RawSwitch();
  // Gyro -> right stick must never synthesize D-pad/menu-button input.
  foreach(float x in new[]{0f,.1f,.5f,.9f,1f})foreach(float y in new[]{0f,.1f,.5f,.9f,1f}){
   HMGamepadState s=default;s.Axes=new Dictionary<HMAxis,float>{{HMAxis.Z,x},{HMAxis.Rz,y}};
   var report=Encode(s);
   if(report[7]!=8||report[8]!=0||report[9]!=0)throw new Exception("Right-stick output contaminated buttons/hat");
   if(report[2]!=(byte)MathF.Round(x*255)||report[3]!=(byte)MathF.Round(y*255))throw new Exception("Right-stick axis encoding mismatch");
  }
  Console.WriteLine("PASS 25 right-stick positions: D-pad neutral, all buttons released");
  var cases=new[]{(HMButton.Back,8,16),(HMButton.Start,8,32),(HMButton.LeftStick,8,64),(HMButton.RightStick,8,128),(HMButton.Guide,9,1),(HMButton.Touchpad,9,2),(HMButton.Misc1,9,4),(HMButton.LeftPaddle2,9,16),(HMButton.RightPaddle2,9,32),(HMButton.LeftPaddle,9,64),(HMButton.RightPaddle,9,128)};
  foreach(var (button,index,mask) in cases){
   HMGamepadState s=default;s.Buttons=button;var report=Encode(s);var neutral=Encode(default);
   for(int i=0;i<report.Length;i++)if(report[i]!=(i==index?(neutral[i]|mask):neutral[i]))throw new Exception($"Wrong report for {button} byte {i}");
   if(Encode(default)[index]!=neutral[index])throw new Exception("Release retained bit");
   Console.WriteLine($"PASS {button}: payload[{index}]={mask}; unrelated bytes unchanged; release neutral");
  }
 }
}
