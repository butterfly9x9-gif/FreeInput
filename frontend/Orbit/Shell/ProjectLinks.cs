using System.ComponentModel;
using System.Diagnostics;

namespace FreeInput.DesktopPreview;

internal static class ProjectLinks
{
    // Pass only these literal HTTPS destinations to the Windows shell.
    internal static bool Allowed(string url) => url is
        "https://github.com/SHUxBUTTERFLY/FreeInput" or
        "https://github.com/SHUxBUTTERFLY/FreeHid";

    internal static bool Open(string url)
    {
        if (!Allowed(url)) return false;
        try
        {
            Process.Start(new ProcessStartInfo(url) { UseShellExecute = true })?.Dispose();
            return true;
        }
        catch (Win32Exception) { return false; }
        catch (InvalidOperationException) { return false; }
    }
}
