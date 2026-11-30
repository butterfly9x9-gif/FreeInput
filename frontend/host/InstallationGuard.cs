using System.ComponentModel;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;
namespace Mapper.Frontend;
// Presence, not ownership: every desktop instance keeps the installer guard alive.
// Synchronize-only access permits other user sessions to share and inspect it.
internal sealed class InstallationGuard : IDisposable {
    readonly SafeWaitHandle handle;
    [StructLayout(LayoutKind.Sequential)] struct SecurityAttributes {public int length;public IntPtr descriptor;public int inherit;}
    [DllImport("advapi32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern bool ConvertStringSecurityDescriptorToSecurityDescriptor(string text,uint revision,out IntPtr result,out uint size);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern SafeWaitHandle CreateMutexEx(ref SecurityAttributes security,string name,uint flags,uint access);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern SafeWaitHandle OpenMutex(uint access,bool inherit,string name);
    [DllImport("kernel32.dll")] static extern IntPtr LocalFree(IntPtr value);
    static void CheckSetup(string name) {
        using var setup=OpenMutex(0x00100000,false,name);
        if(!setup.IsInvalid||Marshal.GetLastWin32Error()!=2)throw new InvalidOperationException("FreeInput 正在安装或卸载，请完成后再启动。");
    }
    internal InstallationGuard(string runningName=@"Global\FreeInput.Desktop.Running",string setupName=@"Global\FreeInput.Setup.Running") {
        CheckSetup(setupName);
        if(!ConvertStringSecurityDescriptorToSecurityDescriptor("D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x00100000;;;WD)",1,out var descriptor,out _))throw new Win32Exception();
        try {
            var security=new SecurityAttributes{length=Marshal.SizeOf<SecurityAttributes>(),descriptor=descriptor};
            handle=CreateMutexEx(ref security,runningName,0,0x00100000);
            if(handle.IsInvalid)throw new Win32Exception();
            try{CheckSetup(setupName);}catch{handle.Dispose();throw;}
        }finally{LocalFree(descriptor);}
    }
    public void Dispose()=>handle.Dispose();
}
