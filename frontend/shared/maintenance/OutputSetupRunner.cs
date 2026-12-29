using System.Diagnostics;
using System.IO;
using System.Text.Json;
namespace Mapper.Frontend;
internal static class OutputSetupRunner {
 internal static async Task<object> Run(string root,string action,CancellationToken token)=>
     new{message=await Execute(root,action,token,false)};
 internal static async Task<string> Execute(string root,string action,CancellationToken token,bool elevate) {
  token.ThrowIfCancellationRequested();
  if(!FreeInput.Shared.OutputPreparation.IsAction(action))throw new InvalidDataException("未知输出操作。");
  var exe=Path.Combine(root,"output-setup","FreeInput.OutputSetup.exe");
  if(elevate){
   // Elevate only the packaged, fixed-function helper. The editor stays at
   // its existing integrity level. No arguments originate in a file path.
   var start=new ProcessStartInfo(exe){UseShellExecute=true,Verb="runas",
       WindowStyle=ProcessWindowStyle.Hidden,WorkingDirectory=Path.GetDirectoryName(exe)!};
   start.ArgumentList.Add(action);
   start.ArgumentList.Add("--authorize-system-changes");
   using var elevated=Process.Start(start)??throw new IOException("无法启动虚拟输出维护工具。");
   await elevated.WaitForExitAsync(token);
   if(elevated.ExitCode!=0)throw new IOException("系统维护未成功，请重新检测驱动。以管理员身份运行 FreeInput 可查看组件的详细错误。");
   return action=="probe"?"已创建并释放中立测试手柄。":"维护工具执行完成，请检查驱动状态。";
  }
  var info=new ProcessStartInfo(exe){UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true,RedirectStandardInput=true,WorkingDirectory=Path.GetDirectoryName(exe)!};
  info.ArgumentList.Add(action);info.ArgumentList.Add("--authorize-system-changes");
  using var process=new Process{StartInfo=info};process.Start();process.StandardInput.Close();
  using var timeout=CancellationTokenSource.CreateLinkedTokenSource(token);timeout.CancelAfter(TimeSpan.FromMinutes(3));
  var output=process.StandardOutput.ReadToEndAsync();var errors=process.StandardError.ReadToEndAsync();
  try{await process.WaitForExitAsync(timeout.Token);}
  catch(OperationCanceledException){try{process.Kill(true);await process.WaitForExitAsync();}catch(InvalidOperationException){}throw new IOException("输出准备被中止或超时。系统变更可能已经部分完成，请重新检测；不能视为已回滚。");}
  var text=await output;var error=await errors;
  if(text.Length>1024*1024||error.Length>1024*1024)throw new IOException("输出准备诊断过大。");
  // SDK may write progress; the last JSON line is the helper's result.
  var last=text.Split('\n').LastOrDefault(s=>s.TrimStart().StartsWith('{'))??throw new IOException("输出准备未返回结果。"+error);
  using var result=JsonDocument.Parse(last);
  var message=result.RootElement.GetProperty("message").GetString()??"输出准备未返回说明。";
  if(process.ExitCode!=0||!result.RootElement.GetProperty("ok").GetBoolean())throw new IOException(message);
  return message;
 }
}
