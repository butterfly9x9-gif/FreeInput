using System.Text;
namespace Mapper.Frontend;

// A one-session grant bound to the exact list shown before enabling global cloak.
internal static class HidHideConsent {
 internal static string[] Authorize(string[] paths,Func<string,string,bool> confirm){
  if(paths.Length==0)return [];
  if(paths.Length>128||paths.Sum(p=>Encoding.UTF8.GetByteCount(p)*2+40)>24000)
   throw new InvalidOperationException("HidHide 原有列表过大，请在其配置工具中检查后重试。");
  var title=UiLanguage.Choose("开启已有设备的隐藏？","Enable hiding for existing devices?");
  var detail=UiLanguage.Choose(
   $"HidHide 全局隐藏当前关闭，隐藏列表中已有 {paths.Length} 个设备条目。\n\n继续后，这些设备和本次手柄都会对未获 HidHide 许可的程序隐藏，可能影响其他游戏或映射软件。\n\n正常停止时会恢复原来的关闭状态，并保留原有列表。如果其他软件期间新增隐藏设备，FreeInput 会保留其设置并提示检查恢复状态。\n\n确认开启？本次将生效的原有设备条目：\n",
   $"Global device hiding is currently off, with {paths.Length} existing entries in HidHide.\n\nContinuing hides these devices and the selected controller from applications not allowed by HidHide. This may affect other games or remappers.\n\nOn normal stop, FreeInput restores the previous off state and preserves the existing list. If another application adds hidden devices during the session, its settings are preserved and recovery needs review.\n\nEnable hiding? Existing entries affected this session:\n");
  if(!confirm(title,detail+string.Join("\n",paths)))throw new OperationCanceledException("USER_CANCELLED");
  return paths.SelectMany(p=>new[]{"--hidhide-authorize-existing-hex",Convert.ToHexString(Encoding.UTF8.GetBytes(p))}).ToArray();
 }
}
