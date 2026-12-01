using System.Globalization;
namespace Mapper.Frontend;
internal static class UiLanguage
{
 internal static bool English { get; private set; } = Resolve("system",CultureInfo.CurrentUICulture.Name);
 internal static bool Resolve(string? preference,string system)=>preference=="en"||(preference!="zh-CN"&&!system.StartsWith("zh",StringComparison.OrdinalIgnoreCase));
 internal static void Set(string? preference)=>English=Resolve(preference,CultureInfo.CurrentUICulture.Name);
 internal static string Choose(string chinese,string english)=>English?english:chinese;
}
