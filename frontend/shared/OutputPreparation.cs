namespace FreeInput.Shared;
// Testable lifecycle policy. All SDK construction is deferred until consent,
// elevation and the cross-process output lease have been checked by the caller.
public interface IOutputPreparation : IDisposable {
    string InstallBase();
    void InstallUsb();
    IDisposable CreateNeutralProbe();
}
public static class OutputPreparation {
    public static bool IsAction(string action)=>action is "prepare-base" or "prepare-usb" or "probe";
    public static string Run(string action,bool consent,bool administrator,Func<IOutputPreparation> factory) {
        if(!IsAction(action))throw new ArgumentException("未知虚拟输出操作。");
        if(!consent)throw new InvalidOperationException("尚未确认系统变更。");
        if(!administrator)throw new UnauthorizedAccessException("请使用管理员入口启动 FreeInput。");
        using var backend=factory();
        if(action=="prepare-base")return backend.InstallBase();
        if(action=="prepare-usb"){backend.InstallUsb();return "USB/IP 组件准备完成。";}
        // Dispose is inside this scope: failure to release cannot report success.
        using(backend.CreateNeutralProbe()){}
        return "已创建 Xbox 360 中立测试设备，并完成释放。此结果不代表游戏接收输入，也不覆盖其他输出类型。";
    }
}
