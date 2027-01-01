using FreeInput.Updates;
using System.Security.Cryptography;
using System.IO.Compression;
using System.Text.Json;
using System.Net;

static class Cases
{
    static void Check(bool valid,string name)
    {
        if(!valid)throw new Exception(name);
        Console.WriteLine("PASS "+name);
    }
    static void Reject(Action action,string name)
    {
        try{action();}catch(Exception e)when(e is IOException or InvalidDataException or InvalidOperationException or UnauthorizedAccessException){
            Check(true,name);return;
        }
        throw new Exception("Accepted "+name);
    }
    static JsonElement State(UpdateService service)=>JsonSerializer.SerializeToElement(service.State);
    static string Hash(byte[] data)=>Convert.ToHexStringLower(SHA256.HashData(data));
    static byte[] Bytes(object data)=>JsonSerializer.SerializeToUtf8Bytes(data);
    static readonly ReleaseId Current=ReleaseId.Parse("v0.2.1")!,Stable=ReleaseId.Parse("v0.2.2")!,Beta=ReleaseId.Parse("v0.3.0-beta.11")!;
    static readonly string[] Required=["FreeInput.exe","FreeInput.Orbit.exe","FreeInput.Orbit.dll","freeinput_mapping.dll","freeinput_runtime.dll","Web/index.html"];
    static byte[] Create(string root,ReleaseId id,string? extra=null)
    {
        Directory.CreateDirectory(root);
        foreach(var name in Required){
            var path=Path.Combine(root,name);
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            File.WriteAllText(path,id.Tag+name);
        }
        var files=Required.Select(path=>new{path,sha256=Hash(File.ReadAllBytes(Path.Combine(root,path)))}).ToList();
        if(extra!=null)files.Add(new{path=extra,sha256=Hash([])});
        var data=Bytes(new{schema=1,product="FreeInput.Orbit",entry="FreeInput.Orbit.exe",version=id.Version.ToString(),preview=id.Preview,files});
        File.WriteAllBytes(PackageLayout.Manifest(root),data);
        return data;
    }
    static byte[] Zip(string root,string? extra=null,bool corrupt=false)
    {
        using var output=new MemoryStream();
        using(var zip=new ZipArchive(output,ZipArchiveMode.Create,true)){
            foreach(string name in Required.Append("RELEASE.json")){
                var entry=zip.CreateEntry(name);
                using var stream=entry.Open();
                if(!corrupt||name!="Web/index.html")stream.Write(File.ReadAllBytes(Path.Combine(root,name)));
            }
            if(extra!=null)zip.CreateEntry(extra);
        }
        return output.ToArray();
    }
    static byte[] Signed(ECDsa signer,ReleaseId id,string release,byte[] zip)
    {
        var blob=Bytes(new{schema=1,product="FreeInput.Orbit.win-x64",tag=id.Tag,notes="测试版更新",release,
            portable=new{name=$"FreeInput-{id.Tag}-win-x64.zip",size=zip.Length,sha256=Hash(zip)},
            setup=new{name=id.Preview==0?$"FreeInput-{id.Version}-Setup-x64.exe":$"FreeInput-{id.Version}-preview-{release[..12]}-Setup-x64.exe",size=zip.Length,sha256=Hash(zip)}});
        return Bytes(new{payload=blob,signature=signer.SignData(blob,HashAlgorithmName.SHA256)});
    }
    public static async Task Main(string[] args)
    {
        var root=Directory.CreateTempSubdirectory("FI-update-").FullName;
        try{
            if(args is ["--distribution",var path,var tag])VerifyDistribution(root,path,tag);
            else if(args is ["--check-public"]){
                using var http=new HttpClient();
                var source=new GitHubFeed(http,UpdateTrust.Embedded());
                foreach(bool preview in new[]{false,true}){
                    var result=await source.Check(Current,preview,false,default);
                    Console.WriteLine($"GitHub preview={preview} from {Current.Tag}: {result?.Id.Tag??"no signed update"}");
                }
            }
            else await Run(root,args);
        }finally{Directory.Delete(root,true);}
    }
    // Verify actual publisher output with the production public key. The
    // signed installer is checked but never executed by this smoke test.
    static void VerifyDistribution(string root,string directory,string tag)
    {
        var id=ReleaseId.Parse(tag)??throw new InvalidDataException(tag);
        var envelope=File.ReadAllBytes(Path.Combine(directory,"FreeInput-update.json"));
        var trust=UpdateTrust.Embedded();
        var setup=trust.Verify(envelope,id,true);
        using(var file=new PreparedUpdate(setup,Path.Combine(directory,setup.File.Name)).OpenVerified())
            Check(file.Length==setup.File.Size,"signed installer and release identity");
        var update=trust.Verify(envelope,id,false);
        var prepared=new PreparedUpdate(update,Path.Combine(directory,update.File.Name));
        Create(root,new ReleaseId(new Version(0,0,0)));
        var layout=PackageLayout.Inspect(root)!;
        var undo=new VersionSwitch(layout,update);
        var next=UpdateInstaller.Apply(layout,prepared,(_,_)=>throw new Exception(),UpdateInstaller.Probe);
        Check(PackageLayout.Inspect(next)?.Current==id,"real ZIP, native probe, activation and version detection");
        Check(undo.Restore()&&layout.ActiveFolder()==root,"real package rollback");
    }
    static async Task Run(string root,string[] args)
    {
        var player=Path.Combine(root,"player");
        var workspace=Path.Combine(player,"Native");
        Directory.CreateDirectory(workspace);
        if(args.Length>0){
            var native=Path.Combine(Path.GetDirectoryName(args[0])!,"Native");
            foreach(var name in new[]{"editor-p3.json","editor-p3.bak"})
                File.Copy(Path.Combine(native,name),Path.Combine(workspace,name));
            using var doc=JsonDocument.Parse(File.ReadAllBytes(args[0]));
            Check(doc.RootElement.GetProperty("profiles").GetArrayLength()>1&&doc.RootElement.GetProperty("history").EnumerateObject().Any(),"mixed profiles and action history from Orbit");
        }else{
            File.WriteAllText(Path.Combine(workspace,"editor-p3.json"),"""{"document":{"history":{"0":{"in":["A"]}}}}""");
        }
        var before=Directory.GetFiles(workspace).ToDictionary(p=>p,p=>Hash(File.ReadAllBytes(p)));
        using(var held=File.Open(Path.Combine(workspace,"editor-p3.json"),FileMode.Open,FileAccess.Read,FileShare.None))
            Reject(()=>WorkspaceBackup.BeforeUpgrade(player),"locked workspace fails closed");
        var backup=WorkspaceBackup.BeforeUpgrade(player)!;
        Check(before.All(kv=>Hash(File.ReadAllBytes(Path.Combine(backup,Path.GetFileName(kv.Key))))==kv.Value),"exact pre-update backup");
        Check(Stable.CompareTo(ReleaseId.Parse("v0.2.2-beta.10"))>0&&Beta.CompareTo(ReleaseId.Parse("v0.3.0-beta.2"))>0&&
            ReleaseId.Parse("v1.0.0/other")==null,"promotion, beta ordering and tag policy");
        var flat=Path.Combine(root,"portable");
        Create(flat,Current);
        var layout=PackageLayout.Inspect(flat)!;
        var source=Path.Combine(root,"candidate");
        var release=Hash(Create(source,Stable));
        var zip=Zip(source);
        using var key=ECDsa.Create(ECCurve.NamedCurves.nistP256);
        var trust=new UpdateTrust(key.ExportSubjectPublicKeyInfo());
        var signed=Signed(key,Stable,release,zip);
        Reject(()=>UpdateTrust.Embedded().Verify(signed,Stable,false),"production client rejects unrelated signer");
        Reject(()=>trust.Verify(signed,Beta,false),"tag substitution");
        var altered=JsonSerializer.Deserialize<Dictionary<string,byte[]>>(signed)!;
        altered["payload"][3]^=1;
        Reject(()=>trust.Verify(Bytes(altered),Stable,false),"modified release metadata");
        var mock=new GitHubStub(signed,Signed(key,Beta,release,zip),zip);
        using var http=new HttpClient(mock);
        var feed=new GitHubFeed(http,trust);
        mock.LegacyOnly=true;
        Check(await feed.Check(Current,false,false,default)==null&&await feed.Check(Current,true,false,default)==null,"legacy pre-releases without signed updates");
        mock.LegacyOnly=false;
        Check((await feed.Check(Current,false,true,default))!.File.Name.EndsWith(".exe"),"installed asset");
        Check((await feed.Check(Current,true,false,default))!.Id==Beta,"latest preview");
        Check(await feed.Check(Beta,false,false,default)==null,"no downgrade on channel change");
        var cache=Path.Combine(root,"cache");
        using var client=new UpdateService(layout,cache,feed);
        client.Load();
        await client.Command("check");
        Check(State(client).GetProperty("version").GetString()==Stable.Tag,"stable channel ignores drafts and beta");
        await client.Command("skip");
        await client.Command("check",true);
        Check(!State(client).GetProperty("notify").GetBoolean(),"skip in background");
        await client.Command("check");
        Check(State(client).GetProperty("notify").GetBoolean(),"manual rediscovery");
        await client.Command("disable");
        await client.Command("preview");
        using(var second=new UpdateService(layout,cache,feed)){
            second.Load();
            int requests=mock.Requests;
            await second.Command("check",true);
            Check(mock.Requests==requests&&!second.Automatic&&State(second).GetProperty("preview").GetBoolean(),"preferences persisted outside workspace");
        }
        await client.Command("stable");
        await client.Command("check");
        mock.Broken=true;
        await client.Command("download");
        Check(!client.RequestInstall(false)&&!Directory.GetFiles(cache,"*.zip",SearchOption.AllDirectories).Any(),"broken download never offered for installation");
        mock.Broken=false;
        mock.Slow=true;
        var transfer=client.Command("download");
        await client.Command("cancel");
        await transfer;
        Check(!client.RequestInstall(false),"cancelled download");
        mock.Slow=false;
        await client.Command("download");
        Check(!client.RequestInstall(true)&&client.Pending==null,"live mapping blocks installation");
        Check(client.RequestInstall(false),"verified download");
        client.AbortInstall("save failed");
        Check(client.Pending==null&&client.RequestInstall(false),"save failure cancels handoff without losing download");
        var prepared=client.Pending!;
        File.AppendAllText(prepared.FilePath,"x");
        Reject(()=>prepared.OpenVerified(),"changed file rejected before execution");
        File.WriteAllBytes(prepared.FilePath,zip);
        Reject(()=>UpdateInstaller.Apply(layout,prepared,(_,_)=>throw new Exception(),_=>throw new IOException("probe")),"failed portable probe");
        Check(!File.Exists(layout.Pointer),"first failure keeps flat package active");
        var foreign=Path.Combine(flat,"player.txt");
        File.WriteAllText(foreign,"custom");
        var rollback=new VersionSwitch(layout,prepared.Release);
        var next=UpdateInstaller.Apply(layout,prepared,(_,_)=>throw new Exception(),_=>{});
        var updated=PackageLayout.Inspect(next)!;
        Check(updated.Current==Stable&&!updated.Installed&&updated.Root==flat&&File.ReadAllText(foreign)=="custom","portable side-by-side upgrade");
        Reject(()=>layout.CheckActive(),"old running instance cannot overwrite selected version");
        var another=Hash(Create(source,Beta));
        var zip2=Zip(source);
        var beta=trust.Verify(Signed(key,Beta,another,zip2),Beta,false);
        var snapshot=File.ReadAllBytes(layout.Pointer);
        var undo=new VersionSwitch(updated,beta);
        PortableInstall.Apply(updated,beta,new MemoryStream(zip2),_=>{});
        Check(!rollback.Restore()&&PackageLayout.Inspect(layout.ActiveFolder())?.Current==Beta,"rollback cannot undo another installer");
        Check(undo.Restore()&&snapshot.SequenceEqual(File.ReadAllBytes(layout.Pointer)),"second upgrade rolls back both pointers");
        Check(rollback.Restore()&&!File.Exists(layout.Pointer),"startup failure restores original portable entry");
        var bad=Hash(Create(source,Stable,"../escaped.txt"));
        Reject(()=>PortableInstall.Apply(layout,prepared.Release with{ReleaseHash=bad},new MemoryStream(Zip(source,"../escaped.txt")),_=>{}),"traversal rejected");
        Create(source,Stable);
        Reject(()=>PortableInstall.Apply(layout,prepared.Release,new MemoryStream(Zip(source,corrupt:true)),_=>{}),"per-file tamper detected");
        string home=Path.Combine(root,"installed"),old=Path.Combine(home,"versions","previous");
        Create(old,Current);
        File.WriteAllText(Path.Combine(home,"versions.ini"),"[Versions]\r\nCurrent=previous\r\n");
        var installed=PackageLayout.Inspect(old)!;
        Check(installed.Installed,"installed tree detection");
        var exe=prepared with{Release=trust.Verify(signed,Stable,true)};
        Reject(()=>UpdateInstaller.Apply(installed,exe,(_,_)=>throw new IOException("cancel"),_=>throw new Exception()),"installer cancellation");
        var repair=new VersionSwitch(installed,exe.Release);
        UpdateInstaller.Apply(installed,exe,(_,r)=>{
            Create(Path.Combine(r,"versions","next"),Stable);
            File.WriteAllText(installed.Pointer,"[Versions]\r\nCurrent=next\r\nPrevious=previous\r\n");
        },_=>throw new Exception());
        Check(repair.Restore()&&installed.ActiveFolder()==old,"failed installed restart rolls back");
        Check(before.All(kv=>Hash(File.ReadAllBytes(kv.Key))==kv.Value),"workspace, memory and recovery file unchanged");
    }
}

