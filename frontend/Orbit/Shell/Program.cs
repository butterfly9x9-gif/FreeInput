using System.IO;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media.Imaging;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.Wpf;

namespace FreeInput.DesktopPreview;

internal static class Program
{
    internal static Func<CoreWebView2, Options, Task>? Configure { get; set; }
    internal static Func<CoreWebView2, Task>? TestDocument { get; set; }
    [STAThread]
    public static int Main(string[] args) => Run(args, minimumClientWidth: 1100);

    public static int Run(string[] args, int minimumClientWidth)
    {
        Options? options = null;
        try
        {
            options = Options.Parse(args);
            return new Application().Run(new PreviewWindow(options, minimumClientWidth));
        }
        catch (Exception error)
        {
            if (options?.Diagnostics is { } path)
                Options.WriteJson(path, new { success = false, error = error.ToString() });
            else
                MessageBox.Show(error.Message, "FreeInput", MessageBoxButton.OK, MessageBoxImage.Error);
            return 1;
        }
    }
}

internal sealed record Options(string Root, string Page, string Layout, string Version,
    string? Runtime, string? Diagnostics, bool SelfTest)
{
    public static Options Parse(string[] args)
    {
        var values = new Dictionary<string, string>();
        bool selfTest = false;
        for (int i = 0; i < args.Length; i++)
        {
            if (args[i] == "--self-test") { selfTest = true; continue; }
            if (args[i] is not ("--repo-root" or "--page" or "--touch-layout" or "--version" or "--runtime" or "--diagnostics") || i + 1 == args.Length)
                throw new ArgumentException($"Unknown or incomplete argument: {args[i]}");
            values.Add(args[i], args[++i]);
        }
        // The packaged UI belongs to this binary. Old launchers may still
        // supply --repo-root, but must never load a different copy of the UI.
        string root=Path.Combine(AppContext.BaseDirectory,"Web");
        if(!File.Exists(Path.Combine(root,"index.html")))throw new DirectoryNotFoundException(root);
        string page = values.GetValueOrDefault("--page", "home");
        string layout = values.GetValueOrDefault("--touch-layout", "folio");
        if (page is not ("home" or "patch" or "gyro" or "touch" or "layout" or "play" or "profiles" or "diagnostics" or "settings") || layout is not ("folio" or "draft"))
            throw new ArgumentException("Unknown page or touch layout.");
        string? diagnostics = values.GetValueOrDefault("--diagnostics");
        if (selfTest && diagnostics is null)
            throw new ArgumentException("--self-test requires --diagnostics <output.json>; screenshots are saved beside it.");
        return new(Path.GetFullPath(root), page, layout, values.GetValueOrDefault("--version", "mapping"),
            values.TryGetValue("--runtime", out var runtime) ? Path.GetFullPath(runtime) : null,
            diagnostics is null ? null : Path.GetFullPath(diagnostics), selfTest);
    }

    public static void WriteJson(string path, object value)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllText(path, JsonSerializer.Serialize(value, new JsonSerializerOptions { WriteIndented = true }));
    }
}

internal sealed class PreviewWindow : Window
{
    readonly int targetWidth;
    const int TargetHeight = 800;
    double ClientMinWidth => MinWidth - PreviewChrome.Edge * 2;
    double ClientMinHeight => MinHeight - PreviewChrome.Edge * 2;
    readonly WebView2 view = new();
    readonly Options options;
    readonly string profile;
    readonly List<object> samples = [];
    string runtimeVersion = "";
    IntPtr hwnd;
    readonly PreviewChrome chrome;

