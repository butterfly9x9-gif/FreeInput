using System.IO;
namespace FreeInput.Shared;
// File sharing lease is process/thread independent and released by the OS on crash.
// Same user, optional calibrator and desktop runtime must not drive output together.
public sealed class OutputLease : IDisposable {
    readonly FileStream stream;
    public OutputLease(){
        var root=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"freeinput","leases");
        Directory.CreateDirectory(root);
        try{stream=new FileStream(Path.Combine(root,"game-output.lock"),FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None);}
        catch(IOException e){throw new IOException("另一个 freeinput 映射或校准会话正在使用输出。请先停止该会话。",e);}
    }
    public void Dispose()=>stream.Dispose();
}
