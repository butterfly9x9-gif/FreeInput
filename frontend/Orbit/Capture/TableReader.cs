using System.Diagnostics;
using System.IO;
using System.Text.Json;
using System.Windows.Media.Imaging;

internal static class TableReader
{
    static readonly SemaphoreSlim Gate=new(1);
    public static async Task<object> Read(BitmapSource image,CancellationToken cancel)
    {
        var capture=Path.Combine(AppContext.BaseDirectory,"Capture");
        var runtime=Path.Combine(capture,"Runtime");
        var python=Path.Combine(runtime,"python.exe");
        var recognize=Path.Combine(capture,"recognize.py");
        if(!File.Exists(python)||!File.Exists(recognize))
            throw new InvalidOperationException("缺少离线识别组件，请使用包含 OCR 的完整程序包");
        var start=new ProcessStartInfo(python){
            WorkingDirectory=runtime,UseShellExecute=false,CreateNoWindow=true,
            RedirectStandardInput=true,RedirectStandardOutput=true,RedirectStandardError=true,
            ArgumentList={"-I","-B","-S",recognize}
        };
        await Gate.WaitAsync(cancel);
        try{
            using var timeout=CancellationTokenSource.CreateLinkedTokenSource(cancel);
            timeout.CancelAfter(TimeSpan.FromSeconds(50));
            using var bytes=new MemoryStream();
            var encoder=new PngBitmapEncoder();
            encoder.Frames.Add(BitmapFrame.Create(image));encoder.Save(bytes);
            using var worker=Process.Start(start)!;
            using var reg=timeout.Token.Register(()=>{try{if(!worker.HasExited)worker.Kill(true);}catch(InvalidOperationException){}});
            var output=worker.StandardOutput.ReadToEndAsync();
            var errors=worker.StandardError.ReadToEndAsync();
            bytes.Position=0;
            await bytes.CopyToAsync(worker.StandardInput.BaseStream,timeout.Token);
            worker.StandardInput.Close();
            await worker.WaitForExitAsync(timeout.Token);
            await errors;
            if(worker.ExitCode!=0)throw new InvalidOperationException("识别失败，请重选或检查组件");
            var rows=JsonSerializer.Deserialize<JsonElement>(await output);
            if(rows.GetArrayLength()==0)throw new InvalidOperationException("未识别到文字，请重新框选");
            return new{image=Convert.ToBase64String(bytes.GetBuffer(),0,(int)bytes.Length),rows};
        }finally{Gate.Release();}
    }
}
