using System.Diagnostics;
using System.IO;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Nodes;
namespace Mapper.Frontend;
// Optional executable discovery/import only. No game capture or calibration logic in Host.
public static class CalibrationPlugin {
    static string Root=>Path.Combine(AppContext.BaseDirectory,"plugins","game-calibration");
    static string Exe=>Path.Combine(Root,"FreeInput.Calibration.exe");
    public static object Status()=>new{installed=File.Exists(Exe),version="0.1",directory=Root};
    public static object Open(){
        if(!File.Exists(Exe))throw new IOException("尚未安装游戏校准插件。将独立插件包完整放入程序目录 plugins/game-calibration 后即可打开；没有插件仍可导入校准结果。");
        using var manifest=JsonDocument.Parse(File.ReadAllText(Path.Combine(Root,"plugin.json")));
        if(manifest.RootElement.GetProperty("id").GetString()!="freeinput.game-calibration"||manifest.RootElement.GetProperty("api").GetInt32()!=1)throw new InvalidDataException("校准插件接口版本不匹配。");
        var files=manifest.RootElement.GetProperty("files").EnumerateArray().ToArray();
        if(!files.Any(f=>f.GetProperty("path").GetString()=="FreeInput.Calibration.exe"))throw new InvalidDataException("插件缺少入口登记。");
        foreach(var f in files){var path=Path.GetFullPath(Path.Combine(Root,f.GetProperty("path").GetString()!));
            if(!path.StartsWith(Path.GetFullPath(Root)+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase)||Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path)))!=f.GetProperty("sha256").GetString())throw new InvalidDataException("插件文件不完整或已改变，请重新解压插件包。");}
        Process.Start(new ProcessStartInfo(Exe){UseShellExecute=true,WorkingDirectory=Root});return new{opened=true};
    }
    public static object Import(){
        var picker=new Microsoft.Win32.OpenFileDialog{Title="导入游戏角度校准",Filter="游戏校准 (*.json)|*.json",InitialDirectory=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"freeinput","GameCalibrations")};
        if(picker.ShowDialog()!=true)return new{cancelled=true};
        if(new FileInfo(picker.FileName).Length>256*1024)throw new InvalidDataException("校准文件过大。");
        var document=JsonNode.Parse(File.ReadAllText(picker.FileName))??throw new InvalidDataException("空校准文件。");
        if(document["schema"]?.GetValue<int>()!=1||document["method"]?.ToString()!="perspective-rotation-lut-v1")throw new InvalidDataException("不是受支持的游戏校准结果。");
        return new{cancelled=false,document};
    }
}
