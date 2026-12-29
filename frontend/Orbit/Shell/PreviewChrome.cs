using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shell;

namespace FreeInput.DesktopPreview;

internal sealed class PreviewChrome
{
    // Keep native resize HWND edges outside WebView2's child HWND.
    public const double Edge = 6;
    readonly Window window;
    readonly Grid surface = new();

    public PreviewChrome(Window window, UIElement page)
    {
        this.window = window;
        // Neutral paper before navigation; then follow the page's fixed paper palette.
        SetPalette("volt");
        WindowChrome.SetWindowChrome(window, new WindowChrome
        {
            CaptionHeight = 0, ResizeBorderThickness = new Thickness(Edge),
            GlassFrameThickness = new Thickness(0), CornerRadius = new CornerRadius(0),
            UseAeroCaptionButtons = false
        });
        surface.Children.Add(page);
        window.Content = surface;
        window.StateChanged += (_, _) => UpdateEdges();
        UpdateEdges();
    }

    void UpdateEdges() => surface.Margin = window.WindowState == WindowState.Maximized
        ? new Thickness(0) : new Thickness(Edge);

    public void SetPalette(string palette)
    {
        if (palette is not ("signal" or "volt")) return;
        window.Background = new SolidColorBrush(palette == "signal"
            ? Color.FromRgb(233, 231, 218) : Color.FromRgb(238, 238, 226));
    }

    MonitorInfo Monitor()
    {
        var monitor = new MonitorInfo { Size = Marshal.SizeOf<MonitorInfo>() };
        GetMonitorInfo(MonitorFromWindow(new WindowInteropHelper(window).Handle, 2), ref monitor);
        return monitor;
    }

    public NativeRect WorkArea => Monitor().Work;

    public void ConstrainMaximize(ref int x, ref int y, ref int width, ref int height)
    {
        var monitor = Monitor();
        if (monitor.Work.Right <= monitor.Work.Left) return;
        x = monitor.Work.Left - monitor.Bounds.Left;
        y = monitor.Work.Top - monitor.Bounds.Top;
        width = monitor.Work.Right - monitor.Work.Left;
        height = monitor.Work.Bottom - monitor.Work.Top;
    }

    public object Diagnostics()
    {
        GetWindowRect(new WindowInteropHelper(window).Handle, out var bounds);
        return new { borderless = true, resizeEdge = Edge, resizeColor = window.Background.ToString(), bounds, workArea = Monitor().Work,
            webViewLogical = new { width = surface.ActualWidth, height = surface.ActualHeight } };
    }

    [StructLayout(LayoutKind.Sequential)] public struct NativeRect
    {
        public int Left, Top, Right, Bottom;
        // Properties are included by System.Text.Json without enabling fields globally.
        public int X => Left; public int Y => Top;
        public int Width => Right - Left; public int Height => Bottom - Top;
    }
    [StructLayout(LayoutKind.Sequential)] struct MonitorInfo { public int Size; public NativeRect Bounds, Work; public uint Flags; }
    [DllImport("user32.dll")] static extern IntPtr MonitorFromWindow(IntPtr hwnd, uint flags);
    [DllImport("user32.dll", CharSet = CharSet.Auto)] static extern bool GetMonitorInfo(IntPtr monitor, ref MonitorInfo info);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr hwnd, out NativeRect rect);
}