    public PreviewWindow(Options options, int minimumClientWidth)
    {
        this.options = options;
        targetWidth = minimumClientWidth;
        profile = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
            "FreeInputDesktopPreview", options.SelfTest ? "SelfTest-" + Guid.NewGuid().ToString("N") : "WebView2");
        Title = "FreeInput";
        Icon = BitmapFrame.Create(new Uri("pack://application:,,,/Freeinput.ico"));
        WindowStyle = WindowStyle.None;
        ResizeMode = ResizeMode.CanResize;
        Width = 1456; Height = 940;
        MinWidth = targetWidth + PreviewChrome.Edge * 2;
        MinHeight = TargetHeight + PreviewChrome.Edge * 2;
        WindowStartupLocation = WindowStartupLocation.CenterScreen;
        chrome = new PreviewChrome(this, view);
        SourceInitialized += (_, _) =>
        {
            hwnd = new WindowInteropHelper(this).Handle;
            HwndSource.FromHwnd(hwnd).AddHook(WindowHook);
            UpdateMinimum(fitInitialWindow: true);
        };
        DpiChanged += (_, _) => Dispatcher.BeginInvoke(new Action(() => UpdateMinimum()));
        LocationChanged += (_, _) => { if (hwnd != IntPtr.Zero) UpdateMinimum(); };
        Loaded += async (_, _) =>
        {
            try { await InitializeAsync(); }
            catch (Exception error)
            {
                if (options.Diagnostics is { } path)
                    Options.WriteJson(path, new { success = false, error = error.ToString(), profile });
                if (!options.SelfTest)
                    MessageBox.Show(this, error.Message, Title, MessageBoxButton.OK, MessageBoxImage.Error);
                Application.Current.Shutdown(1);
            }
        };
        Closed += (_, _) => view.Dispose();
        StateChanged += (_, _) => PostWindowState();
    }

    static bool Local(string url) => Uri.TryCreate(url, UriKind.Absolute, out var uri)
        && uri.Scheme == "https" && uri.Host == "appassets.local" && uri.Port == 443;

    async Task InitializeAsync()
    {
        // Same stable WebView2 environment API as the host, with entirely separate storage.
        runtimeVersion = CoreWebView2Environment.GetAvailableBrowserVersionString(options.Runtime);
        var environment = await CoreWebView2Environment.CreateAsync(options.Runtime, profile,
            new CoreWebView2EnvironmentOptions { ReleaseChannels = CoreWebView2ReleaseChannels.Stable });
        await view.EnsureCoreWebView2Async(environment);
        view.ZoomFactor = 1;
        var web = view.CoreWebView2;
        web.Settings.AreHostObjectsAllowed = false;
        web.Settings.IsWebMessageEnabled = true;
        web.Settings.IsNonClientRegionSupportEnabled = true;
        await web.AddScriptToExecuteOnDocumentCreatedAsync(
            "Object.defineProperty(window,'__freeInputDesktopPreview',{value:true});");
        web.WebMessageReceived += ReceiveWindowCommand;
        web.Settings.AreDevToolsEnabled = false;
        web.Settings.AreDefaultContextMenusEnabled = false;
        web.Settings.AreBrowserAcceleratorKeysEnabled = false;
        web.Settings.IsStatusBarEnabled = false;
        web.Settings.IsZoomControlEnabled = false;
        web.SetVirtualHostNameToFolderMapping("appassets.local",
            options.Root, CoreWebView2HostResourceAccessKind.DenyCors);
        web.NavigationStarting += (_, e) => e.Cancel = !Local(e.Uri);
        web.FrameNavigationStarting += (_, e) => e.Cancel = !Local(e.Uri);
        web.NewWindowRequested += (_, e) =>
        {
            e.Handled = true;
            if (!Local(web.Source) || !ProjectLinks.Allowed(e.Uri)) return;
            // Offline checks use scripted clicks and never start another application.
            if (options.SelfTest)
                web.PostWebMessageAsJson(JsonSerializer.Serialize(new { type = "test-project-link", url = e.Uri }));
            else if (e.IsUserInitiated && !ProjectLinks.Open(e.Uri))
                web.PostWebMessageAsJson(JsonSerializer.Serialize(new { type = "project-link-error", url = e.Uri }));
        };
        web.PermissionRequested += (_, e) => e.State = CoreWebView2PermissionState.Deny;
        web.DownloadStarting += (_, e) => e.Cancel = true;
        web.AddWebResourceRequestedFilter("*", CoreWebView2WebResourceContext.All);
        web.WebResourceRequested += (_, e) =>
        {
            if (!Local(e.Request.Uri))
                e.Response = environment.CreateWebResourceResponse(new MemoryStream(), 403, "Blocked", "");
        };
        var navigated = new TaskCompletionSource<bool>();
        web.NavigationCompleted += (_, e) =>
        {
            if (e.IsSuccess) navigated.TrySetResult(true);
            else navigated.TrySetException(new IOException($"Preview navigation failed: {e.WebErrorStatus}"));
        };
        // Refresh local source on reopening; keep this preview profile's localStorage intact.
        await web.Profile.ClearBrowsingDataAsync(CoreWebView2BrowsingDataKinds.DiskCache);
        if (Program.Configure != null) await Program.Configure(web, options);
        web.Navigate($"https://appassets.local/index.html?v={Uri.EscapeDataString(options.Version)}&page={options.Page}&touchLayout={options.Layout}");
        await navigated.Task.WaitAsync(TimeSpan.FromSeconds(30));
        if(!options.SelfTest)UpdateRestart.NotifyReady();
        PostWindowState();
        if (options.SelfTest)
        {
            if (Program.TestDocument != null) await Program.TestDocument(web);
            await SelfTestAsync();
        }
        else if (options.Diagnostics is { } path)
        {
            // Continuous diagnostics for manual resize/DPI checks, without exposing a bridge.
            int revision = 0;
            async void Record(object? sender, EventArgs e)
            {
                int current = ++revision;
                try
                {
                    // WPF's state event precedes the WebView resize notification.
                    await Task.Delay(150);
                    if (current != revision) return;
                    var result = await DiagnosticsAsync();
                    if (current == revision) Options.WriteJson(path, result);
                }
                catch (Exception error) when (error is IOException or InvalidOperationException or COMException) { }
            }
            SizeChanged += Record;
            StateChanged += Record;
            LocationChanged += Record;
            DpiChanged += (_, _) => Record(this, EventArgs.Empty);
            Record(this, EventArgs.Empty);
        }
    }

    // This isolated bridge accepts window commands only, from the local main document.
    void ReceiveWindowCommand(object? sender, CoreWebView2WebMessageReceivedEventArgs e)
    {
        if (!Local(e.Source) || !Local(view.Source?.ToString() ?? "") || e.WebMessageAsJson.Length > 256) return;
        try
        {
            using var doc = JsonDocument.Parse(e.WebMessageAsJson);
            var root = doc.RootElement;
            if (root.ValueKind != JsonValueKind.Object || !root.TryGetProperty("type", out var type)
                || type.GetString() != "freeinput-preview-window" || !root.TryGetProperty("action", out var action)) return;
            switch (action.GetString())
            {
                case "get-state": PostWindowState(); break;
                case "set-palette":
                    if (root.TryGetProperty("palette", out var palette) && palette.GetString() is { } name)
                        chrome.SetPalette(name);
                    break;
                case "minimize": SystemCommands.MinimizeWindow(this); break;
                case "toggle-maximize":
                    if (WindowState == WindowState.Maximized) SystemCommands.RestoreWindow(this);
                    else SystemCommands.MaximizeWindow(this);
                    break;
                case "close": Close(); break;
            }
        }
        catch (Exception error) when (error is JsonException or InvalidOperationException) { }
    }

    void PostWindowState()
    {
        if (view.CoreWebView2 is not { } web || !Local(view.Source?.ToString() ?? "")) return;
        web.PostWebMessageAsJson(JsonSerializer.Serialize(new
        {
            type = "freeinput-preview-window-state", maximized = WindowState == WindowState.Maximized,
            minimized = WindowState == WindowState.Minimized
        }));
    }

    async Task<object> DiagnosticsAsync()
    {
        GetClientRect(hwnd, out var client);
        var dpi = GetDpiForWindow(hwnd);
        var viewport = await view.ExecuteScriptAsync("({width:innerWidth,height:innerHeight,dpr:devicePixelRatio,url:location.href,ready:document.readyState})");
        return new
        {
            runtimeVersion, profile, root = options.Root, backend = Program.Configure != null,
            bridge = Program.Configure != null ? "behavior-workspace" : "window-commands-only",
            chrome = chrome.Diagnostics(),
            windowState = WindowState.ToString(), dpi,
            clientPixels = new { width = client.Right, height = client.Bottom },
            clientLogical = new { width = client.Right * 96.0 / dpi, height = client.Bottom * 96.0 / dpi },
            minimumWebViewLogical = new { width = ClientMinWidth, height = ClientMinHeight },
            viewport = JsonSerializer.Deserialize<JsonElement>(viewport)
        };
    }

    async Task SelfTestAsync()
    {
        string output = options.Diagnostics!;
        string stem = Path.Combine(Path.GetDirectoryName(output)!, Path.GetFileNameWithoutExtension(output));
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);
        foreach (var (width, height) in new[] { (targetWidth, TargetHeight), (1280, 800), (1440, 900), (1920, 1080), (2560, 1440) }.Distinct())
        {
            WindowState = WindowState.Normal;
            Width += width - view.ActualWidth;
            Height += height - view.ActualHeight;
            await Task.Delay(500);
            using var screenshot = File.Create($"{stem}-{width}x{height}.png");
            await view.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, screenshot);
            samples.Add(new { requestedClient = new { width, height }, actual = await DiagnosticsAsync() });
        }
        WindowState = WindowState.Maximized;
        await Task.Delay(500);
        samples.Add(new { action = "maximize", actual = await DiagnosticsAsync() });
        WindowState = WindowState.Normal;
        await Task.Delay(300);
        samples.Add(new { action = "restore", actual = await DiagnosticsAsync() });
        Width = 500; Height = 400;
        await Task.Delay(300);
        bool minimumPassed = view.ActualWidth >= ClientMinWidth - 1 && view.ActualHeight >= ClientMinHeight - 1;
        samples.Add(new { action = "below-minimum request 500x400 outer", passed = minimumPassed, actual = await DiagnosticsAsync() });
        Options.WriteJson(output, new { success = minimumPassed, kind = "native-window-capture; actual OS DPI, no emulation", samples });
        Application.Current.Shutdown(minimumPassed ? 0 : 1);
    }

    void UpdateMinimum(bool fitInitialWindow = false)
    {
        // A scaled or smaller display may have less room than the preferred viewport.
        var work = chrome.WorkArea;
        if (work.Width <= 0 || work.Height <= 0) return;
        double scale = GetDpiForWindow(hwnd) / 96.0;
        double availableWidth = Math.Floor(work.Width / scale);
        double availableHeight = Math.Floor(work.Height / scale);
        MinWidth = Math.Min(targetWidth + PreviewChrome.Edge * 2, availableWidth);
        MinHeight = Math.Min(TargetHeight + PreviewChrome.Edge * 2, availableHeight);
        if (fitInitialWindow)
        {
            Width = Math.Min(Width, availableWidth);
            Height = Math.Min(Height, availableHeight);
        }
    }

    // WPF minima already include the resize edges. Native tracking uses physical pixels.
    IntPtr WindowHook(IntPtr handle, int message, IntPtr wParam, IntPtr lParam, ref bool handled)
    {
        if (message == 0x0024)
        {
            uint dpi = GetDpiForWindow(handle);
            var info = Marshal.PtrToStructure<MinMaxInfo>(lParam);
            info.MinTrackSize = new NativePoint
            {
                X = (int)Math.Ceiling(MinWidth * dpi / 96),
                Y = (int)Math.Ceiling(MinHeight * dpi / 96)
            };
            chrome.ConstrainMaximize(ref info.MaxPosition.X, ref info.MaxPosition.Y, ref info.MaxSize.X, ref info.MaxSize.Y);
            Marshal.StructureToPtr(info, lParam, false);
            handled = true;
        }
        return IntPtr.Zero;
    }

    [StructLayout(LayoutKind.Sequential)] struct NativePoint { public int X, Y; }
    [StructLayout(LayoutKind.Sequential)] struct NativeRect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] struct MinMaxInfo { public NativePoint Reserved, MaxSize, MaxPosition, MinTrackSize, MaxTrackSize; }
    [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr hwnd);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr hwnd, out NativeRect rect);
}
