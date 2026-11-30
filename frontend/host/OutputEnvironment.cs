using System.IO;
using System.Runtime.InteropServices;
using System.Text.RegularExpressions;
using Microsoft.Win32;
namespace Mapper.Frontend;

// Read-only inspection: never constructs HMContext (its prewarm writes state).
internal static class OutputEnvironment {
    internal const string BundledVersion="2.0.3";
    internal sealed record Report(string state,string detail,string? version=null,bool restartPending=false,string usbip="unknown");
    internal static Version? ParseVersion(string text) {
        var match=Regex.Match(text,@"(?im)^\s*DriverVer\s*=\s*\d{1,2}/\d{1,2}/\d{4}\s*,\s*(\d+\.\d+\.\d+\.\d+)\s*$");
        return match.Success&&Version.TryParse(match.Groups[1].Value,out var version)?version:null;
    }
    internal static Report Classify(Version? main,Version? xusb,bool pending,string usbip) {
        if(pending)return new("restart","发现虚拟输出组件的待重启文件变更。请按安装结果完成重启。",main?.ToString(),true,usbip);
        if(main==null&&xusb==null)return new("missing","未找到基础驱动包。可在下方确认并准备虚拟输出环境。",null,false,usbip);
        if(main==null||xusb==null)return new("partial","基础驱动包不完整，需要准备或修复。",main?.ToString(),false,usbip);
        if(main<new Version(2,0,0)||xusb<new Version(2,0,0))return new("older","驱动包早于此 SDK 所需版本。请先准备或更新环境。",main.ToString(),false,usbip);
        var newer=main>=new Version(2,0,4)||xusb>=new Version(2,0,4);
        return new(newer?"newer":"registered",newer?"存在较新驱动包，程序不会主动降级。兼容性需通过输出自检确认。":"基础驱动包已发现。登记和版本不代表设备能创建，请通过输出自检确认。",main.ToString(),false,usbip);
    }
    internal static Report Check() {
        if(RuntimeInformation.OSArchitecture!=Architecture.X64)return new("unsupported","当前 FreeInput 交付包只验证 Windows x64，不能在此架构部署虚拟输出。");
        try {
            var store=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System),"DriverStore","FileRepository");
            Version? Read(string name) {
                Version? newest=null;
                foreach(var folder in Directory.EnumerateDirectories(store,name+"_amd64_*")) {
                    var path=Path.Combine(folder,name);
                    if(!File.Exists(path))continue;
                    if(new FileInfo(path).Length>1024*1024)throw new InvalidDataException("驱动 INF 超出检查范围。");
                    var version=ParseVersion(File.ReadAllText(path))??throw new InvalidDataException("无法识别驱动包版本。");
                    if(newest==null||version>newest)newest=version;
                }
                return newest;
            }
            using var manager=Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Control\Session Manager");
            var pending=manager?.GetValue("PendingFileRenameOperations") is string[] paths&&paths.Any(p=>p.Contains("HIDMaestro",StringComparison.OrdinalIgnoreCase)||p.Contains("HMXInput",StringComparison.OrdinalIgnoreCase)||p.Contains("usbip2_ude",StringComparison.OrdinalIgnoreCase));
            var usbip=Read("usbip2_ude.inf") is { } usb?usb.ToString():"未找到";
            return Classify(Read("hidmaestro.inf"),Read("hidmaestro_xusb.inf"),pending,usbip);
        }catch(Exception e) when(e is IOException or UnauthorizedAccessException or System.Security.SecurityException){return new("error","无法读取驱动包信息："+e.Message);}
    }
}
