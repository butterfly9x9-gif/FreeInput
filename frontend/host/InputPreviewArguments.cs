using System.IO;
using System.Text.Json.Nodes;
namespace Mapper.Frontend;
// Preview and mapping both use the adapter's explicit source selection.
internal static class InputPreviewArguments {
 public static string[] Read(JsonNode plan) {
  var a=plan["InputArguments"]?.AsArray().Select(v=>v?.GetValue<string>()??"").ToArray()??Array.Empty<string>();
  if(a.Length==2&&a[0]=="--device"&&!string.IsNullOrWhiteSpace(a[1])&&a[1]==plan["Id"]?.GetValue<string>())return a;
  if(a.Length==4&&a[0]=="--pair-left"&&a[2]=="--pair-right"&&!string.IsNullOrWhiteSpace(a[1])&&!string.IsNullOrWhiteSpace(a[3])&&a[1]!=a[3])return a;
  throw new InvalidDataException("输入监看来源参数无效，请重新选择手柄。");
 }
}