sealed class GitHubStub(byte[] stable,byte[] preview,byte[] bytes):HttpMessageHandler
{
    public bool Slow,Broken,LegacyOnly;
    public int Requests;
    protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request,CancellationToken token)
    {
        Requests++;
        string path=request.RequestUri!.PathAndQuery;
        object Item(string tag,bool draft=false)=>new{tag_name=tag,draft,prerelease=tag.Contains("beta"),assets=new[]{new{name="FreeInput-update.json"}}};
        byte[] body;
        if(LegacyOnly)body=JsonSerializer.SerializeToUtf8Bytes(new[]{new{tag_name="v0.2.1",draft=false,prerelease=true,assets=Array.Empty<object>()}});
        else if(path.Contains("?per_page"))body=JsonSerializer.SerializeToUtf8Bytes(new[]{Item("v0.3.0-beta.2"),Item("v0.2.2"),Item("v0.3.0-beta.11"),Item("v8.0.0",true)});
        else if(path.EndsWith("json"))body=path.Contains("beta")?preview:stable;
        else{
            if(Slow)await Task.Delay(Timeout.Infinite,token);
            body=Broken?bytes[1..]:bytes;
        }
        return new HttpResponseMessage(HttpStatusCode.OK){Content=new ByteArrayContent(body),RequestMessage=request};
    }
}
