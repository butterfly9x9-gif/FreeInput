using Mapper.Frontend;
using System.Security.AccessControl;
using System.Security.Principal;
var root=Path.Combine(Path.GetTempPath(),"freeinput-storage-tests-"+Guid.NewGuid().ToString("N"));
Directory.CreateDirectory(root);
int checks=0;
void Check(bool condition,string label){if(!condition)throw new Exception(label);Console.WriteLine("PASS "+label);checks++;}
try {
 var good=Path.Combine(root,"中文 path"); HostStorage.VerifyWritable(good);
 Check(!Directory.EnumerateFileSystemEntries(good).Any(),"write/read probe leaves no files");
 var blocked=Path.Combine(root,"blocked");File.WriteAllText(blocked,"preserve");
 var reported=new List<string>();
 var selected=HostStorage.SelectWritable(new[]{blocked,good},(p,r)=>reported.Add(r));
 Check(selected==good && reported.Count==2,"failed preferred directory falls back");
 Check(File.ReadAllText(blocked)=="preserve","existing data preserved");
 try {HostStorage.SelectWritable(new[]{blocked},(_,_)=>{});throw new Exception("accepted all-invalid paths");}
 catch(IOException e){Check(e.Message.Contains("没有可读写"),"all-invalid paths give actionable failure");}
 try {HostStorage.VerifyProfiles(blocked);throw new Exception("profile silently relocated");}
 catch(IOException e){Check(e.Message.Contains("原 Profile 未移动或删除"),"Profile failure remains explicit");}
 var denied=Directory.CreateDirectory(Path.Combine(root,"denied"));var original=denied.GetAccessControl();
 try {
  var acl=denied.GetAccessControl();acl.AddAccessRule(new FileSystemAccessRule(WindowsIdentity.GetCurrent().User!,FileSystemRights.WriteData,AccessControlType.Deny));denied.SetAccessControl(acl);
  reported.Clear();selected=HostStorage.SelectWritable(new[]{denied.FullName,good},(_,r)=>reported.Add(r));
  Check(selected==good && reported[0].Contains("80070005"),"actual access-denied falls back");
 } finally {denied.SetAccessControl(original);}
 Check(HostStorage.SelectWritable(new[]{good},(_,_)=>{})==good,"writable directory reused");
 var diagnostic=new StartupDiagnostics(new[]{blocked,good});
 diagnostic.Mark("test stage","retained evidence");
 var message=diagnostic.Failure(new UnauthorizedAccessException("test denial"));
 var logfile=Directory.GetFiles(Path.Combine(good,"Diagnostics")).Single();
 Check(message.Contains(logfile) && File.ReadAllText(logfile).Contains("retained evidence") && File.ReadAllText(logfile).Contains("日志位置不可写"),"log fallback preserves original evidence and failures");
 var nowhere=new StartupDiagnostics(new[]{blocked});
 Check(nowhere.Failure(new IOException("original failure")).Contains("所有备用日志位置"),"all log locations denied still report original error");
 Console.WriteLine($"{checks} checks passed");
} finally {Directory.Delete(root,true);}
