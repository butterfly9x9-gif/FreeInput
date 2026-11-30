using System.Runtime.InteropServices;
using Mapper.Frontend;
static class Program {
 [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern IntPtr OpenMutex(uint access,bool inherit,string name);
 [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);
 static readonly string Running=@"Local\FreeInput.Test.Running."+Guid.NewGuid().ToString("N"),Setup=Running+".Setup";
 static void CheckPresent(){var h=OpenMutex(0x00100000,false,Running);if(h==IntPtr.Zero)throw new Exception("Installer guard not visible");CloseHandle(h);}
 static void Main(){
  using(var one=new InstallationGuard(Running,Setup)){
   using(var two=new InstallationGuard(Running,Setup))CheckPresent();
   CheckPresent(); // another instance exiting cannot remove our presence
  }
  using(var installing=new Mutex(false,Setup)){
   try{using var blocked=new InstallationGuard(Running,Setup);throw new Exception("Startup ignored installer");}
   catch(InvalidOperationException){}
  }
  Console.WriteLine("DESKTOP_INSTALL_GUARD_PASS: shared lifetime, inspection and startup blocked during setup");
 }
}
