using System;
using System.Linq;
using System.Reflection;
using System.Collections.Generic;
using HIDMaestro;
using HIDMaestro.Internal;
using HIDMaestro.Internal.Usbip;

// Offline production encoder + pinned SDK protocol. Never construct HMContext.
unsafe class Program {
 static void Check(bool ok,string message){if(!ok)throw new Exception(message);Console.WriteLine("PASS "+message);}
 static byte[] Command(byte cmd,byte sub,params byte[] payload){var b=new byte[8+payload.Length];b[0]=cmd;b[1]=0x91;b[3]=sub;b[5]=(byte)payload.Length;payload.CopyTo(b,8);return b;}
 static void Main(){
  var mouseProfile=ProfileDatabase.Load("profiles/hidmaestro203-source-follow").All.Single(p=>p.Id=="freeinput-relative-mouse");
  var mousePacker=new KeyboardMousePacker(mouseProfile.GetDescriptorBytes());
  uint extra=0;bool sent=false;
  var mouseFrames=mousePacker.PackMouse(new HMMouseState{Buttons=HMMouseButtons.Left|HMMouseButtons.Forward,X=123456,Y=-76543,Wheel=-2},ref extra,ref sent,new KeyboardMouseBuffers());
  long totalX=0,totalY=0,totalWheel=0;foreach(var wireMouse in mouseFrames){Check(wireMouse.Length==6&&wireMouse[0]==17,"virtual mouse five-button wire state");totalX+=BitConverter.ToInt16(wireMouse,1);totalY+=BitConverter.ToInt16(wireMouse,3);totalWheel+=(sbyte)wireMouse[5];}
  Check(totalX==123456&&totalY==-76543&&totalWheel==-2,"virtual mouse SDK packing retains relative counts beyond one report");

  var p=ProfileDatabase.Load("profiles/hidmaestro203-source-follow").All.Single(p=>p.Id=="switch2-pro-controller-composite-source-follow");
  var protocol=CompiledProtocol.Compile(p,new UsbDescriptorSet(p))!;
  var engine=new ProtocolEngine(protocol,runner:ProgramBinder.BindLayouts(protocol.Model));
  Check(!engine.CanSend,"Switch 2 does not bypass receiver handshake");
  engine.HandlePacket(Command(3,0x0d,1,0,255,255,255,255,255,255));
  engine.HandlePacket(Command(3,0x0a,5));engine.HandlePacket(Command(0x0c,2,4));engine.HandlePacket(Command(0x0c,4,4));
  var drain=new byte[1024];while(engine.HasReply)engine.TakeReply(1024,drain);
  Check(engine.CanSend&&engine.SendsOnSubmit,"real start / report selection / IMU feature commands; submit delivery");
  var block=Bridge.BuildSwitch2Data(default,1234567);var wire=new byte[64];engine.SetStateBlock(block);engine.Peek(5,wire);
  Check(wire[0]==5&&BitConverter.ToUInt32(wire,43)==1234567,"SDK report 05 copies source microseconds, not reportsSent × 4000: "+Convert.ToHexString(wire));
  Check(wire.Skip(5).Take(4).All(b=>b==0)&&wire.Skip(49).Take(12).All(b=>b==0),"neutral report has no phantom keys or motion");
  Check(wire.Skip(11).Take(6).SequenceEqual(new byte[]{0,8,128,0,8,128}),"both sticks centered at 2048");
  var apply=typeof(Bridge).GetMethod("ApplySwitch2Field",BindingFlags.NonPublic|BindingFlags.Static)!;
  var hat=typeof(Bridge).GetMethod("DirectionButtons",BindingFlags.NonPublic|BindingFlags.Static)!;
  // Independent literal report-05 bit table from the pinned Switch 2 wire layout.
  int[] wireBits={42,43,40,41,46,47,49,50,56,58,59,57,62,63,48,51,52,53,64,65,54};
  for(int usage=1;usage<=21;usage++){
   HMGamepadState state=default;state.Axes=new();
   object[] args={state,0,new Bridge.Field{Page=9,Usage=(ushort)usage,Kind=1,Value=1,Normalized=1}};apply.Invoke(null,args);state=(HMGamepadState)args[0];state.Hat=(HMHat)hat.Invoke(null,new[]{args[1]})!;
   engine.SetStateBlock(Bridge.BuildSwitch2Data(state,1234567));engine.Peek(5,wire);
   for(int b=40;b<72;b++)if(((wire[b/8]>>(b%8))&1)!=(b==wireBits[usage-1]?1:0))throw new Exception("button isolation usage="+usage+" bit="+b);
  }
  Check(true,"all 21 independent buttons including GL, GR, C and four D-pad directions");
  HMGamepadState motion=default;motion.AccelGX=1;motion.AccelGY=2;motion.AccelGZ=3;motion.GyroDpsX=10;motion.GyroDpsY=20;motion.GyroDpsZ=30;
  engine.SetStateBlock(Bridge.BuildSwitch2Data(motion,0xfffffff0));engine.Peek(5,wire);
  Check(BitConverter.ToInt16(wire,49)==4096&&BitConverter.ToInt16(wire,51)==-12288&&BitConverter.ToInt16(wire,53)==8192,"acceleration units and X/-Z/Y order");
  Check(BitConverter.ToInt16(wire,55)==164&&BitConverter.ToInt16(wire,57)==-493&&BitConverter.ToInt16(wire,59)==329,"one gyro sample with X/-Z/Y encoding");
  engine.SetStateBlock(Bridge.BuildSwitch2Data(default,0x20));engine.Peek(5,wire);Check(BitConverter.ToUInt32(wire,43)==0x20,"32-bit sensor clock rollover");
  Clock();SonyClock(false);SonyClock(true);SwitchOrdinals();RawTickAggregate();
 }
 static void RawTickAggregate(){
  var values=new Bridge.SensorSample[18];
  for(int n=0;n<3;n++)for(int axis=0;axis<6;axis++)values[n*6+axis]=new(){Page=32,Usage=(ushort)(axis<3?0x453+axis:0x457+axis-3),TimestampNs=(ulong)(n+1)*1_000_000,SourceInstance=3,Segment=1,Basis=1,ReportSequence=(ulong)n,MicroSi=axis==3?(n==0?1:n==1?2:-3)*1_000_000:0};
  fixed(Bridge.SensorSample* ptr=values){
   var aggregate=Bridge.RawTickMotion(ptr,values.Length,true,0,(0,0,3,0,1,0,1));
   Check(Math.Abs(aggregate[3])<1e-6,"raw passthrough sums all three signed increments, not the last rate");
   values[12+3].MicroSi=6_000_000;
   aggregate=Bridge.RawTickMotion(ptr,values.Length,true,0,(0,0,3,0,1,0,1));
   Check(Math.Abs(aggregate[3]-3)<1e-6,"raw passthrough encodes accumulated angle over represented duration");
  }
 }
 static void SonyClock(bool ds4){
  var t=typeof(Bridge).GetNestedType("Session",BindingFlags.NonPublic)!;
  var s=Activator.CreateInstance(t,BindingFlags.Instance|BindingFlags.Public|BindingFlags.NonPublic,null,new object[]{null,null,null},null)!;
  var motion=t.GetField("Motion")!.GetValue(s)!;
  var prepare=typeof(Bridge).GetMethod("PrepareSonyMotion",BindingFlags.NonPublic|BindingFlags.Static)!;
  HMGamepadState encoded=default;
  uint Invoke(Bridge.SensorSample[] values){fixed(Bridge.SensorSample* ptr=values){object[] args={s,motion,default(HMGamepadState),Pointer.Box(ptr,typeof(Bridge.SensorSample*)),values.Length,ds4};uint tick=(uint)prepare.Invoke(null,args)!;motion=args[1];encoded=(HMGamepadState)args[2];return tick;}}
  Bridge.SensorSample[] Sample(ulong time,ushort ordinal,ulong segment=1){var a=new Bridge.SensorSample[6];for(int i=0;i<6;i++)a[i]=new(){Page=32,Usage=(ushort)(i<3?0x453+i:0x457+i-3),TimestampNs=time,ReportSequence=1,Ordinal=ordinal,SourceInstance=3,Segment=segment,Basis=1,MicroSi=i==3?(ordinal+1)*1000000:0};return a;}
  var ticks=new[]{Invoke(Sample(0,0)),Invoke(Sample(5_000_000,1)),Invoke(Sample(10_000_000,2))};
  Check(Math.Abs((long)ticks[1]-ticks[0]-15000)<16&&Math.Abs((long)ticks[2]-ticks[1]-15000)<16,(ds4?"DS4":"DSE")+" independent immediate submits retain 5 ms source intervals");
  Check(Math.Abs(encoded.GyroPitch-3*180/Math.PI*16)<=1,"Sony keeps each ordinal's actual motion in native counts");
  Check(Invoke(Sample(10_000_000,2))==ticks[2]&&Invoke(Array.Empty<Bridge.SensorSample>())==ticks[2],"Sony duplicate and button-only frames hold sensor clock");
  var a=Invoke(Sample(0,0,2));var b=Invoke(Sample(5_000_000,1,2));
  Check(Math.Abs((long)b-a-15000)<16,"Sony source segment reset preserves next sample interval");
  var broken=Sample(10_000_000,2,2);broken[5].Usage=broken[4].Usage;
  bool rejected=false;try{Invoke(broken);}catch(TargetInvocationException e)when(e.InnerException is InvalidOperationException){rejected=true;}
  Check(rejected,"Sony incomplete physical sample rejected");
 }
 static void SwitchOrdinals(){
  var t=typeof(Bridge).GetNestedType("Session",BindingFlags.NonPublic)!;
  var s=Activator.CreateInstance(t,BindingFlags.Instance|BindingFlags.Public|BindingFlags.NonPublic,null,new object[]{null,null,null},null)!;
  var add=typeof(Bridge).GetMethod("AddSwitchSamples",BindingFlags.NonPublic|BindingFlags.Static)!;
  for(ushort ordinal=0;ordinal<3;ordinal++){
   var values=new Bridge.SensorSample[6];for(int i=0;i<6;i++)values[i]=new(){Page=32,Usage=(ushort)(i<3?0x453+i:0x457+i-3),TimestampNs=1000000,ReportSequence=1,Ordinal=ordinal,SourceInstance=3,Basis=2,MicroSi=0};
   fixed(Bridge.SensorSample* ptr=values){object[] args={s,Pointer.Box(ptr,typeof(Bridge.SensorSample*)),values.Length};Check((bool)add.Invoke(null,args)!,"Switch retains equal-valued equal-host-time sample ordinal "+ordinal);Check(!(bool)add.Invoke(null,args)!,"Switch rejects replay of same report ordinal");}
  }
 }
 static void Clock(){
  var t=typeof(Bridge).GetNestedType("Session",BindingFlags.NonPublic)!;
  var s=Activator.CreateInstance(t,BindingFlags.Instance|BindingFlags.Public|BindingFlags.NonPublic,null,new object[]{null,null,null},null)!;
  var motion=t.GetField("Motion")!.GetValue(s)!;
  var prepare=typeof(Bridge).GetMethod("PrepareSwitch2Motion",BindingFlags.NonPublic|BindingFlags.Static)!;
  HMGamepadState encoded=default;
  uint Invoke(Bridge.SensorSample[] values,bool reset=false){fixed(Bridge.SensorSample* ptr=values){object[] args={s,motion,default(HMGamepadState),Pointer.Box(ptr,typeof(Bridge.SensorSample*)),values.Length,reset};uint tick=(uint)prepare.Invoke(null,args)!;motion=args[1];encoded=(HMGamepadState)args[2];return tick;}}
  Bridge.SensorSample[] Sample(ulong time,ulong sequence,double matched=0){var a=new Bridge.SensorSample[6];for(int i=0;i<6;i++)a[i]=new(){Page=32,Usage=(ushort)(i<3?0x453+i:0x457+i-3),TimestampNs=time,ReportSequence=sequence,SourceInstance=3,Segment=1,Basis=1,MicroSi=i==3?1000000:0,MatchedSi=i==3?1:0,MatchedInterval=matched};return a;}
  uint origin=Invoke(Sample(0,0));
  Check(Math.Abs(encoded.GyroDpsX-180/Math.PI)<.001,"zero-origin physical motion is encoded, not silently dropped");
  Check(Invoke(Sample(0,0))==origin&&Invoke(Array.Empty<Bridge.SensorSample>())==origin,"duplicate zero-origin and button-only packets do not advance sensor clock");
  uint first=Invoke(Sample(1_000_000,1));Check(first-origin==1000,"valid zero-origin device clock preserves first interval");
  uint a=Invoke(Sample(1_000_000_000,1)),b=Invoke(Sample(1_005_000_000,2)),c=Invoke(Sample(1_006_000_000,3));
  Check(b-a==5000&&c-b==1000,"raw IMU retains irregular 5 ms / 1 ms source intervals");
  Check(Invoke(Sample(1_006_000_000,3))==c&&Invoke(Array.Empty<Bridge.SensorSample>())==c,"duplicate and button-only delivery does not invent sensor time");
  var restart=Sample(0,4);foreach(ref var v in restart.AsSpan())v.Segment=2;
  a=Invoke(restart);foreach(ref var v in restart.AsSpan()){v.TimestampNs=3_000_000;v.ReportSequence++;}
  b=Invoke(restart);Check(b-a==3000,"new device segment accepts zero origin and preserves next interval");
  a=Invoke(Sample(0,8),true);b=Invoke(Sample(1_000_000,9));Check(b-a==1000,"explicit history reset also accepts zero origin");
  var broken=Sample(2_000_000,10);broken[5].Usage=broken[4].Usage;
  bool rejected=false;try{Invoke(broken);}catch(TargetInvocationException e)when(e.InnerException is InvalidOperationException){rejected=true;}
  Check(rejected,"duplicate/missing sensor axes remain rejected");
  a=Invoke(Sample(2_000_000_000,4,.005));b=Invoke(Sample(2_002_000_000,5,.002));
  Check(b-a==2000,"aim-matched output uses represented motion interval");
  var moving=Sample(2_003_000_000,6,.001);var stopped=Sample(2_004_000_000,7,.001);
  foreach(ref var v in stopped.AsSpan())v.MatchedSi=0;
  c=Invoke(moving.Concat(stopped).ToArray());
  Check(c-b==2000&&encoded.GyroDpsX>28&&encoded.GyroDpsX<30,"virtual IMU tick ending stationary retains preceding movement");

 }
}
