using System.IO;
using System.Text.Json.Nodes;
using FreeInput.Client;
using System.Security.Principal;
using System.Text;
using System.Text.Json;
using Mapper.Frontend;
using Microsoft.Win32;
using Microsoft.Web.WebView2.Core;

// Only lifecycle events are logged. No raw reports, key history or profile documents.
internal sealed class SessionDiagnostics
{
    const string Topic="freeinput-diagnostics";
    readonly Queue<string> entries=new();
    readonly string folder;
    readonly DateTimeOffset started=DateTimeOffset.Now;
    string? lastError;
    public string Executor { get; set; }="idle";
    public long Revision { get; set; }
    public int Pending { get; set; }
    public string Live { get; set; }="未启动";
    public SensorReport? Sensors {get;set;}
    public bool VisibilityHeld {get;set;}
    public string? Validation { get; set; }
    public void Log(string text,bool error=false)
    {
        if(error)lastError=text;
        if(entries.Count>=120)entries.Dequeue();
        entries.Enqueue($"{DateTime.Now:HH:mm:ss}  {text}");
    }

    public SessionDiagnostics(string root)
    {
        folder=Path.Combine(root,"Diagnostics");
        Log("新版会话已启动");
    }

    static object EnvironmentReport(string? sourceKey,bool held)
    {
        using var user=WindowsIdentity.GetCurrent();
        var administrator=new WindowsPrincipal(user).IsInRole(WindowsBuiltInRole.Administrator);
        string hidHide;
        try {
            using var service=Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Services\HidHide");
            hidHide=service==null?"未发现服务":service.GetValue("DeleteFlag") is 1?"等待重启":"服务已注册";
        }catch(Exception e) when(e is UnauthorizedAccessException or System.Security.SecurityException or IOException){
            hidHide="无法读取";
        }
        JsonObject? visibility=null;
        try{visibility=RuntimeClient.Visibility(sourceKey);}
        catch(InvalidOperationException){ /* Device may have disappeared during inspection. */ }
        var journal=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Mapper","hidhide-active.txt");
        var driver=OutputEnvironment.Check();
        return new { administrator,hidHide,visibility,held,recovery=visibility?["recoveryJournal"]?.GetValue<bool>()??File.Exists(journal),
            driver=new {driver.state,driver.version,driver.usbip,driver.restartPending},
            dotnet=Environment.Version.ToString(),windows=Environment.OSVersion.Version.ToString() };
    }

    public void Attach(CoreWebView2 web,RecordingHost recording)
    {
        var history=Path.Combine(folder,"last-session.txt");
        System.Windows.Application.Current.MainWindow.Closed+=(_,_)=>{
            try {
                Directory.CreateDirectory(folder);
                File.WriteAllLines(history,new[] {started.ToString("O")}.Concat(entries));
            }catch(Exception e) when(e is IOException or UnauthorizedAccessException){/* Do not block closing. */}
        };
        web.WebMessageReceived+=async (_,e)=>{
            if(!e.Source.StartsWith("https://appassets.local/index.html?",StringComparison.Ordinal))return;
            var json=e.WebMessageAsJson;
            if(json.Length>16384 || !json.StartsWith('{') || !json.Contains(Topic,StringComparison.Ordinal))return;
            int id=0;
            object reply;
            try {
                using var doc=JsonDocument.Parse(json);
                var request=doc.RootElement;
                if(!request.TryGetProperty("type",out var type)||type.GetString()!=Topic)return;
                if(request.TryGetProperty("input",out var input)){
                    // Log only the transport family, never the physical path or serial.
                    Log(input.GetString() switch {
                        "native"=>"已选择原生手柄输入",
                        "standard"=>"已选择标准手柄输入",
                        "none"=>"输入设备已断开",
                        _=>"输入来源已切换"
                    });
                    return;
                }
                id=request.GetProperty("id").GetInt32();
                var view=request.GetProperty("view").Clone();
                var export=request.GetProperty("export").GetBoolean();
                var sourceKey=request.TryGetProperty("sourceKey",out var key)?key.GetString():null;
                var held=VisibilityHeld;
                var runtime=recording.Status;
                var live=Live;
                var browser=web.Environment.BrowserVersionString;
                var session=new {started,sensors=Sensors,at=DateTimeOffset.Now,revision=Revision,pending=Pending,executor=Executor,
                    validation=Validation,lastError,runtime,live,browser,logs=entries.ToArray()};
                reply=await Task.Run(()=>{
                    string[] previous=[];
                    try {
                        if(File.Exists(history)&&new FileInfo(history).Length<256*1024)
                            previous=File.ReadLines(history).Take(121).ToArray();
                    }catch(Exception e) when(e is IOException or UnauthorizedAccessException){previous=["上次会话日志不可读"];}
                    var environment=EnvironmentReport(sourceKey,held);
                    var report=new {session,environment,previous,view};
                    string? path=null;
                    if(export){
                        Directory.CreateDirectory(folder);
                        path=Path.Combine(folder,$"FreeInput-{DateTime.Now:yyyyMMdd-HHmmss}-{Guid.NewGuid().ToString("N")[..6]}.txt");
                        string Field(string key)=>view.TryGetProperty(key,out var v)?v.ToString():"无";
                        var text=$"FreeInput 诊断报告\n{session.at:yyyy-MM-dd HH:mm:ss zzz}\n\n"+
                            $"设备　{Field("device")} · {Field("source")}\n输入　{Field("input")}\n"+
                            $"校准　{Field("calibration")}\n最近错误　{session.lastError??"未记录错误"}\n"+
                            $"执行路径　{session.executor}\n映射输出　{live}\n\n技术详情与最近日志\n"+
                            JsonSerializer.Serialize(report,new JsonSerializerOptions{WriteIndented=true,
                                Encoder=System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping});
                        File.WriteAllText(path,text,new UTF8Encoding(true));
                    }
                    return new {type=Topic,id,report,path};
                });
                if(export)Log("已导出本地诊断报告");
            }catch(Exception ex){
                Log("读取或导出诊断失败 · "+ex.Message,true);
                reply=new {type=Topic,id,error=ex.Message};
            }
            try { web.PostWebMessageAsJson(JsonSerializer.Serialize(reply)); }
            catch(Exception ex) when(ex is InvalidOperationException or System.Runtime.InteropServices.COMException){ }
        };
    }
}
