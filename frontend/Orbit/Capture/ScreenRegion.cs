using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Input;
using System.Windows.Controls;
using System.Windows.Shapes;

internal readonly record struct ScreenRegion(nint Handle, Int32Rect Bounds, Int32Rect Area)
{
    [StructLayout(LayoutKind.Sequential)] struct RectI {public int X,Y,Right,Bottom;}
    [DllImport("user32.dll")] static extern nint GetForegroundWindow();
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(nint h);
    [DllImport("user32.dll")] static extern bool GetWindowRect(nint h,out RectI rect);
    [DllImport("user32.dll")] static extern nint GetDC(nint h);
    [DllImport("user32.dll")] static extern int ReleaseDC(nint h,nint dc);
    [DllImport("user32.dll")] static extern bool SetWindowPos(nint hwnd,nint after,int x,int y,int w,int h,int flags);
    [DllImport("gdi32.dll")] static extern nint CreateCompatibleDC(nint dc);
    [DllImport("gdi32.dll")] static extern nint CreateCompatibleBitmap(nint dc,int w,int h);
    [DllImport("gdi32.dll")] static extern nint SelectObject(nint dc,nint obj);
    [DllImport("gdi32.dll")] static extern bool BitBlt(nint dst,int x,int y,int w,int h,nint src,int sx,int sy,int op);
    [DllImport("gdi32.dll")] static extern bool DeleteDC(nint dc);
    [DllImport("gdi32.dll")] static extern bool DeleteObject(nint obj);

    public static ScreenRegion Foreground()
    {
        var h=GetForegroundWindow();
        if(h==0||HwndSource.FromHwnd(h)!=null||!GetWindowRect(h,out var r)||
            r.Right-r.X<120||r.Bottom-r.Y<60)throw new InvalidOperationException("请先切回游戏");
        return new(h,new(r.X,r.Y,r.Right-r.X,r.Bottom-r.Y),default);
    }

    public static async Task<ScreenRegion?> Select(Window owner)
    {
        var target=Foreground();
        var b=target.Bounds;
        var canvas=new Canvas{Background=new SolidColorBrush(Color.FromArgb(36,0,0,0))};
        var box=new Rectangle{Stroke=new SolidColorBrush(Color.FromRgb(255,202,53)),StrokeThickness=2};
        canvas.Children.Add(box);
        var mask=new Window{WindowStyle=WindowStyle.None,ResizeMode=ResizeMode.NoResize,AllowsTransparency=true,
            Background=Brushes.Transparent,Content=canvas,Cursor=Cursors.Cross,ShowInTaskbar=false,
            Topmost=true,Owner=owner,Width=100,Height=100};
        var complete=new TaskCompletionSource<ScreenRegion?>(TaskCreationOptions.RunContinuationsAsynchronously);
        ScreenRegion? result=null;
        Point? start=null;
        mask.SourceInitialized+=(_,_)=>SetWindowPos(new WindowInteropHelper(mask).Handle,-1,b.X,b.Y,b.Width,b.Height,0);
        mask.PreviewKeyDown+=(_,e)=>{if(e.Key==Key.Escape)mask.Close();};
        mask.Deactivated+=(_,_)=>{if(mask.IsVisible)mask.Close();};
        canvas.MouseLeftButtonDown+=(_,e)=>{start=e.GetPosition(canvas);canvas.CaptureMouse();};
        canvas.MouseMove+=(_,e)=>{
            if(start is not Point from)return;
            var r=new Rect(from,e.GetPosition(canvas));
            Canvas.SetLeft(box,r.Left);Canvas.SetTop(box,r.Top);
            box.Width=r.Width;box.Height=r.Height;
        };
        canvas.MouseLeftButtonUp+=(_,e)=>{
            if(start is not Point from)return;
            var r=new Rect(canvas.PointToScreen(from),canvas.PointToScreen(e.GetPosition(canvas)));
            r.Intersect(new Rect(b.X,b.Y,b.Width,b.Height));
            if(r.Width>=48&&r.Height>=16)result=target with{Area=new((int)r.X-b.X,(int)r.Y-b.Y,(int)r.Width,(int)r.Height)};
            mask.Close();
        };
        mask.Closed+=(_,_)=>complete.TrySetResult(result);
        mask.Show();mask.Activate();
        var selected=await complete.Task;
        // Closing an owned selection mask can activate its toolbar. Never
        // take focus back from a different app that the player switched to.
        if(owner.IsVisible&&GetForegroundWindow()==new WindowInteropHelper(owner).Handle)
            SetForegroundWindow(target.Handle);
        return selected;
    }

    public BitmapSource Read()
    {
        var target=Foreground();
        if(target.Handle!=Handle)throw new InvalidOperationException("请切回原窗口或重新框选");
        if(target.Bounds.Width!=Bounds.Width||target.Bounds.Height!=Bounds.Height)
            throw new InvalidOperationException("窗口尺寸变化，请重新框选");
        var (w,h)=(Area.Width,Area.Height);
        if((long)w*h>16000000)throw new InvalidOperationException("请缩小选区");
        nint dc=GetDC(0),dst=CreateCompatibleDC(dc),bitmap=CreateCompatibleBitmap(dc,w,h),old=SelectObject(dst,bitmap);
        try{
            if(bitmap==0||!BitBlt(dst,0,0,w,h,dc,target.Bounds.X+Area.X,target.Bounds.Y+Area.Y,0x00CC0020))
                throw new InvalidOperationException("无法截取，请导入图片");
            var image=Imaging.CreateBitmapSourceFromHBitmap(bitmap,0,Int32Rect.Empty,BitmapSizeOptions.FromEmptyOptions());
            image.Freeze();
            return image;
        }finally{
            SelectObject(dst,old);DeleteObject(bitmap);DeleteDC(dst);ReleaseDC(0,dc);
        }
    }
}
