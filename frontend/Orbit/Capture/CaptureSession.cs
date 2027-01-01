using System.IO;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using Microsoft.Web.WebView2.Core;

internal sealed class CaptureSession
{
    [DllImport("user32.dll")] static extern bool RegisterHotKey(nint h,int id,uint mods,uint key);
    [DllImport("user32.dll")] static extern bool UnregisterHotKey(nint h,int id);
    const int HotId=824;
    readonly CoreWebView2 web;
    readonly Window main=Application.Current.MainWindow;
    readonly Window bar=new(){WindowStyle=WindowStyle.None,ShowActivated=false,ShowInTaskbar=false,Topmost=true,
        ResizeMode=ResizeMode.NoResize,SizeToContent=SizeToContent.WidthAndHeight,Left=40,Top=40};
    static readonly Brush Ink=new SolidColorBrush(Color.FromRgb(25,24,32));
    static readonly Brush Face=new SolidColorBrush(Color.FromRgb(255,253,247));
    readonly TextBlock info=new(){VerticalAlignment=VerticalAlignment.Center,Margin=new(9,0,9,0),FontWeight=FontWeights.Bold};
    readonly Button shot=new();
    readonly Button repeat=new(){IsEnabled=false,ToolTip="在原窗口直接截取上次框选的位置"};
    readonly CancellationTokenSource stop=new();
    readonly string id;
    nint hwnd;
    ScreenRegion? lastRegion;
    bool busy,ended,hot;
    int pending,number,count;
    readonly int key;
    public static void Attach(CoreWebView2 web,bool testing)
    {
        CaptureSession? active=null;
        web.NavigationStarting+=(_,_)=>active?.End(false);
        Application.Current.MainWindow.Closed+=(_,_)=>active?.End(false,false);
        web.WebMessageReceived+=(_,e)=>{
            if(!e.Source.StartsWith("https://appassets.local/index.html?",StringComparison.Ordinal)
                ||!e.WebMessageAsJson.StartsWith("{\"type\":\"capture-table\"",StringComparison.Ordinal))return;
            using var data=JsonDocument.Parse(e.WebMessageAsJson);
            var msg=data.RootElement;
            if(!msg.TryGetProperty("cmd",out var cmd)||!msg.TryGetProperty("id",out var token))return;
            if(cmd.GetString()=="start"&&!testing&&(active==null||active.ended)){
                int f=msg.TryGetProperty("key",out var k)&&k.TryGetInt32(out var n)&&n>=1&&n<=12?n:8;
                active=new(web,token.GetString()!,f);
                active.Start();
            }else if(active!=null&&!active.ended&&active.id==token.GetString()){
                if(cmd.GetString()=="count"&&msg.TryGetProperty("count",out var c)&&c.TryGetInt32(out int v)){
                    active.count=v;active.Update();
                }
                if(cmd.GetString()=="stop")active.End(false);
            }
        };
    }
    CaptureSession(CoreWebView2 web,string id,int key){this.web=web;this.id=id;this.key=key;}
    void Post(string cmd,object? value=null)=>web.PostWebMessageAsJson(JsonSerializer.Serialize(new{type="capture-table",cmd,id,value}));
    void Start()
    {
        var panel=new StackPanel{Orientation=Orientation.Horizontal,Background=Face};
        bar.Background=Ink;
        bar.Content=new Border{Child=panel,Margin=new(2,2,6,6)};
        bar.SourceInitialized+=(_,_)=>{
            hwnd=new WindowInteropHelper(bar).Handle;
            var src=HwndSource.FromHwnd(hwnd);
            src.AddHook(Handle);
            hot=RegisterHotKey(hwnd,HotId,0x4000,(uint)(0x6f+key));
        };
        void Add(Button button,string text,Action click){
            button.Content=text;button.Padding=new(9,5,9,5);button.Margin=new(4);button.FontWeight=FontWeights.Bold;
            button.BorderBrush=Ink;button.BorderThickness=new(2);button.Foreground=Ink;button.Background=Face;
            button.Click+=(_,_)=>click();panel.Children.Add(button);
        }
        info.MouseLeftButtonDown+=(_,_)=>{if(System.Windows.Input.Mouse.LeftButton==System.Windows.Input.MouseButtonState.Pressed)bar.DragMove();};
        panel.Children.Add(info);
        Add(shot,"",SelectAndCapture);
        shot.Background=new SolidColorBrush(Color.FromRgb(255,202,53));
        Add(repeat,"沿用选区",()=>{if(lastRegion is {} previous)Take(previous);});
        Add(new(),"图片",FileInput);
        Add(new(),"预览",()=>End(true));
        Add(new(),"×",()=>End(false));
        bar.Closing+=(_,e)=>{if(!ended){e.Cancel=true;bar.Dispatcher.BeginInvoke(()=>End(false));}};
        main.Hide();bar.Show();Update();
    }
    nint Handle(nint h,int msg,nint w,nint l,ref bool handled){
        if(msg==0x21){handled=true;return 3;} // MA_NOACTIVATE keeps the game as foreground window.
        if(msg==0x312&&w==HotId){handled=true;SelectAndCapture();}
        return 0;
    }
    void Update(){
        shot.Content="框选按键表"+(hot?"  F"+key:"");
        info.Text=pending>0?"识别中 · "+pending:count>0?"已识别 "+count+" 行":hot?"切回游戏后框选":"快捷键占用，请点击框选";
    }
    // Only the explicit repeat button may skip the picker. A cancelled
    // selection leaves the previous successful region available for reuse.
    void SelectAndCapture()=>Take(null);
    async void Take(ScreenRegion? previous){
        if(busy||ended)return;
        if(pending>=6){info.Text="识别队列已满，请稍后再试";return;}
        busy=true;bar.Opacity=0;
        try{
            var region=previous??await ScreenRegion.Select(bar);
            if(region==null||ended)return;
            await Task.Delay(140,stop.Token);
            var image=region.Value.Read();
            lastRegion=region;
            repeat.IsEnabled=true;
            Enqueue(image);
        }catch(Exception e){if(!ended)info.Text=e is InvalidOperationException?e.Message:"请重新框选";}
        finally{busy=false;if(!ended)bar.Opacity=1;}
    }
    void FileInput(){
        if(busy||pending>=6)return;
        busy=true;
        try{
            var choose=new Microsoft.Win32.OpenFileDialog{Filter="截图|*.png;*.jpg;*.jpeg;*.bmp",Multiselect=true};
            if(choose.ShowDialog(bar)!=true)return;
            foreach(var path in choose.FileNames){
                using var file=File.OpenRead(path);
                var bitmap=BitmapFrame.Create(file,BitmapCreateOptions.IgnoreColorProfile,BitmapCacheOption.OnLoad);
                bitmap.Freeze();Enqueue(bitmap);
            }
        }catch(Exception){info.Text="无法读取图片";}
        finally{busy=false;}
    }
    async void Enqueue(BitmapSource image){
        if((long)image.PixelWidth*image.PixelHeight>16000000||pending>=6){info.Text="图片过大或队列已满";return;}
        int page=++number;
        pending++;Update();
        string? error=null;
        try{
            var payload=await TableReader.Read(image,stop.Token);
            if(!ended)Post("page",new{page,payload});
        }catch(Exception ex){error=ex is InvalidOperationException?ex.Message:"离线识别失败，请重试";}
        finally{
            pending--;
            if(!ended){Update();if(error!=null)info.Text=error;}
        }
    }
    void End(bool preview,bool resume=true){
        if(ended)return;
        if(preview&&pending>0){info.Text="请等 "+pending+" 张识别完成";return;}
        ended=true;
        if(hot)UnregisterHotKey(hwnd,HotId);
        stop.Cancel();bar.Close();
        if(!resume)return;
        if(!main.IsVisible){main.Show();main.Activate();}
        Post(preview?"preview":"cancel");
    }
}
