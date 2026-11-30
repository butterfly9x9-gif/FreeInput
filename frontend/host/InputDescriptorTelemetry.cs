using System.Text.Json.Nodes;
using System.IO;
namespace Mapper.Frontend;
internal static class InputDescriptorTelemetry {
 public const string Prefix="UI_DESCRIPTOR ";
 public static JsonArray Read(string line){
  if(!line.StartsWith(Prefix,StringComparison.Ordinal) || JsonNode.Parse(line[Prefix.Length..]) is not JsonArray fields || fields.Count==0)
   throw new InvalidDataException("输入控件声明为空或格式不正确");
  foreach(var field in fields)if(field is not JsonValue value || !value.TryGetValue<string>(out var row) || !row.StartsWith("logical_field=active ",StringComparison.Ordinal))
   throw new InvalidDataException("输入控件声明包含无效字段");
  return fields;
 }
}
