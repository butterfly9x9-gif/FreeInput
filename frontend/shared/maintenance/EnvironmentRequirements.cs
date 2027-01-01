namespace Mapper.Frontend;

// Read-only policy. These requirements describe the current compiled plan,
// not installed products, the selected output tab, or permission to repair.
internal readonly record struct EnvironmentRequirements(bool HideController,bool VirtualPad,bool CompositeUsb)
{
    internal string[] Attention(EnvironmentSetup.Report report){
        var items=new List<string>();
        // A running session owns its journal. Don't invite a user to undo it.
        if(report.hidHide.state=="busy"||report.recovery.state=="active")return [];
        if(report.recovery.state!="clear")items.Add("recovery");
        if(HideController&&(report.restartPending||report.hidHide.state!="ready"))items.Add("hidHide");
        var output=report.virtualOutput;
        if(VirtualPad&&(output.restartPending||output.state is not ("registered" or "newer" or "ready")))
            items.Add("virtualOutput");
        if(CompositeUsb&&!Version.TryParse(output.usbip,out _))items.Add("usbip");
        return items.ToArray();
    }
}
