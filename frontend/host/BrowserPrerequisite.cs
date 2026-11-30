using System.Diagnostics;
using System.Windows;
using Microsoft.Web.WebView2.Core;

namespace Mapper.Frontend;

internal static class BrowserPrerequisite
{
    internal const string DownloadUrl = "https://developer.microsoft.com/microsoft-edge/webview2/#download-section";
    internal static bool IsReleaseVersion(string? version) => Version.TryParse(version, out var parsed) && parsed.Major > 0;
    internal static string? InstalledVersion()
    {
        try
        {
            var version = CoreWebView2Environment.GetAvailableBrowserVersionString();
            // The API can fall back to preview channels; those are not a release prerequisite.
            return IsReleaseVersion(version) ? version : null;
        }
        catch (WebView2RuntimeNotFoundException) { return null; }
    }
    internal static void OpenDownload() => Process.Start(new ProcessStartInfo(DownloadUrl) { UseShellExecute = true });

    internal static bool Ensure(Window owner, string theme, Func<string?>? inspect = null, Action? openDownload = null)
    {
        inspect ??= InstalledVersion; openDownload ??= OpenDownload;
        if (inspect() != null) return true;
        var dialog = new ProductDialog("准备 FreeInput 界面", "此电脑尚未检测到 WebView2 Runtime。它是微软提供的界面运行组件，可由多个软件共用。\n\n请在微软官网下载并安装 Evergreen Runtime（离线安装可选择 x64 独立安装器）。完成后点击重新检测，即可继续启动。\n\nFreeInput 不会自动安装组件，也不会更改你的配置。", theme, "重新检测", "退出") { Owner = owner };
        var download = new System.Windows.Controls.Button { Content = "微软官方下载", Padding = new Thickness(12, 8, 12, 8), Margin = new Thickness(0, 20, 0, 0),
            Foreground = dialog.Foreground, Background = dialog.Background, BorderBrush = dialog.Foreground, BorderThickness = new Thickness(1), Template = dialog.Secondary.Template, HorizontalAlignment = HorizontalAlignment.Left };
        var content = (System.Windows.Controls.StackPanel)dialog.Actions.Parent;
        content.Children.Insert(content.Children.IndexOf(dialog.Actions), download);
        download.Click += (_, _) =>
        {
            try { openDownload(); }
            catch (Exception e) when (e is System.ComponentModel.Win32Exception or InvalidOperationException)
            { dialog.Description.Text = "未能打开浏览器。请访问：\n" + DownloadUrl + "\n安装 Evergreen Runtime 后点击重新检测。"; }
        };
        dialog.Primary.Click += (_, _) =>
        {
            if (inspect() != null) dialog.DialogResult = true;
            else dialog.Description.Text = "仍未检测到 WebView2 Runtime。请先完成微软安装器中的安装，再重新检测。\n\n若电脑不能联网，可在其他电脑下载 Evergreen x64 独立安装器，复制到本机安装。\n你的 FreeInput 配置已保留。";
        };
        return dialog.ShowDialog() == true;
    }
}
