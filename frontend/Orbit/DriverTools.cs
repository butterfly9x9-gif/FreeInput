using System.IO;
using System.Text.Json;
using System.Windows;
using Mapper.Frontend;
using Microsoft.Web.WebView2.Core;

// The web page can request a named action. The trusted desktop host owns
// the confirmation and all actual paths. Self-tests allow inspection only.
internal sealed class DriverTools(string folder,LiveOutput? live,SessionDiagnostics diagnostics)
{
    const string Topic="freeinput-maintenance",Variable="FREEINPUT_HIDHIDE_CLI";
    readonly Window window=Application.Current.MainWindow;
    readonly string settings=Path.Combine(folder,"driver-tools.json");
    readonly EnvironmentSetup setup=new(Path.Combine(folder,"driver-tools.json"),InspectHidHide);
    static EnvironmentSetup.CliState InspectHidHide(string? application){
        try{
            var snapshot=FreeInput.Client.RuntimeClient.InspectHidHide(application);
            var apps=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            if(application!=null&&snapshot.Listed)apps.Add(application);
            return new(apps,new(snapshot.Hidden,StringComparer.OrdinalIgnoreCase),snapshot.Cloak,snapshot.Inverse);
        }catch(Exception ex) when(ex is EntryPointNotFoundException or DllNotFoundException or BadImageFormatException){
            throw new InvalidDataException("运行组件版本不匹配，请重新解压完整的 FreeInput 程序包。",ex);
        }catch(InvalidOperationException ex){
            throw new IOException("无法读取 HidHide 驱动状态。请关闭 HidHide 配置工具后重新检测，已有隐藏设置保持不变。",ex);
        }
    }
    readonly string? inherited=Environment.GetEnvironmentVariable(Variable);
    internal EnvironmentRequirements Requirements {get;set;}=new(true,false,false);
    bool inspecting;
    public bool Busy {get;private set;}

    public async Task Attach(CoreWebView2 web){
        if(live!=null){
            live.Maintaining=()=>Busy||inspecting;
            if(File.Exists(settings)){
                try{
                    var path=setup.SelectedCli()??throw new FileNotFoundException();
                    await Task.Run(()=>EnvironmentSetup.ValidateCli(path,default));
                    Environment.SetEnvironmentVariable(Variable,path);
                }catch(Exception ex){
                    Environment.SetEnvironmentVariable(Variable,"invalid");
                    diagnostics.Log("保存的 HidHide 路径无效，请在驱动管理中恢复自动查找。"+ex.Message,true);
                }
            }
        }
        web.WebMessageReceived+=async(_,e)=>{
            if(!e.Source.StartsWith("https://appassets.local/index.html?",StringComparison.Ordinal)||
               !e.WebMessageAsJson.Contains(Topic,StringComparison.Ordinal))return;
            int id=0;
            try{
                using var json=JsonDocument.Parse(e.WebMessageAsJson);
                var r=json.RootElement;
                if(r.ValueKind!=JsonValueKind.Object||!r.TryGetProperty("type",out var t)||t.GetString()!=Topic)return;
                id=r.GetProperty("id").GetInt32();
                string action=r.GetProperty("action").GetString()??"";
                if(Busy||inspecting)throw new InvalidOperationException("请等待当前操作完成。");
                if(action!="inspect"&&(live==null||live.InUse))throw new InvalidOperationException("请先停止映射并完成释放。");
                // Closing is safe during a read-only scan. Writes still own
                // the close barrier until the installer or recovery completes.
                inspecting=action=="inspect";
                Busy=!inspecting;
                try{
                    await Task.Yield();
                    string message=action=="inspect"?"":await Execute(action);
                    var report=await setup.Check(default);
                    var status=new{attention=Requirements.Attention(report),report.administrator,report.hidHide,report.virtualOutput,report.recovery,
                        report.restartPending,custom=File.Exists(settings),running=live?.InUse==true};
                    if(!window.Dispatcher.HasShutdownStarted)
                        web.PostWebMessageAsJson(JsonSerializer.Serialize(new{type=Topic,id,status,message}));
                }finally{Busy=inspecting=false;}
            }catch(Exception ex){
                var message=ex is System.ComponentModel.Win32Exception{NativeErrorCode:1223}?"已取消操作":ex.Message;
                diagnostics.Log("驱动管理 · "+message,true);
                if(!window.Dispatcher.HasShutdownStarted)
                    web.PostWebMessageAsJson(JsonSerializer.Serialize(new{type=Topic,id,error=message}));
            }
        };
    }
    bool Confirm(string text)=>window.IsActive&&MessageBox.Show(window,text+"\n\n是否继续？",
        "FreeInput · 驱动管理",MessageBoxButton.YesNo,MessageBoxImage.Warning,MessageBoxResult.No)==MessageBoxResult.Yes;

    async Task<string> Execute(string action){
        if(!window.IsActive)throw new InvalidOperationException("请返回 FreeInput 操作。");
        const string cancel="已取消操作";
        if(FreeInput.Shared.OutputPreparation.IsAction(action)){
            var note=action switch{
                "prepare-base"=>"将安装或修复虚拟手柄基础驱动，并保留较新的驱动。",
                "prepare-usb"=>"将安装或修复 USB/IP 组件。",
                _=>"将临时创建一只中立的 Xbox 360 虚拟手柄，检查后立即释放。"
            };
            if(!Confirm(note+"\n官方组件可能修改系统驱动及 GameInput 设置，Windows 可能要求管理员权限或重启。"))return cancel;
            return await OutputSetupRunner.Execute(AppContext.BaseDirectory,action,default,!EnvironmentSetup.IsAdministrator());
        }
        switch(action){
            case "select":{
                var picker=new Microsoft.Win32.OpenFileDialog{Title="选择已安装的 HidHideCLI.exe",Filter="HidHideCLI.exe|HidHideCLI.exe"};
                if(picker.ShowDialog(window)!=true)return cancel;
                await setup.SetCli(picker.FileName,default);
                Environment.SetEnvironmentVariable(Variable,picker.FileName);
                return "已验证命令行工具并更新路径";
            }
            case "reset":
                setup.ResetCli();
                Environment.SetEnvironmentVariable(Variable,inherited);
                return "已恢复自动查找";
            case "install":
                if(!Confirm("将获取官方 HidHide "+HidHideInstaller.Version+" 安装器并验证文件和签名。请在安装器中选择安装或修复，可能需要重启 Windows。"))return cancel;
                return await HidHideTools.Install(setup);
            case "client":
                return await HidHideTools.OpenClient(setup);
            case "review":{
                var steps=await setup.RecoverySteps(default);
                if(steps.Length>0)return "请在 HidHide 配置工具中核对下列差异，保留其他项目。\n"+string.Join("\n",steps);
                if(!File.Exists(EnvironmentSetup.JournalPath))return "没有待恢复的记录";
                if(!Confirm("已核实程序、设备和全局开关恢复到原状态。将归档本次恢复记录，保留原文件。"))return cancel;
                await setup.ArchiveRestored(default);
                return "状态已恢复，记录已归档";
            }
            default:throw new InvalidOperationException("未知驱动操作。");
        }
    }
}
