using System.IO;

// Save the actual persisted workspace (including action history), never a
// reconstructed editor view. A failed copy prevents the update from starting.
internal static class WorkspaceBackup
{
    internal static string? BeforeUpgrade(string folder)
    {
        var native=Path.Combine(folder,"Native");
        var files=new[]{"editor-p3.json","editor-p3.bak"}.Where(name=>File.Exists(Path.Combine(native,name))).ToList();
        if(files.Count==0)return null;
        var destination=Path.Combine(folder,"Backups","BeforeUpdate-"+DateTime.Now.ToString("yyyyMMdd-HHmmss")+"-"+Guid.NewGuid().ToString("N")[..8]);
        Directory.CreateDirectory(destination);
        foreach(string file in files){
            using var source=File.OpenRead(Path.Combine(native,file));
            using var backup=new FileStream(Path.Combine(destination,file),FileMode.CreateNew,FileAccess.Write,FileShare.None);
            source.CopyTo(backup);
            backup.Flush(true);
        }
        return destination;
    }
}
