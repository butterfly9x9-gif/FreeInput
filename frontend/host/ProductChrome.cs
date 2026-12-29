using System.IO;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shell;
using System.Windows.Automation;

namespace Mapper.Frontend;
// WebView fills the window; trusted page owns caption controls and draggable regions.
public sealed class ProductChrome
{
 readonly Window window; readonly Grid layout=new();
 readonly bool test; readonly string placement=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"MapperProductUX21","window.json");
 public void SetTheme(string theme){
  window.Background=new SolidColorBrush(theme=="light"?Color.FromRgb(255,255,255):theme=="mono"?Color.FromRgb(0,0,0):Color.FromRgb(14,15,14));
 }
 public ProductChrome(Window w,UIElement page,bool selfTest){
  window=w;test=selfTest;SetTheme("dark");
  WindowChrome.SetWindowChrome(w,new WindowChrome {CaptionHeight=0,ResizeBorderThickness=new Thickness(6),GlassFrameThickness=new Thickness(0),CornerRadius=new CornerRadius(0),UseAeroCaptionButtons=false});
  // Reserve native resize edges: WebView2 owns a child HWND and otherwise intercepts side/corner hits.
  layout.Margin=new Thickness(6);layout.Children.Add(page);w.Content=layout;
  w.StateChanged+=(_,_)=>layout.Margin=new Thickness(6);
  w.SourceInitialized+=(_,_)=>{var hwnd=new WindowInteropHelper(w).Handle;HwndSource.FromHwnd(hwnd).AddHook(Hook);int dark=1;DwmSetWindowAttribute(hwnd,20,ref dark,4);if(!test)Restore();};
  w.Closing+=(_,_)=>{if(!test)Save();};
 }
 IntPtr Hook(IntPtr hwnd,int msg,IntPtr wp,IntPtr lp,ref bool handled){
  if(msg==0x24){var monitor=MonitorFromWindow(hwnd,2);var mi=new MonitorInfo{Size=Marshal.SizeOf<MonitorInfo>()};if(GetMonitorInfo(monitor,ref mi)){var info=Marshal.PtrToStructure<MinMax>(lp);info.MaxPosition=new NativePoint{X=mi.Work.Left-mi.Monitor.Left,Y=mi.Work.Top-mi.Monitor.Top};info.MaxSize=new NativePoint{X=mi.Work.Right-mi.Work.Left,Y=mi.Work.Bottom-mi.Work.Top};Marshal.StructureToPtr(info,lp,false);} }
  return IntPtr.Zero;
 }
 void Save(){try{var r=window.RestoreBounds;if(r.IsEmpty)return;Directory.CreateDirectory(Path.GetDirectoryName(placement)!);File.WriteAllText(placement,JsonSerializer.Serialize(new {left=r.Left,top=r.Top,width=r.Width,height=r.Height,maximized=window.WindowState==WindowState.Maximized}));}catch(Exception e) when(e is IOException or UnauthorizedAccessException){}}
 void Restore(){try{if(!File.Exists(placement))return;using var doc=JsonDocument.Parse(File.ReadAllText(placement));var d=doc.RootElement;double x=d.GetProperty("left").GetDouble(),y=d.GetProperty("top").GetDouble(),width=d.GetProperty("width").GetDouble(),height=d.GetProperty("height").GetDouble();if(!double.IsFinite(x+y+width+height)||width<100||height<100||width>5000||height>4000)return;
  width=Math.Max(width,window.MinWidth);height=Math.Max(height,window.MinHeight);
  // Restore dimensions, then constrain the title to the nearest monitor work area at current DPI.
  var dpi=VisualTreeHelper.GetDpi(window);var r=new NativeRect{Left=(int)(x*dpi.DpiScaleX),Top=(int)(y*dpi.DpiScaleY),Right=(int)((x+width)*dpi.DpiScaleX),Bottom=(int)((y+height)*dpi.DpiScaleY)};var mi=new MonitorInfo{Size=Marshal.SizeOf<MonitorInfo>()};if(GetMonitorInfo(MonitorFromRect(ref r,2),ref mi)){window.Width=Math.Min(width,(mi.Work.Right-mi.Work.Left)/dpi.DpiScaleX);window.Height=Math.Min(height,(mi.Work.Bottom-mi.Work.Top)/dpi.DpiScaleY);window.Left=Math.Clamp(x,mi.Work.Left/dpi.DpiScaleX,Math.Max(mi.Work.Left/dpi.DpiScaleX,mi.Work.Right/dpi.DpiScaleX-window.Width));window.Top=Math.Clamp(y,mi.Work.Top/dpi.DpiScaleY,Math.Max(mi.Work.Top/dpi.DpiScaleY,mi.Work.Bottom/dpi.DpiScaleY-window.Height));}if(d.GetProperty("maximized").GetBoolean())window.WindowState=WindowState.Maximized;
 }catch(Exception e) when(e is IOException or UnauthorizedAccessException or JsonException or KeyNotFoundException or InvalidOperationException or ArgumentException){}}
 [StructLayout(LayoutKind.Sequential)]struct NativePoint{public int X,Y;}
 [StructLayout(LayoutKind.Sequential)]struct NativeRect{public int Left,Top,Right,Bottom;}
 [StructLayout(LayoutKind.Sequential)]struct MinMax{public NativePoint Reserved,MaxSize,MaxPosition,MinTrackSize,MaxTrackSize;}
 [StructLayout(LayoutKind.Sequential)]struct MonitorInfo{public int Size;public NativeRect Monitor,Work;public uint Flags;}
 [DllImport("user32.dll")]static extern IntPtr MonitorFromWindow(IntPtr h,uint flags);
 [DllImport("user32.dll")]static extern IntPtr MonitorFromRect(ref NativeRect r,uint flags);
 [DllImport("user32.dll",CharSet=CharSet.Auto)]static extern bool GetMonitorInfo(IntPtr h,ref MonitorInfo i);
 [DllImport("dwmapi.dll")]static extern int DwmSetWindowAttribute(IntPtr h,int a,ref int v,int size);
}
