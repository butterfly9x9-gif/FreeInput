using System.Text.Json.Nodes;
using Access=FreeInput.Client.RuntimeClient.Permissions;

// A saved preference requests a capability. Only the desktop owner's
// confirmation for this exact start can grant it to the native session.
internal sealed record MappingStart(Access Permissions,StartReview? Prompt)
{
    internal static MappingStart Prepare(DesktopPlan plan,JsonObject? visibility)
    {
        if(plan.Actions==0)throw new InvalidOperationException("没有可启动的映射");
        var pads=plan.VirtualPads;
        var hide=plan.HideController;
        var flags=Access.Desktop|Access.Monitor|Access.StartPaused;
        string? hiding=null,devices=null;
        if(hide){
            if(visibility?["recoveryJournal"]?.GetValue<bool>()==true)
                throw new InvalidOperationException("HidHide 有未处理的恢复记录，请先在诊断中核查。");
            var reason=visibility?["state"]?.ToString() switch{
                "ready"=>null,
                "missing"=>"未找到 HidHide 命令行工具。",
                "inverse"=>"HidHide 正在使用反向应用列表。",
                "unverified"=>"无法确认当前手柄的物理接口。",
                "other-devices"=>"开启 HidHide 还会隐藏列表中的其他设备。",
                _=>"无法读取 HidHide 状态。"
            };
            if(reason==null){
                flags|=Access.Hide;
                hiding="HidHide 临时隐藏所选手柄，FreeInput 仍可读取。停止后恢复原设置。";
            }else hiding=reason+"本次不启用隐藏，游戏可能同时收到实体手柄和映射输入。";
        }
        if(pads.Length!=0){
            flags|=Access.Virtual|Access.Maintenance;
            devices="将创建 "+string.Join("、",pads)+" 虚拟手柄。官方组件可能安装或更新驱动、配置 GameInput。";
        }
        if(hiding==null&&devices==null&&plan.Checks.Count==0&&plan.PartialInputs.Count==0&&plan.LayerWarnings.Count==0)
            return new(flags,null);
        return new(flags,new(plan.Actions,[..plan.Checks],[..plan.PartialInputs],hiding,devices,[..plan.LayerWarnings]));
    }

    internal static string VisibilityLabel(JsonObject status){
        if(status["state"]?.ToString()=="waiting")return "等待原设备";
        return status["visibilityHeld"]?.GetValue<bool>()==true?"实体手柄已隐藏":"本次未启用隐藏";
    }
}

// Only presentation data crosses to the view. Permission bits and the
// executable plan stay on the host for the lifetime of the decision.
internal sealed record StartReview(int Actions,string[] Skipped,string[] Partial,string? Hiding,string? Devices,string[] Layers);
