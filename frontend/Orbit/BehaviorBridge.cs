using System.IO;
using System.Text.Json;
using System.Text.Json.Nodes;
using FreeInput.DesktopPreview;
using Microsoft.Web.WebView2.Core;

internal static class BehaviorBridge
{
    const string Message = "freeinput-mapping";
    static readonly JsonSerializerOptions Json = new(JsonSerializerDefaults.Web);

    public static async Task ConnectAsync(CoreWebView2 web, Options options,DesktopUpdates? updates)
    {
        if (options.Version != "mapping") return;
#if FI_LAYER_TRIAL
        const string storage = "Orbit-Layer-Workspace-Trial";
#else
        const string storage = "Orbit";
#endif
        string folder = options.SelfTest
            ? Path.Combine(Path.GetDirectoryName(options.Diagnostics!)!, "mapping-run-" + Guid.NewGuid().ToString("N"))
            : Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "FreeInput", storage);
        var store = new WorkspaceClient(folder);
        var snapshot = store.Load();
        var diagnostics=new SessionDiagnostics(folder){Revision=snapshot.Revision};
        if(store.Migration is JsonObject audit)
            diagnostics.Log($"从旧配置读取 {audit["before"]!["profiles"]} 份配置、{audit["before"]!["bindings"]} 个绑定，转换 {audit["converted"]!.AsArray().Count} 项，引用待确认 {audit["unresolved"]!.AsArray().Count} 项，数量变化 {audit["changedCounts"]}");
        var recording=new RecordingHost(web,diagnostics);
        await FilterHost.Attach(web,folder,diagnostics,options.SelfTest);
        InstrumentHost.Attach(web,diagnostics);
        CaptureSession.Attach(web,options.SelfTest);
        ProfileFiles.Attach(web,store,options.SelfTest?folder:null);
        diagnostics.Attach(web,recording);
        bool hardwareTest=options.SelfTest && Environment.GetEnvironmentVariable("FREEINPUT_TEST_CONTROLLER")=="1";
        var monitor=(!options.SelfTest||hardwareTest)?await DeviceMonitor.Attach(web,diagnostics):null;
        var live=options.SelfTest?null:monitor?.Live;
        live?.Attach();
        bool startupTest=options.SelfTest&&!hardwareTest&&Environment.GetEnvironmentVariable("FREEINPUT_TEST_STARTUP")=="1";
        if(startupTest)WorkspaceChecks.MissingCli(folder);
        var drivers=new DriverTools(folder,live,diagnostics);
        await drivers.Attach(web);
        if(monitor!=null)monitor.Frame=recording.Observe;
        string seed = JsonSerializer.Serialize(snapshot, Json);
        await web.AddScriptToExecuteOnDocumentCreatedAsync(
            "if(self===top && location.href.startsWith('https://appassets.local/index.html?'))" +
            "{Object.defineProperty(window,'freeInputMapping',{value:" + seed + "});" +
            (!options.SelfTest||startupTest?"window.orbitStartupCheck=true;":"")+"}");
        var flush = GuardClose(web,options.SelfTest,monitor,drivers,updates,folder);
        if(updates!=null)await updates.Attach(web,()=>drivers.Busy||live?.InUse==true);
        if (options.SelfTest) Program.TestDocument = async view =>
        {
            if(hardwareTest){
                await TestController(view);
                await monitor!.Stop();
                if(!await flush())throw new InvalidDataException("测试保存失败");
                return;
            }
            WorkspaceChecks.Migration(Path.Combine(folder,"migration"));
            WorkspaceChecks.AttachFixture(view,store);
            await RunTests(view);
            var mixed=await view.ExecuteScriptAsync("window.mappingMixed");
            if(JsonNode.Parse(mixed) is not JsonObject)throw new InvalidDataException("缺少混合配置");
            await File.WriteAllTextAsync(Path.Combine(folder,"mixed-orbit.json"),mixed);
            string exported=Directory.GetFiles(Path.Combine(folder,"Diagnostics"),"FreeInput-*.txt").Single();
            string report=await File.ReadAllTextAsync(exported);
            if(!report.Contains("新版会话已启动")||!report.Contains("DualSense Edge")||!report.Contains("accelerationG"))
                throw new InvalidDataException("导出的诊断数据不完整");
            if (!await flush() || store.Load().Document?["profiles"]?[1]?["name"]?.ToString() != "关窗前最后一次修改")
                throw new InvalidDataException("未保存关窗前最后一次修改");
        };
        web.WebMessageReceived += async (_,e) =>
        {
            if (!e.Source.StartsWith("https://appassets.local/index.html?",StringComparison.Ordinal)) return;
            string message = e.WebMessageAsJson;
            if (!message.Contains(Message, StringComparison.Ordinal)) return;
            int id = 0;
            object reply;
            try
            {
                var request = JsonNode.Parse(message)!.AsObject();
                if (request["type"]?.ToString() != Message) return;
                id = request["id"]!.GetValue<int>();
                var result=await Task.Run(()=>store.Save(request));
                var editor=result["editor"]!.AsObject();
                if(request["preview"]?.GetValue<bool>()==true){
                    web.PostWebMessageAsJson(JsonSerializer.Serialize(new {type=Message,id,preview=true,
                        pending=result["pending"],affected=result["affected"],revision=result["revision"]},Json));
                    return;
                }
                bool changed=result["executionChanged"]?.GetValue<bool>()!=false;
                bool finish=request["finish"]?.GetValue<bool>()==true;
                bool tuning=changed&&!finish&&live?.InUse==true;
                if(finish||changed&&!tuning)live?.Invalidate();
                diagnostics.Revision=result["revision"]!.GetValue<long>();
                diagnostics.Pending=result["pending"]!.AsArray().Count;
                diagnostics.Executor="native";
                DesktopPlan plan;
                try{plan=await Task.Run(()=>DesktopPlan.Read(result,request,tuning));}
                catch(Exception ex){
                    // A preview error cannot undo a commit or lose its revision.
                    plan=new(){Checks=["核心校验未通过 · "+ex.Message]};
                    diagnostics.Log(plan.Checks[0],true);
                }
                if(plan.Inspection!=null)drivers.Requirements=plan.Requirements;
                var profile=editor["profiles"]![editor["profile"]!.GetValue<int>()]!["profileId"]!.ToString();
                var physical=request["physical"]?.DeepClone() as JsonObject;
                if(tuning){
                    var applied=await live!.Retune(plan,request["sourceKey"]?.ToString());
                    if(applied is not { } receipt)live.Invalidate();
                    else try{
                        var ack=await Task.Run(()=>store.Confirm(diagnostics.Revision,profile,physical,
                            receipt.Session,true,receipt.GravityBlocked));
                        editor=ack["editor"]!.AsObject();
                        diagnostics.Revision=ack["revision"]!.GetValue<long>();
                    }catch(Exception ex){
                        diagnostics.Log("调参已生效，行为记忆未更新 · "+ex.Message,true);
                    }
                }
                long version=0;
                bool liveReady=false;
                if(finish){
                    var key=request["sourceKey"]?.ToString();
                    version=recording.Install(plan,key);
                    var revision=diagnostics.Revision;
                    var session=Guid.NewGuid().ToString("N");
                    var dispatcher=System.Windows.Application.Current.Dispatcher;
                    void Confirm(bool gravityBlocked){
                        var ack=store.Confirm(revision,profile,physical,session,false,gravityBlocked);
                        var next=ack["revision"]!.GetValue<long>();
                        if(next==revision)return;
                        var json=JsonSerializer.Serialize(new {type="freeinput-started",revision=next,
                            expected=revision,document=ack["editor"]},Json);
                        dispatcher.InvokeAsync(()=>{
                            diagnostics.Revision=next;
                            if(web.Source.StartsWith("https://appassets.local/index.html?",StringComparison.Ordinal))
                                web.PostWebMessageAsJson(json);
                        });
                    }
                    liveReady=plan.Recording!=null&&key!=null&&live?.Prepare(version,plan,key,session,Confirm)==true;
                    diagnostics.Validation=plan.Checks.FirstOrDefault()??plan.PartialInputs.FirstOrDefault()??plan.LayerWarnings.FirstOrDefault();
                    int count=plan.Checks.Count+plan.PartialInputs.Count+plan.LayerWarnings.Count;
                    if(count>0)diagnostics.Log($"映射检查有 {count} 项待处理");
                }
                reply=new {type=Message,id,revision=diagnostics.Revision,document=editor,affected=result["affected"],
                    pending=result["pending"],notices=result["issues"],inspection=plan.Inspection,
                    plan.Issues,plan.LayerIssues,quickRules=result["quickRules"],padRoutes=result["padRoutes"],unsupported=result["unsupported"],validated=finish&&plan.Recording!=null,
                    checks=finish?plan.Checks.ToArray():[],partialInputs=finish?plan.PartialInputs.ToArray():[],
                    layerWarnings=finish?plan.LayerWarnings.ToArray():[],
                    channels=finish?plan.Channels:[],version,liveReady};
            }
            catch(Exception ex) {
                diagnostics.Log("保存配置失败 · "+ex.Message,true);
                reply = new { type=Message, id, error=ex.Message };
            }
            try { web.PostWebMessageAsJson(JsonSerializer.Serialize(reply, Json)); }
            catch(Exception ex) when (ex is InvalidOperationException or System.Runtime.InteropServices.COMException) { /* window closed */ }
        };
    }

    // Covers both the custom close button and Alt+F4. A final change may
    // still be coalesced behind an outstanding write in the WebView.
    static Func<Task<bool>> GuardClose(CoreWebView2 web, bool selfTest,DeviceMonitor? monitor,DriverTools drivers,DesktopUpdates? updates,string folder)
    {
        var window = System.Windows.Application.Current.MainWindow;
        TaskCompletionSource<bool>? drained = null;
        bool closing = false;
        web.WebMessageReceived += (_, e) =>
        {
            if (!e.Source.StartsWith("https://appassets.local/index.html?", StringComparison.Ordinal)) return;
            if (e.WebMessageAsJson == "\"workspace-saved\"") drained?.TrySetResult(true);
            if (e.WebMessageAsJson == "\"workspace-unsaved\"") drained?.TrySetResult(false);
        };
        async Task<bool> Flush()
        {
            drained = new(TaskCreationOptions.RunContinuationsAsynchronously);
            try
            {
                web.PostWebMessageAsString("flush-workspace");
                return await drained.Task.WaitAsync(TimeSpan.FromSeconds(12));
            }
            catch (TimeoutException) { return false; }
            finally { drained = null; }
        }
        if (selfTest) return Flush;
        window.Closing += OnClosing;
        async void OnClosing(object? sender,System.ComponentModel.CancelEventArgs e)
        {
            if (window.Dispatcher.HasShutdownStarted) return;
            if (closing){e.Cancel=true;return;}
            e.Cancel = true;
            bool install=updates?.Installing==true;
            if (drained != null){
                if(install&&window.IsEnabled)updates!.Abort("正在保存配置，请稍后重试");
                return;
            }
            if(install&&(drivers.Busy||monitor?.Live.InUse==true)){
                updates!.Abort("请先停止映射，并等待驱动操作结束");
                return;
            }
            if(drivers.Busy){
                System.Windows.MessageBox.Show(window,"驱动管理仍在执行，请等待操作结束后再退出。","FreeInput");
                return;
            }
            if(install)window.IsEnabled=false;
            bool saved = await Flush();
            if(install&&(!saved||drivers.Busy||monitor?.Live.InUse==true)){
                window.IsEnabled=true;
                updates!.Abort(!saved?"配置尚未保存，已取消安装":"请先停止映射，并等待驱动操作结束");
                return;
            }
            if (!saved && System.Windows.MessageBox.Show(window, "配置尚未保存。仍要退出吗？",
                "FreeInput", System.Windows.MessageBoxButton.YesNo, System.Windows.MessageBoxImage.Warning,
                System.Windows.MessageBoxResult.No) != System.Windows.MessageBoxResult.Yes) return;
            if(install){
                try{WorkspaceBackup.BeforeUpgrade(folder);}
                catch(Exception){
                    window.IsEnabled=true;
                    updates!.Abort("无法备份配置和行为记忆，已取消安装");
                    return;
                }
            }
            closing = true;
            if(monitor!=null){
                if(!await monitor.Live.Stop()){
                    closing=false;
                    if(install){
                        window.IsEnabled=true;
                        updates!.Abort("输出尚未释放，已取消安装");
                        return;
                    }
                    System.Windows.MessageBox.Show(window,"输出尚未释放，窗口已保留。请重试释放后再退出。","FreeInput");
                    return;
                }
                await monitor.Stop();
            }
            if(install)updates!.Committed=true;
            window.Closing-=OnClosing;
            window.Close();
        }
        return Flush;
    }


    // Opt-in only. Opens the sole attached pad twice using the real settings
    // command and an isolated workspace. Does not simulate USB removal.
    static async Task TestController(CoreWebView2 web)
    {
        async Task Wait(string predicate)
        {
            for(int i=0;i<180;i++){
                if(await web.ExecuteScriptAsync(predicate)=="true")return;
                await Task.Delay(100);
            }
            throw new TimeoutException(predicate+" "+await web.ExecuteScriptAsync("[sourceSession.state,activeInput?.name]"));
        }
        await web.ExecuteScriptAsync("$('#start').click()");
        await Wait("!!activeInput?.driver && nativePads.has(activeInput.key)");
        await web.ExecuteScriptAsync("window.oldPad=activeInput.key;showOverlay('settings');overlay.querySelector('[data-reconnect]').click()");
        await Wait("activeInput===null");
        await Wait("activeInput?.key===oldPad && nativePads.has(oldPad)");
        await web.ExecuteScriptAsync("overlay.close();showOverlay('library');overlay.querySelector('[data-convert-input]').click()");
        await Wait("!!document.querySelector('.devicePreview[open]')");
        await web.ExecuteScriptAsync("document.querySelector('.devicePreview [data-apply]').click()");
        await Wait("profile().controller?.key===oldPad && db.profiles.length===2");
    }

    static async Task RunTests(CoreWebView2 web)
    {
        if(Environment.GetEnvironmentVariable("FREEINPUT_TEST_OCR") is {Length:>0} path)
        {
            using var file=File.OpenRead(path);
            var image=System.Windows.Media.Imaging.BitmapFrame.Create(file);
            var table=await TableReader.Read(image,CancellationToken.None);
            await web.ExecuteScriptAsync("window.testTable="+JsonSerializer.Serialize(table));
        }
        var code = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "mapping-test.js"));
        await web.ExecuteScriptAsync(code);
        for (int i=0; i<180; ++i)
        {
            await Task.Delay(100);
            var status = await web.ExecuteScriptAsync("window.mappingTest ?? null");
            if (status == "true") return;
            if (status != "null") throw new InvalidOperationException(status);
        }
        throw new TimeoutException("未收到映射自检结果");
    }
}
