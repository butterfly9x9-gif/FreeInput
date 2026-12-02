using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using Mapper.Frontend;

static class Program
{
    static void Check(bool ok, string message) { if (!ok) throw new Exception(message); Console.WriteLine("PASS: " + message); }
    static void Click(Button button) => button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
    static DispatcherTimer Act(Window owner, Action<ProductDialog> action)
    {
        var timer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(50) };
        timer.Tick += (_, _) => { var dialog = owner.OwnedWindows.OfType<ProductDialog>().FirstOrDefault(w => w.IsVisible); if (dialog == null) return; timer.Stop(); action(dialog); };
        timer.Start(); return timer;
    }
    static void Capture(ProductDialog dialog, string folder, string name)
    {
        dialog.UpdateLayout();
        var image = new RenderTargetBitmap((int)Math.Ceiling(dialog.ActualWidth), (int)Math.Ceiling(dialog.ActualHeight), 96, 96, PixelFormats.Pbgra32);
        image.Render(dialog); var encoder = new PngBitmapEncoder(); encoder.Frames.Add(BitmapFrame.Create(image));
        using var file = File.Create(Path.Combine(folder, name + ".png")); encoder.Save(file);
    }
    [STAThread] static void Main(string[] args)
    {
        UiLanguage.Set("zh-CN");
        Check(UiLanguage.Resolve("system","en-US") && !UiLanguage.Resolve("system","zh-CN") && UiLanguage.Resolve("en","zh-CN") && !UiLanguage.Resolve("zh-CN","en-US"), "Explicit and system interface languages");
        var app = new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };
        var owner = new Window { Width = 640, Height = 520, ShowInTaskbar = false, ShowActivated = false, WindowStartupLocation = WindowStartupLocation.Manual, Left = -10000, Top = -10000 };
        owner.Show();
        var folder = args.FirstOrDefault() ?? Path.Combine(Path.GetTempPath(), "FreeInput-dialog-tests-" + Guid.NewGuid().ToString("N")); Directory.CreateDirectory(folder);
        var closePath=Path.Combine(folder,"window-settings.json");
        var closeSettings=new WindowCloseSettings(closePath);
        Check(closeSettings.Read()=="ask","first close asks the user");
        foreach(var behavior in new[]{"minimize","exit","ask"}){closeSettings.Write(behavior);Check(new WindowCloseSettings(closePath).Read()==behavior,"close preference survives restart: "+behavior);}
        try{closeSettings.Write("invalid");throw new Exception("invalid accepted");}catch(ArgumentException){Check(closeSettings.Read()=="ask","invalid choice cannot overwrite preference");}
        File.WriteAllText(closePath,"broken json");Check(closeSettings.Read()=="ask","damaged close settings recover to asking");
        foreach(var theme in new[]{"dark","light","mono"}){
            Act(owner,d=>{var body=(StackPanel)d.Actions.Parent;body.Children.OfType<CheckBox>().Single().IsChecked=true;Capture(d,folder,"close-"+theme);Click(d.Primary);});
            var choice=ProductDialog.ChooseClose(owner,theme);Check(choice is {Action:"minimize",Remember:true},"minimize and remember: "+theme);
        }
        Act(owner,d=>Click(d.Actions.Children.OfType<Button>().Single(b=>b!=d.Primary&&b!=d.Secondary)));
        Check(ProductDialog.ChooseClose(owner,"dark") is {Action:"exit",Remember:false},"explicit exit does not remember by default");
        Act(owner,d=>Click(d.Secondary));Check(ProductDialog.ChooseClose(owner,"dark")==null,"cancel keeps current window and session");
        Check(BrowserPrerequisite.IsReleaseVersion("158.0.4370.45") && !BrowserPrerequisite.IsReleaseVersion("158.0.1.0 beta") && !BrowserPrerequisite.IsReleaseVersion("0.0.0.0") && !BrowserPrerequisite.IsReleaseVersion(null), "Only installed release runtime versions satisfy the prerequisite");
        foreach (var theme in new[] { "dark", "light", "mono" })
        {
            Act(owner, dialog => { Capture(dialog, folder, "confirm-" + theme); Click(dialog.Secondary); });
            Check(!ProductDialog.Confirm(owner, "启动映射？", "配置：手柄到鼠标\n\n启动后，手柄会按这份配置产生虚拟手柄或键鼠输入。实体手柄将按当前设置临时隐藏，停止会话后恢复。\n\n此配置已启用陀螺仪：可直接使用手柄；如需改善漂移，请将手柄放稳或点击重新静止校准。", theme, CancellationToken.None), "Cancel does not authorize mapping: " + theme);
        }
        foreach(var theme in new[]{"dark","light","mono"}){
            Act(owner,d=>{var body=(StackPanel)d.Actions.Parent;var choices=body.Children.OfType<StackPanel>().First(x=>x.Children.OfType<RadioButton>().Any());
                var radios=choices.Children.OfType<RadioButton>().ToArray();Check(radios.Length==2&&radios[0].IsChecked==true,"standard mouse is default");
                radios[1].IsChecked=true;Capture(d,folder,"mouse-choice-"+theme);Click(d.Primary);});
            Check(ProductDialog.ChooseMouse(owner,"启动映射？","所有鼠标映射使用所选输出。",theme,CancellationToken.None)=="virtual-hid","virtual mouse selected: "+theme);
        }
        Act(owner,d=>Click(d.Secondary));
        Check(ProductDialog.ChooseMouse(owner,"启动映射？","取消不得创建设备","dark",CancellationToken.None)==null,"mouse selection cancel");
        foreach(var kind in new[]{"mouse_motion","mouse_button","mouse_wheel"}){
            var profile=System.Text.Json.Nodes.JsonNode.Parse("{\"basic_controls\":{\"bindings\":[{\"enabled\":true,\"target\":{\"kind\":\""+kind+"\"}}]}}")!;
            Check(MouseOutputChoice.HasMouse(profile),"compiled mouse destination: "+kind);
            profile["basic_controls"]!["bindings"]![0]!["enabled"]=false;Check(!MouseOutputChoice.HasMouse(profile),"disabled mouse does not prompt");
        }
        foreach(var data in new[]{"{\"mouse_mapping\":{}}","{\"laser_pointer\":{\"target\":\"mouse\"}}"})
            Check(MouseOutputChoice.HasMouse(System.Text.Json.Nodes.JsonNode.Parse("{\"basic_controls\":{\"quaternion_motions\":["+data+"]}}")!),"spatial mouse destination");
        var standardArgs=new[]{"--desktop-basic","--authorize-basic-desktop-injection"};
        Check(MouseOutputChoice.Arguments(standardArgs,"standard","test").SequenceEqual(standardArgs),"standard mode creates no HID device");
        var hidArgs=MouseOutputChoice.Arguments(standardArgs,"virtual-hid","test");
        Check(hidArgs.Contains("--mouse-output")&&hidArgs.Contains("--authorize-hidmaestro203-maintenance")&&!hidArgs.Contains("--hidmaestro203-profile"),"mouse-only mode remains separate from gamepad target");
        Act(owner, d => Click(d.Primary));
        Check(ProductDialog.Confirm(owner, "启动映射？", "授权检查", "dark", CancellationToken.None), "Explicit primary action authorizes the prepared session");
        using (var cancel = new CancellationTokenSource())
        {
            Act(owner, _ => cancel.Cancel());
            try { ProductDialog.Confirm(owner, "取消请求", "不得启动", "dark", cancel.Token); throw new Exception("Canceled request authorized"); }
            catch (OperationCanceledException) { Check(true, "Canceled request dismisses consent without authorization"); }
        }
        foreach(var language in new[]{"zh-CN","en"}){
            UiLanguage.Set(language);
            Act(owner,d=>{Capture(d,folder,"hidhide-consent-"+language);Click(d.Secondary);});
            try {HidHideConsent.Authorize(new[]{@"HID\EXAMPLE_CONTROLLER_1",@"HID\EXAMPLE_CONTROLLER_2"},(title,detail)=>ProductDialog.Confirm(owner,title,detail,"dark",CancellationToken.None));throw new Exception("Expected declined hiding consent");}
            catch(OperationCanceledException){Check(true,"HidHide disclosure is readable and cancel grants no authorization: "+language);}
        }
        UiLanguage.Set("zh-CN");
        var opened = 0;
        Check(BrowserPrerequisite.Ensure(owner, "dark", () => "158.0.0.0", () => opened++), "Installed runtime bypasses setup");
        Act(owner, d => { Capture(d, folder, "missing-runtime"); Click(d.Secondary); });
        Check(!BrowserPrerequisite.Ensure(owner, "dark", () => null, () => opened++), "Missing runtime can exit without installing anything");
        string? installed = null;
        Act(owner, d =>
        {
            Click(d.Primary); Check(d.IsVisible, "Retry cannot continue while runtime is absent");
            var body = (StackPanel)d.Actions.Parent;
            Click(body.Children.OfType<Button>().Single());
            installed = "158.0.0.0"; Click(d.Primary);
        });
        Check(BrowserPrerequisite.Ensure(owner, "light", () => installed, () => opened++), "Retry continues after explicit external installation");
        Check(opened == 1, "Download page opens only on explicit click");
        UiLanguage.Set("en");
        Act(owner, d => { Check(d.Primary.Content.ToString()=="Start mapping" && d.Secondary.Content.ToString()=="Cancel", "English confirmation uses the same dialog and actions"); Click(d.Secondary); });
        Check(!ProductDialog.Confirm(owner, "Start mapping?", "Prepared profile", "dark", CancellationToken.None), "English cancel does not authorize mapping");
        Console.WriteLine("SYSTEM_WEBVIEW2_READONLY: " + (BrowserPrerequisite.InstalledVersion() ?? "absent"));
        owner.Close(); app.Shutdown(); Console.WriteLine("DESKTOP_DIALOGS_PASS");
    }
}
