using System.Text.Json;
using System.Text.Json.Nodes;

namespace FreeInput.BehaviorMapping;

public sealed record Snapshot(long Revision, JsonObject? Document, bool Recovered=false);
public sealed record CommitResult(long Revision, JsonObject Profile, List<Pending> Pending);

public sealed class WorkspaceStore(string folder,Func<string,bool>? supports=null)
{
    readonly string path = Path.Combine(folder, "workspace.json");

    static Snapshot Read(string file)
    {
        var bytes=File.ReadAllBytes(file);
        try
        {
            if(JsonNode.Parse(bytes) is not JsonObject root ||
               root["schema"] is not JsonValue version || !version.TryGetValue<int>(out int schema))
                throw new InvalidDataException("配置缺少版本");
            // A newer application may own this file. Never roll it back.
            if(schema!=1)throw new NotSupportedException("不支持的配置版本");
            if(root["document"] is not JsonObject doc ||
               root["revision"] is not JsonValue rev || !rev.TryGetValue<long>(out long revision) || revision<0)
                throw new InvalidDataException("配置内容不完整");
            Workspace.Validate(doc);
            return new(revision,doc);
        }
        catch(Exception e) when(e is JsonException or FormatException or InvalidOperationException
                                 or ArgumentException or OverflowException)
        {
            throw new InvalidDataException("配置内容损坏",e);
        }
    }

    public Snapshot Load()
    {
        try{return Read(path);}
        catch(Exception primary) when(primary is InvalidDataException or FileNotFoundException or DirectoryNotFoundException)
        {
            try{return Read(path+".bak") with {Recovered=true};}
            catch(Exception backup) when(backup is FileNotFoundException or DirectoryNotFoundException or InvalidDataException)
            {
                if(primary is not InvalidDataException && backup is not InvalidDataException)return new(0,null);
                throw new InvalidDataException("配置与备份无法恢复，原文件已保留",new AggregateException(primary,backup));
            }
        }
    }

    // A restored backup can be one revision behind an open editor. Repeated
    // recoveries may even restore the same backup. Reserve recovery revisions
    // durably under the existing writer lock before replacing the primary.
    static long NextRevision(Snapshot current,FileStream guard)
    {
        if(!current.Recovered)return checked(current.Revision+1);
        Span<byte> buffer=stackalloc byte[sizeof(long)];
        long previous=0;
        if(guard.Length!=0){
            guard.ReadExactly(buffer);
            previous=System.Buffers.Binary.BinaryPrimitives.ReadInt64LittleEndian(buffer);
        }
        long next=checked(Math.Max(current.Revision+2,previous+1));
        System.Buffers.Binary.BinaryPrimitives.WriteInt64LittleEndian(buffer,next);
        guard.Position=0;
        guard.Write(buffer);
        guard.Flush(true);
        return next;
    }

    public CommitResult Save(long expected, JsonObject document,string? inputBoard=null,JsonNode? connected=null)
    {
        var pending = Workspace.Reconcile(document,inputBoard,supports,connected);
        Directory.CreateDirectory(folder);
        using var guard = new FileStream(path + ".lock", FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
        var current = Load();
        if (current.Revision != expected)
            throw new InvalidOperationException("另一个窗口已更新配置，请重新打开，当前更改未写入");
        if (!current.Recovered && JsonNode.DeepEquals(current.Document, document))
            return new(expected, Workspace.Active(document), pending);
        var revision = NextRevision(current,guard);
        string temp = path + ".tmp";
        try
        {
            using (var file = new FileStream(temp, FileMode.Create, FileAccess.Write, FileShare.None))
            {
                JsonSerializer.Serialize(file, new { schema = 1, revision, document });
                file.Flush(true);
            }
            // Keep the last good backup through the first post-recovery commit.
            string previous=current.Recovered?path+".corrupt-"+Guid.NewGuid().ToString("N"):path+".bak";
            if (File.Exists(path)) File.Replace(temp,path,previous);
            else File.Move(temp, path);
        }
        finally { File.Delete(temp); }
        return new(revision, Workspace.Active(document), pending);
    }
}
