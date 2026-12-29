using System.Diagnostics;
using System.IO;
using System.Security.Cryptography;
using System.Text.Json;
using System.Windows;
using System.Windows.Threading;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.Wpf;

namespace Mapper.Frontend;

// Host owns the application service; App owns the real mapping session.
public sealed class Shell : Window
{
    readonly WebView2 view = new();
    readonly StartupDiagnostics startup = new();
    readonly ApplicationService service;
    bool closeAfterCleanup, closeInProgress, interfaceReady;
    readonly Stopwatch clock = Stopwatch.StartNew();
    readonly Dictionary<string,CancellationTokenSource> pending = new();
    readonly DispatcherTimer timer = new() { Interval = TimeSpan.FromMilliseconds(100) };
    readonly string root = AppContext.BaseDirectory;
    string userData;
    readonly bool test;
    readonly bool integrationTest;
    readonly bool liveTest;
    readonly bool mappingReview=Environment.GetCommandLineArgs().Contains("--mapping-ui-test");
    readonly bool layoutReview=Environment.GetCommandLineArgs().Contains("--layout-ui-test");
    readonly bool mainReview=Environment.GetCommandLineArgs().Contains("--main-ui-test");
    readonly bool languageReview=Environment.GetCommandLineArgs().Contains("--language-ui-test");
    readonly bool offlineReview=Environment.GetCommandLineArgs().Contains("--offline-ui-test");
    readonly bool inputReview=Environment.GetCommandLineArgs().Contains("--input-ui-test");
    readonly bool touchReview=Environment.GetCommandLineArgs().Contains("--touch-ui-test");
    readonly bool gyroReview=Environment.GetCommandLineArgs().Contains("--gyro-ui-test");
    readonly List<object> records = new();
    int generation, sequence;
    bool subscribed, closing;
    Dictionary<int,double> cpuBaseline = new();
    double resourceStart;
    public Shell(bool selfTest,bool integration=false,bool live=false,bool authorizedTest=false)
    {
        service=new ApplicationService(live&&authorizedTest,selfTest);test=selfTest;integrationTest=integration;liveTest=live; Title="FreeInput · v0.1"; Icon=System.Windows.Media.Imaging.BitmapFrame.Create(new Uri("pack://application:,,,/Freeinput.ico")); Width=Math.Min(1386,SystemParameters.WorkArea.Width*0.97); Height=Math.Min(1126,SystemParameters.WorkArea.Height*0.96); WindowStartupLocation=WindowStartupLocation.CenterScreen; MinWidth=Math.Min(1100,SystemParameters.WorkArea.Width); MinHeight=Math.Min(960,SystemParameters.WorkArea.Height); ResizeMode=ResizeMode.CanResize;
        var chrome = new ProductChrome(this, view, test);
        UiLanguage.Set(test?"zh-CN":service.Preferences.Read()["freeinput.settings.language.v1"]?.ToString());
        Title=UiLanguage.Choose("FreeInput · v0.1","FreeInput · v0.1");
        chrome.SetTheme(test?"dark":service.Preferences.Read()["freeinput.settings.theme.v1"]?.ToString()??"dark");
        service.ThemeChanged=theme=>chrome.SetTheme(theme);
        service.ConfirmStart=(title,detail,token)=>ProductDialog.Confirm(this,title,detail,service.Preferences.Read()["freeinput.settings.theme.v1"]?.ToString()??"dark",token);
        service.ChooseMouseStart=(title,detail,token)=>ProductDialog.ChooseMouse(this,title,detail,service.Preferences.Read()["freeinput.settings.theme.v1"]?.ToString()??"dark",token);
        userData=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"MapperProductUX21",test || Environment.GetCommandLineArgs().Contains("--startup-diagnostic") ? Guid.NewGuid().ToString("N") : "WebView2");
        Loaded += async (_,_)=>{try{await Initialize();}catch(Exception e){interfaceReady=false;MessageBox.Show(startup.Failure(e),UiLanguage.Choose("FreeInput 启动失败","FreeInput could not start"));Close();}};
        Closing += async (_,e)=>{
            if(closeAfterCleanup){closing=true;CancelPage();timer.Stop();view.Dispose();Save();return;}
            e.Cancel=true;
            if(closeInProgress)return;
            closeInProgress=true;
            try {
                if(!test&&interfaceReady){
                    var action=service.CloseSettings.Read();
                    if(action=="ask"){
                        var choice=ProductDialog.ChooseClose(this,service.Preferences.Read()["freeinput.settings.theme.v1"]?.ToString()??"dark");
                        if(choice==null)return;
                        action=choice.Action;
                        if(choice.Remember){
                            try{service.CloseSettings.Write(action);}catch(Exception ex){MessageBox.Show(ex.Message,UiLanguage.Choose("关闭偏好保存失败","Could not save close preference"));}
                        }
                    }
                    if(action=="minimize"){WindowState=WindowState.Minimized;return;}
                }
                try{if(!test&&view.CoreWebView2!=null){var checkpoint=await view.ExecuteScriptAsync("window.__freeinputPreferences?.() ?? {}");using var document=JsonDocument.Parse(checkpoint);service.Preferences.Write(document.RootElement);}}
                catch(Exception ex){Record("workspace-checkpoint-error",ex.Message);}
                CancelPage();service.PrepareClose();
                try{await service.Stop();closeAfterCleanup=true;_ = Dispatcher.BeginInvoke(new Action(Close));}
                catch(Exception ex){MessageBox.Show(ex.Message,UiLanguage.Choose("停止尚未完成","Session has not stopped yet"));}
            } finally {closeInProgress=false;}
        };
        if(Application.Current!=null)Application.Current.SessionEnding+=(_,_)=>interfaceReady=false;
        timer.Tick += (_,_)=>{if(subscribed) Post(new{v=1,kind="event",name="host.status",data=new{sequence=++sequence,elapsedMs=clock.Elapsed.TotalMilliseconds,channel="host-heartbeat-not-device-telemetry"}});};
    }
    void Record(string name, object? data=null) { if(!test&&name!="request-error")return;if(records.Count>=2048)records.RemoveAt(0);records.Add(new { name, ms=clock.Elapsed.TotalMilliseconds, data }); }
    void Save()
    {
        if(records.Count==0)return;
        try {
            var folder=test?Path.Combine(root,"evidence"):
                HostStorage.SelectWritable(HostStorage.FallbackRoots(root).Select(p=>Path.Combine(p,"Diagnostics")),(_,_)=>{});
            Directory.CreateDirectory(folder);
            File.WriteAllText(Path.Combine(folder,"run-"+Environment.ProcessId+".json"),JsonSerializer.Serialize(records,new JsonSerializerOptions{WriteIndented=true}));
        }catch(Exception e) when(e is IOException or UnauthorizedAccessException){startup.Mark("保存会话诊断失败",e.Message);}
    }
    void CancelPage(){generation++; subscribed=false;timer.Stop();timer.Interval=TimeSpan.FromMilliseconds(100);foreach(var c in pending.Values)c.Cancel();pending.Clear();}
    static bool Trusted(string url)=>Uri.TryCreate(url,UriKind.Absolute,out var u)&&u.Scheme=="https"&&u.Host=="mapper.local"&&u.Port==443;
    async Task Initialize()
    {
        startup.Begin(root,userData);
        userData=HostStorage.BrowserData(userData,root,test || Environment.GetCommandLineArgs().Contains("--startup-diagnostic"),
            (path,result)=>startup.Mark("检查浏览器数据目录",$"{path}: {result}"));
        startup.Mark("浏览器数据目录已选择",userData);
        startup.Mark("准备内置浏览器权限");
        var browserFolder=BrowserRuntime.Resolve(root);
        if(browserFolder==null && !BrowserPrerequisite.Ensure(this,service.Preferences.Read()["freeinput.settings.theme.v1"]?.ToString()??"dark")){Close();return;}
        var version=CoreWebView2Environment.GetAvailableBrowserVersionString(browserFolder);
        Record("runtime",version);
        startup.Mark("创建浏览器环境",$"version={version}; folder={browserFolder ?? "Evergreen"}");
        var options = new CoreWebView2EnvironmentOptions();
        options.ReleaseChannels = CoreWebView2ReleaseChannels.Stable;
        if (Environment.GetCommandLineArgs().Contains("--startup-diagnostic"))
        {
            Directory.CreateDirectory(userData);
            var browserLog=Path.Combine(userData,"browser-startup.log");
            options.AdditionalBrowserArguments=$"--enable-logging --v=1 --log-file=\"{browserLog}\"";
            startup.Mark("隔离浏览器诊断",$"browserLog={browserLog}");
        }
        var env=await CoreWebView2Environment.CreateAsync(browserFolder,userData,options);
        startup.Mark("创建页面控件");
        await view.EnsureCoreWebView2Async(env);
        view.ZoomFactor=1; // Retire prior window-driven zoom; Windows DPI remains in effect.
        startup.Mark("配置本地页面");
        var web=view.CoreWebView2;
        web.Settings.IsNonClientRegionSupportEnabled=true;
        web.Settings.AreDevToolsEnabled=false;web.Settings.AreDefaultContextMenusEnabled=false;
        web.Settings.AreHostObjectsAllowed=false;web.Settings.IsWebMessageEnabled=true;
        web.Settings.IsStatusBarEnabled=false;web.Settings.AreBrowserAcceleratorKeysEnabled=false;
        web.SetVirtualHostNameToFolderMapping("mapper.local",Path.Combine(root,"web"),CoreWebView2HostResourceAccessKind.DenyCors);
        web.NavigationStarting += (_,e)=>{if(!Trusted(e.Uri)){e.Cancel=true;Record("navigation-blocked",e.Uri);}else CancelPage();};
        web.FrameNavigationStarting += (_,e)=>e.Cancel=true;
        web.NewWindowRequested += (_,e)=>e.Handled=true;
        web.PermissionRequested += (_,e)=>e.State=CoreWebView2PermissionState.Deny;
        web.DownloadStarting += (_,e)=>e.Cancel=true;
        web.ProcessFailed += (_,e)=>{Record("process-failed",e.ProcessFailedKind.ToString());CancelPage();Title=UiLanguage.Choose("FreeInput · 页面异常，请关闭并重新打开","FreeInput · Interface error — close and reopen");};
        web.AddWebResourceRequestedFilter("*",CoreWebView2WebResourceContext.All);
        web.WebResourceRequested += (_,e)=>{if(!Trusted(e.Request.Uri))e.Response=env.CreateWebResourceResponse(new MemoryStream(),403,"Blocked","");};
        web.WebMessageReceived += Receive;
        web.NavigationCompleted += (_,e)=>{interfaceReady=e.IsSuccess;Record("navigation",new{e.IsSuccess,e.WebErrorStatus});startup.Mark("页面加载",$"success={e.IsSuccess}; status={e.WebErrorStatus}");};
        if(test) {
            await web.CallDevToolsProtocolMethodAsync("Network.enable","{}");
            await web.CallDevToolsProtocolMethodAsync("Network.emulateNetworkConditions","{\"offline\":true,\"latency\":0,\"downloadThroughput\":0,\"uploadThroughput\":0}");
            Record("network-offline",true);
        }
        if(!test)await web.AddScriptToExecuteOnDocumentCreatedAsync(service.Preferences.Script());
        else await web.AddScriptToExecuteOnDocumentCreatedAsync("window.__freeinputSystemLanguage='zh-CN';");
        web.Navigate("https://mapper.local/index.html"+(mappingReview?"?mapping-review=1":languageReview?"?main-review=1&language-review=1":layoutReview?"?main-review=1&layout-review=1":integrationTest?(liveTest?"?integration-test=1&live-test=1":"?integration-test=1"):mainReview?"?main-review=1":offlineReview?"?offline-review=1":inputReview?"?test=1&input-review=1":touchReview?"?touch-review=1":gyroReview?"?gyro-review=1":test?"?test=1":""));
        Record("webview-created");
    }
    void Post(object value){if(!closing&&Trusted(view.Source?.ToString()??""))view.CoreWebView2.PostWebMessageAsJson(JsonSerializer.Serialize(value));}
    async void Receive(object? sender, CoreWebView2WebMessageReceivedEventArgs e)
    {
        if(!Trusted(e.Source)||e.WebMessageAsJson.Length>524288)return;
        string id="",requestMethod="envelope"; int page=generation; CancellationTokenSource? cancel=null;
        try
        {
            using var doc=JsonDocument.Parse(e.WebMessageAsJson);var msg=doc.RootElement;
            if(msg.ValueKind!=JsonValueKind.Object||msg.EnumerateObject().Any(p=>p.Name is not ("v" or "id" or "method" or "params")))throw new InvalidDataException("Invalid envelope");
            id=msg.GetProperty("id").GetString()??"";
            if(id.Length is <1 or >80||msg.GetProperty("v").GetInt32()!=1||msg.GetProperty("params").ValueKind!=JsonValueKind.Object)throw new InvalidDataException("Unsupported protocol");
            var method=msg.GetProperty("method").GetString()??throw new InvalidDataException("Missing method");requestMethod=method;var args=msg.GetProperty("params");
            if(method=="cancel"){var target=args.GetProperty("id").GetString();if(target!=null&&pending.TryGetValue(target,out var c))c.Cancel();return;}
            if(pending.Count>=8||pending.ContainsKey(id))throw new InvalidDataException("Request limit");
            if(!method.StartsWith("service.",StringComparison.Ordinal) && method is not ("test.complete" or "test.capture" or "test.viewport" or "test.window" or "cancel")&&args.EnumerateObject().Any())throw new InvalidDataException("Unexpected parameters");
            cancel=new CancellationTokenSource(TimeSpan.FromSeconds(method is "service.start" or "service.apply"||method is "service.environment.prepare-base" or "service.environment.prepare-usb" or "service.environment.probe"?300:60));pending.Add(id,cancel);
            object result;
            if(method.StartsWith("service.",StringComparison.Ordinal))result=await service.Handle(method,args,cancel.Token);
            else switch(method)
            {
                case "window.minimize": WindowState=WindowState.Minimized;result=new{minimized=true};break;
                case "window.toggleMaximize": WindowState=WindowState==WindowState.Maximized?WindowState.Normal:WindowState.Maximized;result=new{maximized=WindowState==WindowState.Maximized};break;
                case "window.state": result=new{maximized=WindowState==WindowState.Maximized,uiScale=view.ZoomFactor};break;
                case "window.close": result=new{closing=true};_ = Dispatcher.BeginInvoke(new Action(Close),DispatcherPriority.ApplicationIdle);break;
                case "app.status": result=await Probe(cancel.Token);break;
                case "bridge.ping":result=new{monotonicMs=clock.Elapsed.TotalMilliseconds,protocol=1};break;
                case "status.subscribe":subscribed=true;timer.Interval=TimeSpan.FromMilliseconds(100);timer.Start();result=new{intervalMs=100,source="host-only"};break;
                case "status.unsubscribe":subscribed=false;timer.Stop();result=new{unsubscribed=true};break;
                case "ui.ready":interfaceReady=true;Record("interactive");result=new{ready=true};break;
                case "test.delay" when test:await Task.Delay(1000,cancel.Token);result=new{done=true};break;
                case "test.resources.begin" when test:cpuBaseline=Processes().ToDictionary(p=>p.Id,p=>p.TotalProcessorTime.TotalMilliseconds);resourceStart=clock.Elapsed.TotalMilliseconds;result=new{started=true};break;
                case "test.resources.end" when test:
                    var processes=Processes();double elapsed=clock.Elapsed.TotalMilliseconds-resourceStart;
                    result=new{elapsedMs=elapsed,processes=processes.Select(p=>new{pid=p.Id,workingSetBytes=p.WorkingSet64,privateBytes=p.PrivateMemorySize64,cpuMs=p.TotalProcessorTime.TotalMilliseconds-cpuBaseline.GetValueOrDefault(p.Id)}).ToArray()};break;
                case "test.load" when test:timer.Interval=TimeSpan.FromMilliseconds(1000.0/30);subscribed=true;timer.Start();result=new{hz=30,synthetic=true};break;
                case "test.capture" when test:
                    var name=args.GetProperty("name").GetString()??"";
                    if(!System.Text.RegularExpressions.Regex.IsMatch(name,"^[a-z0-9-]{1,60}$")||args.EnumerateObject().Any(p=>p.Name!="name"))throw new InvalidDataException("Invalid capture name");
                    using(var shot=File.Create(Path.Combine(root,"evidence",name+".png"))){await view.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png,shot);}result=new{captured=name};break;
                case "test.viewport" when test:
                    var width=args.GetProperty("width").GetInt32();var height=args.GetProperty("height").GetInt32();var scale=args.GetProperty("scale").GetDouble();
                    if(width<640||width>3840||height<500||height>2160||scale<1||scale>2||args.EnumerateObject().Any(p=>p.Name is not ("width" or "height" or "scale")))throw new InvalidDataException("Invalid viewport");
                    await view.CoreWebView2.CallDevToolsProtocolMethodAsync("Emulation.setDeviceMetricsOverride",JsonSerializer.Serialize(new{width,height,deviceScaleFactor=scale,mobile=false}));result=new{width,height,scale,kind="webview-emulation-not-os-dpi"};break;
                case "test.window" when test:
                    var windowWidth=args.GetProperty("width").GetInt32();var windowHeight=args.GetProperty("height").GetInt32();
                    if(windowWidth<760||windowWidth>1400||windowHeight<600||windowHeight>1000||args.EnumerateObject().Any(p=>p.Name is not ("width" or "height")))throw new InvalidDataException("Invalid window size");
                    await view.CoreWebView2.CallDevToolsProtocolMethodAsync("Emulation.clearDeviceMetricsOverride","{}");
                    WindowState=WindowState.Normal;Width=windowWidth;Height=windowHeight;await Task.Delay(250,cancel.Token);
                    result=new{width=ActualWidth,height=ActualHeight,dpi=System.Windows.Media.VisualTreeHelper.GetDpi(this).DpiScaleX,kind="actual-wpf-window"};break;
                case "test.close" when test:result=new{closing=true};_ = Dispatcher.BeginInvoke(new Action(Close),DispatcherPriority.ApplicationIdle);break;
                case "test.complete" when test:
                    Record("browser-tests",args.Clone()); result=new{saved=true};
                    await Task.Delay(200);using(var png=File.Create(Path.Combine(root,"evidence","ui-"+Environment.ProcessId+".png"))){await view.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png,png);}Save();break;
                default:throw new InvalidDataException("METHOD_NOT_ALLOWED");
            }
            if(page==generation)Post(new{v=1,id,ok=true,result});
        }
        catch(Exception ex){service.RecordError(requestMethod,ex.Message);Record("request-error",new{id,method=requestMethod,error=ex.Message,detail=ex.ToString()});Save();if(page==generation)Post(new{v=1,id,ok=false,error=new{code=ex is OperationCanceledException?"CANCELLED":"REQUEST_FAILED",message=ex.Message}});}
        finally{if(cancel!=null){if(page==generation)pending.Remove(id);cancel.Dispose();}}
    }
    Process[] Processes(){return view.CoreWebView2.Environment.GetProcessInfos().Select(p=>(int)p.ProcessId).Append(Environment.ProcessId).Distinct().Select(id=>{try{return Process.GetProcessById(id);}catch(ArgumentException){return null;}}).Where(p=>p!=null).Cast<Process>().ToArray();}
    async Task<object> Probe(CancellationToken token)
    {
        var exe=Path.Combine(root,"backend","build","v1-win","Release","mapper_pc_app.exe");
        using var manifest=JsonDocument.Parse(File.ReadAllText(Path.Combine(root,"RELEASE.json")));
        var expected=manifest.RootElement.GetProperty("app").GetString()!;
        using(var file=File.OpenRead(exe)){if(Convert.ToHexString(await SHA256.HashDataAsync(file,token))!=expected)throw new InvalidDataException("App hash mismatch");}
        // Exact allowlisted no-argument SAFE_IDLE path; no arbitrary CLI, paths or shell.
        using var process=new Process{StartInfo=new ProcessStartInfo(exe){UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true,WorkingDirectory=Path.GetDirectoryName(exe)!}};
        var watch=Stopwatch.StartNew();process.Start();
        using var registration=token.Register(()=>{try{if(!process.HasExited)process.Kill(true);}catch(InvalidOperationException){}});
        var output=process.StandardOutput.ReadToEndAsync(token);var error=process.StandardError.ReadToEndAsync(token);
        await process.WaitForExitAsync(token);var text=await output;var err=await error;
        if(process.ExitCode!=0||!text.StartsWith("SAFE_IDLE:"))throw new InvalidDataException("App probe failed: "+err);
        Record("app-probe",new{exitCode=process.ExitCode,probeMs=watch.Elapsed.TotalMilliseconds});
        return new{state="safe-idle-probe",detail=text.Trim(),appSha256=expected,probeMs=watch.Elapsed.TotalMilliseconds,hardwareAccess=false,liveSessionStatus=false};
    }
    [STAThread] public static void Main(string[] args)
    {
        var diagnostic=new StartupDiagnostics();
        try {
            using var installationGuard=new InstallationGuard();
            diagnostic.Begin(AppContext.BaseDirectory,"尚未创建窗口");
            diagnostic.Mark("检查配置目录与创建宿主");
            if(args.Any(a=>a.EndsWith("test",StringComparison.Ordinal))) Directory.CreateDirectory(Path.Combine(AppContext.BaseDirectory,"evidence"));
            new Application().Run(new Shell(args.Contains("--mapping-ui-test")||args.Contains("--language-ui-test")||args.Contains("--layout-ui-test")||args.Contains("--main-ui-test")||args.Contains("--offline-ui-test")||args.Contains("--input-ui-test")||args.Contains("--touch-ui-test")||args.Contains("--gyro-ui-test")||args.Contains("--self-test")||args.Contains("--integration-test")||args.Contains("--integration-live-test"),args.Contains("--integration-test")||args.Contains("--integration-live-test"),args.Contains("--integration-live-test"),args.Contains("--authorize-session-test")));
        } catch(Exception e) { MessageBox.Show(diagnostic.Failure(e),UiLanguage.Choose("FreeInput 启动失败","FreeInput could not start")); Environment.ExitCode=1; }
    }
}

