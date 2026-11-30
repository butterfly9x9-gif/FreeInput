using System.Diagnostics;
using System.Text;
using System.Text.Json;
Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);
async Task<string> Read(Encoding encoding){var info=new ProcessStartInfo("powershell.exe"){RedirectStandardOutput=true,UseShellExecute=false,StandardOutputEncoding=encoding};foreach(var x in new[]{"-NoProfile","-ExecutionPolicy","Bypass","-File",Path.GetFullPath("tests/frontend_encoding/emit.ps1")})info.ArgumentList.Add(x);using var p=Process.Start(info)!;var text=await p.StandardOutput.ReadToEndAsync();await p.WaitForExitAsync();if(p.ExitCode!=0||string.IsNullOrWhiteSpace(text))throw new Exception("child failed");return text;}
var old=await Read(Encoding.GetEncoding(936));bool failed=false;try{JsonDocument.Parse(old);}catch(JsonException){failed=true;}if(!failed)throw new Exception("old-path reproduction failed");
var current=await Read(new UTF8Encoding(false,true));using var doc=JsonDocument.Parse(current);if(doc.RootElement.GetProperty("name").GetString()!="新配置 · 仅键鼠")throw new Exception("name mismatch");Console.WriteLine("PASS: CP936 reproduces malformed JSON; explicit UTF8 preserves exact Chinese name and parses.");

