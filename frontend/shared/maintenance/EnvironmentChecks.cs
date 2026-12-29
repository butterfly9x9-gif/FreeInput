using System.IO;
namespace Mapper.Frontend;

// Pure policy/parsing; no registry, process, driver or UI access.
internal static class EnvironmentChecks {
    internal const string JournalHeader="Mapper selected-device HidHide session; review actual HidHide app/device/cloak lists before manual recovery.";
    internal sealed record Recovery(string App,bool AppExisted,bool CloakExisted,Dictionary<string,bool> Devices,HashSet<string> ExistingCloakDevices);
    internal static HashSet<string> ReadPaths(string text,string verb) {
        var paths=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach(var raw in text.Split('\n')) {
            var line=raw.Trim();if(line.Length==0)continue;
            var prefix="--"+verb+" \"";
            if(!line.StartsWith(prefix,StringComparison.Ordinal)||!line.EndsWith('"'))throw new InvalidDataException("HidHide 返回了无法识别的列表。");
            var path=line[prefix.Length..^1];
            if(path.Length==0||path.Contains('"'))throw new InvalidDataException("HidHide 列表路径无效。");
            paths.Add(path.Replace('/','\\'));
        }
        return paths;
    }
    internal static bool ReadFlag(string text,string name) => text.Trim() switch {
        var s when s=="--"+name+"-on"=>true,
        var s when s=="--"+name+"-off"=>false,
        _=>throw new InvalidDataException("HidHide 返回了无法识别的开关状态。")
    };
    internal static Recovery ReadRecovery(string text) {
        if(text.Length>65536)throw new InvalidDataException("恢复记录过大。");
        var lines=text.Replace("\r","").TrimEnd('\n').Split('\n');
        if(lines.Length<5||lines[0]!=JournalHeader)throw new InvalidDataException("恢复记录格式未知，请保留原文件并人工检查。");
        static (string,bool) Entry(string line,string prefix) {
            const string suffix=" preexisting=";
            var pos=line.LastIndexOf(suffix,StringComparison.Ordinal);
            if(!line.StartsWith(prefix,StringComparison.Ordinal)||pos<=prefix.Length||pos+suffix.Length+1!=line.Length||line[^1] is not ('0' or '1'))throw new InvalidDataException("恢复记录不完整。");
            return (line[prefix.Length..pos].Replace('/','\\'),line[^1]=='1');
        }
        var app=Entry(lines[1],"mapper_executable=");
        if(!Path.IsPathFullyQualified(app.Item1)||Path.GetFileName(app.Item1).ToLowerInvariant() is not ("mapper_pc_app.exe" or "freeinput.orbit.exe"))throw new InvalidDataException("恢复记录的程序路径无效。");
        if(lines[2] is not ("cloak_preexisting=0" or "cloak_preexisting=1"))throw new InvalidDataException("恢复记录不完整。");
        var devices=new Dictionary<string,bool>(StringComparer.OrdinalIgnoreCase);
        var existing=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        for(int i=3;i<lines.Length;) {
            const string prefix="cloak_existing_device=";
            if(lines[i].StartsWith(prefix,StringComparison.Ordinal)){
                var path=lines[i++][prefix.Length..];if(string.IsNullOrWhiteSpace(path)||path.Contains('"'))throw new InvalidDataException("恢复记录中的原有设备无效。");
                existing.Add(path.Replace('/','\\'));continue;
            }
            if(existing.Count>0||i+1>=lines.Length)throw new InvalidDataException("恢复记录不完整。");
            if(!lines[i].StartsWith("selected_hid_interface=",StringComparison.Ordinal)||lines[i].Length=="selected_hid_interface=".Length)throw new InvalidDataException("恢复记录缺少实体接口。");
            var item=Entry(lines[i+1],"hidden_device_instance=");
            if(devices.TryGetValue(item.Item1,out var prior)&&prior!=item.Item2)throw new InvalidDataException("恢复记录包含冲突条目。");
            devices[item.Item1]=item.Item2;
            i+=2;
        }
        if(devices.Count==0)throw new InvalidDataException("恢复记录缺少实体接口。");
        return new(app.Item1,app.Item2,lines[2].EndsWith('1'),devices,existing);
    }
    internal static IEnumerable<string> Differences(Recovery record,HashSet<string> apps,HashSet<string> hidden,bool cloak,bool inverse){
        if(inverse)yield return "请先检查反向应用列表";
        if(apps.Contains(record.App)!=record.AppExisted)
            yield return (record.AppExisted?"恢复允许程序 ":"移除临时允许程序 ")+record.App;
        foreach(var pair in record.Devices)
            if(hidden.Contains(pair.Key)!=pair.Value)
                yield return (pair.Value?"恢复隐藏 ":"取消临时隐藏 ")+pair.Key;
        foreach(var id in record.ExistingCloakDevices)
            if(!hidden.Contains(id))yield return "恢复原隐藏项 "+id;
        if(cloak!=record.CloakExisted)
            yield return record.CloakExisted?"恢复全局隐藏":"请先核对其他设备的隐藏需求，再关闭全局隐藏";
    }
    internal static bool IsRestored(Recovery r,HashSet<string> apps,HashSet<string> hidden,bool cloak,bool inverse) =>
        !Differences(r,apps,hidden,cloak,inverse).Any();
}
