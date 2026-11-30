using System.Security.Principal;
using System.Text.Json;
using HIDMaestro;
using FreeInput.Shared;

// A separate, bounded host operation. No real controller input, HidHide, or
// automatic uninstall/cleanup-all commands. Only its own test device is disposed.
internal static class Program {
 static int Main(string[] args) {
  try {
   if(args.Length!=2||args[1]!="--authorize-system-changes"||!OutputPreparation.IsAction(args[0]))throw new ArgumentException("操作必须经过 FreeInput 明确确认。");
   using var identity=WindowsIdentity.GetCurrent();
   bool admin=new WindowsPrincipal(identity).IsInRole(WindowsBuiltInRole.Administrator);
   if(!admin)throw new UnauthorizedAccessException("需要管理员权限。");
   using var lease=new OutputLease();
   var message=OutputPreparation.Run(args[0],true,admin,()=>new SdkPreparation());
   Console.WriteLine(JsonSerializer.Serialize(new{ok=true,message}));return 0;
  }catch(Exception e){Console.WriteLine(JsonSerializer.Serialize(new{ok=false,message=e is HMDriverVersionException?"驱动协议不兼容，请保留诊断并更新 FreeInput。"+e.Message:e.Message}));return 1;}
 }
 sealed class SdkPreparation:IOutputPreparation {
  HMContext? ownedContext;
  HMContext Context=>ownedContext??=new HMContext();
  public string InstallBase(){Context.InstallDriver();return Context.LastDriverInstall switch {
   HMDriverInstallOutcome.AlreadyCurrent=>"基础驱动已是当前版本。",
   HMDriverInstallOutcome.KeptNewer=>"保留已安装的较新驱动，未降级。请继续进行输出自检。",
   HMDriverInstallOutcome.Upgraded=>"基础驱动已更新，请继续进行输出自检。",
   _=>"基础驱动已准备完成，请继续进行输出自检。"};}
  public void InstallUsb()=>HMContext.InstallUsbipBackend();
  public IDisposable CreateNeutralProbe(){
   Context.LoadDefaultProfiles();
   var profile=Context.GetProfile("xbox-360-wired")??throw new InvalidOperationException("测试输出模板缺失。");
   var controller=Context.CreateController(profile);
   try {
    var axes=new Dictionary<HMAxis,float>();
    foreach(var stick in profile.Sticks){axes[stick.XAxis]=.5f;axes[stick.YAxis]=.5f;}
    foreach(var trigger in profile.Triggers)axes[trigger.Axis]=0;
    controller.SubmitState(new HMGamepadState{Axes=axes,Hat=HMHat.None});
    if(controller.DriverVersion==null)throw new InvalidOperationException("已创建设备，但尚未读到驱动协议版本。");
    return controller;
   }catch{controller.Dispose();throw;}
  }
  public void Dispose()=>ownedContext?.Dispose();
 }
}
